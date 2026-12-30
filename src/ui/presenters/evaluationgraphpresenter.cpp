/// @file evaluationgraphpresenter.cpp
/// @brief 対局中の評価値と表示中の手数の評価値グラフへの反映の実装

#include "evaluationgraphpresenter.h"

#include "evaluationchartwidget.h"
#include "evaluationseries.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunavigationstate.h"
#include "livegamesession.h"
#include "logcategories.h"

EvaluationGraphPresenter::EvaluationGraphPresenter(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_evalChart(deps.evalChart)
    , m_navState(deps.navState)
    , m_liveSession(deps.liveSession)
    , m_series(new EvaluationSeries(this))
{
    Q_ASSERT(m_evalChart);
    m_evalChart->setSeries(m_series);
    if (m_navState) {
        connect(m_navState, &KifuNavigationState::changed, this, &EvaluationGraphPresenter::showCurrentPly);
        const KifuBranchTree* tree = m_navState->tree();
        connect(tree, &KifuBranchTree::nodeAppended, this, &EvaluationGraphPresenter::refreshAnalysisLineName);
        connect(tree, &KifuBranchTree::childrenReordered, this, &EvaluationGraphPresenter::refreshAnalysisLineName);
        connect(tree, &KifuBranchTree::subtreeRemoved, this, &EvaluationGraphPresenter::refreshAnalysisLineName);
        connect(tree, &KifuBranchTree::reset, this, &EvaluationGraphPresenter::refreshAnalysisLineName);
    }
}

EvaluationGraphPresenter::~EvaluationGraphPresenter() = default;

int EvaluationGraphPresenter::recordLength() const
{
    if (!m_navState) return 0;
    const KifuBranchNode* node = m_navState->currentNode();
    if (!node) node = m_navState->tree()->root();
    if (!node) return 0;
    while (const KifuBranchNode* next = m_navState->nextNode(node)) {
        node = next;
    }
    return node->ply();
}

void EvaluationGraphPresenter::setEngine1Name(const QString& name)
{
    m_series->setName(0, name);
}

void EvaluationGraphPresenter::setEngine2Name(const QString& name)
{
    m_series->setName(1, name);
}

void EvaluationGraphPresenter::clear()
{
    m_series->clear();
}

void EvaluationGraphPresenter::trimToPly(int maxPly)
{
    m_series->trimToPly(maxPly);
}

void EvaluationGraphPresenter::plotEngineScore(Turn side, int ply, const UsiScore& score)
{
    qCDebug(lcUi) << "plotEngineScore side=" << static_cast<int>(side) << "ply=" << ply;
    // 先手のエンジンは1つ目、後手のエンジンは2つ目の系列。評価値は指した側から見た値
    m_series->setScore(side == Turn::Black ? 0 : 1, ply, side, score);
    m_evalChart->setCurrentPly(ply);
}

void EvaluationGraphPresenter::beginAnalysis(const QString& engineName, int lineEndNodeId)
{
    m_series->clear();
    m_series->setName(0, engineName);
    m_series->setName(1, QString());
    m_series->setAnalysisLine(lineEndNodeId, lineName(lineEndNodeId));
}

void EvaluationGraphPresenter::refreshAnalysisLineName()
{
    const int lineEnd = m_series->analysisLineEnd();
    if (lineEnd >= 0) m_series->setAnalysisLine(lineEnd, lineName(lineEnd));
}

QString EvaluationGraphPresenter::lineName(int lineEndNodeId) const
{
    if (!m_navState) return QString();
    const KifuBranchTree* tree = m_navState->tree();
    const std::optional<int> index = tree->findLineIndexForNode(tree->nodeAt(lineEndNodeId));
    if (!index) return QString();
    return *index == 0 ? tr("本譜") : tr("分岐 %1").arg(*index);
}

void EvaluationGraphPresenter::plotAnalysisScore(int ply, const UsiScore& blackScore)
{
    // 解析の点はまとめて描く（グラフが少し待ってから描く）。表示中の手は動かさない
    m_series->setScore(0, ply, Turn::Black, blackScore);
}

void EvaluationGraphPresenter::markAnalysisMove(int ply, const EvaluationSeries::MoveMark& mark)
{
    m_series->setMoveMark(ply, mark);
}

void EvaluationGraphPresenter::showCurrentPly()
{
    // 対局中の手は評価値の点を足すときに描くので、縦線は棋譜をたどったときだけ動かす
    if (!m_evalChart || !m_navState || (m_liveSession && m_liveSession->isActive())) return;
    const int ply = m_navState->currentPly();

    // 記録の長さには現在手数も含める。棋譜の長さだけを先に渡すと横軸がいったん縮み、
    // 直後の setCurrentPly で元に戻って目盛りを2回作り直す（手ごとに数十ミリ秒かかる）。
    m_evalChart->setRecordLength(qMax(recordLength(), ply));
    m_evalChart->setCurrentPly(ply);
}
