#ifndef TSUMEANALYSISSERVICE_H
#define TSUMEANALYSISSERVICE_H

/// @file tsumeanalysisservice.h
/// @brief 詰将棋局面判定の共有サービス（単一エンジン・優先度キュー・バイナリハッシュメモ化・統一検証）

#include "tsumeevaluation.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <optional>

class TsumeMateEngine;
class TsumeProgressStore;
class TsumeSolutionSearch;

/**
 * @brief 詰将棋の局面判定（外部エンジン／内蔵探索＋キャッシュ照合・保存）を共有提供するサービス
 *
 * - シングルトンではなく、ダイアログやセッション単位で 1 インスタンスを所有・注入する
 * - 1 台の外部エンジン（TsumeMateEngine）と 1 台の内蔵探索（TsumeSolutionSearch）を共有し、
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

    explicit TsumeAnalysisService(QObject* parent = nullptr);
    ~TsumeAnalysisService() override;

    /// エンジンパスに応じた永続キャッシュ用キーを計算する（外部バイナリの SHA-256 はメタデータでメモ化）
    static QString computeEngineKey(const QString& enginePath);

    /// 判定エンジンとキャッシュストアを設定する（同じ enginePath なら稼働中プロセスを維持する）
    void configure(const QString& enginePath, TsumeProgressStore* store);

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
    void onEngineFinished(const TsumeEvaluation& result);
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

    void enqueueRequest(Request request);
    void enqueueDelivery(RequestId id, TsumeEvaluation result, Callback callback);
    void startNext();
    void completeActive(TsumeEvaluation result);

    TsumeMateEngine* m_engine = nullptr;       ///< QObject parent 所有
    TsumeSolutionSearch* m_search = nullptr;   ///< QObject parent 所有
    TsumeProgressStore* m_store = nullptr;     ///< 非所有
    bool m_configured = false;
    QString m_enginePath;
    QString m_engineKey;
    RequestId m_nextId = 1;
    std::optional<Request> m_active;
    QList<Request> m_queue;
    QList<PendingDelivery> m_deliveries;
    QTimer m_deliveryTimer;
};

#endif // TSUMEANALYSISSERVICE_H
