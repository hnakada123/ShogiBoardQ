/// @file pvvariationcontroller.cpp
/// @brief エンジンの読み筋を棋譜の変化として足す利用者操作の実装

#include "pvvariationcontroller.h"

#include "branchtreeeditcontroller.h"
#include "enginemovevalidator.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "kifubranchnode.h"
#include "kifunavigationstate.h"
#include "moverecord.h"
#include "sfenutils.h"
#include "shogienginethinkingmodel.h"
#include "shogiinforecord.h"
#include "shogiposition.h"

#include <QAction>
#include <QMenu>
#include <QStatusBar>

#include <optional>

namespace {

/// base の局面から読み筋の合法手だけを順に指した行（消費時間は、盤で指して足した手と同じく空欄）
QList<KifuBranchTree::SubtreeEntry> legalEntries(const KifuBranchNode& base, const PvText& pv)
{
    QList<KifuBranchTree::SubtreeEntry> entries;
    std::optional<Position> position = base.position();
    if (!position) return entries;
    BoardSquare previousTo = base.isActualMove() ? base.move().move.to : BoardSquare{};
    const QList<PvText::Step>& steps = pv.steps();
    entries.reserve(steps.size());
    for (const PvText::Step& step : steps) {
        // 読み筋の値（PvText）は合法手かを確かめていない
        if (!EngineMoveValidator::isLegal(EngineMoveValidator::load(*position), step.move)) break;
        std::optional<RecordEntry> played = MoveRecord::play(*position, step.move, previousTo);
        if (!played) break;
        entries.append({static_cast<int>(entries.size()) - 1, std::move(*played)});
        previousTo = step.move.to;
    }
    return entries;
}

} // namespace

PvVariationController::PvVariationController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.branchEdit && m_deps.navState && m_deps.analysisModel);
}

KifuBranchNode* PvVariationController::findBase(const PvText& pv) const
{
    const KifuBranchNode* root = m_deps.navState->tree()->root();
    const std::optional<Position> target = SfenUtils::positionFromSfenLike(pv.baseSfen());
    const std::optional<Position> start = root ? root->position() : std::nullopt;
    if (!target || !start) return nullptr;
    // 手数の同じ手を先に探す: 同じ局面が何度も現れる手順（千日手）でも、エンジンが読んだ手の後に足す。
    // 開始局面の詰み探索（MateSearchPosition）のように、手数を1にして送った局面は、局面だけで探す
    const QString key = target->positionKey();
    KifuBranchNode* sameMoveNumber = findPosition(key, target->moveNumber() - start->moveNumber());
    return sameMoveNumber ? sameMoveNumber : findPosition(key, std::nullopt);
}

KifuBranchNode* PvVariationController::findPosition(const QString& positionKey, std::optional<int> ply) const
{
    const auto matches = [ply, &positionKey](const KifuBranchNode* node) {
        if (node->isTerminal() || (ply && node->ply() != *ply)) return false;
        const std::optional<Position> position = node->position();
        return position && position->positionKey() == positionKey;
    };

    // 手順前後で同じ局面になる変化があれば、見ている手順の方に足す
    KifuBranchNode* current = m_deps.navState->currentNode();
    if (current && matches(current)) return current;
    const QList<KifuBranchNode*> path = m_deps.navState->selectedPath();
    for (KifuBranchNode* node : path) {
        if (matches(node)) return node;
    }
    QList<KifuBranchNode*> pending{m_deps.navState->tree()->root()};
    while (!pending.isEmpty()) {
        KifuBranchNode* node = pending.takeLast();
        if (matches(node)) return node;
        if (ply && node->ply() >= *ply) continue;
        // 後ろから取り出すので、本譜の側を後に積む
        for (int i = node->childCount() - 1; i >= 0; --i) pending.append(node->childAt(i));
    }
    return nullptr;
}

PvVariationController::Plan PvVariationController::planFor(const PvText& pv) const
{
    Plan plan;
    if (pv.moveCount() == 0) return plan;
    if (!m_deps.branchEdit->canEdit()) {
        plan.refusal = Plan::Refusal::NotEditable;
        return plan;
    }
    plan.base = findBase(pv);
    if (!plan.base) {
        plan.refusal = Plan::Refusal::PositionNotFound;
        return plan;
    }
    plan.entries = legalEntries(*plan.base, pv);
    if (plan.entries.isEmpty()) return plan;

    // 棋譜にすでにある手をたどり、足す所を決める
    KifuBranchNode* attach = plan.base;
    qsizetype known = 0;
    while (known < plan.entries.size()) {
        KifuBranchNode* next = m_deps.navState->tree()->findMatchingChild(attach, plan.entries.at(known).entry);
        if (!next) break;
        attach = next;
        ++known;
    }
    plan.newMoves = static_cast<int>(plan.entries.size() - known);
    plan.attachPly = attach->ply();
    plan.continuesLine = attach->childCount() == 0;
    plan.refusal = plan.newMoves > 0 ? Plan::Refusal::None : Plan::Refusal::AlreadyInRecord;
    return plan;
}

int PvVariationController::addToRecord(const PvText& pv)
{
    const Plan plan = planFor(pv);
    if (plan.refusal != Plan::Refusal::None) return 0;
    const int added = m_deps.branchEdit->addVariationSubtree(plan.base, plan.entries);
    if (added > 0 && m_deps.statusBar) {
        m_deps.statusBar->showMessage(
            plan.attachPly > 0 ? tr("%1手目の後に、読み筋の %2 手を棋譜に追加しました").arg(plan.attachPly).arg(added)
                               : tr("開始局面の後に、読み筋の %1 手を棋譜に追加しました").arg(added),
            5000);
    }
    return added;
}

QString PvVariationController::toolTipOf(const Plan& plan)
{
    switch (plan.refusal) {
    case Plan::Refusal::NoMoves:
        return tr("この行には局面に合った読み筋がありません");
    case Plan::Refusal::NotEditable:
        return tr("対局中・棋譜解析中・局面編集中と、通信対局・P2P対局の接続中は、棋譜に追加できません");
    case Plan::Refusal::PositionNotFound:
        return tr("この読み筋の局面が棋譜にないので、追加できません");
    case Plan::Refusal::AlreadyInRecord:
        return tr("この読み筋の手は、すべて棋譜にあります");
    case Plan::Refusal::None:
        break;
    }
    if (plan.continuesLine) {
        return plan.attachPly > 0 ? tr("%1手目の後に、手順の続きとして足します。表示中の手は変わりません").arg(plan.attachPly)
                                  : tr("開始局面の後に、手順の続きとして足します。表示中の手は変わりません");
    }
    return plan.attachPly > 0 ? tr("%1手目の後に、変化として足します。表示中の手は変わりません").arg(plan.attachPly)
                              : tr("開始局面の後に、変化として足します。表示中の手は変わりません");
}

void PvVariationController::addMenuAction(QMenu* menu, const PvText& pv)
{
    m_menuPv = pv;
    const Plan plan = planFor(pv);
    const bool addable = plan.refusal == Plan::Refusal::None;
    QAction* action = menu->addAction(addable ? tr("読み筋を棋譜に追加（%1手）").arg(plan.newMoves)
                                              : tr("読み筋を棋譜に追加"));
    action->setObjectName(QStringLiteral("addPvToRecord"));
    action->setEnabled(addable);
    action->setToolTip(toolTipOf(plan));
    connect(action, &QAction::triggered, this, &PvVariationController::addMenuPv);
}

void PvVariationController::onThinkingRowContextMenu(ShogiEngineThinkingModel* model, int row, QMenu* menu)
{
    const ShogiInfoRecord* record = model ? model->recordAt(row) : nullptr;
    if (record && menu) addMenuAction(menu, record->pv());
}

void PvVariationController::onAnalysisRowContextMenu(int row, QMenu* menu)
{
    if (!menu || !m_deps.analysisModel->row(row)) return;
    // 行に出している読み筋は、その手を指す前の局面（直前の行）の読み筋
    const KifuAnalysisRow* shown = m_deps.analysisModel->row(m_deps.analysisModel->bestLineRow(row));
    addMenuAction(menu, shown ? shown->pv : PvText{});
}

void PvVariationController::addMenuPv()
{
    addToRecord(m_menuPv);
}
