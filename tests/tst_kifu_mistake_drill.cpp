/// @file tst_kifu_mistake_drill.cpp
/// @brief 棋譜解析結果からの実戦やり直しドリル（抽出・値コピー・反撃手順・再出題・UI連動）の単体テスト

#include <QtTest>

#include "analysisresultspanel.h"
#include "appactivitystate.h"
#include "applicationfonts.h"
#include "josekistudycoordinator.h"
#include "josekistudydialog.h"
#include "josekistudyprogressrepository.h"
#include "josekistudyuicontroller.h"
#include "kifuanalysisfilter.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "kifumistakedrillcontroller.h"
#include "operationpolicy.h"
#include "pvtext.h"
#include "settingscommon.h"
#include "shogiposition.h"
#include "usimove.h"
#include "usiscore.h"

#include <QAction>
#include <QMenu>
#include <QPushButton>
#include <QTemporaryDir>

namespace {

Position applyMoveOrFail(const Position& before, const QString& usi)
{
    Position next = before;
    const auto mv = UsiMove::parse(usi);
    Q_ASSERT(mv.has_value());
    const bool ok = next.apply(*mv);
    Q_ASSERT(ok);
    return next;
}

void populateSampleAnalysisModel(KifuAnalysisListModel& model)
{
    model.clear();

    const Position pos0 = Position::hirate();
    const Position pos1 = applyMoveOrFail(pos0, QStringLiteral("7g7f"));
    const Position pos2 = applyMoveOrFail(pos1, QStringLiteral("1c1d"));
    const Position pos3 = applyMoveOrFail(pos2, QStringLiteral("9g9f"));
    const Position pos4 = applyMoveOrFail(pos3, QStringLiteral("9c9d"));

    // 0手目（開始局面）
    KifuAnalysisRow r0;
    r0.ply = 0;
    r0.sfen = pos0.toSfen();
    r0.evaluation = UsiScore::cp(30);
    r0.pv = PvText::play(r0.sfen, QStringList{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")});
    model.appendRow(r0);

    // 1手目（先手: 最善手一致 7g7f → 出題対象外）
    KifuAnalysisRow r1;
    r1.ply = 1;
    r1.move = QStringLiteral("▲７六歩");
    r1.lastUsiMove = QStringLiteral("7g7f");
    r1.beforeSfen = pos0.toSfen();
    r1.sfen = pos1.toSfen();
    r1.candidateUsi = QStringLiteral("7g7f");
    r1.candidateSfen = pos0.toSfen();
    r1.previousEvaluation = UsiScore::cp(30);
    r1.evaluation = UsiScore::cp(35);
    r1.evaluationDifference = 5;
    r1.pv = PvText::play(r1.sfen, QStringList{QStringLiteral("3c3d"), QStringLiteral("2g2f")});
    model.appendRow(r1);

    // 2手目（後手: 悪手 1c1d、最善は 3c3d、損失 600 点、反撃手順あり）
    KifuAnalysisRow r2;
    r2.ply = 2;
    r2.move = QStringLiteral("△１四歩");
    r2.lastUsiMove = QStringLiteral("1c1d");
    r2.beforeSfen = pos1.toSfen();
    r2.sfen = pos2.toSfen();
    r2.candidateUsi = QStringLiteral("3c3d");
    r2.candidateSfen = pos1.toSfen();
    r2.previousEvaluation = UsiScore::cp(35);
    r2.evaluation = UsiScore::cp(635);
    r2.evaluationDifference = 600;
    r2.pv = PvText::play(r2.sfen, QStringList{QStringLiteral("2g2f"), QStringLiteral("8c8d"), QStringLiteral("2f2e")});
    model.appendRow(r2);

    // 3手目（先手: 緩手 9g9f、最善は 2g2f、損失 200 点）
    KifuAnalysisRow r3;
    r3.ply = 3;
    r3.move = QStringLiteral("▲９六歩");
    r3.lastUsiMove = QStringLiteral("9g9f");
    r3.beforeSfen = pos2.toSfen();
    r3.sfen = pos3.toSfen();
    r3.candidateUsi = QStringLiteral("2g2f");
    r3.candidateSfen = pos2.toSfen();
    r3.previousEvaluation = UsiScore::cp(635);
    r3.evaluation = UsiScore::cp(435);
    r3.evaluationDifference = -200;
    r3.pv = PvText::play(r3.sfen, QStringList{QStringLiteral("3c3d"), QStringLiteral("7i6h")});
    model.appendRow(r3);

    // 4手目（後手: 詰み逃し → 悪手判定、最善は 8c8d）
    KifuAnalysisRow r4;
    r4.ply = 4;
    r4.move = QStringLiteral("△９四歩");
    r4.lastUsiMove = QStringLiteral("9c9d");
    r4.beforeSfen = pos3.toSfen();
    r4.sfen = pos4.toSfen();
    r4.candidateUsi = QStringLiteral("8c8d");
    r4.candidateSfen = pos3.toSfen();
    r4.previousEvaluation = UsiScore::mate(-3);
    r4.evaluation = UsiScore::cp(120);
    r4.pv = PvText::play(r4.sfen, QStringList{QStringLiteral("2g2f")});
    model.appendRow(r4);
}

} // namespace

class TestKifuMistakeDrill : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(SettingsCommon::resetAllSettings());
        ApplicationFonts::initialize();
    }

    void collectRowsAndValueCopySafety()
    {
        KifuAnalysisListModel model;
        populateSampleAnalysisModel(model);

        QVERIFY(!KifuMistakeDrillController::isDrillableRow(*model.row(0)));
        QVERIFY(!KifuMistakeDrillController::isDrillableRow(*model.row(1)));
        QVERIFY(KifuMistakeDrillController::isDrillableRow(*model.row(2)));
        QVERIFY(KifuMistakeDrillController::isDrillableRow(*model.row(3)));
        QVERIFY(KifuMistakeDrillController::isDrillableRow(*model.row(4)));

        // 全判定手（悪手・疑問手・緩手）
        KifuAnalysisFilter judgedFilter;
        judgedFilter.moves = KifuAnalysisFilter::Moves::Judged;
        QCOMPARE(KifuMistakeDrillController::collectRows(model, judgedFilter, false), (QList<int>{2, 3, 4}));

        // 悪手・疑問手のみ（緩手の row 3 を除外）
        QCOMPARE(KifuMistakeDrillController::collectRows(model, judgedFilter, true), (QList<int>{2, 4}));

        // 手番別絞り込み
        KifuAnalysisFilter blackFilter = judgedFilter;
        blackFilter.side = KifuAnalysisFilter::Side::Black;
        QCOMPARE(KifuMistakeDrillController::collectRows(model, blackFilter, false), (QList<int>{3}));

        KifuAnalysisFilter whiteFilter = judgedFilter;
        whiteFilter.side = KifuAnalysisFilter::Side::White;
        QCOMPARE(KifuMistakeDrillController::collectRows(model, whiteFilter, false), (QList<int>{2, 4}));

        const QList<JosekiReview::Item> items = KifuMistakeDrillController::buildItems(model, {2, 3, 4});
        QCOMPARE(items.size(), 3);

        // 値コピーされているため、元の解析結果モデルを消去しても出題データは完全に自立して動作する
        model.clear();
        QCOMPARE(model.rowCount(), 0);

        const JosekiStudySource& first = *items.at(0).lesson;
        QCOMPARE(first.learnerSide(), Turn::White);
        QCOMPARE(first.precedingMoveUsi(), QStringLiteral("7g7f"));
        // 目標文に正解手（3c3d / ３四歩）のネタバレを含めない
        QVERIFY(!first.goalText().contains(QStringLiteral("3c3d")));
        QVERIFY(!first.goalText().contains(QStringLiteral("３四")));

        const auto node = first.positionNode(SfenUtils::normalizeSfenKey(first.startSfen()));
        QVERIFY(node.has_value());
        QCOMPARE(node->acceptedMoves.size(), 1);
        QCOMPARE(node->acceptedMoves.first().move, QStringLiteral("3c3d"));
        QCOMPARE(node->commonMistakes.size(), 1);
        QCOMPARE(node->commonMistakes.first().move, QStringLiteral("1c1d"));
        QCOMPARE(node->commonMistakes.first().refutationPv,
                 (QStringList{QStringLiteral("2g2f"), QStringLiteral("8c8d"), QStringLiteral("2f2e")}));
    }

    void practicalDrillCoordinatorRefutationRequeueAndProgressIsolation()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        JosekiStudyProgressRepository progressRepo(tempDir.path());
        QVERIFY(progressRepo.open());

        KifuAnalysisListModel model;
        populateSampleAnalysisModel(model);
        const QList<JosekiReview::Item> items = KifuMistakeDrillController::buildItems(model, {2, 3});
        QCOMPARE(items.size(), 2);

        JosekiStudyCoordinator coordinator;
        coordinator.startPracticalDrill(items);
        QCOMPARE(coordinator.origin(), JosekiStudyCoordinator::Origin::PracticalDrill);
        QVERIFY(coordinator.review() != nullptr);
        QCOMPARE(coordinator.review()->total(), 2);
        QCOMPARE(coordinator.review()->remaining(), 2);

        // 1問目（2手目・後手番）で実戦の悪手 1c1d を指すと CommonMistake になり、反撃手順を盤上で再生できる
        const auto blunderMove = UsiMove::parse(QStringLiteral("1c1d"));
        QVERIFY(blunderMove.has_value());
        QVERIFY(!coordinator.submitMove(*blunderMove));
        QCOMPARE(coordinator.session()->currentFeedback().outcome,
                 JosekiStudySession::MoveOutcome::CommonMistake);
        QVERIFY(coordinator.refutation().hasLine());

        coordinator.playRefutation();
        QVERIFY(coordinator.refutation().isActive());
        coordinator.refutationForward();
        coordinator.leaveRefutation();
        QVERIFY(!coordinator.refutation().isActive());

        // 続いて最善手 3c3d を指すと正解になるが、初手で間違えたため末尾に再出題が積まれる（remaining: 2 のまま）
        const auto bestMove1 = UsiMove::parse(QStringLiteral("3c3d"));
        QVERIFY(bestMove1.has_value());
        QVERIFY(coordinator.submitMove(*bestMove1));
        QVERIFY(coordinator.session()->isCompleted());
        QCOMPARE(coordinator.review()->firstTryCorrect(), 0);
        QCOMPARE(coordinator.review()->remaining(), 2);

        // 2問目（3手目・先手番）を一発正解
        coordinator.goToNextQuestion();
        const auto bestMove2 = UsiMove::parse(QStringLiteral("2g2f"));
        QVERIFY(bestMove2.has_value());
        QVERIFY(coordinator.submitMove(*bestMove2));
        QCOMPARE(coordinator.review()->firstTryCorrect(), 1);
        QCOMPARE(coordinator.review()->remaining(), 1);

        // 3問目（再出題された1問目）を一発正解して全問完了
        coordinator.goToNextQuestion();
        QVERIFY(coordinator.submitMove(*bestMove1));
        QVERIFY(coordinator.review()->isFinished());

        // 定跡学習の進捗 DB（joseki_study.sqlite）には一切書き込まれていないこと
        QVERIFY(progressRepo.courseLessonProgress(QStringLiteral("practical:kifu_analysis")).isEmpty());
        QVERIFY(progressRepo.coursePositionMastery(QStringLiteral("practical:kifu_analysis")).isEmpty());

        // ダイアログ表示もエラーなく構成できること
        JosekiStudyDialog dialog;
        dialog.setPracticalDrill(items, QStringLiteral("実戦やり直しドリル（悪手・疑問手）"));
        QVERIFY(!dialog.windowTitle().isEmpty());
    }

    void panelButtonStateAndRowContextMenu()
    {
        KifuAnalysisListModel model;
        AnalysisResultsPanel panel;
        panel.setModel(&model);
        QVERIFY(!panel.drillButton()->isEnabled());

        AppActivityState activity;
        OperationPolicy policy(OperationPolicy::Deps{&activity});

        JosekiStudyUiController::Deps studyDeps;
        studyDeps.parentWidget = &panel;
        studyDeps.operationPolicy = &policy;
        JosekiStudyUiController studyUi(studyDeps);

        KifuMistakeDrillController::Deps drillDeps;
        drillDeps.parentWidget = &panel;
        drillDeps.analysisModel = &model;
        drillDeps.resultsPanel = &panel;
        drillDeps.studyUi = &studyUi;
        drillDeps.operationPolicy = &policy;
        drillDeps.activity = &activity;
        KifuMistakeDrillController controller(drillDeps);

        populateSampleAnalysisModel(model);
        QVERIFY(panel.drillButton()->isEnabled());

        // 解析実行中は無効、解析完了で再び有効
        panel.beginAnalysis(5, QStringLiteral("TestEngine"));
        QVERIFY(!panel.drillButton()->isEnabled());
        panel.finishAnalysis(true);
        QVERIFY(panel.drillButton()->isEnabled());

        // 対局中などの動作状態ではドリル起動を禁止
        {
            const ActivityLease gameLease = activity.begin(AppActivityState::Activity::DuringGame, this);
            QVERIFY(!panel.drillButton()->isEnabled());
        }
        QVERIFY(panel.drillButton()->isEnabled());

        // 悪手行（row 2）の右クリックメニューでは単発ドリル・一括ドリルとも有効になる
        QMenu blunderMenu;
        controller.onAnalysisRowContextMenu(2, &blunderMenu);
        auto* blunderSingle = blunderMenu.findChild<QAction*>(QStringLiteral("drillSingleRow"));
        auto* blunderBatch = blunderMenu.findChild<QAction*>(QStringLiteral("drillBatchFromMenu"));
        QVERIFY(blunderSingle != nullptr && blunderSingle->isEnabled());
        QVERIFY(blunderBatch != nullptr && blunderBatch->isEnabled());

        // 最善手一致行（row 1）の右クリックメニューでは単発ドリルは無効になり、一括ドリルのみ有効になる
        QMenu bestMenu;
        controller.onAnalysisRowContextMenu(1, &bestMenu);
        auto* bestSingle = bestMenu.findChild<QAction*>(QStringLiteral("drillSingleRow"));
        auto* bestBatch = bestMenu.findChild<QAction*>(QStringLiteral("drillBatchFromMenu"));
        QVERIFY(bestSingle != nullptr && !bestSingle->isEnabled());
        QVERIFY(bestBatch != nullptr && bestBatch->isEnabled());
    }
};

QTEST_MAIN(TestKifuMistakeDrill)
#include "tst_kifu_mistake_drill.moc"
