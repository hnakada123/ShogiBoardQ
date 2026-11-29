#include "tsumehint.h"

#include "tsumeanalysisservice.h"
#include "tsumepositionanalyzer.h"

TsumeHint::TsumeHint(QObject* parent)
    : TsumeHint(nullptr, parent)
{
}

TsumeHint::TsumeHint(TsumeAnalysisService* sharedService, QObject* parent)
    : QObject(parent)
    , m_analyzer(new TsumePositionAnalyzer(sharedService, this))
{
    connect(m_analyzer, &TsumePositionAnalyzer::finished, this, &TsumeHint::evaluated);
}

void TsumeHint::setSharedService(TsumeAnalysisService* sharedService)
{
    clear();
    m_analyzer->setSharedService(sharedService);
}

void TsumeHint::configure(const QString& enginePath, TsumeProgressStore* store)
{
    clear();
    m_analyzer->configure(enginePath, store);
}

void TsumeHint::request(const QString& sfen, const std::optional<QString>& known, int milliseconds)
{
    m_analyzer->cancel();
    m_move.clear();
    m_detail.clear();
    if (known && !known->isEmpty()) {
        m_move = *known;
        setState(State::Shown);
        return;
    }
    setState(State::Searching);
    // 1手目だけあればよいので FirstMove 詳細度・Hint 優先度で要求する
    m_analyzer->evaluate(sfen, milliseconds, TsumeEvaluation::DetailLevel::FirstMove,
                         TsumeAnalysisService::Priority::Hint);
}

void TsumeHint::clear()
{
    m_analyzer->cancel();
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
