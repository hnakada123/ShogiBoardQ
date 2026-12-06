#ifndef TSUMEANALYSISSERVICE_H
#define TSUMEANALYSISSERVICE_H

/// @file tsumeanalysisservice.h
/// @brief 詰将棋局面判定の共有サービス（単一外部エンジン・優先度キュー・バイナリハッシュメモ化・軽量スロット）

#include "tsumeevaluation.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

class TsumeEvaluationCache;
class TsumeMateEngineClient;
class TsumeSolutionSearch;
struct MateAnswer;

/**
 * @brief 詰将棋の局面判定（外部エンジン／内蔵探索＋キャッシュ照合・保存）を共有提供するサービス
 *
 * - シングルトンではなく、ダイアログやセッション単位で 1 インスタンスを所有・注入する
 * - 1 台の外部エンジン（TsumeMateEngineClient）と 1 台の内蔵探索（TsumeSolutionSearch）を共有し、
 *   優先度付きキュー（Interactive > Hint > Background）で調停する
 * - 外部エンジン実行ファイルの SHA-256 キーを (絶対パス, サイズ, 更新時刻) でメモ化し、
 *   画面構成時の繰り返しファイル読み込み・ハッシュ計算をなくす
 * - 同じエンジンへの再 configure() ではアイドル中の外部エンジンプロセスを終了させない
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

    /**
     * @brief 1 呼び出し元ごとの解析スロット（非 QObject・RequestId 自動管理・共有/独立モード両対応）
     *
     * 共有 TsumeAnalysisService が注入されていればそれを利用し、未指定時は独立サービスを所有する。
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
        void cancel();

        QString engineKey() const;
        QString enginePath() const;

    private:
        TsumeAnalysisService* activeService() const;

        std::unique_ptr<TsumeAnalysisService> m_ownedService;
        QPointer<TsumeAnalysisService> m_sharedService;
        RequestId m_requestId = 0;
        std::shared_ptr<bool> m_alive;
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
    void flushDeliveries();

private:
    struct Request {
        RequestId id = 0;
        QString sfen;
        QString positionId;
        int milliseconds = 0;
        TsumeEvaluation::DetailLevel detailLevel = TsumeEvaluation::DetailLevel::LengthOnly;
        Priority priority = Priority::Interactive;
        Callback callback;
    };

    struct PendingDelivery {
        RequestId id = 0;
        TsumeEvaluation result;
        Callback callback;
    };

    void startExternalSearch();
    void sendExternalQuery();
    void finishExternal(TsumeEvaluation result);
    void failExternal(const QString& message);
    void enqueueRequest(Request request);
    void enqueueDelivery(RequestId id, TsumeEvaluation result, Callback callback);
    void startNext();
    void completeActive(TsumeEvaluation result);

    TsumeMateEngineClient* m_client = nullptr; ///< QObject parent 所有
    TsumeSolutionSearch* m_search = nullptr;   ///< QObject parent 所有
    TsumeEvaluationCache* m_cache = nullptr;   ///< 非所有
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
