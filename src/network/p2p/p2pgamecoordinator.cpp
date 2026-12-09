/// @file p2pgamecoordinator.cpp
/// @brief P2P対局の司令塔の実装

#include "p2pgamecoordinator.h"

#include <QDateTime>

#include "builtinengines.h"
#include "gameboard.h"
#include "gameinfokeys.h"
#include "logcategories.h"
#include "matchending.h"
#include "matchengineseat.h"
#include "matchrecordsink.h"
#include "p2pdisplayname.h"
#include "p2pknownpeers.h"
#include "p2precordstore.h"
#include "p2ptransport.h"
#include "shogiclock.h"
#include "usigotime.h"

namespace {

using P2p::Cause;

/// 条件の確認と開始署名の期限（条件の交換と双方の利用者による確認を終えるまで。実装仕様 3.3節）
constexpr qint64 kConfirmationMs = 60'000;
/// 再接続の間隔
constexpr qint64 kReconnectIntervalMs = 5'000;

using P2p::turnOf;

} // namespace

P2pGameCoordinator::P2pGameCoordinator(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_driver({deps.gameBoard, deps.clock, deps.activity, this})
    , m_engines(deps.engines)
    , m_clockMonitor(new P2pClockMonitor(this))
{
    connect(m_clockMonitor, &P2pClockMonitor::deadlineReached, this, &P2pGameCoordinator::onDeadline);
    connect(m_clockMonitor, &P2pClockMonitor::clockDiscontinuityDetected,
            this, &P2pGameCoordinator::onClockDiscontinuity);
}

P2pGameCoordinator::~P2pGameCoordinator() = default;

void P2pGameCoordinator::setEnvironment(P2pTransport* transport, P2pRecordStore* store, P2pKnownPeers* knownPeers,
                                        const P2p::SigningKey* playerKey)
{
    m_transport = transport;
    m_store = store;
    if (m_knownPeers != knownPeers) {
        if (m_knownPeers) disconnect(m_knownPeers, &P2pKnownPeers::changed, this, &P2pGameCoordinator::onKnownPeersChanged);
        if (knownPeers) connect(knownPeers, &P2pKnownPeers::changed, this, &P2pGameCoordinator::onKnownPeersChanged);
    }
    m_knownPeers = knownPeers;
    m_playerKey = playerKey;
}

void P2pGameCoordinator::onKnownPeersChanged()
{
    // 交渉の途中（条件確認画面が出ている間）に相手をブロックした・友だちの申し込みの相手を友だちから外したら、
    // 交渉をやめる（ブロックは相手の HELLO のときにしか見ないので。監査 2026-11-21 I-9）
    if (m_phase != Phase::Negotiating || !m_negotiation || !m_negotiation->opponent() || !m_knownPeers) return;
    const P2pKnownPeer* peer = m_knownPeers->find(m_negotiation->opponent()->playerKey);
    const bool blocked = peer && peer->blocked;
    const bool noLongerFriend = m_friendNegotiation && !(peer && peer->isFriend);
    if (blocked || noLongerFriend) cancelNegotiation();
}

bool P2pGameCoordinator::Conditions::isValid() const
{
    return P2p::DisplayName::isValid(displayName) && terms.isValid();
}

QByteArray P2pGameCoordinator::opponentPlayerKey() const
{
    if (m_match) return m_match->agreement().playerKey(!m_match->iAmBlack());
    if (m_negotiation && m_negotiation->opponent()) return m_negotiation->opponent()->playerKey;
    return {};
}

// ---------------------------------------------------------------- 交渉

bool P2pGameCoordinator::startNegotiation(const NegotiationRequest& request)
{
    if (isBusy() || !m_transport || !m_playerKey || !m_playerKey->isValid() || request.connection == 0) return false;
    // エンジンで指すなら、エンジンの枠と、登録エンジンの場所が要る
    const PlayerSetup& player = request.mine.player;
    if (player.isEngine() && (!m_engines || player.enginePath.isEmpty())) return false;
    resetMatch();
    P2p::NegotiationConfig config;
    config.role = request.role;
    config.networkId = m_transport->networkId();
    config.myPeerId = m_transport->localPeerId();
    config.opponentPeerId = request.opponentPeerIdBytes;
    config.myDisplayName = request.mine.displayName;
    config.mySide = request.mine.side;
    config.myKind = player.kind;
    config.hostTerms = request.mine.terms;
    config.expectedPlayerKey = request.friendPlayerKey;
    config.nowSeconds = []() { return static_cast<quint64>(QDateTime::currentSecsSinceEpoch()); };
    P2pKnownPeers* known = m_knownPeers;
    // ブロックは申込みで名乗ったプレイヤーID で判定してよい（名乗った側が断られるだけ。実装仕様 3.3節）
    config.isBlocked = [known](const QByteArray& playerKey) {
        const P2pKnownPeer* peer = known ? known->find(playerKey) : nullptr;
        return peer && peer->blocked;
    };
    m_negotiation = std::make_unique<P2p::Negotiation>(config, m_playerKey);
    m_connection = request.connection;
    m_opponentPeerId = request.opponentPeerId;
    m_role = request.role;
    m_viaRelay = request.viaRelay;
    m_friendNegotiation = !request.friendPlayerKey.isEmpty();
    m_opponentDisplayName.clear();
    m_myDisplayName = request.mine.displayName;
    m_player = player;
    m_confirmationDeadline = now() + kConfirmationMs;
    m_phase = Phase::Negotiating;
    m_engineLaunched = false;
    armNextDeadline();
    m_negotiation->begin();
    flushNegotiation();
    return true;
}

void P2pGameCoordinator::launchEngine()
{
    // エンジンは、相手の HELLO を受け入れてから（名乗った ID・ブロック・友だちの照合の後）起動し、利用者が条件を
    // 確かめている間に初期化を済ませる（readyok まで開始署名を送らない。起動の失敗は戻った後に届く）。接続を開いた
    // だけの相手に、エンジンを起動させない（監査 2026-11-21 S9）
    if (!m_player.isEngine() || m_engineLaunched || !m_negotiation || !m_negotiation->opponent()) return;
    m_engineLaunched = true;
    m_engineRequestedPly = -1;
    if (!m_engineSeat) {
        m_engineSeat = new MatchEngineSeat(m_engines, this);
        connect(m_engineSeat, &MatchEngineSeat::initialized, this, &P2pGameCoordinator::onEngineInitialized);
        connect(m_engineSeat, &MatchEngineSeat::errorOccurred, this, &P2pGameCoordinator::onEngineError);
        connect(m_engineSeat, &MatchEngineSeat::moveReady, this, &P2pGameCoordinator::onEngineMoveReady);
        connect(m_engineSeat, &MatchEngineSeat::resigned, this, &P2pGameCoordinator::onEngineResigned);
        connect(m_engineSeat, &MatchEngineSeat::declaredWin, this, &P2pGameCoordinator::onEngineDeclaredWin);
    }
    m_engineTimeSource.setSnapshot([this](Turn side, bool pondering) { return engineTimingSnapshot(side, pondering); });
    MatchEngineSeat::Params params;
    params.slot = 1;
    params.enginePath = m_player.enginePath;
    params.engineName = BuiltinEngines::displayName(m_player.engineName);
    params.profileName = m_player.engineName;
    params.role = QStringLiteral("P2P");
    params.timeSource = &m_engineTimeSource;
    emit engineStarting();
    m_engineSeat->start(params);
}

MatchSearchTiming P2pGameCoordinator::engineTimingSnapshot(Turn side, bool pondering) const
{
    if (!m_match) return MatchSearchTiming::fromInput(UsiGoTimeInput{});
    const P2p::TimeControlTerms terms = m_match->terms();
    // 残り時間は、双方が署名した最新の状態のもの。自分の手を送って承認を待つ間は、その手の消費を引いた残り
    const P2p::GameState* pending = m_match->pendingState();
    const P2p::GameState& state = pending ? *pending : m_match->lastState();
    const Turn mine = turnOf(m_match->iAmBlack());
    // 自分の今の手番の経過時間は、まだ残りから引いていない（先読みを始めるのは、指し手を送る直前。その手の消費を
    // 引いた残りが、次の自分の手番の持ち時間になる）。相手の手番の経過時間は、相手の申告が届くまで分からない
    const qint64 unsettled = !pending && m_match->isMyTurn() ? m_match->myTurnSpentMs() : 0;
    const auto remainingOf = [&state](Turn player) { return static_cast<qint64>(state.mainMs(player)); };
    const auto clockSide = [&](Turn player) {
        return UsiClockSide{remainingOf(player), false, player == mine ? unsettled : 0};
    };
    UsiGoTimeInput input = UsiGoTimeCalculator::fromClock(P2p::GameRules::timeControl(terms), side, pondering,
                                                          clockSide(Turn::Black), clockSide(Turn::White));
    // 基本の持ち時間を使い切った後は、秒読みの残りだけを使える
    const qint64 byoyomi = static_cast<qint64>(terms.byoyomiMs);
    if (!pondering && side == mine && byoyomi > 0) {
        input.moverByoyomiMs = qMax<qint64>(0, byoyomi - qMax<qint64>(0, unsettled - remainingOf(mine)));
    }
    return MatchSearchTiming::fromInput(input);
}

void P2pGameCoordinator::flushNegotiation()
{
    if (!m_negotiation) return;
    sendFrames(m_negotiation->takeOutgoing());
    if (m_negotiation->opponent()) m_opponentDisplayName = m_negotiation->opponent()->displayName;
    switch (m_negotiation->stage()) {
    case P2p::Negotiation::Stage::Started:
        endNegotiation(true);
        return;
    case P2p::Negotiation::Stage::Failed:
        endNegotiation(false);
        return;
    default:
        launchEngine();
        emit negotiationChanged();
        return;
    }
}

void P2pGameCoordinator::sendFrames(const std::vector<P2p::Frame>& frames)
{
    if (!m_transport || m_connection == 0) return;
    for (const P2p::Frame& frame : frames) m_transport->sendFrame(m_connection, frame.encode());
}

void P2pGameCoordinator::confirmStart()
{
    if (m_phase != Phase::Negotiating || !m_negotiation) return;
    // 対局が始まるとすぐ時計が動くので、エンジンが指せるようになるまで開始署名を送らない
    if (isEngineStarting()) return;
    m_negotiation->confirm();
    flushNegotiation();
}

void P2pGameCoordinator::cancelNegotiation()
{
    if (m_phase != Phase::Negotiating || !m_negotiation) return;
    m_negotiation->cancel();
    flushNegotiation();
}

void P2pGameCoordinator::endNegotiation(bool started)
{
    if (started) {
        startMatch();
        return;
    }
    const std::optional<P2p::ErrorCode> code = m_negotiation ? m_negotiation->failure() : std::nullopt;
    const bool byPeer = m_negotiation && m_negotiation->failedByPeer();
    if (m_transport && m_connection != 0) m_transport->closeConnection(m_connection);
    m_connection = 0;
    m_phase = Phase::Idle;
    stopTimers();
    // 対局は始まらないので、起動したエンジンを手放す
    releaseEngine();
    emit negotiationEnded(false, code, byPeer);
}

// ---------------------------------------------------------------- 対局の開始

void P2pGameCoordinator::startMatch()
{
    P2p::Negotiation& n = *m_negotiation;
    const P2p::MatchSetup setup = n.matchSetup();
    const QByteArray gameId = setup.agreement.gameId();

    // ジャーナルに書けなければ、対局の状態機械が開始の件を書くところで中断する
    m_journal = m_store ? m_store->createJournal(gameId) : nullptr;
    const auto persist = [this](const P2p::CborValue& record) { return m_journal && m_journal->append(record); };
    m_match = std::make_unique<P2p::Match>(setup, n.takeSessionKey(), m_playerKey, [this]() { return now(); }, persist);
    m_negotiation.reset();
    m_phase = Phase::Playing;
    m_engineRequestedPly = -1;
    if (m_transport) m_transport->setGamePeer(m_opponentPeerId);

    // 相手の開始署名を確かめたので、プレイヤーID を既知の相手として数える
    if (m_knownPeers) m_knownPeers->recordGameStarted(setup.agreement.playerKey(!setup.iAmBlack), m_opponentDisplayName);

    // 棋譜を作ってから P2P対局中にする（対局者名は双方が名乗った表示名）
    const QString initialSfen = QString::fromLatin1(P2p::Rules::initialSfen());
    const TimeControl timeControl = P2p::GameRules::timeControl(setup.terms);
    MatchRecordStart start;
    start.startSfen = initialSfen;
    start.players.seat(turnOf(setup.iAmBlack)).humanName = m_myDisplayName;
    start.players.seat(turnOf(!setup.iAmBlack)).humanName = m_opponentDisplayName;
    start.timeControl = timeControl;
    start.extraInfo.append({GameInfoKeys::kP2pGameId, QString::fromLatin1(gameId.toHex())});

    RecordLine initialRecord;
    initialRecord.startSfen = initialSfen;
    m_driver.beginMatch(LiveMatchDriver::StartParams::forMirror(
        AppActivityState::Activity::DuringP2pGame, std::move(initialRecord), std::move(start), timeControl,
        /*startClockNow=*/false, /*useNewGameReset=*/true, std::nullopt, Turn::Black));

    emit negotiationEnded(true, std::nullopt, false);
    emit gameStarted();
    if (m_player.isEngine()) {
        emit matchEngineStarted(turnOf(setup.iAmBlack), BuiltinEngines::displayName(m_player.engineName));
    }

    m_clockMonitor->startDiscontinuityWatch();
    m_match->begin();
    flushMatch();
}

// ---------------------------------------------------------------- 通信の知らせ

void P2pGameCoordinator::onConnectionOpened(quint64 connection, const QString& peerId, bool viaRelay)
{
    // 対局中の相手の再接続だけを受ける（交渉の接続は startNegotiation で渡される）
    if (m_phase != Phase::Playing || !m_match || peerId != m_opponentPeerId) return;
    if (m_connection != 0 && m_connection != connection && m_transport) m_transport->closeConnection(m_connection);
    // 相手が接続し直してきた（こちらはまだ切れたと気づいていない）: 古い接続を捨てて照合からやり直す
    if (m_match->phase() == P2p::Match::Phase::Playing) m_match->connectionLost();
    m_connection = connection;
    m_viaRelay = viaRelay;
    m_match->connectionEstablished();
    flushMatch();
}

void P2pGameCoordinator::onFrame(quint64 connection, const QByteArray& bytes)
{
    if (!ownsConnection(connection)) return;
    // 通信プロセスが確かめた外枠も、ここで決定的CBORからすべて確かめ直す
    QString error;
    const std::optional<P2p::Frame> frame = P2p::Frame::decode(bytes, &error);
    if (m_phase == Phase::Negotiating && m_negotiation) {
        if (!frame) {
            m_negotiation->cancel();
        } else {
            m_negotiation->receive(*frame);
        }
        flushNegotiation();
        return;
    }
    if (m_phase == Phase::Playing && m_match) {
        if (!frame) {
            qCWarning(lcGame) << "P2P: malformed frame:" << error;
            m_match->abort(P2p::ErrorCode::ConditionMismatch);
        } else {
            m_match->receive(*frame);
        }
        flushMatch();
    }
}

void P2pGameCoordinator::onConnectionClosed(quint64 connection)
{
    if (!ownsConnection(connection)) return;
    m_connection = 0;
    if (m_phase == Phase::Negotiating && m_negotiation) {
        // 招待で接続した側が、相手の応答を受ける前に閉じられたら、招待が受け付けられなかった
        const bool refused = m_role == P2p::kRoleApplicant
                             && m_negotiation->stage() == P2p::Negotiation::Stage::AwaitingHello;
        // 開始前に切れたら交渉をやめる
        m_negotiation->cancel();
        m_negotiation->takeOutgoing();
        endNegotiation(false);
        if (refused) emit inviteRefused();
        return;
    }
    if (m_phase == Phase::Playing && m_match) {
        m_match->connectionLost();
        m_nextReconnectAt = now();
        flushMatch();
    }
}

void P2pGameCoordinator::onRouteChanged(quint64 connection, bool viaRelay)
{
    if (!ownsConnection(connection)) return;
    m_viaRelay = viaRelay;
    emit statusChanged();
}

void P2pGameCoordinator::stopTimers()
{
    m_clockMonitor->stop();
}

void P2pGameCoordinator::armNextDeadline()
{
    std::optional<qint64> nextAt;
    if (m_phase == Phase::Negotiating && m_negotiation) {
        nextAt = m_confirmationDeadline + 1;
    } else if (m_phase == Phase::Playing && m_match) {
        nextAt = m_match->nextDeadline();
        if (m_match->phase() == P2p::Match::Phase::Reconnecting && m_connection == 0
            && m_role == P2p::kRoleApplicant && m_transport) {
            nextAt = nextAt ? qMin(*nextAt, m_nextReconnectAt) : m_nextReconnectAt;
        }
    }
    m_clockMonitor->armDeadline(nextAt);
}

void P2pGameCoordinator::onClockDiscontinuity()
{
    if (m_phase != Phase::Playing || !m_match) {
        m_clockMonitor->stop();
        return;
    }
    if (m_match->phase() != P2p::Match::Phase::Finished) {
        qCWarning(lcGame) << "P2P: clock discontinuity (sleep?), aborting the game";
        m_match->abort(P2p::ErrorCode::ClockDiscontinuity);
        flushMatch();
    }
}

void P2pGameCoordinator::onDeadline()
{
    if (m_phase == Phase::Negotiating && m_negotiation) {
        // 確認の期限（60秒）を過ぎたら取りやめる
        if (now() > m_confirmationDeadline) {
            m_negotiation->cancel();
            flushNegotiation();
        } else {
            armNextDeadline();
        }
        return;
    }
    if (m_phase != Phase::Playing || !m_match) {
        stopTimers();
        return;
    }
    // スリープ・時計の飛びで計時の連続性を確かめられなくなったら、対局を中断する（結果未確定）
    if (m_clockMonitor->checkDiscontinuity() && m_match->phase() != P2p::Match::Phase::Finished) {
        qCWarning(lcGame) << "P2P: clock discontinuity (sleep?), aborting the game";
        m_match->abort(P2p::ErrorCode::ClockDiscontinuity);
        flushMatch();
        return;
    }
    m_match->tick();
    // 回線が切れている間は、申込側（最初に接続した側）が接続し直す
    if (m_match->phase() == P2p::Match::Phase::Reconnecting && m_connection == 0 && m_role == P2p::kRoleApplicant
        && now() >= m_nextReconnectAt && m_transport) {
        m_nextReconnectAt = now() + kReconnectIntervalMs;
        m_transport->reconnectGamePeer(m_opponentPeerId);
    }
    flushMatch();
}

// ---------------------------------------------------------------- 対局の知らせ

void P2pGameCoordinator::flushMatch()
{
    if (!m_match) return;
    sendFrames(m_match->takeOutgoing());
    for (const P2p::MatchEvent& event : m_match->takeEvents()) handleMatchEvent(event);
    armNextDeadline();
}

void P2pGameCoordinator::handleMatchEvent(const P2p::MatchEvent& event)
{
    switch (event.type) {
    case P2p::MatchEvent::Type::Ready:
        syncClock();
        emit statusChanged();
        // 先手のエンジンは、初手の計時が始まったここから考える
        requestEngineMove();
        return;
    case P2p::MatchEvent::Type::MoveCommitted:
        applyCommittedMove(event);
        return;
    case P2p::MatchEvent::Type::OfferReceived:
        if (event.result) emit offerReceived(event.result->cause);
        return;
    case P2p::MatchEvent::Type::ProposalDeclined:
        // 答えを待っている申し出がなくなった（P2P対局のウィンドウの状態の行と、待っている知らせを先に消す）
        emit statusChanged();
        emit proposalDeclined();
        return;
    case P2p::MatchEvent::Type::ResultAgreed:
        // 棋譜を確定してから P2P対局中を手放す（相手の署名の待ちは棋譜の閲覧を止めない）
        if (event.result) {
            finishMatchRuntime(&*event.result);
            emit resultAgreed(*event.result);
        }
        return;
    case P2p::MatchEvent::Type::Reconnecting:
        if (m_transport && m_connection != 0) m_transport->closeConnection(m_connection);
        m_connection = 0;
        m_nextReconnectAt = now();
        if (m_driver.clock()) m_driver.clock()->updateClock();
        emit statusChanged();
        return;
    case P2p::MatchEvent::Type::Resumed:
        emit statusChanged();
        return;
    case P2p::MatchEvent::Type::Finished: {
        finishMatchRuntime(nullptr);
        saveEvidence();
        if (m_knownPeers && m_match->settlement() != P2p::Settlement::MutuallySigned) {
            m_knownPeers->recordUnconfirmed(opponentPlayerKey());
        }
        if (m_transport) {
            m_transport->setGamePeer(QString());
            if (m_connection != 0) m_transport->closeConnection(m_connection);
        }
        m_connection = 0;
        m_phase = Phase::Finished;
        stopTimers();
        emit gameFinished(m_match->settlement(), m_match->endingError(), m_lastEvidencePath);
        return;
    }
    }
}

void P2pGameCoordinator::applyCommittedMove(const P2p::MatchEvent& event)
{
    if (!m_driver.gameBoard() || m_driver.isRecordFinished()) return;
    const std::optional<UsiMove> move = UsiMove::parse(QString::fromLatin1(event.moveUsi));
    if (!move) return;

    const P2p::GameState& state = m_match->lastState();
    const Turn mover = P2p::GameRules::sideToMove(state.ply - 1);
    const bool mine = (mover == Turn::Black) == m_match->iAmBlack();

    LiveMatchDriver::MirrorMoveParams params;
    params.move = *move;
    params.validateLegality = true;
    params.spentMs = static_cast<qint64>(event.spentMs);
    params.clock.remainingMs = std::pair<qint64, qint64>{
        static_cast<qint64>(state.blackMainMs), static_cast<qint64>(state.whiteMainMs)};
    params.clock.nextTurn = P2p::GameRules::sideToMove(state.ply);
    params.clock.startClock = true;
    params.notifyPieceSound = (!mine || m_player.isEngine());

    if (!m_driver.commitMirrorMove(params)) {
        // 状態機械が確かめた手が盤に指せないのは実装の不一致
        m_match->abort(P2p::ErrorCode::InvalidMove);
        flushMatch();
        return;
    }
    emit statusChanged();
    // 相手の手を盤に指したら、自分のエンジンに次の手を頼む
    requestEngineMove();
}

void P2pGameCoordinator::syncClock()
{
    if (!m_match) return;
    const P2p::GameState& state = m_match->lastState();
    LiveMatchDriver::MirrorClockUpdate update;
    update.remainingMs = std::pair<qint64, qint64>{
        static_cast<qint64>(state.blackMainMs), static_cast<qint64>(state.whiteMainMs)};
    update.nextTurn = P2p::GameRules::sideToMove(state.ply);
    update.startClock = true;
    m_driver.syncMirrorClock(update, /*notifyNow=*/true);
}

void P2pGameCoordinator::finishMatchRuntime(const P2p::FinalResult* result)
{
    const quint32 ply = result ? result->ply : (m_match ? m_match->lastState().ply : 0);
    m_driver.finishMatch(LiveMatchDriver::EndingParams::forMirror(
        result ? P2p::GameRules::endInfo(*result) : MatchGameEndInfo{MatchCause::BreakOff, Turn::Black},
        P2p::GameRules::sideToMove(ply), /*shouldAutoSave=*/false, /*shouldReleaseActivity=*/true,
        std::nullopt, [this, result]() { finishEngine(result); }));
}

void P2pGameCoordinator::saveEvidence()
{
    if (!m_match || !m_store) return;
    P2pHistoryInfo info;
    info.mySide = P2p::sideCode(mySide());
    info.opponentDisplayName = m_opponentDisplayName;
    info.settlement = m_match->settlement();
    info.endedAt = static_cast<quint64>(QDateTime::currentSecsSinceEpoch());
    // 相手が同じ手数の異なる状態に署名した証明があれば、ジャーナルを残す
    if (m_journal) m_journal->close();
    m_lastEvidencePath = m_store->saveEvidence(m_match->evidence(), info, m_match->hasConflictProof());
    m_journal.reset();
}

void P2pGameCoordinator::resetMatch()
{
    stopTimers();
    releaseEngine();
    m_clockMonitor->resetWatchBaseline();
    m_match.reset();
    m_negotiation.reset();
    m_journal.reset();
    m_driver.reset();
    m_connection = 0;
    m_phase = Phase::Idle;
}

// ---------------------------------------------------------------- 対局の操作

GameChannel::MoveResult P2pGameCoordinator::playMove(const UsiMove& move)
{
    if (!isHumanToMove()) return GameChannel::MoveResult::Rejected;
    const P2p::Match::MoveError error = m_match->playMove(move);
    if (error == P2p::Match::MoveError::None) {
        onMoveSent(/*notifySound=*/true);
    }
    flushMatch();
    emit statusChanged();
    // 盤は相手の承認を受けてから動かす（確認待ちの手を棋譜へ先に入れない）
    return error == P2p::Match::MoveError::None ? GameChannel::MoveResult::Sent : GameChannel::MoveResult::Rejected;
}

void P2pGameCoordinator::onMoveSent(bool notifySound)
{
    // 駒を置いた時点に合わせる。消費時間は送る状態を作った時点で固定しているので、自分の時計をその残り時間で止める
    const P2p::GameState* sent = m_match->pendingState();
    if (!sent) return;
    m_driver.notifyMoveSent(
        P2p::GameRules::sideToMove(sent->ply - 1),
        static_cast<int>(sent->ply),
        std::pair<qint64, qint64>{static_cast<qint64>(sent->blackMainMs), static_cast<qint64>(sent->whiteMainMs)},
        notifySound);
}

bool P2pGameCoordinator::canResign() const
{
    // エンジンに指させている対局でも、自分の手番なら人が投了できる（通信対局と同じ）
    return isMyMoveExpected();
}

void P2pGameCoordinator::resign()
{
    if (!m_match || !m_match->resign()) return;
    // エンジンに指させている対局で人が投了したら、考えているエンジンの指し手はもう受けない（投了を送った後に指さない）
    if (m_engineSeat) m_engineSeat->cancelThinking();
    flushMatch();
}

void P2pGameCoordinator::offerDraw()
{
    offer(Cause::AgreedDraw);
}

void P2pGameCoordinator::offerAbort()
{
    offer(Cause::AgreedAbort);
}

void P2pGameCoordinator::offer(P2p::Cause cause)
{
    if (!m_match) return;
    const P2p::Match::OfferResult result = m_match->offer(cause);
    if (result == P2p::Match::OfferResult::Sent) flushMatch();
    // 申し出た側にも、申し出たことを知らせる（相手には尋ねる箱が出るが、申し出た側には何も出ず、押せたのかが分からな
    // かった）。答えを待っている間に押し直したときは送り直さないが、相手が尋ねられている申し出を知らせ直す
    const std::optional<Cause> waiting = m_match->offerAwaitingAnswer();
    if (result != P2p::Match::OfferResult::Unavailable && waiting) {
        emit statusChanged();
        emit offerPending(*waiting);
        return;
    }
    // 送れなかったことも知らせる。相手の同じ申し出と行き違って結果が一致したときは、対局はもう進行中でない
    // （終局の知らせが出る）
    if (isInProgress()) emit offerNotSent();
}

void P2pGameCoordinator::answerOffer(bool accept)
{
    if (!m_match) return;
    m_match->answerOffer(accept);
    flushMatch();
}

void P2pGameCoordinator::leaveGame()
{
    if (m_phase == Phase::Negotiating) {
        cancelNegotiation();
        return;
    }
    if (!m_match || m_match->phase() == P2p::Match::Phase::Finished) return;
    m_match->abort(P2p::ErrorCode::Cancelled);
    flushMatch();
}

bool P2pGameCoordinator::isInProgress() const
{
    return m_phase == Phase::Playing && m_match && !m_driver.isRecordFinished();
}

bool P2pGameCoordinator::isMyMoveExpected() const
{
    if (!isInProgress()) return false;
    const P2p::Match::Phase phase = m_match->phase();
    // 棋譜から終局（千日手など）が決まった局面では、もう指さない（結果を交わすだけ）
    return (phase == P2p::Match::Phase::Playing || phase == P2p::Match::Phase::Reconnecting) && m_match->isMyTurn()
        && !m_match->hasPendingMove() && !m_match->isDecidedByRecord();
}

bool P2pGameCoordinator::isHumanToMove() const
{
    // エンジンで指す対局では、盤の手を受け付けない（Rules に書いた種別のとおりに指す）
    return !m_player.isEngine() && isMyMoveExpected();
}

Turn P2pGameCoordinator::mySide() const
{
    return turnOf(m_match && m_match->iAmBlack());
}

std::optional<P2p::PlayerKind> P2pGameCoordinator::opponentKind() const
{
    if (m_match) return m_match->rules().kind(!m_match->iAmBlack());
    if (m_negotiation) return m_negotiation->opponentKind();
    return std::nullopt;
}

// ---------------------------------------------------------------- エンジン

bool P2pGameCoordinator::isEngineStarting() const
{
    return m_phase == Phase::Negotiating && m_player.isEngine() && !(m_engineSeat && m_engineSeat->isReady());
}

void P2pGameCoordinator::releaseEngine()
{
    if (m_engineSeat) m_engineSeat->release();
    m_engineRequestedPly = -1;
}

void P2pGameCoordinator::finishEngine(const P2p::FinalResult* result)
{
    if (m_engineSeat) {
        const MatchGameEndInfo info =
            result ? P2p::GameRules::endInfo(*result) : MatchGameEndInfo{MatchCause::BreakOff, Turn::Black};
        m_engineSeat->finishMatch(info, turnOf(!m_match || m_match->iAmBlack()), /*releaseSeat=*/true);
    }
    m_engineRequestedPly = -1;
}

void P2pGameCoordinator::requestEngineMove()
{
    if (!m_player.isEngine() || !m_engineSeat || !m_engineSeat->isReady() || !isMyMoveExpected()) return;
    const qint64 ply = static_cast<qint64>(m_match->lastState().ply);
    if (ply == m_engineRequestedPly) return;
    const std::optional<UsiPosition> position = m_driver.usiPosition();
    if (!position || position->isEmpty()) return;
    m_engineRequestedPly = ply;
    m_engineSeat->requestMove(*position);
}

void P2pGameCoordinator::forceImmediateMove()
{
    if (m_player.isEngine() && m_engineSeat && isMyMoveExpected()) m_engineSeat->moveNow();
}

void P2pGameCoordinator::onEngineInitialized()
{
    // 条件確認画面の「開始」を押せるようにする
    if (m_phase == Phase::Negotiating) emit negotiationChanged();
}

void P2pGameCoordinator::onEngineError(const QString& message)
{
    releaseEngine();
    if (m_phase == Phase::Negotiating && m_negotiation) {
        // エンジンが指せないので、対局を始めない
        cancelNegotiation();
        emit engineNotice(EngineNoticeKind::StartFailed, message);
        return;
    }
    if (m_phase != Phase::Playing || !m_match || m_driver.isRecordFinished()) return;
    // 持ち時間の間に指し手が返らなかったときは、対局の状態機械が時間切れとして相手に知らせる
    if (isMyMoveExpected() && m_match->hasMyTurnRunOutOfTime()) {
        emit engineNotice(EngineNoticeKind::TurnTimedOut, QString());
        return;
    }
    // エンジンが指せなくなったら、対局を中断する（結果未確定。通信対局と同じ）
    m_match->abort(P2p::ErrorCode::Cancelled);
    flushMatch();
    emit engineNotice(EngineNoticeKind::StoppedInGame, message);
}

void P2pGameCoordinator::onEngineMoveReady(const UsiMatchMove& result)
{
    if (!m_player.isEngine() || !isMyMoveExpected()) return;
    const Turn side = mySide();
    const int ply = static_cast<int>(m_match->lastState().ply) + 1;
    const P2p::Match::MoveError error =
        result.move.isValid() ? m_match->playMove(result.move) : P2p::Match::MoveError::Illegal;
    bool illegalMove = false;
    if (error == P2p::Match::MoveError::None) {
        onMoveSent(/*notifySound=*/false);
        emit engineMovePlayed(side, ply, result.score);
    } else if (error == P2p::Match::MoveError::Illegal) {
        // 指せない手は相手に送らない（相手は不正な手として対局を止める）。反則は負けなので、投了にする
        illegalMove = true;
        m_match->resign();
    }
    // 時間切れ（TimeUp）は、対局の状態機械が相手に知らせる
    flushMatch();
    emit statusChanged();
    if (illegalMove) emit engineNotice(EngineNoticeKind::IllegalMove, result.move.toString());
}

void P2pGameCoordinator::onEngineResigned(Turn /*side*/)
{
    if (!m_player.isEngine() || !isMyMoveExpected()) return;
    if (m_match->resign()) flushMatch();
}

void P2pGameCoordinator::onEngineDeclaredWin(Turn /*side*/)
{
    if (!m_player.isEngine() || !isMyMoveExpected()) return;
    // P2P対局は入玉宣言を扱わない（実装仕様 1.1節。双方の合意による引き分けはできる）
    // 申し出たことは下の知らせに書くので、申し出の知らせ（offerPending）は重ねて出さない
    if (m_match->offer(Cause::AgreedDraw) == P2p::Match::OfferResult::Sent) flushMatch();
    emit statusChanged();
    emit engineNotice(EngineNoticeKind::DeclaredWin, QString());
}

Turn P2pGameCoordinator::sideToMove() const
{
    if (!m_match || m_match->confirmedStates().empty()) return Turn::Black;
    return P2p::GameRules::sideToMove(m_match->lastState().ply);
}
