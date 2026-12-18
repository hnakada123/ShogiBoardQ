/// @file josekiregistrationcontroller.cpp
/// @brief エンジンの読み筋を定跡に登録する利用者操作の実装

#include "josekiregistrationcontroller.h"
#include "notificationpresenter.h"

#include "josekianalysisregisterdialog.h"
#include "josekibooksession.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "josekitablemodel.h"
#include "shogienginethinkingmodel.h"
#include "sfenutils.h"
#include "shogiinforecord.h"

#include <QAction>
#include <QMenu>
#include <QStatusBar>

JosekiRegistrationController::JosekiRegistrationController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.book);
}

bool JosekiRegistrationController::canRegister() const
{
    return m_deps.book->canEdit();
}

void JosekiRegistrationController::recordBoardMove(const QString& sfen, const QString& usiMove)
{
    if (!m_deps.recordBoardMoves || !m_deps.recordBoardMoves->isChecked() || sfen.isEmpty() || usiMove.isEmpty()) return;
    if (!canRegister()) {
        showStatus(m_deps.book->isReadOnly()
                       ? tr("読み取り専用のため、盤の手を登録できませんでした")
                       : tr("定跡の読み書き中のため、盤の手を登録できませんでした"));
        return;
    }
    if (m_deps.book->hasMove(sfen, usiMove)) return;
    if (m_deps.book->addMove(sfen, {usiMove, std::nullopt, 0, 0, 1, {}}))
        showStatus(tr("%1 を定跡に登録しました").arg(JosekiTableModel::moveText(usiMove, sfen)));
}

void JosekiRegistrationController::showStatus(const QString& text) const
{
    if (m_deps.statusBar) m_deps.statusBar->showMessage(text, 5000);
}

JosekiRegistrationController::Target JosekiRegistrationController::targetOf(const KifuAnalysisRow& row)
{
    Target target;
    target.sfen = row.sfen;
    target.pv = row.pv.usiMoves();
    // 結果の表は先手から見た評価値で持つので、局面の手番側から見た値に戻す
    target.score = row.evaluation.viewedBy(SfenUtils::sideToMove(row.sfen));
    target.depth = row.depth;
    return target;
}

void JosekiRegistrationController::addRegisterAction(QMenu* menu, const Target& target)
{
    m_menuTarget = target;
    QString text = tr("読み筋の最初の手を定跡に登録");
    if (target.isValid()) {
        text = tr("読み筋の最初の手（%1）を定跡に登録")
                   .arg(JosekiTableModel::moveText(target.pv.constFirst(), target.sfen));
    }
    QAction* action = menu->addAction(text);
    action->setObjectName(QStringLiteral("josekiRegisterPv"));
    action->setEnabled(target.isValid() && canRegister());
    if (!target.isValid()) {
        action->setToolTip(tr("この行には局面に合った読み筋がありません"));
    } else if (m_deps.book->isReadOnly()) {
        action->setToolTip(tr("読み取り専用の定跡には登録できません"));
    } else if (!canRegister()) {
        action->setToolTip(tr("定跡ウィンドウで定跡を開くと登録できます（読み書き中は登録できません）"));
    } else {
        action->setToolTip(tr("読み筋の2手目を予想応手にします。登録済みの手は評価値・深さ・予想応手だけを書き換えます"));
    }
    connect(action, &QAction::triggered, this, &JosekiRegistrationController::registerMenuTarget);
}

void JosekiRegistrationController::onThinkingRowContextMenu(ShogiEngineThinkingModel* model, int row, QMenu* menu)
{
    const ShogiInfoRecord* record = model ? model->recordAt(row) : nullptr;
    if (!record || !menu) return;
    Target target;
    target.sfen = record->pv().baseSfen();
    target.pv = record->pv().usiMoves();
    target.score = record->score();
    target.depth = record->depth();
    addRegisterAction(menu, target);
}

void JosekiRegistrationController::onAnalysisRowContextMenu(int row, QMenu* menu)
{
    if (!m_deps.analysisModel || !m_deps.analysisModel->row(row) || !menu) return;
    // 行に出している読み筋は、その手を指す前の局面（直前の行）の読み筋。先頭の手は「最善手」の列の手
    const KifuAnalysisRow* shown = m_deps.analysisModel->row(m_deps.analysisModel->bestLineRow(row));
    addRegisterAction(menu, shown ? targetOf(*shown) : Target{});
    QAction* all = menu->addAction(tr("結果をまとめて定跡に登録..."));
    all->setObjectName(QStringLiteral("josekiRegisterAnalysis"));
    all->setEnabled(canRegister());
    if (m_deps.book->isReadOnly()) {
        all->setToolTip(tr("読み取り専用の定跡には登録できません"));
    }
    connect(all, &QAction::triggered, this, &JosekiRegistrationController::registerAnalysisResults);
}

void JosekiRegistrationController::registerMenuTarget()
{
    const Target target = m_menuTarget;
    if (!target.isValid() || !canRegister()) return;
    const QString move = JosekiTableModel::moveText(target.pv.constFirst(), target.sfen);
    switch (m_deps.book->registerEnginePv(target.sfen, target.pv, target.score, target.depth)) {
    case JosekiBookSession::EngineRegistration::Added:
        showStatus(tr("%1 を定跡に登録しました").arg(move));
        break;
    case JosekiBookSession::EngineRegistration::Updated:
        showStatus(tr("定跡の %1 の評価値・深さ・予想応手を書き換えました").arg(move));
        break;
    case JosekiBookSession::EngineRegistration::Invalid:
        break;
    }
}

JosekiRegistrationController::BatchResult JosekiRegistrationController::registerAnalysisRows(int fromPly, int toPly,
                                                                                              bool black, bool white)
{
    BatchResult result;
    if (!m_deps.analysisModel || !canRegister()) return result;
    m_deps.book->beginUndoGroup(tr("解析結果の定跡登録"));
    for (int i = 0; i < m_deps.analysisModel->rowCount(); ++i) {
        const KifuAnalysisRow* row = m_deps.analysisModel->row(i);
        if (!row || row->ply < fromPly || row->ply > toPly) continue;
        if (SfenUtils::sideToMove(row->sfen) == Turn::White ? !white : !black) continue;
        const Target target = targetOf(*row);
        if (!target.isValid()) continue;
        switch (m_deps.book->registerEnginePv(target.sfen, target.pv, target.score, target.depth)) {
        case JosekiBookSession::EngineRegistration::Added: ++result.added; break;
        case JosekiBookSession::EngineRegistration::Updated: ++result.updated; break;
        case JosekiBookSession::EngineRegistration::Invalid: break;
        }
    }
    m_deps.book->endUndoGroup();
    return result;
}

void JosekiRegistrationController::registerAnalysisResults()
{
    if (!m_deps.analysisModel || !canRegister()) return;
    int minPly = -1;
    int maxPly = -1;
    for (int i = 0; i < m_deps.analysisModel->rowCount(); ++i) {
        const KifuAnalysisRow* row = m_deps.analysisModel->row(i);
        if (!row || row->ply < 0) continue;
        minPly = minPly < 0 ? row->ply : qMin(minPly, row->ply);
        maxPly = qMax(maxPly, row->ply);
    }
    if (minPly < 0) return;

    JosekiAnalysisRegisterDialog dialog(minPly, maxPly, m_deps.parentWidget);
    if (dialog.exec() != QDialog::Accepted) return;
    const JosekiAnalysisRegisterDialog::Range range = dialog.range();
    const BatchResult result = registerAnalysisRows(range.fromPly, range.toPly, range.black, range.white);
    const QString text = result.updated > 0
        ? tr("定跡に %1 手を登録し、%2 手を書き換えました（定跡ウィンドウで保存してください）").arg(result.added).arg(result.updated)
        : tr("定跡に %1 手を登録しました（定跡ウィンドウで保存してください）").arg(result.added);
    showStatus(text);
    NotificationPresenter::information(m_deps.parentWidget, tr("結果をまとめて定跡に登録"), text);
}
