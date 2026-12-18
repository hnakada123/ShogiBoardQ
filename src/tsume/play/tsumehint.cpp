#include "tsumehint.h"

TsumeHint::TsumeHint(QObject* parent)
    : TsumeHint(nullptr, parent)
{
}

TsumeHint::TsumeHint(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_ownedService(sharedService ? nullptr : new TsumeAnalysisService(this))
    , m_service(sharedService ? sharedService : m_ownedService)
{
}

void TsumeHint::configure(const QString& enginePath, TsumeEvaluationCache* cache)
{
    clear();
    if (m_ownedService) m_ownedService->configure(enginePath, cache);
}

void TsumeHint::request(const QString& sfen, const std::optional<QString>& known, int milliseconds)
{
    m_handle.cancel();
    if (m_ownedService) m_ownedService->cancelAll();
    m_move.clear();
    m_detail.clear();
    if (known && !known->isEmpty()) {
        m_move = *known;
        setState(State::Shown);
        return;
    }
    setState(State::Searching);
    // 1手目だけあればよいので FirstMove 詳細度・Hint 優先度で要求する
    if (m_service) {
        m_handle = m_service->submitHandled(
            sfen, milliseconds, TsumeEvaluation::DetailLevel::FirstMove,
            TsumeAnalysisService::Priority::Hint,
            [this](const TsumeEvaluation& result) {
                m_handle.detach();
                evaluated(result);
            });
    }
}

void TsumeHint::clear()
{
    m_handle.cancel();
    if (m_ownedService) m_ownedService->cancelAll();
    m_move.clear();
    m_detail.clear();
    if (m_state != State::Idle) setState(State::Idle);
}

void TsumeHint::evaluated(const TsumeEvaluation& result)
{
    if (m_state != State::Searching) return;
    const QString firstMove = !result.bestMove.isEmpty()
        ? result.bestMove
        : (!result.pv.isEmpty() ? result.pv.first() : QString());
    if (result.status == TsumeEvaluation::Status::Mate && !firstMove.isEmpty()) {
        m_move = firstMove;
        setState(State::Shown);
        return;
    }
    m_detail = result.status == TsumeEvaluation::Status::NoMate ? tr("この局面からは詰みません。") : result.detail;
    setState(State::Failed);
}

void TsumeHint::setState(State state)
{
    m_state = state;
    emit changed();
}
