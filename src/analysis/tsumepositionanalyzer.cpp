#include "tsumepositionanalyzer.h"

#include <QPointer>

#include <memory>

TsumePositionAnalyzer::TsumePositionAnalyzer(QObject* parent)
    : QObject(parent)
    , m_ownedService(new TsumeAnalysisService(this))
{
    // QCoreApplication::translate("TsumePositionAnalyzer", ...) の翻訳コンテキスト維持（実体は TsumeAnalysisService）
}

TsumePositionAnalyzer::TsumePositionAnalyzer(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_sharedService(sharedService)
{
    if (!m_sharedService) m_ownedService = new TsumeAnalysisService(this);
}

TsumePositionAnalyzer::~TsumePositionAnalyzer()
{
    cancel();
}

void TsumePositionAnalyzer::setSharedService(TsumeAnalysisService* sharedService)
{
    if (sharedService == m_sharedService.data() && (sharedService != nullptr || m_ownedService != nullptr)) {
        return;
    }
    cancel();
    m_sharedService = sharedService;
    if (m_sharedService) {
        if (m_ownedService) {
            m_ownedService->cancelAll();
            m_ownedService->deleteLater();
            m_ownedService = nullptr;
        }
    } else if (!m_ownedService) {
        m_ownedService = new TsumeAnalysisService(this);
    }
}

TsumeAnalysisService* TsumePositionAnalyzer::activeService() const
{
    return m_sharedService ? m_sharedService.data() : m_ownedService;
}

void TsumePositionAnalyzer::configure(const QString& enginePath, TsumeProgressStore* store)
{
    cancel();
    if (TsumeAnalysisService* service = activeService()) {
        service->configure(enginePath, store);
    }
}

void TsumePositionAnalyzer::cancel()
{
    const auto id = m_requestId;
    m_requestId = 0;
    if (TsumeAnalysisService* service = activeService()) {
        if (!m_sharedService) {
            // 独立モードでは既存の cancel() 契約に従いエンジンプロセスも確実に停止する
            service->cancelAll();
        } else if (id != 0) {
            service->cancel(id);
        }
    }
}

void TsumePositionAnalyzer::evaluate(const QString& sfen, int milliseconds, bool requireLine)
{
    evaluate(sfen, milliseconds,
             requireLine ? TsumeEvaluation::DetailLevel::FullLine : TsumeEvaluation::DetailLevel::LengthOnly,
             TsumeAnalysisService::Priority::Interactive);
}

void TsumePositionAnalyzer::evaluate(const QString& sfen, int milliseconds,
                                     TsumeEvaluation::DetailLevel detailLevel,
                                     TsumeAnalysisService::Priority priority)
{
    if (m_requestId != 0) cancel();
    TsumeAnalysisService* service = activeService();
    if (!service) return;

    const QPointer<TsumePositionAnalyzer> guard(this);
    // リクエスト ID は submit() の戻り値で確定するが、完了は必ず非同期配信されるため
    // コールバック実行時には m_requestId に格納済み（万一一致しなければ破棄）
    const auto idHolder = std::make_shared<TsumeAnalysisService::RequestId>(0);
    const TsumeAnalysisService::RequestId id = service->submit(
        sfen, milliseconds, detailLevel, priority,
        [guard, idHolder](const TsumeEvaluation& result) {
            if (!guard) return;
            guard->onRequestCompleted(*idHolder, result);
        });
    *idHolder = id;
    m_requestId = id;
}

void TsumePositionAnalyzer::onRequestCompleted(TsumeAnalysisService::RequestId id, const TsumeEvaluation& result)
{
    if (id == 0 || m_requestId != id) return;
    m_requestId = 0;
    emit finished(result);
}

QString TsumePositionAnalyzer::engineKey() const
{
    const TsumeAnalysisService* service = activeService();
    return service ? service->engineKey() : QString();
}

QString TsumePositionAnalyzer::enginePath() const
{
    const TsumeAnalysisService* service = activeService();
    return service ? service->enginePath() : QString();
}
