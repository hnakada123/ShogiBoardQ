/// @file kifumistakedrillcontroller.cpp
/// @brief 棋譜解析結果から悪手・疑問手・詰み逃し局面を抽出し、実戦やり直しドリルとして出題する実装

#include "kifumistakedrillcontroller.h"

#include "analysisresultspanel.h"
#include "appactivitystate.h"
#include "appcapabilities.h"
#include "josekistudyuicontroller.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "mistakequestions.h"
#include "mistakereviewcontroller.h"
#include "operationpolicy.h"

#include <QAction>
#include <QCursor>
#include <QMenu>
#include <QPushButton>
#include <utility>

namespace {

inline constexpr char kDrillTitleProp[] = "drillTitle";

} // namespace

KifuMistakeDrillController::KifuMistakeDrillController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.analysisModel && m_deps.studyUi);
    if (m_deps.activity) {
        connect(m_deps.activity, &AppActivityState::changed,
                this, &KifuMistakeDrillController::syncAllowedState);
    }
    syncAllowedState();
}

bool KifuMistakeDrillController::isDrillableRow(const KifuAnalysisRow& row)
{
    return MistakeQuestions::isUsable(row);
}

QList<int> KifuMistakeDrillController::collectRows(const KifuAnalysisListModel& model,
                                                   const KifuAnalysisFilter& filter,
                                                   bool onlySevere)
{
    QList<int> rows;
    for (int i = 0; i < model.rowCount(); ++i) {
        const KifuAnalysisRow* item = model.row(i);
        if (!item || !isDrillableRow(*item) || !filter.accepts(*item)) continue;
        if (onlySevere) {
            const auto q = item->moveQuality();
            if (q != KifuAnalysisRow::MoveQuality::Blunder
                && q != KifuAnalysisRow::MoveQuality::Mistake) {
                continue;
            }
        }
        rows.append(i);
    }
    return rows;
}

QList<JosekiReview::Item> KifuMistakeDrillController::buildItems(const KifuAnalysisListModel& model,
                                                                 const QList<int>& sourceRows)
{
    return MistakeQuestions::items(MistakeQuestions::fromRows(model, sourceRows));
}

bool KifuMistakeDrillController::canOpenDrill() const
{
    return !m_deps.operationPolicy || m_deps.operationPolicy->capabilities().canOpenJosekiStudy;
}

void KifuMistakeDrillController::syncAllowedState()
{
    if (m_deps.resultsPanel) {
        m_deps.resultsPanel->setDrillAllowed(canOpenDrill());
    }
}

bool KifuMistakeDrillController::startDrillForRows(const QList<int>& sourceRows, const QString& title)
{
    if (!canOpenDrill() || !m_deps.analysisModel) return false;
    const QList<JosekiReview::Item> items = buildItems(*m_deps.analysisModel, sourceRows);
    if (items.isEmpty()) return false;
    m_deps.studyUi->openPracticalDrill(items, title);
    return true;
}

void KifuMistakeDrillController::addScopeAction(QMenu* menu, const QString& text, const QString& drillTitle,
                                                const QList<int>& rows, const QString& objectName)
{
    QAction* action = menu->addAction(text);
    action->setObjectName(objectName);
    action->setEnabled(canOpenDrill() && !rows.isEmpty());
    action->setData(QVariant::fromValue(rows));
    action->setProperty(kDrillTitleProp, drillTitle);
    connect(action, &QAction::triggered, this, &KifuMistakeDrillController::onScopeActionTriggered);
}

void KifuMistakeDrillController::openDrillMenu()
{
    if (!m_deps.analysisModel || !canOpenDrill()) return;
    const KifuAnalysisListModel& model = *m_deps.analysisModel;

    QMenu menu(m_deps.resultsPanel ? static_cast<QWidget*>(m_deps.resultsPanel) : m_deps.parentWidget);
    menu.setObjectName(QStringLiteral("analysisMistakeDrillMenu"));

    if (m_deps.resultsPanel && !m_deps.resultsPanel->filter().isAll()) {
        const QList<int> filtered = collectRows(model, m_deps.resultsPanel->filter());
        addScopeAction(&menu,
                       tr("現在の絞り込み対象を復習（%1 問）").arg(filtered.size()),
                       tr("絞り込み対象"),
                       filtered,
                       QStringLiteral("drillFilteredRows"));
        menu.addSeparator();
    }

    KifuAnalysisFilter judgedFilter;
    judgedFilter.moves = KifuAnalysisFilter::Moves::Judged;
    const QList<int> severeRows = collectRows(model, judgedFilter, /*onlySevere=*/true);
    const QList<int> allJudged = collectRows(model, judgedFilter);

    KifuAnalysisFilter blackJudged = judgedFilter;
    blackJudged.side = KifuAnalysisFilter::Side::Black;
    const QList<int> blackRows = collectRows(model, blackJudged);

    KifuAnalysisFilter whiteJudged = judgedFilter;
    whiteJudged.side = KifuAnalysisFilter::Side::White;
    const QList<int> whiteRows = collectRows(model, whiteJudged);

    KifuAnalysisFilter notBestFilter;
    notBestFilter.moves = KifuAnalysisFilter::Moves::NotBest;
    const QList<int> notBestRows = collectRows(model, notBestFilter);

    addScopeAction(&menu,
                   tr("悪手・疑問手を復習（%1 問）").arg(severeRows.size()),
                   tr("悪手・疑問手"),
                   severeRows,
                   QStringLiteral("drillSevereRows"));
    addScopeAction(&menu,
                   tr("すべての判定手（悪手・疑問手・緩手）を復習（%1 問）").arg(allJudged.size()),
                   tr("すべての判定手"),
                   allJudged,
                   QStringLiteral("drillAllJudgedRows"));
    addScopeAction(&menu,
                   tr("▲先手の判定手を復習（%1 問）").arg(blackRows.size()),
                   tr("▲先手の判定手"),
                   blackRows,
                   QStringLiteral("drillBlackJudgedRows"));
    addScopeAction(&menu,
                   tr("△後手の判定手を復習（%1 問）").arg(whiteRows.size()),
                   tr("△後手の判定手"),
                   whiteRows,
                   QStringLiteral("drillWhiteJudgedRows"));
    menu.addSeparator();
    addScopeAction(&menu,
                   tr("最善手と違うすべての手を復習（%1 問）").arg(notBestRows.size()),
                   tr("最善手と違う手"),
                   notBestRows,
                   QStringLiteral("drillNotBestRows"));

    if (m_deps.review) {
        menu.addSeparator();
        m_deps.review->addMenuItems(&menu, severeRows);
    }

    if (m_deps.resultsPanel && m_deps.resultsPanel->drillButton()) {
        QPushButton* btn = m_deps.resultsPanel->drillButton();
        menu.exec(btn->mapToGlobal(QPoint(0, btn->height())));
    } else {
        menu.exec(QCursor::pos());
    }
}

void KifuMistakeDrillController::onAnalysisRowContextMenu(int sourceRow, QMenu* menu)
{
    if (!m_deps.analysisModel || !menu) return;
    const KifuAnalysisListModel& model = *m_deps.analysisModel;
    const KifuAnalysisRow* row = model.row(sourceRow);
    if (!row) return;

    menu->addSeparator();
    const QList<int> single = isDrillableRow(*row) ? QList<int>{sourceRow} : QList<int>{};
    addScopeAction(menu,
                   tr("この手をドリルで解き直す"),
                   tr("%1手目の解き直し").arg(row->ply),
                   single,
                   QStringLiteral("drillSingleRow"));

    KifuAnalysisFilter judgedFilter;
    judgedFilter.moves = KifuAnalysisFilter::Moves::Judged;
    QList<int> batchRows = collectRows(model, judgedFilter);
    QString batchLabel = tr("判定手（悪手・疑問手・緩手）をまとめて復習（%1 問）").arg(batchRows.size());
    QString batchTitle = tr("すべての判定手");
    if (batchRows.isEmpty()) {
        KifuAnalysisFilter notBest;
        notBest.moves = KifuAnalysisFilter::Moves::NotBest;
        batchRows = collectRows(model, notBest);
        batchLabel = tr("最善手と違う手をまとめて復習（%1 問）").arg(batchRows.size());
        batchTitle = tr("最善手と違う手");
    }
    addScopeAction(menu, batchLabel, batchTitle, batchRows, QStringLiteral("drillBatchFromMenu"));
    if (m_deps.review) m_deps.review->addRowItem(menu, sourceRow);
}

void KifuMistakeDrillController::onScopeActionTriggered()
{
    const auto* action = qobject_cast<const QAction*>(sender());
    if (!action) return;
    const QList<int> rows = action->data().value<QList<int>>();
    const QString title = action->property(kDrillTitleProp).toString();
    startDrillForRows(rows, title);
}
