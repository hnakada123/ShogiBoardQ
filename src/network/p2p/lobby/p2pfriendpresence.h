#ifndef P2PFRIENDPRESENCE_H
#define P2PFRIENDPRESENCE_H

/// @file p2pfriendpresence.h
/// @brief 友だち一覧の在席（預ける・調べる・友だちの申し込みを受ける。protocol/README.md 3.3節・実装仕様 3.3.3節）

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <map>
#include <optional>

#include "p2pfriend.h"
#include "p2pgamecoordinator.h"
#include "p2psignature.h"
#include "peeripc.h"

class P2pIdentityStore;
class P2pKnownPeers;
class P2pLobbyService;
class QTimer;

/**
 * @brief 友だちの在席
 *
 * 友だち（既知の相手のうち、友だちにした相手）ごとに、自分のプレイヤー鍵と相手のプレイヤーID から2人だけの秘密を
 * 作る。「友だちに在席を知らせる」が有効で接続している間、通信プロセスが作った在席の知らせ（接続先と申し込み用の
 * トークン）を、友だちごとの鍵で暗号化して協力ノードに預ける。友だちの一覧を表示している間は、友だちが預けた知らせを
 * 引き取って復号し、読めれば「オンライン」とする。友だちの側も自分を友だちにしていなければ、どちらも起きない。
 *
 * 知らせの中身（接続先）は読まない（通信プロセスが作ったバイト列を、暗号化して運ぶだけ）。協力ノードには、番号の
 * 意味も中身も分からない（運営者には、どの接続元どうしが同じ番号を預けて引き取ったかは見える）。
 */
class P2pFriendPresence : public QObject
{
    Q_OBJECT
public:
    /// 申し込みを受けるときの自分の今の条件（「招待」タブの欄の値）を返す部品（表示名が使えないなど、申し込みを
    /// 受けられなければ nullopt）
    using ConditionsProvider = std::function<std::optional<P2pGameCoordinator::Conditions>()>;

    /// 申し込みを始めた結果
    enum class ApplyResult {
        Started,       ///< 相手へ接続を始めた（つながれば、双方に条件確認画面が開く）
        NotOnline,     ///< 相手の在席の知らせが無い（オンラインでない・期限が過ぎた）
        Busy,          ///< 自分が交渉中・対局中
        Unavailable,   ///< 接続していない・合言葉に対応した協力ノードが無い
    };
    Q_ENUM(ApplyResult)

    /// 預け直す・調べ直す間隔と、預けておく時間（秒）
    static constexpr int kDepositIntervalSeconds = 75;
    static constexpr int kWatchIntervalSeconds = 60;
    static constexpr int kDepositTtlSeconds = 180;
    /// 友だちの在席の知らせの期限の上限（秒。通信プロセスの知らせのトークンの期限と同じ。友だちが書いた期限を
    /// そのまま信じて、いつまでもオンラインと出さない）
    static constexpr int kPresenceLifetimeSeconds = P2p::Schema::Meet::kPresenceLifetimeSecs;
    /// 同じ友だちの申し込みを、続けて受けるまでの間隔（秒）
    static constexpr int kApplicationIntervalSeconds = 20;
    /// 答えを待っている通信プロセスへの要求の上限（通信プロセスが答えなくても、待ちを増やし続けない）
    static constexpr int kMaxPendingRequests = 256;

    /// lobby・game・knownPeers・identity は非所有（この部品より長く生きること。knownPeers/identity 省略時は lobby の profile から取得）
    P2pFriendPresence(P2pLobbyService* lobby, P2pGameCoordinator* game,
                      P2pKnownPeers* knownPeers, const P2pIdentityStore* identity,
                      QObject* parent = nullptr);
    P2pFriendPresence(P2pLobbyService* lobby, P2pGameCoordinator* game, QObject* parent = nullptr);
    ~P2pFriendPresence() override;

    void setConditionsProvider(ConditionsProvider provider) { m_conditions = std::move(provider); }

    /// 「友だちに在席を知らせる」（無効にすると、作った知らせを無効にする）
    void setSharing(bool sharing);
    bool isSharing() const { return m_sharing; }
    /// 友だちの在席を調べる（友だちの一覧を表示している間だけ。自分も在席を知らせているときだけ調べる。知らせて
    /// いない人の照会でも、協力ノードの運営者には、だれとだれが友だちかが分かるため。監査 2026-11-21 S10）
    void setWatching(bool watching);
    /// 友だちの在席を、今すぐ調べ直す（一覧を表示し直したとき。調べていない間は何もしない）
    void refreshNow() { startWatchRound(); }

    /// 使えるか（接続していて、合言葉の待ち合わせに対応した協力ノードにつながっている）
    bool isAvailable() const;
    /// 友だちが在席を知らせているか（最後に調べたときに、期限内の知らせを読めた）
    bool isOnline(const QByteArray& playerKey) const;

    /// 友だちに対局を申し込む（mine は「招待」タブの欄の値。持ち時間と先後は使わない）
    ApplyResult apply(const QByteArray& playerKey, const P2pGameCoordinator::Conditions& mine);

signals:
    /// 友だちの在席・使えるかどうかが変わった
    void presenceChanged();

private slots:
    /// 友だちの組が変わった（P2pKnownPeers::friendsChanged）。外した友だちへの知らせを無効にして、預け直す
    void reloadFriends();
    void onLobbyChanged();
    void startDepositRound();
    void onTick();

private:
    struct Online {
        P2p::Friend::Presence presence;
    };
    struct PendingGet {
        QByteArray playerKey;
        QList<quint64> epochs;   ///< これから試す期間（先頭が、今尋ねている期間）
    };
    struct Created {
        QByteArray playerKey;
        quint64 expiresAt = 0;
    };
    struct DepositState {
        QList<QByteArray> queue;               ///< この回に知らせを預ける友だち
        quint64 generation = 0;                ///< 預け直し・共有解除時に古い応答を捨てる世代番号
        int pending = 0;                       ///< 現世代で応答待ちの createPresence / meetPut 件数
        QHash<quint64, Created> created;       ///< 在席の知らせの番号 → 預けた友だちと期限
        std::optional<qint64> nextRoundMs;     ///< 次回預け直し期限（単調時計 ms）
        std::optional<qint64> retryAtMs;       ///< 失敗時の再試行期限（単調時計 ms）

        void reset()
        {
            queue.clear();
            ++generation;
            pending = 0;
            created.clear();
            nextRoundMs.reset();
            retryAtMs.reset();
        }
    };
    struct WatchState {
        QList<QByteArray> queue;               ///< この回に在席を調べる友だち
        quint64 generation = 0;                ///< 共有解除時に古い meetGet 応答を捨てる世代番号
        int pending = 0;                       ///< 現世代で応答待ちの meetGet 件数
        QHash<QByteArray, Online> online;      ///< 在席を知らせている友だち
        std::optional<qint64> nextRoundMs;     ///< 次回調べ直し期限（単調時計 ms）

        bool reset()
        {
            queue.clear();
            ++generation;
            pending = 0;
            nextRoundMs.reset();
            const bool hadOnline = !online.isEmpty();
            online.clear();
            return hadOnline;
        }
    };

    void startWatchRound();
    void step();
    void expire();
    void armRetry();
    void rescheduleTimer();
    /// 友だちとの2人だけの秘密（保護付きメモリ。作れなければ nullptr）
    const P2p::SecureBytes* pairSecretFor(const QByteArray& playerKey);
    QByteArray myPlayerKey() const;
    bool canDeposit() const;
    bool canWatch() const;
    void handlePresenceCreated(const QByteArray& playerKey, const PeerIpc::CreatedPresence& presence,
                               quint64 depositGeneration);
    void handleMeetStored(int stored);
    void handleMeetFetched(PendingGet get, const QList<QByteArray>& blobs, quint64 watchGeneration);
    void fetch(const PendingGet& get);
    /// 答えを待っている要求が上限に達したか
    bool tooManyPending() const;
    void setOnline(const QByteArray& playerKey, const std::optional<P2p::Friend::Presence>& presence);
    void clearState();
    /// 友だちの申し込み（在席の知らせの番号）を受けるときの交渉の条件。受けなければ nullopt
    std::optional<P2pGameCoordinator::NegotiationRequest> acceptApplication(quint64 presenceId);

    QPointer<P2pLobbyService> m_lobby;
    QPointer<P2pGameCoordinator> m_game;
    QPointer<P2pKnownPeers> m_knownPeers;
    QPointer<const P2pIdentityStore> m_identity;
    ConditionsProvider m_conditions;
    QElapsedTimer m_clock;
    QTimer* m_timer = nullptr;   ///< Deposit / Watch / Step / Expire / Retry を単一デッドラインで駆動
    std::optional<qint64> m_nextStepMs;
    std::optional<qint64> m_nextExpireMs;
    bool m_sharing = false;
    bool m_watching = false;
    bool m_wasAvailable = false;

    std::map<QByteArray, P2p::SecureBytes> m_pairSecrets; ///< プレイヤーID → 2人だけの秘密（保護付きメモリ）
    DepositState m_deposit;
    WatchState m_watch;
    QHash<QByteArray, quint64> m_lastApplication;      ///< 友だち → 最後に申し込みを受けた時刻（秒）
};

#endif // P2PFRIENDPRESENCE_H
