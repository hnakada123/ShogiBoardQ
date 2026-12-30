/// @file mistakereviewcontroller.cpp
/// @brief 過去の悪手の復習帳の操作の実装

#include "mistakereviewcontroller.h"

#include "analysissettings.h"
#include "appcapabilities.h"
#include "gamesettings.h"
#include "josekistudyuicontroller.h"
#include "kifuanalysisfilter.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysissession.h"
#include "kifudocument.h"
#include "kifumistakedrillcontroller.h"
#include "mistakequestions.h"
#include "mistakereviewdialog.h"
#include "notificationpresenter.h"
#include "operationpolicy.h"
#include "playersetupwidget.h"

#include <QAction>
#include <QMenu>
#include <QStatusBar>

MistakeReviewController::MistakeReviewController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
    , m_deck(deps.dataDirectory)
{
    Q_ASSERT(m_deps.document && m_deps.analysisModel && m_deps.analysis && m_deps.studyUi);
    connect(m_deps.analysis, &KifuAnalysisSession::finished, this, &MistakeReviewController::onAnalysisFinished);
}

MistakeReviewController::~MistakeReviewController() = default;

QStringList MistakeReviewController::ownNames()
{
    QStringList names{PlayerSetupWidget::ownName().trimmed()};
    const QStringList saved = GameSettings::kifuLibraryPlayerNames().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString& name : saved) names.append(name.trimmed());
    names.removeAll(QString());
    names.removeDuplicates();
    return names;
}

QList<int> MistakeReviewController::rowsOf(const QList<int>& rows, Turn side) const
{
    QList<int> result;
    for (const int row : rows) {
        const KifuAnalysisRow* item = m_deps.analysisModel->row(row);
        if (item && item->mover() == side) result.append(row);
    }
    return result;
}

void MistakeReviewController::onAnalysisFinished(bool completed)
{
    if (!completed || !AnalysisSettings::mistakeReviewAutoAdd()) return;
    KifuAnalysisFilter judged;
    judged.moves = KifuAnalysisFilter::Moves::Judged;
    const QList<int> severe =
        KifuMistakeDrillController::collectRows(*m_deps.analysisModel, judged, /*onlySevere=*/true);
    const QStringList names = ownNames();
    QList<int> rows;
    for (const Turn side : {Turn::Black, Turn::White}) {
        const QString player = m_deps.document->headerPlayerName(side).trimmed();
        if (!player.isEmpty() && names.contains(player, Qt::CaseInsensitive)) rows += rowsOf(severe, side);
    }
    if (!rows.isEmpty()) addRows(rows);
}

int MistakeReviewController::addRows(const QList<int>& rows)
{
    QList<MistakeQuestion> questions = MistakeQuestions::fromRows(*m_deps.analysisModel, rows);
    if (questions.isEmpty()) return 0;
    for (MistakeQuestion& question : questions) {
        question.blackName = m_deps.document->headerPlayerName(Turn::Black);
        question.whiteName = m_deps.document->headerPlayerName(Turn::White);
    }
    const int added = m_deck.add(questions);
    if (added < 0) {
        NotificationPresenter::warning(m_deps.parentWidget, tr("過去の悪手の復習"),
                                       tr("復習帳に書き込めませんでした。\n%1").arg(m_deck.error()));
    } else if (m_deps.statusBar) {
        m_deps.statusBar->showMessage(
            added > 0 ? tr("悪手・疑問手を復習帳に %1問入れました（「対局」→「過去の悪手の復習…」で解き直せます）").arg(added)
                      : tr("選んだ手はすでに復習帳にあります"), 8000);
    }
    if (m_dialog) m_dialog->reload();
    return added;
}

void MistakeReviewController::addAction(QMenu* menu, const QString& text, const QList<int>& rows,
                                        const QString& objectName)
{
    QAction* action = menu->addAction(text);
    action->setObjectName(objectName);
    action->setEnabled(!rows.isEmpty());
    action->setData(QVariant::fromValue(rows));
    connect(action, &QAction::triggered, this, &MistakeReviewController::onAddTriggered);
}

void MistakeReviewController::addMenuItems(QMenu* menu, const QList<int>& severeRows)
{
    const QList<int> black = rowsOf(severeRows, Turn::Black);
    const QList<int> white = rowsOf(severeRows, Turn::White);
    addAction(menu, tr("▲先手の悪手・疑問手を復習帳に入れる（%1 問）").arg(black.size()), black,
              QStringLiteral("mistakeReviewAddBlack"));
    addAction(menu, tr("△後手の悪手・疑問手を復習帳に入れる（%1 問）").arg(white.size()), white,
              QStringLiteral("mistakeReviewAddWhite"));
    QAction* open = menu->addAction(tr("過去の悪手の復習…"));
    open->setObjectName(QStringLiteral("mistakeReviewOpen"));
    connect(open, &QAction::triggered, this, &MistakeReviewController::openReview);
}

void MistakeReviewController::addRowItem(QMenu* menu, int row)
{
    const KifuAnalysisRow* item = m_deps.analysisModel->row(row);
    if (!item) return;
    addAction(menu, tr("この手を復習帳に入れる"), MistakeQuestions::isUsable(*item) ? QList<int>{row} : QList<int>{},
              QStringLiteral("mistakeReviewAddRow"));
}

void MistakeReviewController::onAddTriggered()
{
    if (const auto* action = qobject_cast<const QAction*>(sender())) addRows(action->data().value<QList<int>>());
}

void MistakeReviewController::openReview()
{
    if (m_deps.operationPolicy && !m_deps.operationPolicy->capabilities().canOpenJosekiStudy) return;
    if (m_dialog) return;
    MistakeReviewDialog dialog(&m_deck, ownNames(), m_deps.parentWidget);
    m_dialog = &dialog;
    connect(&dialog, &MistakeReviewDialog::drillRequested, this, &MistakeReviewController::onDrillRequested);
    dialog.exec();
}

void MistakeReviewController::onDrillRequested(const QList<MistakeQuestion>& questions)
{
    const bool handedOver = m_deps.studyUi->openPracticalDrill(
        MistakeQuestions::items(questions, QString::fromLatin1(MistakeDeck::kCourseId)), tr("過去の悪手"),
        m_deck.progress());
    if (!m_dialog) return;
    if (handedOver) m_dialog->accept();
    else m_dialog->reload();
}
