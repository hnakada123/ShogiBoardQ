#ifndef TSUMEANALYSISSERVICE_H
#define TSUMEANALYSISSERVICE_H

/// @file tsumeanalysisservice.h
/// @brief 詰将棋局面判定・玉方応手探索の共有サービス（単一外部エンジン・優先度キュー・RAII AnalysisHandle）

#include "position.h"
#include "tsume.h"
#include "tsumeevaluation.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <variant>

class TsumeDefenseSearch;
class TsumeEvaluationCache;
class TsumeMateEngineClient;
class TsumeSolutionSearch;
struct MateAnswer;

/**
 * @brief 詰将棋の局面判定（外部エンジン／内蔵探索＋キャッシュ）と玉方応手探索を共有提供するサービス
 *
 * - 1 台の外部エンジン（TsumeMateEngineClient）、1 台の内蔵詰み探索（TsumeSolutionSearch）、
 *   1 台の内蔵応手探索（TsumeDefenseSearch）を単一の優先度キュー（Interactive > Hint > Background）で調停する
 * - リクエスト寿命は極小 RAII キャンセラ AnalysisHandle（および後方互換 Slot）で安全に管理する
 * - 外部エンジン実行ファイルの SHA-256 キーを (絶対パス, サイズ, 更新時刻) でメモ化する
 * - キャッシュヒット・不正局面を含め、全結果を必ず非同期にコールバック配信する
 */
class TsumeAnalysisService : public QObject
{
    Q_OBJECT

public:
    enum class Priority {
        Background = 0,  ///< 問題一覧のバックグラウンド判定など
        Hint = 1,        ///< 対局中のヒント検索
        Interactive = 2, ///< 対局中の応手判定・手順再生・応手調査など
    };

    using RequestId = quint64;
    using Callback = std::function<void(const TsumeEvaluation&)>;
    using DefenseCallback = std::function<void(const shogi::TsumeResult&)>;

    /**
     * @brief 進行中リクエストをスコープ終了時に自動キャンセルする極小 RAII ハンドル
     */
    class AnalysisHandle
    {
    public:
        AnalysisHandle() = default;
        AnalysisHandle(TsumeAnalysisService* service, RequestId id) noexcept
            : m_service(service)
            , m_id(id)
        {
        }
        ~AnalysisHandle() { cancel(); }

        AnalysisHandle(const AnalysisHandle&) = delete;
        AnalysisHandle& operator=(const AnalysisHandle&) = delete;

        AnalysisHandle(AnalysisHandle&& other) noexcept
            : m_service(other.m_service)
            , m_id(other.m_id)
        {
            other.m_id = 0;
        }
        AnalysisHandle& operator=(AnalysisHandle&& other) noexcept
        {
            if (this != &other) {
                cancel();
                m_service = other.m_service;
                m_id = other.m_id;
                other.m_id = 0;
            }
            return *this;
        }

        bool isActive() const noexcept { return m_service != nullptr && m_id != 0; }
        RequestId id() const noexcept { return m_id; }
        void detach() noexcept { m_id = 0; }

        void cancel()
        {
            const RequestId id = m_id;
            m_id = 0;
            if (m_service && id != 0) m_service->cancel(id);
        }

    private:
        QPointer<TsumeAnalysisService> m_service;
        RequestId m_id = 0;
    };

    /**
     * @brief 1 呼び出し元ごとの解析スロット（共有サービスまたは独立サービス＋RAII AnalysisHandle）
     */
    class Slot
    {
    public:
        explicit Slot(TsumeAnalysisService* sharedService = nullptr);
        ~Slot();
        Slot(const Slot&) = delete;
        Slot& operator=(const Slot&) = delete;

        /// 共有サービスへ切り替える（nullptr を渡すと自前の独立サービスに戻す）
        void setSharedService(TsumeAnalysisService* sharedService);

        void configure(const QString& enginePath, TsumeEvaluationCache* cache);
        void evaluate(const QString& sfen, int milliseconds, bool requireLine, Callback onFinished);
        void evaluate(const QString& sfen, int milliseconds, TsumeEvaluation::DetailLevel detailLevel,
                      Priority priority, Callback onFinished);
        void evaluateDefense(const shogi::Position& position, shogi::Color attacker, int remainingPlies,
                             int milliseconds, Priority priority, DefenseCallback onFinished);
        void cancel();

        QString engineKey() const;
        QString enginePath() const;

    private:
        TsumeAnalysisService* activeService() const;

        std::unique_ptr<TsumeAnalysisService> m_ownedService;
        QPointer<TsumeAnalysisService> m_sharedService;
        AnalysisHandle m_handle; ///< m_ownedService より後に宣言し先に破棄（安全キャンセル）
    };

    explicit TsumeAnalysisService(QObject* parent = nullptr);
    ~TsumeAnalysisService() override;

    /// エンジンパスに応じた永続キャッシュ用キーを計算する（外部バイナリの SHA-256 はメタデータでメモ化）
    static QString computeEngineKey(const QString& enginePath);

    /// 判定エンジンと解析キャッシュを設定する（同じ enginePath なら稼働中プロセスを維持する）
    void configure(const QString& enginePath, TsumeEvaluationCache* cache);

    /// 局面判定リクエストを投入する。返された RequestId で個別キャンセル可能
    RequestId submit(const QString& sfen, int milliseconds, TsumeEvaluation::DetailLevel detailLevel,
                     Priority priority, Callback onFinished);

    /// 局面判定リクエストを RAII ハンドル付きで投入する
    AnalysisHandle submitHandled(const QString& sfen, int milliseconds, TsumeEvaluation::DetailLevel detailLevel,
                                 Priority priority, Callback onFinished);

    /// 内蔵玉方応手探索（Defense）リクエストを優先度キューへ投入する
    RequestId submitDefense(const shogi::Position& position, shogi::Color attacker, int remainingPlies,
                            int milliseconds, Priority priority, DefenseCallback onFinished);

    /// 内蔵玉方応手探索リクエストを RAII ハンドル付きで投入する
    AnalysisHandle submitDefenseHandled(const shogi::Position& position, shogi::Color attacker, int remainingPlies,
                                        int milliseconds, Priority priority, DefenseCallback onFinished);

    /// 指定リクエストのみを取り消す（他リクエストや待機中の外部エンジンプロセスは維持）
    void cancel(RequestId id);
    /// 全リクエストを中止し、実行中の探索・外部エンジンプロセスを停止する
    void cancelAll();

    QString enginePath() const { return m_enginePath; }
    QString engineKey() const { return m_engineKey; }
    bool hasPendingWork() const { return m_active.has_value() || !m_queue.isEmpty(); }

private slots:
    void onClientReady();
    void onClientAnswered(const MateAnswer& answer, qint64 elapsedMs);
    void onClientUnsupported();
    void onClientShortestMateUnsupported();
    void onClientTimedOut();
    void onClientError(const QString& message, bool duringStartup);
    void onInternalFinished(const TsumeEvaluation& result);
    void onDefenseFinished(const shogi::TsumeResult& result);
    void flushDeliveries();

private:
    struct EvalPayload {
        QString sfen;
        QString positionId;
        TsumeEvaluation::DetailLevel detailLevel = TsumeEvaluation::DetailLevel::LengthOnly;
        Callback callback;
    };

    struct DefensePayload {
        shogi::Position position;
        shogi::Color attacker = shogi::Color::Black;
        int remainingPlies = 0;
        DefenseCallback callback;
    };

    struct Request {
        RequestId id = 0;
        int milliseconds = 0;
        Priority priority = Priority::Interactive;
        std::variant<EvalPayload, DefensePayload> payload;
    };

    struct EvalDelivery {
        TsumeEvaluation result;
        Callback callback;
    };

    struct DefenseDelivery {
        shogi::TsumeResult result;
        DefenseCallback callback;
    };

    struct PendingDelivery {
        RequestId id = 0;
        std::variant<EvalDelivery, DefenseDelivery> payload;
    };

    void stopActiveBackend(const Request& active);
    void startExternalSearch();
    void sendExternalQuery();
    void finishExternal(TsumeEvaluation result);
    void failExternal(const QString& message);
    void enqueueRequest(Request request);
    void enqueueEvalDelivery(RequestId id, TsumeEvaluation result, Callback callback);
    void startNext();
    void completeActiveEval(TsumeEvaluation result);

    TsumeMateEngineClient* m_client = nullptr;  ///< QObject parent 所有
    TsumeSolutionSearch* m_search = nullptr;    ///< QObject parent 所有
    TsumeDefenseSearch* m_defense = nullptr;    ///< QObject parent 所有
    TsumeEvaluationCache* m_cache = nullptr;    ///< 非所有
    bool m_configured = false;
    bool m_externalSearching = false;
    QString m_enginePath;
    QString m_engineKey;
    RequestId m_nextId = 1;
    std::optional<Request> m_active;
    QList<Request> m_queue;
    QList<PendingDelivery> m_deliveries;
    QTimer m_deliveryTimer;
};

#endif // TSUMEANALYSISSERVICE_H
