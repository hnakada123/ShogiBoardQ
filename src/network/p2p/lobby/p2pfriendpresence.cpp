/// @file p2pfriendpresence.cpp
/// @brief 友だち一覧の在席の実装

#include "p2pfriendpresence.h"

#include <QDateTime>
#include <QTimer>

#include <algorithm>
#include <limits>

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
    , m_timer(new QTimer(this))
{
    m_clock.start();
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &P2pFriendPresence::onTick);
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
    return m_deposit.pending + m_watch.pending >= kMaxPendingRequests;
}

bool P2pFriendPresence::isOnline(const QByteArray& playerKey) const
{
    const auto it = m_watch.online.constFind(playerKey);
    return it != m_watch.online.constEnd() && it->presence.expiresAt > nowSeconds();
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
        m_deposit.reset();
        if (m_lobby) m_lobby->cancelPresence();
        // 自分が知らせていない間は、友だちの在席も調べない（調べた結果・進行中要求も消す）
        const bool hadOnline = m_watch.reset();
        m_nextStepMs.reset();
        rescheduleTimer();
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
        m_watch.nextRoundMs.reset();
        m_watch.queue.clear();
        if (m_deposit.queue.isEmpty()) m_nextStepMs.reset();
        rescheduleTimer();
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
    for (auto it = m_watch.online.begin(); it != m_watch.online.end();) {
        if (friends.contains(it.key())) {
            ++it;
        } else {
            it = m_watch.online.erase(it);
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
        m_deposit.reset();
        if (m_lobby) m_lobby->cancelPresence();
        startDepositRound();
    }
    if (m_watching) startWatchRound();
    rescheduleTimer();
    if (changed) emit presenceChanged();
}

void P2pFriendPresence::onLobbyChanged()
{
    const bool available = isAvailable();
    if (available == m_wasAvailable) return;
    m_wasAvailable = available;
    if (available) {
        m_nextExpireMs = m_clock.elapsed() + kExpireMs;
        startDepositRound();
        startWatchRound();
        rescheduleTimer();
    } else {
        clearState();
    }
    emit presenceChanged();
}

void P2pFriendPresence::clearState()
{
    m_timer->stop();
    m_nextStepMs.reset();
    m_nextExpireMs.reset();
    m_deposit.reset();
    m_watch.reset();
    m_lastApplication.clear();
    // プレイヤー鍵は接続を終えるとメモリから消える。秘密も保護付きメモリごと解放する
    m_pairSecrets.clear();
}

void P2pFriendPresence::armRetry()
{
    if (!m_deposit.retryAtMs) {
        m_deposit.retryAtMs = m_clock.elapsed() + kRetryMs;
        rescheduleTimer();
    }
}

void P2pFriendPresence::rescheduleTimer()
{
    std::optional<qint64> earliest;
    const auto consider = [&earliest](const std::optional<qint64>& deadline) {
        if (deadline && (!earliest || *deadline < *earliest)) earliest = *deadline;
    };
    consider(m_deposit.nextRoundMs);
    consider(m_deposit.retryAtMs);
    consider(m_watch.nextRoundMs);
    consider(m_nextStepMs);
    consider(m_nextExpireMs);
    if (!earliest) {
        m_timer->stop();
        return;
    }
    const qint64 delay = std::clamp<qint64>(*earliest - m_clock.elapsed(), 0, std::numeric_limits<int>::max());
    m_timer->start(static_cast<int>(delay));
}

void P2pFriendPresence::onTick()
{
    const QPointer<P2pFriendPresence> self(this);
    const qint64 now = m_clock.elapsed();

    if (m_nextExpireMs && *m_nextExpireMs <= now) {
        m_nextExpireMs = isAvailable() ? std::optional<qint64>(now + kExpireMs) : std::nullopt;
        expire();
        if (!self) return;
    }

    const bool depositRoundDue = m_deposit.nextRoundMs && *m_deposit.nextRoundMs <= now;
    const bool depositRetryDue = m_deposit.retryAtMs && *m_deposit.retryAtMs <= now;
    if (depositRoundDue || depositRetryDue) {
        if (depositRoundDue) m_deposit.nextRoundMs.reset();
        if (depositRetryDue) m_deposit.retryAtMs.reset();
        if (canDeposit()) {
            startDepositRound();
        } else if (m_sharing && isAvailable()) {
            m_deposit.nextRoundMs = now + static_cast<qint64>(kDepositIntervalSeconds) * 1000;
        }
    }

    if (m_watch.nextRoundMs && *m_watch.nextRoundMs <= now) {
        m_watch.nextRoundMs.reset();
        startWatchRound();
    }

    if (m_nextStepMs && *m_nextStepMs <= now) {
        m_nextStepMs.reset();
        step();
    }

    if (self) rescheduleTimer();
}

void P2pFriendPresence::startDepositRound()
{
    if (!canDeposit() || !m_knownPeers) return;
    m_deposit.queue.clear();
    m_deposit.retryAtMs.reset();
    const QList<P2pKnownPeer> friends = m_knownPeers->friends();
    for (const P2pKnownPeer& peer : friends) m_deposit.queue.append(peer.playerKey);
    const qint64 now = m_clock.elapsed();
    m_deposit.nextRoundMs = now + static_cast<qint64>(kDepositIntervalSeconds) * 1000;
    if (!m_deposit.queue.isEmpty() && !m_nextStepMs) m_nextStepMs = now + kStepMs;
    rescheduleTimer();
}

void P2pFriendPresence::startWatchRound()
{
    if (!canWatch() || !m_knownPeers) return;
    m_watch.queue.clear();
    const QList<P2pKnownPeer> friends = m_knownPeers->friends();
    for (const P2pKnownPeer& peer : friends) m_watch.queue.append(peer.playerKey);
    const qint64 now = m_clock.elapsed();
    m_watch.nextRoundMs = now + static_cast<qint64>(kWatchIntervalSeconds) * 1000;
    if (!m_watch.queue.isEmpty() && !m_nextStepMs) m_nextStepMs = now + kStepMs;
    rescheduleTimer();
}

void P2pFriendPresence::step()
{
    if (!isAvailable()) {
        m_nextStepMs.reset();
        rescheduleTimer();
        return;
    }
    // 通信プロセスが答えないまま待ちが増えたら、答えが届くまで送らない
    if (tooManyPending()) {
        m_nextStepMs = m_clock.elapsed() + kStepMs;
        rescheduleTimer();
        return;
    }
    // 1回に1つだけ送る。預けるのを先にする（知らせを作らせ、応答が届いたら暗号化して預ける）
    if (!m_deposit.queue.isEmpty()) {
        const QByteArray playerKey = m_deposit.queue.takeFirst();
        if (canDeposit() && pairSecretFor(playerKey) != nullptr) {
            const quint64 gen = m_deposit.generation;
            const QPointer<P2pFriendPresence> self(this);
            const bool sent = m_lobby->createPresence(
                [self, playerKey, gen](const PeerIpc::CreatedPresence& presence) {
                    if (!self || self->m_deposit.generation != gen) return;
                    self->m_deposit.pending = qMax(0, self->m_deposit.pending - 1);
                    self->handlePresenceCreated(playerKey, presence, gen);
                },
                [self, gen]() {
                    if (!self || self->m_deposit.generation != gen) return;
                    self->m_deposit.pending = qMax(0, self->m_deposit.pending - 1);
                });
            if (sent) ++m_deposit.pending;
        }
    } else if (!m_watch.queue.isEmpty()) {
        const QByteArray playerKey = m_watch.queue.takeFirst();
        if (canWatch()) fetch(PendingGet{playerKey, epochsToTry(nowSeconds())});
    }
    if (!m_deposit.queue.isEmpty() || !m_watch.queue.isEmpty()) {
        m_nextStepMs = m_clock.elapsed() + kStepMs;
    } else {
        m_nextStepMs.reset();
    }
    rescheduleTimer();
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
    const quint64 gen = m_watch.generation;
    const QPointer<P2pFriendPresence> self(this);
    const QByteArray playerKey = get.playerKey;
    const bool sent = m_lobby->meetGet(
        slot,
        [self, get, gen](const QList<QByteArray>& blobs) mutable {
            if (!self || self->m_watch.generation != gen) return;
            self->m_watch.pending = qMax(0, self->m_watch.pending - 1);
            self->handleMeetFetched(std::move(get), blobs, gen);
        },
        [self, playerKey, gen]() {
            if (!self || self->m_watch.generation != gen) return;
            self->m_watch.pending = qMax(0, self->m_watch.pending - 1);
            // 調べられなかった友だちは、前に読めた知らせのままオンラインと出さない（監査 2026-11-21 I-8）
            self->setOnline(playerKey, std::nullopt);
        });
    if (sent) ++m_watch.pending;
}

void P2pFriendPresence::handlePresenceCreated(const QByteArray& playerKey, const PeerIpc::CreatedPresence& presence,
                                              quint64 depositGeneration)
{
    if (!canDeposit()) return;
    // 接続先の入っていない知らせでは、友だちはつなげない（協力ノードの中継の予約がまだ取れていないなど）。
    // 次の回（75秒後）を待たずに、少し後で作り直す
    if (presence.addressCount <= 0) {
        armRetry();
        return;
    }
    const P2p::SecureBytes* secret = pairSecretFor(playerKey);
    const QByteArray mine = myPlayerKey();
    if (!secret || mine.isEmpty()) return;
    const quint64 epoch = P2p::Friend::epochOf(nowSeconds());
    const QByteArray blob = P2p::Friend::seal(m_lobby->networkId(), *secret, mine, epoch,
                                              P2p::Friend::Presence{presence.expiresAt, presence.body});
    if (blob.isEmpty()) return;
    m_deposit.created.insert(presence.id, Created{playerKey, presence.expiresAt});
    const QPointer<P2pFriendPresence> self(this);
    const bool sent = m_lobby->meetPut(
        P2p::Friend::slot(m_lobby->networkId(), *secret, mine, epoch), blob, kDepositTtlSeconds,
        [self, depositGeneration](int stored) {
            if (!self || self->m_deposit.generation != depositGeneration) return;
            self->m_deposit.pending = qMax(0, self->m_deposit.pending - 1);
            self->handleMeetStored(stored);
        },
        [self, depositGeneration]() {
            if (!self || self->m_deposit.generation != depositGeneration) return;
            self->m_deposit.pending = qMax(0, self->m_deposit.pending - 1);
            if (self->canDeposit()) self->armRetry();
        });
    if (sent) ++m_deposit.pending;
}

void P2pFriendPresence::handleMeetStored(int stored)
{
    // どの協力ノードも預からなかった（応答がない・上限）。次の回（75秒後）を待たずに、少し後で預け直す
    if (stored <= 0 && canDeposit()) armRetry();
}

void P2pFriendPresence::handleMeetFetched(PendingGet get, const QList<QByteArray>& blobs, quint64 watchGeneration)
{
    if (!m_sharing || watchGeneration != m_watch.generation || get.epochs.isEmpty()) return;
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
        m_watch.online.insert(playerKey, Online{capped});
    } else {
        m_watch.online.remove(playerKey);
    }
    if (was != isOnline(playerKey)) emit presenceChanged();
}

void P2pFriendPresence::expire()
{
    const quint64 now = nowSeconds();
    bool changed = false;
    for (auto it = m_watch.online.begin(); it != m_watch.online.end();) {
        if (it->presence.expiresAt > now) {
            ++it;
        } else {
            it = m_watch.online.erase(it);
            changed = true;
        }
    }
    for (auto it = m_deposit.created.begin(); it != m_deposit.created.end();) {
        if (it->expiresAt > now) ++it;
        else it = m_deposit.created.erase(it);
    }
    if (changed) emit presenceChanged();
}

P2pFriendPresence::ApplyResult P2pFriendPresence::apply(const QByteArray& playerKey,
                                                        const P2pGameCoordinator::Conditions& mine)
{
    if (!isAvailable()) return ApplyResult::Unavailable;
    if (m_game && m_game->isBusy()) return ApplyResult::Busy;
    const auto it = m_watch.online.constFind(playerKey);
    if (it == m_watch.online.constEnd() || it->presence.expiresAt <= nowSeconds()) return ApplyResult::NotOnline;
    P2pGameCoordinator::NegotiationRequest request;
    request.mine = mine.asApplicant();
    // 相手は、この友だちのプレイヤーID を名乗らなければならない
    request.friendPlayerKey = playerKey;
    return m_lobby->connectPresence(it->presence.body, request) ? ApplyResult::Started : ApplyResult::Unavailable;
}

std::optional<P2pGameCoordinator::NegotiationRequest> P2pFriendPresence::acceptApplication(quint64 presenceId)
{
    const auto it = m_deposit.created.constFind(presenceId);
    if (!m_sharing || it == m_deposit.created.constEnd() || it->expiresAt <= nowSeconds()) return std::nullopt;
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
