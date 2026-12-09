/// @file p2pmatchresync.cpp
/// @brief P2p::Match の単一期限テーブル（tick / nextDeadline）と再接続・状態照合の実装

#include "p2pmatch.h"

#include "p2precordkinds.h"

namespace P2p {

// ---------------------------------------------------------------- 期限（単一テーブル）

std::vector<Match::MatchDeadline> Match::collectDeadlines(qint64 t) const
{
    std::vector<MatchDeadline> deadlines;
    const NetworkPolicy policy = NetworkPolicy::v1();

    if (std::holds_alternative<FinishedPhase>(m_phase)) return deadlines;
    if (const auto* opening = std::get_if<OpeningPhase>(&m_phase)) {
        deadlines.push_back({opening->deadline + 1, DeadlineKind::OpeningExpired});
        return deadlines;
    }
    if (const auto* finishing = std::get_if<FinishingPhase>(&m_phase)) {
        deadlines.push_back({finishing->agreedAt + kResultSignatureWaitMs + 1, DeadlineKind::ResultSignatureExpired});
        return deadlines;
    }
    if (std::holds_alternative<ReconnectingPhase>(m_phase)) {
        if (const std::optional<qint64> waitAt = m_timer.reconnectWaitDeadline(policy.reconnectWaitMs)) {
            deadlines.push_back({*waitAt, DeadlineKind::ReconnectWaitExpired});
        }
        if (const std::optional<qint64> totalAt = m_timer.disconnectTotalDeadline(policy.disconnectTotalMs)) {
            deadlines.push_back({*totalAt, DeadlineKind::DisconnectTotalExpired});
        }
        return deadlines;
    }

    const auto* playing = std::get_if<PlayingPhase>(&m_phase);
    if (!playing) return deadlines;

    if (m_control.isOverLimit()) {
        deadlines.push_back({t, DeadlineKind::ControlOverLimit});
        return deadlines;
    }

    // 1局の実時間の上限: 合意中断を提案する（合意できなければ未確定で終える）
    const qint64 limitDeadline = m_startedAt + static_cast<qint64>(policy.gameLimitMs) + 1;
    const qint64 hardLimitDeadline = m_startedAt + static_cast<qint64>(policy.gameLimitMs + policy.reconnectWaitMs) + 1;
    if (t >= limitDeadline) {
        if (!m_result.myProposal()) deadlines.push_back({t, DeadlineKind::GameLimitSoft});
        deadlines.push_back({hardLimitDeadline, DeadlineKind::GameLimitHard});
        return deadlines;
    }
    if (!m_result.myProposal()) deadlines.push_back({limitDeadline, DeadlineKind::GameLimitSoft});
    deadlines.push_back({hardLimitDeadline, DeadlineKind::GameLimitHard});

    // 着手の確認: 5秒で同じメッセージを再送し、30秒で接続の復旧へ移る
    if (m_pending && m_pending->sent) {
        deadlines.push_back({m_timer.disconnectDetectDeadline(policy.disconnectDetectMs), DeadlineKind::DisconnectDetect});
        deadlines.push_back({m_pending->sentAt + static_cast<qint64>(policy.resendMs), DeadlineKind::ResendPending});
    }

    if (!m_result.hasAgreed()) {
        const quint64 byoyomi = m_setup.terms.byoyomiMs;
        if (isMyTurn() && !m_pending && !playing->myTimeoutDeclared && m_timer.myTurnStarted()) {
            deadlines.push_back({m_timer.myTurnDeadline(myMainMs() + byoyomi), DeadlineKind::MyTimeout});
        } else if (!isMyTurn() && playing->claimedTimeoutPly != lastState().ply) {
            deadlines.push_back(
                {m_timer.opponentTimeoutDeadline(opponentMainMs() + byoyomi + policy.toleranceMs),
                 DeadlineKind::OpponentTimeout});
        }
    }
    return deadlines;
}

void Match::tick()
{
    const qint64 t = now();
    for (const MatchDeadline& d : collectDeadlines(t)) {
        if (t < d.at) continue;
        switch (d.kind) {
        case DeadlineKind::OpeningExpired:
            finish(Settlement::Error, ErrorCode::Expired);
            return;
        case DeadlineKind::ResultSignatureExpired:
            finish(Settlement::SignatureMissing, std::nullopt);
            return;
        case DeadlineKind::ReconnectWaitExpired:
            finish(Settlement::Disconnected, std::nullopt);
            return;
        case DeadlineKind::DisconnectTotalExpired:
            finish(Settlement::Aborted, ErrorCode::DisconnectLimit);
            return;
        case DeadlineKind::ControlOverLimit:
            failWithError(ErrorCode::LimitExceeded, lastState().ply);
            return;
        case DeadlineKind::GameLimitSoft:
            proposeResult(Outcome::Aborted, Cause::AgreedAbort);
            break;
        case DeadlineKind::GameLimitHard:
            abort(ErrorCode::GameTimeLimit);
            return;
        case DeadlineKind::DisconnectDetect:
            connectionLost();
            return;
        case DeadlineKind::ResendPending:
            resendPending();
            break;
        case DeadlineKind::MyTimeout:
            if (auto* playing = std::get_if<PlayingPhase>(&m_phase)) {
                playing->myTimeoutDeclared = true;
                proposeResult(GameRules::winnerOutcome(them()), Cause::Timeout);
            }
            break;
        case DeadlineKind::OpponentTimeout:
            if (auto* playing = std::get_if<PlayingPhase>(&m_phase)) {
                playing->claimedTimeoutPly = lastState().ply;
                proposeResult(GameRules::winnerOutcome(me()), Cause::Timeout);
            }
            break;
        }
    }
}

std::optional<qint64> Match::nextDeadline() const
{
    const std::vector<MatchDeadline> deadlines = collectDeadlines(now());
    if (deadlines.empty()) return std::nullopt;
    qint64 best = deadlines.front().at;
    for (const MatchDeadline& d : deadlines) best = qMin(best, d.at);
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
    reconnecting.resync = ResyncAwaitingConnection{};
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
    const QByteArray myRandom = Crypto::randomBytes(kNonceSize);
    m_control.restart();
    reconnecting->resync = ResyncAwaitingHello{myRandom};
    send(FrameType::Hello, ReconnectHello{sideCode(me()), myRandom}.toCbor());
}

void Match::handleReconnectHello(const ReconnectHello& hello)
{
    auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    if (!reconnecting) return;
    const auto* awaitingHello = std::get_if<ResyncAwaitingHello>(&reconnecting->resync);
    if (!awaitingHello || hello.side != sideCode(them()) || hello.connectionRandom == awaitingHello->myRandom) {
        return;
    }
    m_control.setConnectionId(connectionIdFor(m_gameId, me(), awaitingHello->myRandom, hello.connectionRandom));
    // 新しい connectionId に対する RESUME の一局用鍵の署名で、相手を確かめ直す
    reconnecting->resync = ResyncAwaitingResume{};
    sendControl(ControlKind::Resume, ControlBody::resume(lastState().ply, lastState().hash()));
}

void Match::handleResume(const ControlBody::Resume* resume)
{
    auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    if (!resume || !reconnecting || !std::holds_alternative<ResyncAwaitingResume>(reconnecting->resync)) {
        return failWithError(ErrorCode::StateConflict, 0);
    }
    const quint32 myPly = lastState().ply;
    if (resume->latestPly > myPly) {
        // 自分が古い: 足りない分を求める（RESUME の最新手数・ハッシュを記憶して final 時に照合する。L3）
        reconnecting->resync = ResyncAwaitingSyncChunks{resume->latestPly, resume->latestStateHash};
        send(FrameType::SyncRequest, SyncRequestPayload{myPly + 1, lastState().hash()}.toCbor());
        return;
    }
    // 相手の最新は自分も持っている: 同じ状態であること
    if (m_line.at(resume->latestPly).state.hash() != resume->latestStateHash) {
        return failWithError(ErrorCode::StateConflict, resume->latestPly);
    }
    // 同じなら照合は終わり。相手が古ければ、相手の SYNC_REQUEST に応えてから終える
    if (resume->latestPly == myPly) finishResume();
    else reconnecting->resync = ResyncAwaitingSyncRequest{};
}

void Match::handleSyncRequest(const SyncRequestPayload& request)
{
    // 応えるのは、再接続の照合で相手の要求を待っている間の1回だけ（監査 2026-11-13 P17）
    const auto* reconnecting = std::get_if<ReconnectingPhase>(&m_phase);
    if (!reconnecting || !std::holds_alternative<ResyncAwaitingSyncRequest>(reconnecting->resync)) return;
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
    if (!reconnecting) return failWithError(ErrorCode::StateConflict, 0);
    const auto* awaitingChunks = std::get_if<ResyncAwaitingSyncChunks>(&reconnecting->resync);
    if (!awaitingChunks) return failWithError(ErrorCode::StateConflict, 0);
    // commit() 等で m_phase が変わり得るため、検証用の期待値を先に値コピーしておく
    const quint32 expectedPly = awaitingChunks->expectedPly;
    const QByteArray expectedHash = awaitingChunks->expectedHash;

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
    if (chunk.final) {
        if (lastState().ply != expectedPly || lastState().hash() != expectedHash) {
            return failWithError(ErrorCode::StateConflict, lastState().ply);
        }
        finishResume();
    }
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
    // 同期中に棋譜から終局が決まった局面を取り込んでいた場合は、Playing 遷移後に結果を提案する（L3）
    if (!m_result.hasAgreed() && !m_pending) {
        if (const std::optional<GameRules::Terminal>& terminal = m_line.terminal()) {
            proposeResult(terminal->outcome, terminal->cause);
        }
    }
    // 結果を提案していたなら送り直す（未承認着手がある間は古い手数の提案を再送しない）
    if (!m_result.hasAgreed() && !m_pending) {
        if (const std::optional<FinalResult> proposal = m_result.takeProposalForResend()) {
            proposeResult(proposal->outcome, proposal->cause);
        }
    }
}

} // namespace P2p
