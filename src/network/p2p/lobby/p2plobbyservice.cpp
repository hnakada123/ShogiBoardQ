/// @file p2plobbyservice.cpp
/// @brief P2P対局の通信プロセスの窓口の実装

#include "p2plobbyservice.h"

#include <QPointer>

#include <utility>
#include <variant>

#include "logcategories.h"
#include "p2pbuildexpiry.h"
#include "p2pidentitystore.h"
#include "p2pplayerprofile.h"
#include "peeripcschema_generated.h"
#include "peeripc.h"

namespace {
/// 接続の状態の知らせを出す間隔の下限
constexpr int kNetworkStatusIntervalMs = 250;
} // namespace

P2pLobbyService::P2pLobbyService(const Deps& deps, P2pPlayerProfile* profile, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
    , m_profile(profile)
    , m_networkStatusTimer(new QTimer(this))
{
    m_networkStatusTimer->setSingleShot(true);
    m_networkStatusTimer->setInterval(kNetworkStatusIntervalMs);
    connect(m_networkStatusTimer, &QTimer::timeout, this, &P2pLobbyService::networkStatusChanged);
    if (m_deps.activity) {
        connect(m_deps.activity, &AppActivityState::revoked, this, &P2pLobbyService::onActivityRevoked);
        // ほかの動作（対局・検討など）が始まる・終わると、接続できるか（canBegin）が変わる
        connect(m_deps.activity, &AppActivityState::changed, this, &P2pLobbyService::statusChanged);
    }
    if (m_deps.game) {
        connect(m_deps.game, &P2pGameCoordinator::gameStarted, this, &P2pLobbyService::onGameStarted);
        connect(m_deps.game, &P2pGameCoordinator::resultAgreed, this, &P2pLobbyService::onGameReleased);
        connect(m_deps.game, &P2pGameCoordinator::gameFinished, this, &P2pLobbyService::onGameReleased);
        connect(m_deps.game, &P2pGameCoordinator::inviteRefused, this, &P2pLobbyService::onInviteRefused);
    }
}

P2pLobbyService::~P2pLobbyService() = default;

// ---------------------------------------------------------------- 開始と終了

P2pLobbyService::StartFailure P2pLobbyService::begin(const QString& networkName, const QStringList& bootstrap,
                                                     bool relayOnly)
{
    if (m_automationDisabled) return StartFailure::AutomationEnabled;
    if (m_status == Status::Starting || m_status == Status::Online) return StartFailure::None;
    const std::optional<P2p::NetworkInfo> network = P2p::findNetwork(networkName);
    if (!network) return StartFailure::NetworkNotAllowed;
    // 期限を過ぎたビルドは、インターネットのネットワークへ参加しない（ローカルのネットワークは使える）
    if (!network->local && P2pBuildExpiry::isExpired()) return StartFailure::BuildExpired;
    // 保存先を使えるアプリは同時に1つ（実装仕様 9章）
    if (!m_profile || !m_profile->open()) return StartFailure::Locked;
    if (!m_profile->identity()->isUnlocked()) return StartFailure::NoIdentity;
    // ほかの動作（ローカル対局・CSA 通信対局・検討など）を取り上げない（待機中だけ始める）
    if (!canBegin()) return StartFailure::Busy;

    m_networkName = networkName;
    m_bootstrap = bootstrap.mid(0, static_cast<qsizetype>(P2p::Schema::Ipc::kMaxBootstrap));
    m_relayOnly = relayOnly;
    m_localProfile = network->local;
    m_status = Status::Starting;
    m_connectedPeers = 0;
    m_reachability = PeerIpc::Reachability::Unknown;
    m_relayReservations = 0;
    m_meetNodes = 0;
    holdConnectionActivity();

    // 止めている途中の前の通信プロセスは、知らせを受けずに、止まったら消す（古い知らせを新しい接続に混ぜない。
    // 前のプロセスの stopped で新しいプロセスを消さない）
    if (m_peer) {
        PeerProcess* previous = m_peer;
        m_peer = nullptr;
        previous->clearCallbacks();
        previous->disconnect(this);
        if (previous->isRunning()) {
            connect(previous, &PeerProcess::stopped, previous, &QObject::deleteLater);
            previous->stop();
        } else {
            previous->deleteLater();
        }
    }
    m_peer = new PeerProcess(this);
    connect(m_peer, &PeerProcess::ready, this, &P2pLobbyService::onPeerReady);
    connect(m_peer, &PeerProcess::notified, this, &P2pLobbyService::onPeerNotified);
    connect(m_peer, &PeerProcess::failed, this, &P2pLobbyService::onPeerFailed);
    connect(m_peer, &PeerProcess::stopped, this, &P2pLobbyService::onPeerStopped);
    if (m_deps.game) {
        m_deps.game->setEnvironment(this, m_profile->records(), m_profile->knownPeers(), m_profile->identity()->key());
    }
    emit statusChanged();
    // 同じ LAN へ出られるのは、ローカルのネットワークだけ（Windows では OS が止める。実装仕様 10.4節）
    m_peer->start(network->local ? PeerConfinement::Reach::LocalNetwork : PeerConfinement::Reach::Internet, m_relayOnly);
    return StartFailure::None;
}

void P2pLobbyService::resetTransientState()
{
    m_inviteActive = false;
    m_pendingConnections.clear();
    m_negotiatingAttempt.reset();
    if (m_networkStatusTimer) m_networkStatusTimer->stop();
}

void P2pLobbyService::end()
{
    if (m_deps.game) m_deps.game->leaveGame();
    if (m_peer) m_peer->clearCallbacks();
    if (m_peer && m_peer->isReady()) m_peer->request(PeerIpc::Requests::cancelInvites());
    resetTransientState();
    if (m_peer) m_peer->stop();
    m_status = Status::Off;
    m_lease.reset();
    if (m_profile) m_profile->close();
    emit statusChanged();
    cancelAttempts();
}

void P2pLobbyService::waitForExit(int msecs)
{
    const QPointer<PeerProcess> peer = m_peer;
    if (peer) peer->waitForExit(msecs);
}

bool P2pLobbyService::canBegin() const
{
    return !m_deps.activity || m_deps.activity->is(AppActivityState::Activity::Idle);
}

void P2pLobbyService::holdConnectionActivity()
{
    if (!m_deps.activity || (m_deps.game && m_deps.game->isInProgress())) return;
    if (m_lease.isCurrent() && m_deps.activity->is(AppActivityState::Activity::DuringP2pConnection)) return;
    m_lease = m_deps.activity->begin(AppActivityState::Activity::DuringP2pConnection, this);
}

void P2pLobbyService::onActivityRevoked(QObject* owner)
{
    if (owner != this) return;
    // 知らせは次のイベントループで届く。その前に取り直した（対局が同じ呼び出しの中で終わった）なら古い知らせ
    if (m_lease.isCurrent()) return;
    // 対局が始まって司令塔が「P2P対局中」にしたのは取り上げではない
    if (m_deps.game && m_deps.game->isBusy()) return;
    if (m_status == Status::Online || m_status == Status::Starting) {
        qCInfo(lcGame) << "P2P: activity revoked, ending P2P play";
        end();
    }
}

void P2pLobbyService::onGameStarted()
{
    m_negotiatingAttempt.reset();
}

void P2pLobbyService::onGameReleased()
{
    m_negotiatingAttempt.reset();
    if (m_status == Status::Online) holdConnectionActivity();
}

// ---------------------------------------------------------------- 通信プロセス

void P2pLobbyService::onPeerReady()
{
    const QPointer<P2pLobbyService> self(this);
    m_peer->requestTyped<PeerIpc::StartResult>(
        PeerIpc::Requests::start(m_networkName, m_bootstrap, m_relayOnly),
        [self](const PeerIpc::StartResult& started) {
            if (!self) return;
            self->m_peerIdBytes = started.peerIdBytes;
            self->m_networkId = started.networkId;
            // 通信プロセスが返した networkId を、こちらで計算した値と比べる
            if (self->m_networkId != P2p::networkId(self->m_networkName.toLatin1())) {
                // 食い違う通信プロセスは使わない（ネットワークに参加したまま残さない）
                if (self->m_peer) self->m_peer->stop();
                self->onPeerFailed(PeerProcess::Failure::HelloMismatch, QStringLiteral("networkId mismatch"));
                return;
            }
            self->m_status = Status::Online;
            emit self->statusChanged();
        });
}

void P2pLobbyService::onPeerFailed(PeerProcess::Failure failure, const QString& detail)
{
    m_status = Status::Failed;
    // 通信プロセスの異常終了: 招待・交渉は取消。対局中なら中断（結果未確定）
    if (m_deps.game) {
        m_deps.game->leaveGame();
    }
    resetTransientState();
    emit peerFailed(failure, detail);
    emit statusChanged();
    cancelAttempts();
}

void P2pLobbyService::onPeerStopped()
{
    if (m_peer) {
        m_peer->deleteLater();
        m_peer = nullptr;
    }
    if (m_status != Status::Failed) m_status = Status::Off;
    m_lease.reset();
    emit statusChanged();
}

void P2pLobbyService::onPeerNotified(const PeerIpc::Notification& notification)
{
    std::visit([this](const auto& value) { handleNotification(value); }, notification);
}

void P2pLobbyService::handleNotification(const PeerIpc::NetworkStatus& status)
{
    const bool changed = m_connectedPeers != status.connectedPeers || m_reachability != status.reachability
        || m_relayReservations != status.relayReservations || m_meetNodes != status.meetNodes;
    m_connectedPeers = status.connectedPeers;
    m_reachability = status.reachability;
    m_relayReservations = status.relayReservations;
    m_meetNodes = status.meetNodes;
    // 変わったときだけ、少しまとめてから知らせる（通信プロセスが知らせを続けて送っても、画面の負荷にしない）
    if (changed && !m_networkStatusTimer->isActive()) m_networkStatusTimer->start();
}

void P2pLobbyService::handleNotification(const PeerIpc::ConnectionRoute& route)
{
    if (m_deps.game) m_deps.game->onRouteChanged(route.connection, route.viaRelay);
}

void P2pLobbyService::handleNotification(const PeerIpc::FrameReceived& received)
{
    if (m_deps.game) m_deps.game->onFrame(received.connection, received.frame);
}

void P2pLobbyService::handleNotification(const PeerIpc::ConnectionClosed& closed)
{
    if (m_pendingConnections.contains(closed.connection)) {
        const PendingConnect pending = m_pendingConnections.take(closed.connection);
        // 合言葉の宛先で応えた相手が、合言葉を知っていることを確かめられなかった（確認の値が返らない・合わない）。
        // 開いた後に相手が何も返さずに閉じたときと同じく、断られたものとして知らせる（監査 2026-11-21 S3）
        const ConnectFailure::Stage stage = closed.reason == PeerIpc::CloseReason::Refused
                                                ? ConnectFailure::Stage::Refused
                                                : ConnectFailure::Stage::NotOpened;
        failAttempt(pending.attempt, stage, PeerIpc::InviteRejection::Unreadable, closed.reason);
    }
    if (m_deps.game) m_deps.game->onConnectionClosed(closed.connection);
}

// ---------------------------------------------------------------- 接続の振り分け

void P2pLobbyService::handleNotification(const PeerIpc::ConnectionOpened& opened)
{
    const quint64 connection = opened.connection;
    if (!m_deps.game) {
        closeConnection(connection);
        return;
    }

    // 対局の相手の再接続
    if (opened.origin == PeerIpc::Origin::Game) {
        m_deps.game->onConnectionOpened(connection, opened.peerId, opened.viaRelay);
        if (!m_deps.game->ownsConnection(connection)) closeConnection(connection);
        return;
    }

    if (opened.outbound) {
        // 自分が招待・友だちへの申し込みで接続した
        const auto it = m_pendingConnections.find(connection);
        if (it == m_pendingConnections.end()) {
            closeConnection(connection);
            return;
        }
        PendingConnect pending = it.value();
        m_pendingConnections.erase(it);
        pending.request.opponentPeerId = opened.peerId;
        pending.request.opponentPeerIdBytes = opened.peerIdBytes;
        pending.request.viaRelay = opened.viaRelay;
        if (!m_deps.game->startNegotiation(pending.request)) {
            closeConnection(connection);
            failAttempt(pending.attempt, ConnectFailure::Stage::Cancelled);
            return;
        }
        m_openAttempts.removeOne(pending.attempt);
        m_negotiatingAttempt = pending.attempt;
        return;
    }

    // 自分の招待を使った相手・在席の知らせを引き取った友だちからの接続。交渉中・対局中なら BUSY
    if (m_deps.game->isBusy()) {
        rejectConnection(connection, P2p::ErrorCode::Busy);
        return;
    }
    if (opened.origin == PeerIpc::Origin::Friend) {
        // 友だちの申し込み。だれの知らせか・自分の条件は、友だち一覧の部品が決める（受けないなら BUSY）
        std::optional<P2pGameCoordinator::NegotiationRequest> request =
            m_friendHandler ? m_friendHandler(opened.presence) : std::nullopt;
        if (!request || request->friendPlayerKey.isEmpty()) {
            rejectConnection(connection, P2p::ErrorCode::Busy);
            return;
        }
        request->connection = connection;
        request->opponentPeerId = opened.peerId;
        request->opponentPeerIdBytes = opened.peerIdBytes;
        request->role = P2p::kRoleHost;
        request->viaRelay = opened.viaRelay;
        m_negotiatingAttempt.reset();
        if (!m_deps.game->startNegotiation(*request)) rejectConnection(connection, P2p::ErrorCode::Busy);
        return;
    }
    if (!m_inviteActive) {
        rejectConnection(connection, P2p::ErrorCode::Expired);
        return;
    }
    P2pGameCoordinator::NegotiationRequest request;
    request.connection = connection;
    request.opponentPeerId = opened.peerId;
    request.opponentPeerIdBytes = opened.peerIdBytes;
    request.role = P2p::kRoleHost;
    request.viaRelay = opened.viaRelay;
    request.mine = m_inviteConditions;
    m_negotiatingAttempt.reset();
    if (!m_deps.game->startNegotiation(request)) rejectConnection(connection, P2p::ErrorCode::Busy);
}

void P2pLobbyService::rejectConnection(quint64 connection, P2p::ErrorCode code)
{
    sendFrame(connection, P2p::rejectFrame(code).encode());
    closeConnection(connection);
}

// ---------------------------------------------------------------- 招待

void P2pLobbyService::createInvite(const P2pGameCoordinator::Conditions& mine)
{
    if (!m_peer || m_status != Status::Online) return;
    m_inviteConditions = mine;
    const QPointer<P2pLobbyService> self(this);
    m_peer->requestTyped<PeerIpc::CreatedInvite>(
        PeerIpc::Requests::createInvite(),
        [self](const PeerIpc::CreatedInvite& created) {
            if (!self) return;
            self->m_inviteActive = true;
            emit self->inviteCreated(created.invite, created.code, created.expiresAt, created.addressCount);
        });
}

void P2pLobbyService::inspectInvite(const QString& invite)
{
    if (!m_peer || m_status != Status::Online) return;
    const QPointer<P2pLobbyService> self(this);
    m_peer->requestTyped<PeerIpc::InspectedInvite>(
        PeerIpc::Requests::inspectInvite(invite),
        [self](const PeerIpc::InspectedInvite& inspected) {
            if (self) emit self->inviteInspected(inspected);
        },
        [self](const QString& errorCode) {
            if (!self) return;
            if (const std::optional<PeerIpc::InviteRejection> rejection =
                    PeerIpc::inviteRejection(PeerIpc::Method::InspectInvite, errorCode)) {
                emit self->inspectRejected(*rejection);
            }
        });
}

void P2pLobbyService::connectInvite(const QString& invite, ConnectAttempt attempt, bool allowPrivate,
                                    const P2pGameCoordinator::Conditions& mine)
{
    PendingConnect pending;
    pending.attempt = attempt;
    pending.request.mine = mine;
    if (!startConnect(PeerIpc::Requests::connectInvite(invite, allowPrivate), pending)) {
        failAttempt(attempt, ConnectFailure::Stage::Cancelled);
    }
}

// ---------------------------------------------------------------- 友だち一覧

bool P2pLobbyService::createPresence(std::function<void(const PeerIpc::CreatedPresence&)> onReply,
                                     std::function<void()> onError)
{
    if (!m_peer || m_status != Status::Online) return false;
    return m_peer->requestTyped<PeerIpc::CreatedPresence>(
               PeerIpc::Requests::createPresence(),
               std::move(onReply),
               [cb = std::move(onError)](const QString&) {
                   if (cb) cb();
               })
           != 0;
}

void P2pLobbyService::cancelPresence()
{
    if (m_peer && m_peer->isReady() && m_status == Status::Online) m_peer->request(PeerIpc::Requests::cancelPresence());
}

bool P2pLobbyService::meetPut(const QByteArray& slot, const QByteArray& blob, int ttlSeconds,
                              std::function<void(int stored)> onReply, std::function<void()> onError)
{
    if (!m_peer || m_status != Status::Online) return false;
    return m_peer->requestTyped<PeerIpc::MeetStored>(
               PeerIpc::Requests::meetPut(slot, blob, ttlSeconds),
               [cb = std::move(onReply)](const PeerIpc::MeetStored& stored) {
                   if (cb) cb(stored.stored);
               },
               [cb = std::move(onError)](const QString&) {
                   if (cb) cb();
               })
           != 0;
}

bool P2pLobbyService::meetGet(const QByteArray& slot, std::function<void(const QList<QByteArray>& blobs)> onReply,
                              std::function<void()> onError)
{
    if (!m_peer || m_status != Status::Online) return false;
    return m_peer->requestTyped<PeerIpc::MeetFetched>(
               PeerIpc::Requests::meetGet(slot),
               [cb = std::move(onReply)](const PeerIpc::MeetFetched& fetched) {
                   if (cb) cb(fetched.blobs);
               },
               [cb = std::move(onError)](const QString&) {
                   if (cb) cb();
               })
           != 0;
}

bool P2pLobbyService::connectPresence(const QByteArray& presence, const P2pGameCoordinator::NegotiationRequest& request)
{
    if (request.friendPlayerKey.isEmpty()) return false;
    PendingConnect pending;
    pending.attempt = ConnectAttempt::Friend;
    pending.request = request;
    return startConnect(PeerIpc::Requests::connectPresence(presence, false), pending);
}

bool P2pLobbyService::startConnect(const PeerIpc::Request& ipcRequest, const PendingConnect& pending)
{
    if (!m_peer || m_status != Status::Online || (m_deps.game && m_deps.game->isBusy())) return false;
    PendingConnect applicant = pending;
    applicant.request.role = P2p::kRoleApplicant;
    // 先後の希望は「指定なし」にし、条件は相手（招待した側・友だち）の HELLO の応答で初めて知る
    applicant.request.mine = applicant.request.mine.asApplicant();
    const QPointer<P2pLobbyService> self(this);
    const PeerIpc::Method method = ipcRequest.method;
    const ConnectAttempt attempt = applicant.attempt;
    const bool sent = m_peer->requestTyped<PeerIpc::ConnectionStarted>(
                          ipcRequest,
                          [self, applicant = std::move(applicant)](const PeerIpc::ConnectionStarted& connecting) mutable {
                              if (!self) return;
                              applicant.request.connection = connecting.connection;
                              self->m_pendingConnections.insert(connecting.connection, std::move(applicant));
                          },
                          [self, method, attempt](const QString& errorCode) {
                              if (!self) return;
                              if (const std::optional<PeerIpc::InviteRejection> rejection =
                                      PeerIpc::inviteRejection(method, errorCode)) {
                                  self->failAttempt(attempt, ConnectFailure::Stage::Rejected, *rejection);
                              } else {
                                  // 招待の中身とは関係なく断られた（接続の数の上限など）: 開かなかったものとして知らせる
                                  self->failAttempt(attempt, ConnectFailure::Stage::NotOpened);
                              }
                          })
                      != 0;
    if (sent) m_openAttempts.append(attempt);
    return sent;
}

void P2pLobbyService::failAttempt(ConnectAttempt attempt, ConnectFailure::Stage stage, PeerIpc::InviteRejection rejection,
                                  PeerIpc::CloseReason reason)
{
    m_openAttempts.removeOne(attempt);
    ConnectFailure failure;
    failure.attempt = attempt;
    failure.stage = stage;
    failure.rejection = rejection;
    failure.reason = reason;
    emit connectAttemptFailed(failure);
}

void P2pLobbyService::cancelAttempts()
{
    const QList<ConnectAttempt> attempts = std::exchange(m_openAttempts, {});
    for (const ConnectAttempt attempt : attempts) failAttempt(attempt, ConnectFailure::Stage::Cancelled);
}

void P2pLobbyService::onInviteRefused()
{
    if (!m_negotiatingAttempt) return;
    const ConnectAttempt attempt = *m_negotiatingAttempt;
    m_negotiatingAttempt.reset();
    failAttempt(attempt, ConnectFailure::Stage::Refused);
}

// ---------------------------------------------------------------- P2pTransport

bool P2pLobbyService::sendFrame(quint64 connection, const QByteArray& frame)
{
    if (!m_peer || !m_peer->isReady() || connection == 0) return false;
    return m_peer->request(PeerIpc::Requests::sendFrame(connection, frame)) != 0;
}

void P2pLobbyService::closeConnection(quint64 connection)
{
    if (!m_peer || !m_peer->isReady() || connection == 0) return;
    m_peer->request(PeerIpc::Requests::closeConnection(connection));
}

void P2pLobbyService::setGamePeer(const QString& peerId)
{
    if (!m_peer || !m_peer->isReady()) return;
    m_peer->request(PeerIpc::Requests::setGamePeer(peerId));
}

void P2pLobbyService::reconnectGamePeer(const QString& peerId)
{
    if (!m_peer || !m_peer->isReady() || peerId.isEmpty()) return;
    m_peer->request(PeerIpc::Requests::connectPeer(peerId));
}
