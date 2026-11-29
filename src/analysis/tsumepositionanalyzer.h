#ifndef TSUMEPOSITIONANALYZER_H
#define TSUMEPOSITIONANALYZER_H

#include "tsumeanalysisservice.h"
#include "tsumeevaluation.h"

#include <QObject>
#include <QPointer>

class TsumeProgressStore;

/// 詰将棋の局面の判定（最短の詰み手数と初手・手順）。
/// 共有 TsumeAnalysisService が注入されていればそれを利用し、未指定時は独立サービスを所有する。
class TsumePositionAnalyzer : public QObject
{
    Q_OBJECT
public:
    explicit TsumePositionAnalyzer(QObject* parent = nullptr);
    explicit TsumePositionAnalyzer(TsumeAnalysisService* sharedService, QObject* parent = nullptr);
    ~TsumePositionAnalyzer() override;

    /// 共有サービスへ切り替える（nullptr を渡すと自前の独立サービスに戻す）
    void setSharedService(TsumeAnalysisService* sharedService);

    void configure(const QString& enginePath, TsumeProgressStore* store);
    void evaluate(const QString& sfen, int milliseconds, bool requireLine = false);
    void evaluate(const QString& sfen, int milliseconds, TsumeEvaluation::DetailLevel detailLevel,
                  TsumeAnalysisService::Priority priority = TsumeAnalysisService::Priority::Interactive);
    void cancel();
    QString engineKey() const;
    QString enginePath() const;

signals:
    void finished(const TsumeEvaluation& result);

private:
    TsumeAnalysisService* activeService() const;
    void onRequestCompleted(TsumeAnalysisService::RequestId id, const TsumeEvaluation& result);

    TsumeAnalysisService* m_ownedService = nullptr;  ///< 独立モード時の所有サービス（QObject parent 所有）
    QPointer<TsumeAnalysisService> m_sharedService;  ///< 共有モード時の非所有サービス
    TsumeAnalysisService::RequestId m_requestId = 0;
};

#endif
