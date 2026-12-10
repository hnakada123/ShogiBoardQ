#ifndef P2PKNOWNPEERS_H
#define P2PKNOWNPEERS_H

/// @file p2pknownpeers.h
/// @brief 既知の相手（プレイヤーID・手元で付けた名前・確認済みか・ブロック・対局数。実装仕様 3.4節・9章）

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

/// 既知の相手1人
struct P2pKnownPeer {
    QByteArray playerKey;          ///< プレイヤーID（公開鍵32バイト）
    QString localName;             ///< 利用者が付けた名前（棋譜・相手には出さない）
    QString lastDisplayName;       ///< 相手が最後に名乗った表示名
    bool verified = false;         ///< 確認コードを別の経路で見比べた
    bool blocked = false;
    quint32 games = 0;             ///< 開始した対局の数
    quint32 unconfirmed = 0;       ///< 結果が確定しなかった数
    bool isFriend = false;         ///< 友だち（在席を知らせ合い、申し込みを受ける相手。ブロックした相手は友だちにしない）
};

/**
 * @brief 既知の相手の記録（`p2p/peers.cbor`）と、友だちにした相手（`p2p/peers-friends.cbor`）
 *
 * 友だちは別のファイルに持つ（友だち一覧のない版のアプリが、相手の記録をそのまま読み書きできるように）。
 * 確認済みかどうかは手元の記録だけで決め、相手の申告を使わない。相手のプレイヤーID は署名で確かめてから
 * 記録する（申告だけの ID を記録しない）。書き換えは意図ごとの関数だけで行い、どれもその場でファイルに保存する
 * （戻り値は保存できたか）。書き換えたら changed で、友だちの組が変わったら friendsChanged でも知らせる（表示と
 * 友だちの在席は、それを受けて読み直す）。
 */
class P2pKnownPeers : public QObject
{
    Q_OBJECT
public:
    static constexpr int kMaxPeers = 10000;

    explicit P2pKnownPeers(const QString& path, QObject* parent = nullptr);

    bool load();
    bool save() const;

    QList<P2pKnownPeer> all() const { return m_peers; }
    /// 手元で付ける名前の長さの上限（文字）
    static constexpr int kMaxLocalNameLength = 64;

    /// プレイヤーID の記録（無ければ nullptr）
    const P2pKnownPeer* find(const QByteArray& playerKey) const;

    /// 開始署名で確かめた相手との対局を始めた（名乗った表示名を覚え、対局の数を数える）
    bool recordGameStarted(const QByteArray& playerKey, const QString& displayName);
    /// その相手との対局の結果が確定しなかった
    bool recordUnconfirmed(const QByteArray& playerKey);
    /// 手元で付ける名前（前後の空白を除き、上限で切る。空なら名前なし）
    bool setLocalName(const QByteArray& playerKey, const QString& name);
    /// 確認コードを別の経路で見比べたか
    bool setVerified(const QByteArray& playerKey, bool verified);
    /// ブロックする・解除する（ブロックした相手は、友だちから外す）
    bool setBlocked(const QByteArray& playerKey, bool blocked);
    /// 友だちにする・外す。記録のない相手・ブロックした相手・上限（P2p::Friend::kMaxFriends）を超える分は、
    /// 友だちにできない（false）
    bool setFriend(const QByteArray& playerKey, bool isFriend);
    /// 友だちにした相手
    QList<P2pKnownPeer> friends() const;
    /// 記録を消す
    bool remove(const QByteArray& playerKey);

    /// 名前を付けた相手のうち、同じ表示名（比べる形で）で別のプレイヤーID の相手
    QList<P2pKnownPeer> sameNameDifferentId(const QString& displayName, const QByteArray& playerKey) const;

signals:
    /// 記録が変わった（対局の数・名前・確認済み・ブロック・友だち・削除。保存できなかったときも）
    void changed();
    /// 友だちにした相手の組が変わった（友だちにした・外した・ブロックや削除で外れた。changed の後に出す）
    void friendsChanged();

private:
    /// 書き換えを知らせて、保存できたかを返す
    bool notify(bool saved, bool friendsChanged = false);
    /// プレイヤーID の記録（無ければ作る）
    P2pKnownPeer& entry(const QByteArray& playerKey);
    void rebuildIndex();
    bool loadFriends();
    bool saveFriends() const;
    QString friendsPath() const;

    QString m_path;
    QList<P2pKnownPeer> m_peers;
    QHash<QByteArray, qsizetype> m_index; ///< playerKey → m_peers インデックス（O(1) 検索用）
};

#endif // P2PKNOWNPEERS_H
