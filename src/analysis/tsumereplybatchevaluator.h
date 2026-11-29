#ifndef TSUMEREPLYBATCHEVALUATOR_H
#define TSUMEREPLYBATCHEVALUATOR_H

/// @file tsumereplybatchevaluator.h
/// @brief 玉方の合法応手リストを TsumePositionAnalyzer で逐次評価する共通バッチ実行器

#include "tsumeanalysisservice.h"
#include "tsumeevaluation.h"

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

class TsumePositionAnalyzer;
class TsumeProgressStore;

/**
 * @brief 複数の応手後局面を 1 つずつ順に TsumePositionAnalyzer で評価するヘルパ
 *
 * - TotalTurn モード: 呼び出し全体で 1 つの時間予算を共有（対局中の外部エンジン応手探索用）。
 * - PerItem モード: 各応手ごとに個別の時間予算を適用（応手一覧調査用）。
 * itemEvaluated() スロット内で stop() を呼ぶことで、反駁検出時の早期打ち切りが可能。
 */
class TsumeReplyBatchEvaluator : public QObject
{
    Q_OBJECT
public:
    struct Item {
        QString move; ///< 応手（USI）
        QString sfen; ///< 応手後の局面（攻め方手番）
    };

    enum class BudgetMode {
        TotalTurn,
        PerItem,
    };

    explicit TsumeReplyBatchEvaluator(QObject* parent = nullptr);
    TsumeReplyBatchEvaluator(TsumeAnalysisService* sharedService, QObject* parent = nullptr);
    ~TsumeReplyBatchEvaluator() override;

    void setSharedService(TsumeAnalysisService* sharedService);
    void configure(const QString& enginePath, TsumeProgressStore* store);
    void setPriority(TsumeAnalysisService::Priority priority);

    void start(const QList<Item>& items, int budgetMs, BudgetMode mode, bool requireLine = true);
    void setBudgetMs(int budgetMs) { m_budgetMs = budgetMs; }
    void stop();

    bool isRunning() const { return m_running; }
    int currentIndex() const { return m_index; }
    int currentQueryMs() const { return m_currentQueryMs; }

signals:
    void itemEvaluated(int index, const TsumeReplyBatchEvaluator::Item& item,
                       const TsumeEvaluation& result, int triedMs);
    void finished(bool timedOut);

private slots:
    void dispatchNext();
    void onAnalyzerFinished(const TsumeEvaluation& result);

private:
    void attachAnalyzer(TsumePositionAnalyzer* analyzer);

    TsumePositionAnalyzer* m_analyzer = nullptr;
    QString m_enginePath;
    TsumeProgressStore* m_store = nullptr;
    TsumeAnalysisService::Priority m_priority = TsumeAnalysisService::Priority::Interactive;
    QList<Item> m_items;
    int m_index = 0;
    int m_budgetMs = 0;
    int m_currentQueryMs = 0;
    BudgetMode m_mode = BudgetMode::TotalTurn;
    bool m_requireLine = true;
    bool m_running = false;
    QElapsedTimer m_elapsed;
    QTimer m_nextTimer;
};

#endif // TSUMEREPLYBATCHEVALUATOR_H
