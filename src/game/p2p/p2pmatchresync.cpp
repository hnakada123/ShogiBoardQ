/// @file p2pmatchresync.cpp
/// @brief P2p::Match の期限判定（tick / nextDeadline）と再接続・状態照合の実装

#include "p2pmatch.h"

#include "p2precordkinds.h"

namespace P2p {

namespace {

/// 接続ID（双方の乱数を先手・後手の順に並べて作る。実装仕様 8.3節）
QByteArray connectionIdOf(const QByteArray& gameId, Turn me, const QByteArray& myRandom,
                          const QByteArray& opponentRandom)
{
    const auto [black, white] = inSideOrder(me, myRandom, opponentRandom);
    return connectionId(gameId, black, white);
}

void considerDeadline(std::optional<qint64>& best, qint64 candidate)
{
    best = best ? qMin(*best, candidate) : candidate;
}

} // namespace

// ---------------------------------------------------------------- 期限

void Match::tick()
{
    const qint64 t = now();
    const NetworkPolicy policy = NetworkPolicy::v1();

    if (std::holds_alternative<FinishedPhase>(m_phase)) {
        return;
    }
    if (const auto* opening = std::get_if<OpeningPhase>(&m_phase)) {
        if (t > opening->deadline) finish(Settlement::Error, ErrorCode::Expired);
        return;
    }
    if (const auto* finishing = std::get_if<FinishingPhase>(&m_phase)) {
        if (t - finishing->agreedAt > kResultSignatureWaitMs) finish(Settlement::SignatureMissing, std::nullopt);
        return;
    }
    if (std::holds_alternative<ReconnectingPhase>(m_phase)) {
        if (m_timer.currentDisconnectMs(t) > static_cast<qint64>(policy.reconnectWaitMs)) {
            finish(Settlement::Disconnected, std::nullopt);
        } else if (m_timer.disconnectedTotalMs(t) > static_cast<qint64>(policy.disconnectTotalMs)) {
            finish(Settlement::Aborted, ErrorCode::DisconnectLimit);
        }
        return;
    }

    auto* playing = std::get_if<PlayingPhase>(&m_phase);
    if (!playing) return;

    if (m_control.isOverLimit()) return failWithError(ErrorCode::LimitExceeded, lastState().ply);
    // 1局の実時間の上限: 合意中断を提案する（合意できなければ未確定で終える）
    if (t - m_startedAt > static_cast<qint64>(policy.gameLimitMs)) {
        if (!m_result.myProposal) proposeResult(Outcome::Aborted, Cause::AgreedAbort);
        if (t - m_startedAt > static_cast<qint64>(policy.gameLimitMs + policy.reconnectWaitMs)) {
            abort(ErrorCode::GameTimeLimit);
        }
        return;
    }
    // 着手の確認: 5秒で同じメッセージを再送し、30秒で接続の復旧へ移る
    if (m_pending && m_pending->sent) {
        if (m_timer.observedMs(t) > static_cast<qint64>(policy.disconnectDetectMs)) {
            connectionLost();
            return;
        }
        if (t - m_pending->sentAt >= static_cast<qint64>(policy.resendMs)) resendPending();
    }
    if (m_result.agreed) return;
    const quint64 byoyomi = m_setup.terms.byoyomiMs;
    if (isMyTurn() && !m_pending) {
        // 自分の時計が切れたら、負けを申告する
        if (!playing->myTimeoutDeclared
            && !GameRules::canMoveWithin(myMainMs(), byoyomi, static_cast<quint64>(m_timer.mySpentMs(t)))) {
            playing->myTimeoutDeclared = true;
            proposeResult(GameRules::winnerOutcome(them()), Cause::Timeout);
        }
    } else if (!isMyTurn() && playing->claimedTimeoutPly != lastState().ply) {
        // 相手の着手が届かないまま、相手の R + B に許容差を足した時間を超えたら、時間切れの勝ちを主張できる
        const qint64 observed = m_timer.observedMs(t) - m_timer.disconnectedSinceObservingMs(t);
        if (observed > static_cast<qint64>(opponentMainMs() + byoyomi + policy.toleranceMs)) {
            playing->claimedTimeoutPly = lastState().ply;
            proposeResult(GameRules::winnerOutcome(me()), Cause::Timeout);
        }
    }
}

std::optional<qint64> Match::nextDeadline() const
{
    const NetworkPolicy policy = NetworkPolicy::v1();

    if (std::holds_alternative<FinishedPhase>(m_phase)) {
        return std::nullopt;
    }
    if (const auto* opening = std::get_if<OpeningPhase>(&m_phase)) {
        return opening->deadline + 1;
    }
    if (const auto* finishing = std::get_if<FinishingPhase>(&m_phase)) {
        return finishing->agreedAt + kResultSignatureWaitMs + 1;
    }
    if (std::holds_alternative<ReconnectingPhase>(m_phase)) {
        const qint64 start = m_timer.disconnectStart();
        if (start < 0) return std::nullopt;
        const qint64 waitAt = start + static_cast<qint64>(policy.reconnectWaitMs) + 1;
        const qint64 totalRemaining =
            qMax<qint64>(0, static_cast<qint64>(policy.disconnectTotalMs) - m_timer.disconnectedTotalClosed());
        const qint64 totalAt = start + totalRemaining + 1;
        return qMin(waitAt, totalAt);
    }

    const auto* playing = std::get_if<PlayingPhase>(&m_phase);
    if (!playing) return std::nullopt;
    if (m_control.isOverLimit()) return now();

    std::optional<qint64> best;
    if (!m_result.myProposal) {
        considerDeadline(best, m_startedAt + static_cast<qint64>(policy.gameLimitMs) + 1);
    }
    considerDeadline(best, m_startedAt + static_cast<qint64>(policy.gameLimitMs + policy.reconnectWaitMs) + 1);

    if (m_pending && m_pending->sent) {
        considerDeadline(best, m_timer.observeStart() + static_cast<qint64>(policy.disconnectDetectMs) + 1);
        considerDeadline(best, m_pending->sentAt + static_cast<qint64>(policy.resendMs));
    }

    if (!m_result.agreed) {
        const quint64 byoyomi = m_setup.terms.byoyomiMs;
        if (isMyTurn() && !m_pending && !playing->myTimeoutDeclared && m_timer.myTurnStarted()) {
            considerDeadline(best, m_timer.myTurnStart() + static_cast<qint64>(myMainMs() + byoyomi));
        } else if (!isMyTurn() && playing->claimedTimeoutPly != lastState().ply) {
            const qint64 disconnectedSinceObserve =
                m_timer.disconnectedTotalClosed() - m_timer.disconnectedAtObserveStart();
            const qint64 opponentLimit =
                static_cast<qint64>(opponentMainMs() + byoyomi + policy.toleranceMs);
            considerDeadline(best, m_timer.observeStart() + disconnectedSinceObserve + opponentLimit + 1);
        }
    }
    return best;
}

// ---------------------------------------------------------------- 再接続

void Match::connectionLost()
{
    if (std::holds_alternative<FinishedPhase>(m_phase) || std::holds_alternative<ReconnectingPhase>(m_phase)) {
        return;
    }
    if (std::holds_alternative<OpeningPhase>(m_phase)) {
        finish(Settlement::Error, ErrorCode::Expired);
        return;
    }
    if (std::holds_alternative<FinishingPhase>(m_phase)) {
        // 結果は一致している。相手の署名を待たずに、署名のない証跡として閉じる
        finish(Settlement::SignatureMissing, std::nullopt);
        return;
    }

    const auto& playing = std::get<PlayingPhase>(m_phase);
    // 承認のない自分の手を送ってから待っていた時間（切れていた時間を除く）。照合の後に切断の時間として数える
    const qint64 unack = m_pending && m_pending->sent
                             ? m_timer.observedMs(now()) - m_timer.disconnectedSinceObservingMs(now())
                             : 0;
    ReconnectingPhase reconnecting;
    reconnecting.step = Resync::AwaitingConnection;
    reconnecting.unacknowledgedMs = unack;
    reconnecting.savedClaimedTimeoutPly = playing.claimedTimeoutPly;
    reconnecting.savedMyTimeoutDeclared = playing.myTimeoutDeclared;
    m_phase = std::move(reconnecting);
    m_timer.disconnected(now());
    emitEvent(MatchEvent{MatchEvent::Type::Reconnecting, {}, 0, std::nullopt});
}

void Match::connectionEstablished()
{
    auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    if (!reconnecting) return;
    // 接続ごとに新しい乱数で connectionId を決め直し、制御メッセージの番号を数え直す
    reconnecting->myRandom = Crypto::randomBytes(kNonceSize);
    m_control.restart();
    reconnecting->step = Resync::AwaitingHello;
    send(FrameType::Hello, ReconnectHello{sideCode(me()), reconnecting->myRandom}.toCbor());
}

void Match::handleReconnectHello(const ReconnectHello& hello)
{
    auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    if (!reconnecting || reconnecting->step != Resync::AwaitingHello || hello.side != sideCode(them())
        || hello.connectionRandom == reconnecting->myRandom) {
        return;
    }
    m_control.setConnectionId(connectionIdOf(m_gameId, me(), reconnecting->myRandom, hello.connectionRandom));
    // 新しい connectionId に対する RESUME の一局用鍵の署名で、相手を確かめ直す
    reconnecting->step = Resync::AwaitingResume;
    sendControl(ControlKind::Resume, ControlBody::resume(lastState().ply, lastState().hash()));
}

void Match::handleResume(const CborValue& body)
{
    auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    const std::optional<ControlBody::Resume> resume = ControlBody::parseResume(body);
    if (!resume || !reconnecting || reconnecting->step != Resync::AwaitingResume) {
        return failWithError(ErrorCode::StateConflict, 0);
    }
    const quint32 myPly = lastState().ply;
    if (resume->latestPly > myPly) {
        // 自分が古い: 足りない分を求める
        reconnecting->step = Resync::AwaitingSyncChunks;
        send(FrameType::SyncRequest, SyncRequestPayload{myPly + 1, lastState().hash()}.toCbor());
        return;
    }
    // 相手の最新は自分も持っている: 同じ状態であること
    if (m_line.at(resume->latestPly).state.hash() != resume->latestStateHash) {
        return failWithError(ErrorCode::StateConflict, resume->latestPly);
    }
    // 同じなら照合は終わり。相手が古ければ、相手の SYNC_REQUEST に応えてから終える
    if (resume->latestPly == myPly) finishResume();
    else reconnecting->step = Resync::AwaitingSyncRequest;
}

void Match::handleSyncRequest(const SyncRequestPayload& request)
{
    // 応えるのは、再接続の照合で相手の要求を待っている間の1回だけ（監査 2026-11-13 P17）
    const auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    if (!reconnecting || reconnecting->step != Resync::AwaitingSyncRequest) return;
    if (request.fromPly == 0 || request.fromPly > lastState().ply
        || m_line.at(request.fromPly - 1).state.hash() != request.previousStateHash) {
        return failWithError(ErrorCode::StateConflict, request.fromPly);
    }
    quint32 ply = request.fromPly;
    while (ply <= lastState().ply) {
        SyncChunkPayload chunk;
        while (ply <= lastState().ply && chunk.states.size() < kMaxSyncChunkStates) {
            chunk.states.push_back(m_line.at(ply++));
        }
        chunk.final = ply > lastState().ply;
        send(FrameType::SyncChunk, chunk.toCbor());
    }
    finishResume();
}

void Match::handleSyncChunk(const SyncChunkPayload& chunk)
{
    const auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    if (!reconnecting || reconnecting->step != Resync::AwaitingSyncChunks) {
        return failWithError(ErrorCode::StateConflict, 0);
    }
    for (const SignedState& s : chunk.states) {
        // 棋譜から終局が決まった局面の後の状態は取り込まない（着手の提案と同じ）
        if (isDecidedByRecord()) return failWithError(ErrorCode::StateConflict, s.state.ply);
        if (s.state.ply != lastState().ply + 1 || !verifyApproval(s.state, s.blackApproval, Turn::Black)
            || !verifyApproval(s.state, s.whiteApproval, Turn::White)
            || GameRules::checkNext(lastState(), s.state, m_setup.terms) != GameRules::StateCheck::Ok) {
            return failWithError(ErrorCode::StateConflict, s.state.ply);
        }
        // 確認待ちだった自分の手と違う状態は受け入れない
        const bool replacesPending = m_pending && s.state.ply == m_pending->state.state.ply;
        if (replacesPending && s.state != m_pending->state.state) {
            return failWithError(ErrorCode::StateConflict, s.state.ply);
        }
        if (!persist(RecordKinds::state(s))) return failWithError(ErrorCode::StorageError, s.state.ply);
        const bool byMe = isMyTurn();
        if (replacesPending) m_pending.reset();
        if (!byMe) m_timer.startMyTurn(now());
        commit(s);
        if (std::holds_alternative<FinishedPhase>(m_phase)) return;
    }
    if (chunk.final) finishResume();
}

void Match::finishResume()
{
    auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    if (!reconnecting) return;
    const qint64 unacknowledgedMs = reconnecting->unacknowledgedMs;
    const PlayingPhase restored{reconnecting->savedClaimedTimeoutPly, reconnecting->savedMyTimeoutDeclared};

    m_timer.reconnected(now());
    // 承認を待った時間は切断の時間として1局の切断の上限に数える（監査 2026-11-21 S1）
    if (m_pending) m_timer.addDisconnected(unacknowledgedMs);
    if (m_timer.disconnectedTotalMs(now()) > static_cast<qint64>(NetworkPolicy::v1().disconnectTotalMs)) {
        // 接続は再確立済みのため ABORT を送信して即座に Finished へ遷移する（Playing への偽装代入はしない）
        if (!m_line.isEmpty()) {
            sendControl(ControlKind::Abort, ControlBody::abort(lastState().hash(), ErrorCode::DisconnectLimit),
                        /*allowDuringResume=*/true);
        }
        finish(Settlement::Aborted, ErrorCode::DisconnectLimit);
        return;
    }

    m_phase = restored;
    emitEvent(MatchEvent{MatchEvent::Type::Resumed, {}, 0, std::nullopt});
    if (m_pending) {
        m_pending->sent = false;
        resendPending();
    }
    // 結果を提案していたなら送り直す
    if (m_result.myProposal) {
        const FinalResult proposal = *m_result.myProposal;
        m_result.myProposal.reset();
        proposeResult(proposal.outcome, proposal.cause);
    }
}

} // namespace P2p
