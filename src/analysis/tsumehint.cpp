#include "tsumehint.h"
#include "tsumepositionanalyzer.h"

TsumeHint::TsumeHint(QObject* parent)
    : QObject(parent)
    , m_analyzer(new TsumePositionAnalyzer(this))
{
    connect(m_analyzer, &TsumePositionAnalyzer::finished, this, &TsumeHint::evaluated);
}

void TsumeHint::configure(const QString& enginePath, TsumeProgressStore* store)
{
    clear();
    m_analyzer->configure(enginePath, store);
}

void TsumeHint::request(const QString& sfen, const std::optional<QString>& known, int milliseconds)
{
    m_analyzer->cancel();
    m_sfen = sfen;
    m_move.clear();
    m_detail.clear();
    if (known && !known->isEmpty()) {
        m_move = *known;
        setState(State::Shown);
        return;
    }
    setState(State::Searching);
    // 1手目が要るので手順も求める（判定のキャッシュは対局・手順の再生と同じ）
    m_analyzer->evaluate(sfen, milliseconds, true);
}

void TsumeHint::clear()
{
    m_analyzer->cancel();
    m_sfen.clear();
    m_move.clear();
    m_detail.clear();
    if (m_state != State::Idle) setState(State::Idle);
}

void TsumeHint::evaluated(const TsumeEvaluation& result)
{
    if (m_state != State::Searching) return;
    if (result.status == TsumeEvaluation::Status::Mate && !result.pv.isEmpty()) {
        m_move = result.pv.first();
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
