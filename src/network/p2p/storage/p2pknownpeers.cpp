/// @file p2pknownpeers.cpp
/// @brief 既知の相手の記録の実装

#include "p2pknownpeers.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "p2pcbor.h"
#include "p2pdisplayname.h"
#include "p2pfriend.h"
#include "p2pownerfile.h"
#include "p2pprotocol.h"

namespace {

using P2p::CborValue;

constexpr qint64 kMaxFileBytes = 8LL * 1024 * 1024;

} // namespace

P2pKnownPeers::P2pKnownPeers(const QString& path, QObject* parent)
    : QObject(parent)
    , m_path(path)
{
}

bool P2pKnownPeers::notify(bool saved, bool friends)
{
    emit changed();
    if (friends) emit friendsChanged();
    return saved;
}

void P2pKnownPeers::rebuildIndex()
{
    m_index.clear();
    m_index.reserve(m_peers.size());
    for (qsizetype i = 0; i < m_peers.size(); ++i) {
        m_index.insert(m_peers.at(i).playerKey, i);
    }
}

bool P2pKnownPeers::load()
{
    m_peers.clear();
    m_index.clear();
    if (!QFileInfo::exists(m_path)) return true;
    const std::optional<QByteArray> raw = P2pOwnerFile::readRegularOwnerFile(m_path, kMaxFileBytes);
    if (!raw || raw->size() > kMaxFileBytes) return false;
    const std::optional<CborValue> value = P2p::Cbor::decode(*raw);
    if (!value) return false;
    P2p::CborCursor c(*value, "SBQ-PEERS", 3);
    const std::vector<CborValue>& items = c.nextArray(kMaxPeers);
    if (!c.ok()) return false;
    for (const CborValue& item : items) {
        P2p::CborCursor p(item, nullptr, 7);
        P2pKnownPeer peer;
        peer.playerKey = p.nextBytes(P2p::kPublicKeySize);
        peer.localName = p.nextUtf8(256);
        peer.lastDisplayName = p.nextUtf8(96);
        peer.verified = p.nextUInt(1) == 1;
        peer.blocked = p.nextUInt(1) == 1;
        peer.games = static_cast<quint32>(p.nextUInt(0xFFFFFFFFu));
        peer.unconfirmed = static_cast<quint32>(p.nextUInt(0xFFFFFFFFu));
        if (p.ok()) m_peers.append(peer);
    }
    rebuildIndex();
    return loadFriends();
}

QString P2pKnownPeers::friendsPath() const
{
    // 相手の記録のファイルと同じ場所に、名前を足して置く（peers.cbor なら peers-friends.cbor）
    const QFileInfo peers(m_path);
    return peers.dir().filePath(peers.completeBaseName() + QStringLiteral("-friends.cbor"));
}

bool P2pKnownPeers::loadFriends()
{
    const QString path = friendsPath();
    if (!QFileInfo::exists(path)) return true;
    const std::optional<QByteArray> raw = P2pOwnerFile::readRegularOwnerFile(path, kMaxFileBytes);
    if (!raw || raw->size() > kMaxFileBytes) return false;
    const std::optional<CborValue> value = P2p::Cbor::decode(*raw);
    if (!value) return false;
    P2p::CborCursor c(*value, "SBQ-FRIENDS", 3);
    const std::vector<CborValue>& items = c.nextArray(P2p::Friend::kMaxFriends);
    if (!c.ok()) return false;
    for (const CborValue& item : items) {
        if (!item.isBytes() || item.data().size() != P2p::kPublicKeySize) continue;
        // 記録のある相手だけ（記録を消した相手・ブロックした相手は、友だちにしない）
        const auto it = m_index.constFind(item.data());
        if (it != m_index.constEnd() && !m_peers[it.value()].blocked) {
            m_peers[it.value()].isFriend = true;
        }
    }
    return true;
}

bool P2pKnownPeers::saveFriends() const
{
    std::vector<CborValue> items;
    for (const P2pKnownPeer& peer : m_peers) {
        if (peer.isFriend) items.push_back(CborValue::bytes(peer.playerKey));
    }
    const QByteArray bytes = P2p::Cbor::encode(
        CborValue::array({CborValue::text("SBQ-FRIENDS"), CborValue::uint(1), CborValue::array(std::move(items))}));
    return P2pOwnerFile::writeAtomically(friendsPath(), bytes);
}

bool P2pKnownPeers::setFriend(const QByteArray& playerKey, bool isFriend)
{
    const auto it = m_index.constFind(playerKey);
    if (it == m_index.constEnd()) return false;
    P2pKnownPeer& peer = m_peers[it.value()];
    if (peer.isFriend == isFriend) return true;
    if (isFriend && (peer.blocked || friends().size() >= P2p::Friend::kMaxFriends)) return false;
    peer.isFriend = isFriend;
    return notify(saveFriends(), true);
}

QList<P2pKnownPeer> P2pKnownPeers::friends() const
{
    QList<P2pKnownPeer> result;
    for (const P2pKnownPeer& peer : m_peers) {
        if (peer.isFriend) result.append(peer);
    }
    return result;
}

bool P2pKnownPeers::save() const
{
    std::vector<CborValue> items;
    items.reserve(static_cast<std::size_t>(m_peers.size()));
    for (const P2pKnownPeer& peer : m_peers) {
        items.push_back(CborValue::array({CborValue::bytes(peer.playerKey), CborValue::text(peer.localName),
                                          CborValue::text(peer.lastDisplayName), CborValue::uint(peer.verified ? 1 : 0),
                                          CborValue::uint(peer.blocked ? 1 : 0), CborValue::uint(peer.games),
                                          CborValue::uint(peer.unconfirmed)}));
    }
    const QByteArray bytes = P2p::Cbor::encode(
        CborValue::array({CborValue::text("SBQ-PEERS"), CborValue::uint(1), CborValue::array(std::move(items))}));
    return P2pOwnerFile::writeAtomically(m_path, bytes);
}

const P2pKnownPeer* P2pKnownPeers::find(const QByteArray& playerKey) const
{
    const auto it = m_index.constFind(playerKey);
    return it == m_index.constEnd() ? nullptr : &m_peers.at(it.value());
}

P2pKnownPeer& P2pKnownPeers::entry(const QByteArray& playerKey)
{
    const auto it = m_index.constFind(playerKey);
    if (it != m_index.constEnd()) return m_peers[it.value()];
    // kMaxPeers を超過して保存すると次回 load() が失敗するため、上限到達時は優先度の低い最古項目を追い出す（L10）
    while (m_peers.size() >= kMaxPeers) {
        qsizetype evict = -1;
        for (qsizetype i = 0; i < m_peers.size(); ++i) {
            const P2pKnownPeer& p = m_peers.at(i);
            if (!p.isFriend && !p.verified && !p.blocked) {
                evict = i;
                break;
            }
        }
        if (evict < 0) {
            for (qsizetype i = 0; i < m_peers.size(); ++i) {
                const P2pKnownPeer& p = m_peers.at(i);
                if (!p.isFriend && !p.blocked) {
                    evict = i;
                    break;
                }
            }
        }
        if (evict < 0) evict = 0;
        m_peers.removeAt(evict);
        rebuildIndex();
    }
    P2pKnownPeer peer;
    peer.playerKey = playerKey;
    const qsizetype index = m_peers.size();
    m_peers.append(peer);
    m_index.insert(playerKey, index);
    return m_peers.last();
}

bool P2pKnownPeers::recordGameStarted(const QByteArray& playerKey, const QString& displayName)
{
    P2pKnownPeer& peer = entry(playerKey);
    peer.lastDisplayName = displayName;
    ++peer.games;
    return notify(save());
}

bool P2pKnownPeers::recordUnconfirmed(const QByteArray& playerKey)
{
    ++entry(playerKey).unconfirmed;
    return notify(save());
}

bool P2pKnownPeers::setLocalName(const QByteArray& playerKey, const QString& name)
{
    entry(playerKey).localName = name.trimmed().left(kMaxLocalNameLength);
    return notify(save());
}

bool P2pKnownPeers::setVerified(const QByteArray& playerKey, bool verified)
{
    entry(playerKey).verified = verified;
    return notify(save());
}

bool P2pKnownPeers::setBlocked(const QByteArray& playerKey, bool blocked)
{
    P2pKnownPeer& peer = entry(playerKey);
    peer.blocked = blocked;
    // ブロックした相手には、在席を知らせず、申し込みも受けない
    const bool wasFriend = blocked && peer.isFriend;
    if (wasFriend) peer.isFriend = false;
    const bool saved = save();
    return notify(wasFriend ? saveFriends() && saved : saved, wasFriend);
}

bool P2pKnownPeers::remove(const QByteArray& playerKey)
{
    const P2pKnownPeer* peer = find(playerKey);
    const bool wasFriend = peer && peer->isFriend;
    m_peers.removeIf([&playerKey](const P2pKnownPeer& known) { return known.playerKey == playerKey; });
    rebuildIndex();
    const bool saved = save();
    return notify(wasFriend ? saveFriends() && saved : saved, wasFriend);
}

QList<P2pKnownPeer> P2pKnownPeers::sameNameDifferentId(const QString& displayName, const QByteArray& playerKey) const
{
    QList<P2pKnownPeer> result;
    const QString key = P2p::DisplayName::comparisonKey(displayName);
    for (const P2pKnownPeer& peer : m_peers) {
        if (peer.playerKey == playerKey || peer.localName.isEmpty()) continue;
        if (P2p::DisplayName::comparisonKey(peer.lastDisplayName) == key) result.append(peer);
    }
    return result;
}
