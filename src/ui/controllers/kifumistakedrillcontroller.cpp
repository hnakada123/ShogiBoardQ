/// @file kifumistakedrillcontroller.cpp
/// @brief 棋譜解析結果から悪手・疑問手・詰み逃し局面を抽出し、実戦やり直しドリルとして出題する実装

#include "kifumistakedrillcontroller.h"

#include "analysisresultspanel.h"
#include "appactivitystate.h"
#include "appcapabilities.h"
#include "josekistudyuicontroller.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "operationpolicy.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QAction>
#include <QCoreApplication>
#include <QCursor>
#include <QMenu>
#include <QPushButton>
#include <utility>

namespace {

inline constexpr char kDrillCourseId[] = "practical:kifu_analysis";
inline constexpr char kOkNoteKey[] = "ok";
inline constexpr char kNgNoteKey[] = "ng";
inline constexpr char kDrillTitleProp[] = "drillTitle";

JosekiArrowAnnotation makeMoveArrow(const UsiMove& mv, JosekiAnnotationStyle style)
{
    JosekiArrowAnnotation arrow;
    arrow.to = mv.to;
    arrow.style = style;
    if (mv.isDrop()) {
        arrow.dropPiece = mv.drop;
    } else {
        arrow.from = mv.from;
    }
    return arrow;
}

/// 1 局面分の解析結果データを値コピーで保持するドリル教材ソース
class PracticalMistakeStudySource final : public JosekiStudySource
{
public:
    struct Data {
        QString courseTitle;
        QString lessonTitle;
        QString goalText;
        Turn learnerSide = Turn::Black;
        QString startSfen;
        QString normalizedKey;
        QString precedingMoveUsi;
        JosekiPositionNode node;
        QString okNote;
        QString ngNote;
    };

    explicit PracticalMistakeStudySource(Data data)
        : m_data(std::move(data))
    {
    }

    QString courseId() const override { return QString::fromLatin1(kDrillCourseId); }
    QString lessonId() const override { return {}; }
    QString courseTitle() const override { return m_data.courseTitle; }
    QString lessonTitle() const override { return m_data.lessonTitle; }
    QString goalText() const override { return m_data.goalText; }
    Turn learnerSide() const override { return m_data.learnerSide; }
    QString startSfen() const override { return m_data.startSfen; }
    QString precedingMoveUsi() const override { return m_data.precedingMoveUsi; }
    QStringList mainLine() const override { return {}; }
    int maxPlies() const override { return 1; }

    std::optional<JosekiPositionNode> positionNode(const QString& normalizedSfenKey) const override
    {
        if (normalizedSfenKey == m_data.normalizedKey) return m_data.node;
        return std::nullopt;
    }

    bool isGoal(const QString&) const override { return false; }

    QString translate(const QString& key) const override
    {
        if (key == QLatin1String(kOkNoteKey)) return m_data.okNote;
        if (key == QLatin1String(kNgNoteKey)) return m_data.ngNote;
        return {};
    }

private:
    Data m_data;
};

QString sideText(Turn side)
{
    return side == Turn::Black
        ? QCoreApplication::translate("KifuMistakeDrillController", "▲先手番")
        : QCoreApplication::translate("KifuMistakeDrillController", "△後手番");
}

QString buildGoalText(const KifuAnalysisRow& row, const KifuAnalysisRow::Evaluation& eval, Turn side)
{
    const QString turnLabel = sideText(side);
    if (eval.mateSwing == KifuAnalysisRow::MateSwing::MissedMate) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では詰みを逃しました。最善手を盤上で指してください。")
            .arg(row.ply)
            .arg(turnLabel);
    }
    if (eval.mateSwing == KifuAnalysisRow::MateSwing::AllowedMate) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では詰まされる局面になりました。最善手を盤上で指してください。")
            .arg(row.ply)
            .arg(turnLabel);
    }
    if (eval.moveQuality != KifuAnalysisRow::MoveQuality::None) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では%3（損失 %4）でした。最善手を盤上で指してください。")
            .arg(row.ply)
            .arg(turnLabel, KifuAnalysisListModel::qualityName(eval.moveQuality),
                 KifuAnalysisListModel::lossText(row));
    }
    return QCoreApplication::translate(
               "KifuMistakeDrillController",
               "%1手目（%2）：エンジンの最善手を盤上で指してください。")
        .arg(row.ply)
        .arg(turnLabel);
}

QString buildOkNote(const KifuAnalysisListModel& model, int rowIdx, const KifuAnalysisRow& row)
{
    const QString scoreText = KifuAnalysisListModel::evaluationText(row.previousEvaluation);
    const QString bestLine = model.bestLineText(rowIdx);
    if (!bestLine.isEmpty()) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "エンジンの最善手です（直前評価値 %1）。\n想定手順: %2")
            .arg(scoreText, bestLine);
    }
    return QCoreApplication::translate(
               "KifuMistakeDrillController",
               "エンジンの最善手です（直前評価値 %1）。")
        .arg(scoreText);
}

QString buildNgNote(const KifuAnalysisRow& row, const KifuAnalysisRow::Evaluation& eval)
{
    const QString beforeEval = KifuAnalysisListModel::evaluationText(row.previousEvaluation);
    const QString afterEval = KifuAnalysisListModel::evaluationText(row.evaluation);
    if (eval.moveQuality != KifuAnalysisRow::MoveQuality::None) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "実戦で指した手（%1・損失 %2、評価値 %3 → %4）です。")
            .arg(KifuAnalysisListModel::qualityName(eval.moveQuality),
                 KifuAnalysisListModel::lossText(row),
                 beforeEval,
                 afterEval);
    }
    return QCoreApplication::translate(
               "KifuMistakeDrillController",
               "実戦で指した手（評価値 %1 → %2）です。より良い手を探してください。")
        .arg(beforeEval, afterEval);
}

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
    return row.hasComparableCandidate() && !row.matchesCandidate();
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
    QList<JosekiReview::Item> items;
    for (int rowIdx : sourceRows) {
        const KifuAnalysisRow* row = model.row(rowIdx);
        if (!row || !isDrillableRow(*row)) continue;
        const std::optional<Position> pos = Position::fromSfen(row->beforeSfen);
        if (!pos) continue;

        const KifuAnalysisRow::Evaluation eval = row->evaluate();
        const Turn side = pos->sideToMove();
        PracticalMistakeStudySource::Data data;
        data.learnerSide = side;
        data.startSfen = pos->toSfen();
        data.normalizedKey = SfenUtils::normalizeSfenKey(data.startSfen);
        data.courseTitle = tr("%1手目（%2）").arg(row->ply).arg(sideText(side));
        data.lessonTitle = eval.moveQuality != KifuAnalysisRow::MoveQuality::None
            ? tr("実戦: %1（%2）")
                  .arg(KifuAnalysisListModel::qualityName(eval.moveQuality),
                       KifuAnalysisListModel::lossText(*row))
            : tr("実戦: 最善手不一致");
        data.goalText = buildGoalText(*row, eval, side);
        data.okNote = buildOkNote(model, rowIdx, *row);
        data.ngNote = buildNgNote(*row, eval);

        const int prevIdx = model.bestLineRow(rowIdx);
        if (const KifuAnalysisRow* prev = model.row(prevIdx)) {
            data.precedingMoveUsi = prev->lastUsiMove;
        }

        JosekiAcceptedMove accepted;
        accepted.move = row->candidateUsi;
        accepted.primary = true;
        accepted.noteKey = QString::fromLatin1(kOkNoteKey);
        if (const auto candMove = UsiMove::parse(row->candidateUsi)) {
            accepted.arrows.append(makeMoveArrow(*candMove, JosekiAnnotationStyle::Point));
        }
        data.node.acceptedMoves.append(std::move(accepted));

        JosekiCommonMistake mistake;
        mistake.move = row->lastUsiMove;
        mistake.reasonKey = QString::fromLatin1(kNgNoteKey);
        mistake.refutationPv = row->pv.usiMoves().mid(0, JosekiCourseLimits::kMaxRefutationLength);
        if (const auto playedMove = UsiMove::parse(row->lastUsiMove)) {
            mistake.arrows.append(makeMoveArrow(*playedMove, JosekiAnnotationStyle::Threat));
        }
        data.node.commonMistakes.append(std::move(mistake));

        const QString preceding = data.precedingMoveUsi;
        auto source = std::make_shared<PracticalMistakeStudySource>(std::move(data));
        items.append({std::move(source), *pos, preceding});
    }
    return items;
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
}

void KifuMistakeDrillController::onScopeActionTriggered()
{
    const auto* action = qobject_cast<const QAction*>(sender());
    if (!action) return;
    const QList<int> rows = action->data().value<QList<int>>();
    const QString title = action->property(kDrillTitleProp).toString();
    startDrillForRows(rows, title);
}
