/// @file p2pfriendpresence.cpp
/// @brief 友だち一覧の在席の実装

#include "p2pfriendpresence.h"

#include <QDateTime>
#include <QTimer>

#include "p2pidentitystore.h"
#include "p2pknownpeers.h"
#include "p2plobbyservice.h"
#include "p2pplayerprofile.h"
#include "p2psignature.h"

namespace {

/// 協力ノードへの要求を続けて送らない（協力ノードは、接続元ごとの頻度を絞る）
constexpr int kStepMs = 300;
constexpr int kExpireMs = 15'000;
/// 預けられなかった知らせ（接続先がまだ無い・協力ノードが預からなかった）を作り直すまでの時間
constexpr int kRetryMs = 5'000;

quint64 nowSeconds()
{
    return static_cast<quint64>(QDateTime::currentSecsSinceEpoch());
}

/// 友だちが預けた知らせを探す期間。預ける側は 75 秒ごとに預け直し、知らせは 180 秒残るので、期間が変わった直後は
/// 前の期間にだけあることがある。時計のずれ（1分まで）に備えて、変わる直前は次の期間も見る
QList<quint64> epochsToTry(quint64 now)
{
    const quint64 epoch = P2p::Friend::epochOf(now);
    const quint64 into = now % P2p::Friend::kEpochSeconds;
    QList<quint64> epochs{epoch};
    if (into < static_cast<quint64>(P2pFriendPresence::kDepositTtlSeconds) && epoch > 0) epochs.append(epoch - 1);
    if (into + P2p::Schema::Meet::kNextWindowMarginSecs >= P2p::Friend::kEpochSeconds) epochs.append(epoch + 1);
    return epochs;
}

} // namespace

P2pFriendPresence::P2pFriendPresence(P2pLobbyService* lobby, P2pGameCoordinator* game, QObject* parent)
    : P2pFriendPresence(lobby, game,
                        lobby && lobby->profile() ? lobby->profile()->knownPeers() : nullptr,
                        lobby && lobby->profile() ? lobby->profile()->identity() : nullptr,
                        parent)
{
}

P2pFriendPresence::P2pFriendPresence(P2pLobbyService* lobby, P2pGameCoordinator* game,
                                     P2pKnownPeers* knownPeers, const P2pIdentityStore* identity,
                                     QObject* parent)
    : QObject(parent)
    , m_lobby(lobby)
    , m_game(game)
    , m_knownPeers(knownPeers)
    , m_identity(identity)
    , m_depositTimer(new QTimer(this))
    , m_watchTimer(new QTimer(this))
    , m_stepTimer(new QTimer(this))
    , m_expireTimer(new QTimer(this))
    , m_retryTimer(new QTimer(this))
{
    m_retryTimer->setSingleShot(true);
    m_retryTimer->setInterval(kRetryMs);
    connect(m_retryTimer, &QTimer::timeout, this, &P2pFriendPresence::startDepositRound);
    m_depositTimer->setInterval(kDepositIntervalSeconds * 1000);
    m_watchTimer->setInterval(kWatchIntervalSeconds * 1000);
    m_stepTimer->setInterval(kStepMs);
    m_expireTimer->setInterval(kExpireMs);
    connect(m_depositTimer, &QTimer::timeout, this, &P2pFriendPresence::startDepositRound);
    connect(m_watchTimer, &QTimer::timeout, this, &P2pFriendPresence::startWatchRound);
    connect(m_stepTimer, &QTimer::timeout, this, &P2pFriendPresence::step);
    connect(m_expireTimer, &QTimer::timeout, this, &P2pFriendPresence::expire);
    if (m_lobby) {
        connect(m_lobby, &P2pLobbyService::statusChanged, this, &P2pFriendPresence::onLobbyChanged);
        connect(m_lobby, &P2pLobbyService::networkStatusChanged, this, &P2pFriendPresence::onLobbyChanged);
        // 友だちの申し込みを受けるかは、ここで決める（コールバックの注入。connect ではない）
        m_lobby->setFriendHandler([this](quint64 presenceId) { return acceptApplication(presenceId); });
    }
    if (m_knownPeers) {
        connect(m_knownPeers, &P2pKnownPeers::friendsChanged, this, &P2pFriendPresence::reloadFriends);
    }
    if (m_game) {
        // 交渉・対局が終わったら、在席を預け直す（その間は預けていない）
        connect(m_game, &P2pGameCoordinator::gameFinished, this, &P2pFriendPresence::startDepositRound);
        connect(m_game, &P2pGameCoordinator::negotiationEnded, this, &P2pFriendPresence::startDepositRound);
    }
}

P2pFriendPresence::~P2pFriendPresence()
{
    if (m_lobby) m_lobby->setFriendHandler({});
    clearState();
}

QByteArray P2pFriendPresence::myPlayerKey() const
{
    const P2p::SigningKey* key = m_identity ? m_identity->key() : nullptr;
    return key ? key->publicKey() : QByteArray();
}

const P2p::SecureBytes* P2pFriendPresence::pairSecretFor(const QByteArray& playerKey)
{
    const auto known = m_pairSecrets.find(playerKey);
    if (known != m_pairSecrets.end()) return &known->second;
    const P2p::SigningKey* key = m_identity ? m_identity->key() : nullptr;
    if (!key) return nullptr;
    P2p::SecureBytes secret = P2p::Friend::pairSecretSecure(*key, playerKey);
    if (!secret.isValid()) return nullptr;
    const auto [it, inserted] = m_pairSecrets.emplace(playerKey, std::move(secret));
    Q_UNUSED(inserted)
    return &it->second;
}

bool P2pFriendPresence::isAvailable() const
{
    return m_lobby && m_lobby->status() == P2pLobbyService::Status::Online && m_lobby->meetNodes() > 0
           && !myPlayerKey().isEmpty();
}

bool P2pFriendPresence::canDeposit() const
{
    return m_sharing && isAvailable() && !(m_game && m_game->isBusy());
}

bool P2pFriendPresence::canWatch() const
{
    return m_watching && m_sharing && isAvailable();
}

bool P2pFriendPresence::tooManyPending() const
{
    return m_pendingDeposits + m_pendingGets >= kMaxPendingRequests;
}

bool P2pFriendPresence::isOnline(const QByteArray& playerKey) const
{
    const auto it = m_online.constFind(playerKey);
    return it != m_online.constEnd() && it->presence.expiresAt > nowSeconds();
}

void P2pFriendPresence::setSharing(bool sharing)
{
    if (m_sharing == sharing) return;
    m_sharing = sharing;
    if (sharing) {
        startDepositRound();
        startWatchRound();
    } else {
        // 作った知らせを無効にする（協力ノードに残った分は、3分で消える。そのトークンでは、もうつなげない）
        m_depositTimer->stop();
        m_retryTimer->stop();
        m_stepTimer->stop();
        m_depositQueue.clear();
        ++m_depositGeneration;
        m_pendingDeposits = 0;
        m_created.clear();
        if (m_lobby) m_lobby->cancelPresence();
        // 自分が知らせていない間は、友だちの在席も調べない（調べた結果・進行中要求も消す）
        m_watchTimer->stop();
        m_watchQueue.clear();
        ++m_watchGeneration;
        m_pendingGets = 0;
        const bool hadOnline = !m_online.isEmpty();
        m_online.clear();
        if (hadOnline) emit presenceChanged();
    }
}

void P2pFriendPresence::setWatching(bool watching)
{
    if (m_watching == watching) return;
    m_watching = watching;
    if (watching) {
        startWatchRound();
    } else {
        m_watchTimer->stop();
        m_watchQueue.clear();
    }
}

void P2pFriendPresence::reloadFriends()
{
    // 外した友だちの秘密と在席を捨て、知らせを作り直す（外した相手に預けた知らせのトークンを無効にする）
    QList<QByteArray> friends;
    if (m_knownPeers) {
        const QList<P2pKnownPeer> peers = m_knownPeers->friends();
        for (const P2pKnownPeer& peer : peers) friends.append(peer.playerKey);
    }
    bool changed = false;
    for (auto it = m_online.begin(); it != m_online.end();) {
        if (friends.contains(it.key())) {
            ++it;
        } else {
            it = m_online.erase(it);
            changed = true;
        }
    }
    for (auto it = m_pairSecrets.begin(); it != m_pairSecrets.end();) {
        if (friends.contains(it->first)) {
            ++it;
        } else {
            it = m_pairSecrets.erase(it);
        }
    }
    if (m_sharing && isAvailable()) {
        m_created.clear();
        ++m_depositGeneration;
        m_pendingDeposits = 0;
        m_retryTimer->stop();
        if (m_lobby) m_lobby->cancelPresence();
        startDepositRound();
    }
    if (m_watching) startWatchRound();
    if (changed) emit presenceChanged();
}

void P2pFriendPresence::onLobbyChanged()
{
    const bool available = isAvailable();
    if (available == m_wasAvailable) return;
    m_wasAvailable = available;
    if (available) {
        m_expireTimer->start();
        startDepositRound();
        startWatchRound();
    } else {
        clearState();
    }
    emit presenceChanged();
}

void P2pFriendPresence::clearState()
{
    m_depositTimer->stop();
    m_watchTimer->stop();
    m_stepTimer->stop();
    m_expireTimer->stop();
    m_retryTimer->stop();
    m_depositQueue.clear();
    m_watchQueue.clear();
    ++m_depositGeneration;
    ++m_watchGeneration;
    m_pendingDeposits = 0;
    m_pendingGets = 0;
    m_created.clear();
    m_online.clear();
    m_lastApplication.clear();
    // プレイヤー鍵は接続を終えるとメモリから消える。秘密も保護付きメモリごと解放する
    m_pairSecrets.clear();
}

void P2pFriendPresence::startDepositRound()
{
    if (!canDeposit() || !m_knownPeers) return;
    m_depositQueue.clear();
    const QList<P2pKnownPeer> friends = m_knownPeers->friends();
    for (const P2pKnownPeer& peer : friends) m_depositQueue.append(peer.playerKey);
    m_depositTimer->start();
    if (!m_depositQueue.isEmpty() && !m_stepTimer->isActive()) m_stepTimer->start();
}

void P2pFriendPresence::startWatchRound()
{
    if (!canWatch() || !m_knownPeers) return;
    m_watchQueue.clear();
    const QList<P2pKnownPeer> friends = m_knownPeers->friends();
    for (const P2pKnownPeer& peer : friends) m_watchQueue.append(peer.playerKey);
    m_watchTimer->start();
    if (!m_watchQueue.isEmpty() && !m_stepTimer->isActive()) m_stepTimer->start();
}

void P2pFriendPresence::step()
{
    if (!isAvailable()) {
        m_stepTimer->stop();
        return;
    }
    // 通信プロセスが答えないまま待ちが増えたら、答えが届くまで送らない
    if (tooManyPending()) return;
    // 1回に1つだけ送る。預けるのを先にする（知らせを作らせ、応答が届いたら暗号化して預ける）
    if (!m_depositQueue.isEmpty()) {
        const QByteArray playerKey = m_depositQueue.takeFirst();
        if (canDeposit() && pairSecretFor(playerKey) != nullptr) {
            const quint64 gen = m_depositGeneration;
            const QPointer<P2pFriendPresence> self(this);
            const bool sent = m_lobby->createPresence(
                [self, playerKey, gen](const PeerIpc::CreatedPresence& presence) {
                    if (!self || self->m_depositGeneration != gen) return;
                    self->m_pendingDeposits = qMax(0, self->m_pendingDeposits - 1);
                    self->handlePresenceCreated(playerKey, presence, gen);
                },
                [self, gen]() {
                    if (!self || self->m_depositGeneration != gen) return;
                    self->m_pendingDeposits = qMax(0, self->m_pendingDeposits - 1);
                });
            if (sent) ++m_pendingDeposits;
        }
    } else if (!m_watchQueue.isEmpty()) {
        const QByteArray playerKey = m_watchQueue.takeFirst();
        if (canWatch()) fetch(PendingGet{playerKey, epochsToTry(nowSeconds())});
    }
    if (m_depositQueue.isEmpty() && m_watchQueue.isEmpty()) m_stepTimer->stop();
}

void P2pFriendPresence::fetch(const PendingGet& get)
{
    if (get.epochs.isEmpty()) {
        setOnline(get.playerKey, std::nullopt);
        return;
    }
    const P2p::SecureBytes* secret = pairSecretFor(get.playerKey);
    if (!secret || tooManyPending()) return;
    // 友だちが預けた知らせの番号（預ける側は友だち）
    const QByteArray slot = P2p::Friend::slot(m_lobby->networkId(), *secret, get.playerKey, get.epochs.first());
    const quint64 gen = m_watchGeneration;
    const QPointer<P2pFriendPresence> self(this);
    const QByteArray playerKey = get.playerKey;
    const bool sent = m_lobby->meetGet(
        slot,
        [self, get, gen](const QList<QByteArray>& blobs) mutable {
            if (!self || self->m_watchGeneration != gen) return;
            self->m_pendingGets = qMax(0, self->m_pendingGets - 1);
            self->handleMeetFetched(std::move(get), blobs, gen);
        },
        [self, playerKey, gen]() {
            if (!self || self->m_watchGeneration != gen) return;
            self->m_pendingGets = qMax(0, self->m_pendingGets - 1);
            // 調べられなかった友だちは、前に読めた知らせのままオンラインと出さない（監査 2026-11-21 I-8）
            self->setOnline(playerKey, std::nullopt);
        });
    if (sent) ++m_pendingGets;
}

void P2pFriendPresence::handlePresenceCreated(const QByteArray& playerKey, const PeerIpc::CreatedPresence& presence,
                                              quint64 depositGeneration)
{
    if (!canDeposit()) return;
    // 接続先の入っていない知らせでは、友だちはつなげない（協力ノードの中継の予約がまだ取れていないなど）。
    // 次の回（75秒後）を待たずに、少し後で作り直す
    if (presence.addressCount <= 0) {
        if (!m_retryTimer->isActive()) m_retryTimer->start();
        return;
    }
    const P2p::SecureBytes* secret = pairSecretFor(playerKey);
    const QByteArray mine = myPlayerKey();
    if (!secret || mine.isEmpty()) return;
    const quint64 epoch = P2p::Friend::epochOf(nowSeconds());
    const QByteArray blob = P2p::Friend::seal(m_lobby->networkId(), *secret, mine, epoch,
                                              P2p::Friend::Presence{presence.expiresAt, presence.body});
    if (blob.isEmpty()) return;
    m_created.insert(presence.id, Created{playerKey, presence.expiresAt});
    const QPointer<P2pFriendPresence> self(this);
    const bool sent = m_lobby->meetPut(
        P2p::Friend::slot(m_lobby->networkId(), *secret, mine, epoch), blob, kDepositTtlSeconds,
        [self, depositGeneration](int stored) {
            if (!self || self->m_depositGeneration != depositGeneration) return;
            self->m_pendingDeposits = qMax(0, self->m_pendingDeposits - 1);
            self->handleMeetStored(stored);
        },
        [self, depositGeneration]() {
            if (!self || self->m_depositGeneration != depositGeneration) return;
            self->m_pendingDeposits = qMax(0, self->m_pendingDeposits - 1);
            if (self->canDeposit() && !self->m_retryTimer->isActive()) self->m_retryTimer->start();
        });
    if (sent) ++m_pendingDeposits;
}

void P2pFriendPresence::handleMeetStored(int stored)
{
    // どの協力ノードも預からなかった（応答がない・上限）。次の回（75秒後）を待たずに、少し後で預け直す
    if (stored <= 0 && canDeposit() && !m_retryTimer->isActive()) m_retryTimer->start();
}

void P2pFriendPresence::handleMeetFetched(PendingGet get, const QList<QByteArray>& blobs, quint64 watchGeneration)
{
    if (!m_sharing || watchGeneration != m_watchGeneration || get.epochs.isEmpty()) return;
    const P2p::SecureBytes* secret = pairSecretFor(get.playerKey);
    if (!secret) return;
    const quint64 now = nowSeconds();
    // 復号（認証の検査）に通り、期限内のものだけを読む。鍵を知らない協力ノードが作ったものは、ここで捨てる
    for (const QByteArray& blob : blobs) {
        const std::optional<P2p::Friend::Presence> presence =
            P2p::Friend::open(m_lobby->networkId(), *secret, get.playerKey, get.epochs.first(), blob);
        if (presence && presence->expiresAt > now) {
            setOnline(get.playerKey, presence);
            return;
        }
    }
    get.epochs.removeFirst();
    fetch(get);
}

void P2pFriendPresence::setOnline(const QByteArray& playerKey, const std::optional<P2p::Friend::Presence>& presence)
{
    const bool was = isOnline(playerKey);
    if (presence) {
        // 期限は友だちが書いた値。通信プロセスの知らせのトークンより長くは信じない（監査 2026-11-21 I-8）
        P2p::Friend::Presence capped = *presence;
        capped.expiresAt = qMin(capped.expiresAt, nowSeconds() + static_cast<quint64>(kPresenceLifetimeSeconds));
        m_online.insert(playerKey, Online{capped});
    } else {
        m_online.remove(playerKey);
    }
    if (was != isOnline(playerKey)) emit presenceChanged();
}

void P2pFriendPresence::expire()
{
    const quint64 now = nowSeconds();
    bool changed = false;
    for (auto it = m_online.begin(); it != m_online.end();) {
        if (it->presence.expiresAt > now) {
            ++it;
        } else {
            it = m_online.erase(it);
            changed = true;
        }
    }
    for (auto it = m_created.begin(); it != m_created.end();) {
        if (it->expiresAt > now) ++it;
        else it = m_created.erase(it);
    }
    if (changed) emit presenceChanged();
}

P2pFriendPresence::ApplyResult P2pFriendPresence::apply(const QByteArray& playerKey,
                                                        const P2pGameCoordinator::Conditions& mine)
{
    if (!isAvailable()) return ApplyResult::Unavailable;
    if (m_game && m_game->isBusy()) return ApplyResult::Busy;
    const auto it = m_online.constFind(playerKey);
    if (it == m_online.constEnd() || it->presence.expiresAt <= nowSeconds()) return ApplyResult::NotOnline;
    P2pGameCoordinator::NegotiationRequest request;
    request.mine = mine.asApplicant();
    // 相手は、この友だちのプレイヤーID を名乗らなければならない
    request.friendPlayerKey = playerKey;
    return m_lobby->connectPresence(it->presence.body, request) ? ApplyResult::Started : ApplyResult::Unavailable;
}

std::optional<P2pGameCoordinator::NegotiationRequest> P2pFriendPresence::acceptApplication(quint64 presenceId)
{
    const auto it = m_created.constFind(presenceId);
    if (!m_sharing || it == m_created.constEnd() || it->expiresAt <= nowSeconds()) return std::nullopt;
    const QByteArray playerKey = it->playerKey;
    // 知らせを預けた後で、友だちから外した・ブロックした相手の申し込みは受けない
    const P2pKnownPeer* peer = m_knownPeers ? m_knownPeers->find(playerKey) : nullptr;
    if (!peer || !peer->isFriend || peer->blocked) return std::nullopt;
    // 同じ友だちの申し込みは、続けて受けない（申し込みのたびに条件確認画面が出るので。監査 2026-11-21 S9）
    const quint64 now = nowSeconds();
    const auto last = m_lastApplication.constFind(playerKey);
    if (last != m_lastApplication.constEnd() && now < last.value() + static_cast<quint64>(kApplicationIntervalSeconds)) {
        return std::nullopt;
    }
    const std::optional<P2pGameCoordinator::Conditions> mine = m_conditions ? m_conditions() : std::nullopt;
    if (!mine) return std::nullopt;
    m_lastApplication.insert(playerKey, now);
    P2pGameCoordinator::NegotiationRequest request;
    request.mine = *mine;
    request.friendPlayerKey = playerKey;
    return request;
}
