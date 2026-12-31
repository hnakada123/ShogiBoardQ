/// @file tst_kifu_mistake_drill.cpp
/// @brief 棋譜解析結果からの実戦やり直しドリル（抽出・値コピー・反撃手順・再出題・UI連動）の単体テスト

#include <QtTest>

#include "analysisresultspanel.h"
#include "analysissettings.h"
#include "appactivitystate.h"
#include "applicationfonts.h"
#include "applicationtranslations.h"
#include "appsettings.h"
#include "josekisettings.h"
#include "josekistudycoordinator.h"
#include "josekistudydialog.h"
#include "josekistudyprogressrepository.h"
#include "josekistudyuicontroller.h"
#include "kifuanalysisfilter.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "engineslots.h"
#include "gamesettings.h"
#include "kifuanalysissession.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifumistakedrillcontroller.h"
#include "mistakedeck.h"
#include "mistakequestions.h"
#include "mistakereviewcontroller.h"
#include "mistakereviewdialog.h"
#include "operationpolicy.h"
#include "pvtext.h"
#include "settingscommon.h"
#include "shogiposition.h"
#include "usimove.h"
#include "usiscore.h"

#include <QAction>
#include <QDir>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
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
    r1.pv = PvText::play(r1.sfen, QStringList{QStringLiteral("3c3d"), QStringLiteral("2g2f")});
    model.appendRow(r1);

    // 2手目（後手: 悪手 1c1d、最善は 3c3d、損失 22.8%、反撃手順あり）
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
    r2.pv = PvText::play(r2.sfen, QStringList{QStringLiteral("2g2f"), QStringLiteral("8c8d"), QStringLiteral("2f2e")});
    model.appendRow(r2);

    // 3手目（先手: 緩手 9g9f、最善は 2g2f、損失 6.9%）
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

    /// 環境変数 SHOGIBOARDQ_GUIDE_SHOTS_OUT 指定時のみ、公開ガイド用 4 言語スクリーンショットを撮影する
    void captureGuideScreenshotsIfRequested()
    {
        const QString outDir = qEnvironmentVariable("SHOGIBOARDQ_GUIDE_SHOTS_OUT");
        if (outDir.isEmpty()) return;

        const QString lang = qEnvironmentVariable("SHOGIBOARDQ_GUIDE_SHOTS_LANG", QStringLiteral("ja_JP"));
        AppSettings::language.set(lang);
        QLocale::setDefault(QLocale(lang));
        ApplicationTranslations translations(QStringLiteral(TRANSLATION_DIR));
        ApplicationFonts::initialize(AppSettings::uiFontFamily(), translations.language());
        AnalysisSettings::kifuAnalysisResultsFontSize.set(10);
        JosekiSettings::josekiStudyFontSize.set(10);
        JosekiSettings::josekiStudyBoardSquareSize.set(46);

        KifuAnalysisListModel model;
        const Position p0 = Position::hirate();
        const Position p1 = applyMoveOrFail(p0, QStringLiteral("7g7f"));
        const Position p2 = applyMoveOrFail(p1, QStringLiteral("3c3d"));
        const Position p3 = applyMoveOrFail(p2, QStringLiteral("2g2f"));
        const Position p4 = applyMoveOrFail(p3, QStringLiteral("8c8d"));
        const Position p5 = applyMoveOrFail(p4, QStringLiteral("2f2e"));
        const Position p6 = applyMoveOrFail(p5, QStringLiteral("4a3b"));
        const Position p7 = applyMoveOrFail(p6, QStringLiteral("9g9f"));
        const Position p8 = applyMoveOrFail(p7, QStringLiteral("3b4b"));

        auto addRow = [&](int ply, const Position& before, const Position& after, const QString& playedUsi,
                          const QString& candUsi, int prevCp, int curCp, const QStringList& pvMoves) {
            KifuAnalysisRow r;
            r.ply = ply;
            if (ply > 0) {
                r.lastUsiMove = playedUsi;
                r.beforeSfen = before.toSfen();
                r.candidateUsi = candUsi;
                r.candidateSfen = before.toSfen();
                r.previousEvaluation = UsiScore::cp(prevCp);
            }
            r.sfen = after.toSfen();
            r.evaluation = UsiScore::cp(curCp);
            r.pv = PvText::play(r.sfen, pvMoves);
            model.appendRow(r);
        };

        addRow(0, p0, p0, {}, {}, 0, 35, {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")});
        addRow(1, p0, p1, QStringLiteral("7g7f"), QStringLiteral("7g7f"), 35, 38,
               {QStringLiteral("3c3d"), QStringLiteral("2g2f"), QStringLiteral("8c8d")});
        addRow(2, p1, p2, QStringLiteral("3c3d"), QStringLiteral("3c3d"), 38, 34,
               {QStringLiteral("2g2f"), QStringLiteral("8c8d"), QStringLiteral("2f2e")});
        addRow(3, p2, p3, QStringLiteral("2g2f"), QStringLiteral("2g2f"), 34, 42,
               {QStringLiteral("8c8d"), QStringLiteral("2f2e"), QStringLiteral("8d8e")});
        addRow(4, p3, p4, QStringLiteral("8c8d"), QStringLiteral("8c8d"), 42, 40,
               {QStringLiteral("2f2e"), QStringLiteral("8d8e"), QStringLiteral("6i7h")});
        addRow(5, p4, p5, QStringLiteral("2f2e"), QStringLiteral("2f2e"), 40, 48,
               {QStringLiteral("8d8e"), QStringLiteral("6i7h"), QStringLiteral("4a3b")});
        // 6手目（後手・疑問手 4a3b、最善 8d8e、損失 13.6%）
        addRow(6, p5, p6, QStringLiteral("4a3b"), QStringLiteral("8d8e"), 48, 388,
               {QStringLiteral("8h2b+"), QStringLiteral("3a2b"), QStringLiteral("6i7h")});
        // 7手目（先手・緩手 9g9f、最善 6i7h、損失 7.4%）
        addRow(7, p6, p7, QStringLiteral("9g9f"), QStringLiteral("6i7h"), 388, 198,
               {QStringLiteral("8d8e"), QStringLiteral("6i7h"), QStringLiteral("3b4b")});
        // 8手目（後手・悪手 3b4b、最善 8d8e、損失 23.0%、角交換からの反撃手順付き）
        addRow(8, p7, p8, QStringLiteral("3b4b"), QStringLiteral("8d8e"), 198, 878,
               {QStringLiteral("8h2b+"), QStringLiteral("3a2b"), QStringLiteral("2e2d"), QStringLiteral("2c2d"),
                QStringLiteral("2h2d")});

        QVERIFY(QDir().mkpath(outDir));
        const auto grabTo = [&](QWidget* w, const QString& fileName) {
            QApplication::processEvents();
            QTest::qWait(80);
            QVERIFY(w->grab().save(QDir(outDir).filePath(fileName)));
        };

        // 1. 棋譜解析結果パネル（「復習ドリル…」ボタンと悪手行選択）
        {
            AnalysisResultsPanel panel;
            panel.setModel(&model);
            panel.beginAnalysis(8, QStringLiteral("Shidare 1.0.9"));
            panel.finishAnalysis(true);
            panel.resize(1160, 560);
            panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&panel));
            panel.selectRow(8);
            panel.view()->scrollToBottom();
            grabTo(&panel, QStringLiteral("analysis-drill-panel.png"));
            panel.hide();
        }

        // 2. 実戦やり直しドリル画面（実戦の悪手を指して損失解説と「反撃手順を盤で見る」が出た状態）
        {
            const QList<JosekiReview::Item> items = KifuMistakeDrillController::buildItems(model, {8, 6, 7});
            QVERIFY(!items.isEmpty());
            JosekiStudyDialog::MainWindowHandoff handoff;
            handoff.playFromPosition = [](const QString&, Turn) { return false; };
            handoff.considerPosition = [](const QString&) { return false; };

            JosekiStudyDialog dialog;
            dialog.setMainWindowHandoff(handoff);
            dialog.setPracticalDrill(items, QCoreApplication::translate("KifuMistakeDrillController", "悪手・疑問手"));
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            dialog.resize(1120, 760);

            auto* coord = dialog.findChild<JosekiStudyCoordinator*>();
            QVERIFY(coord != nullptr);
            coord->submitMove(*UsiMove::parse(QStringLiteral("3b4b")));
            grabTo(&dialog, QStringLiteral("drill-refutation.png"));
            dialog.reject();
        }
    }

    // 復習帳は、値だけを保存して読み戻し、同じ局面は1問にまとめる
    void deckKeepsOneQuestionPerPosition()
    {
        QTemporaryDir dir;
        KifuAnalysisListModel model;
        populateSampleAnalysisModel(model);
        QList<MistakeQuestion> questions = MistakeQuestions::fromRows(model, {0, 1, 2, 4});
        QCOMPARE(questions.size(), 2); // 開始局面と最善手は問題にならない
        QCOMPARE(questions.at(0).quality, MistakeQuestion::Quality::Blunder);
        QCOMPARE(questions.at(0).precedingMove, QStringLiteral("7g7f"));
        QCOMPARE(questions.at(0).bestLine, (QStringList{QStringLiteral("3c3d"), QStringLiteral("2g2f")}));
        QCOMPARE(questions.at(1).swing, MistakeQuestion::Swing::MissedMate);
        questions[0].blackName = QStringLiteral("先手太郎");

        {
            MistakeDeck deck(dir.path());
            QCOMPARE(deck.add(questions), 2);
            QCOMPARE(deck.add(questions), 0);
        }
        MistakeDeck deck(dir.path());
        QCOMPARE(deck.count(), 2);
        const QList<MistakeDeck::Entry> entries = deck.entries();
        const auto blunder = std::find_if(entries.cbegin(), entries.cend(), [](const MistakeDeck::Entry& entry) {
            return entry.question.ply == 2;
        });
        QVERIFY(blunder != entries.cend());
        QVERIFY(blunder->due);
        const MistakeQuestion& saved = blunder->question;
        QCOMPARE(saved.sfen, questions.at(0).sfen);
        QCOMPARE(saved.bestMove, QStringLiteral("3c3d"));
        QCOMPARE(saved.bestLine, questions.at(0).bestLine);
        QCOMPARE(saved.playedLine, questions.at(0).playedLine);
        QCOMPARE(saved.blackName, QStringLiteral("先手太郎"));
        QCOMPARE(saved.after, UsiScore::cp(635));
        QCOMPARE(saved.loss, questions.at(0).loss);
        const auto missed = std::find_if(entries.cbegin(), entries.cend(), [](const MistakeDeck::Entry& entry) {
            return entry.question.ply == 4;
        });
        QCOMPARE(missed->question.before, UsiScore::mate(-3));

        QVERIFY(deck.remove({blunder->key}));
        QCOMPARE(deck.count(), 1);
    }

    // 解いた問題は、間隔をあけてまた今日の問題になる。今日の問題は、復習の日が来た問題・まだ解いていない問題の順
    void deckOrdersByReviewDate()
    {
        QTemporaryDir dir;
        KifuAnalysisListModel model;
        populateSampleAnalysisModel(model);
        MistakeDeck deck(dir.path());
        QCOMPARE(deck.add(MistakeQuestions::fromRows(model, {2, 3, 4})), 3);
        const auto keyOf = [&deck](int ply) {
            const QList<MistakeDeck::Entry> entries = deck.entries();
            for (const MistakeDeck::Entry& entry : entries)
                if (entry.question.ply == ply) return entry.key;
            return QString();
        };
        const QString course = QString::fromLatin1(MistakeDeck::kCourseId);
        QDateTime now = QDateTime::currentDateTimeUtc();
        deck.progress()->setClockForTesting([&now]() { return now; });
        QVERIFY(deck.progress()->recordPositionAttempt(course, keyOf(3), true));
        QList<MistakeDeck::Entry> entries = deck.entries();
        QCOMPARE(entries.constLast().question.ply, 3);
        QVERIFY(!entries.constLast().due);
        QVERIFY(entries.at(0).due && entries.at(1).due);

        now = now.addDays(2);
        entries = deck.entries();
        QCOMPARE(entries.constFirst().question.ply, 3);
        QVERIFY(entries.constFirst().due);
        QCOMPARE(entries.constFirst().attempts, 1);
    }

    // 問題を消すと、解いた記録も消える。同じ局面をもう一度入れたら、まだ解いていない問題から始まる
    void removingQuestionForgetsItsRecord()
    {
        QTemporaryDir dir;
        KifuAnalysisListModel model;
        populateSampleAnalysisModel(model);
        MistakeDeck deck(dir.path());
        const QList<MistakeQuestion> questions = MistakeQuestions::fromRows(model, {2, 4});
        QCOMPARE(deck.add(questions), 2);
        const QString course = QString::fromLatin1(MistakeDeck::kCourseId);
        const QList<MistakeDeck::Entry> before = deck.entries();
        for (const MistakeDeck::Entry& entry : before) {
            QVERIFY(deck.progress()->recordPositionAttempt(course, entry.key, true));
        }
        const QString removed = before.constFirst().key;
        QVERIFY(deck.remove({removed}));
        QCOMPARE(deck.count(), 1);
        QCOMPARE(deck.progress()->coursePositionMastery(course).keys(), QStringList{before.constLast().key});

        QCOMPARE(deck.add(questions), 1);
        const QList<MistakeDeck::Entry> after = deck.entries();
        for (const MistakeDeck::Entry& entry : after) {
            QCOMPARE(entry.attempts, entry.key == removed ? 0 : 1);
            QCOMPARE(entry.due, entry.key == removed);
        }
    }

    // 定跡学習の「すべての進捗をリセット」では、復習帳の解いた記録は消えない
    void resettingJosekiProgressKeepsRecords()
    {
        QTemporaryDir dir;
        KifuAnalysisListModel model;
        populateSampleAnalysisModel(model);
        MistakeDeck deck(dir.path());
        QCOMPARE(deck.add(MistakeQuestions::fromRows(model, {2})), 1);
        const QString key = deck.entries().constFirst().key;
        QVERIFY(deck.progress()->recordPositionAttempt(QString::fromLatin1(MistakeDeck::kCourseId), key, true));

        JosekiStudyProgressRepository joseki(dir.path());   // 定跡学習の画面が開くもの（同じファイル）
        QVERIFY(joseki.recordPositionAttempt(QStringLiteral("course"), key, true));
        QVERIFY(joseki.resetAllProgress());
        QVERIFY(joseki.coursePositionMastery(QStringLiteral("course")).isEmpty());
        QCOMPARE(deck.entries().constFirst().attempts, 1);
        QVERIFY(!deck.entries().constFirst().due);
    }

    // 上限を超えて古い問題が消えるときも、解いた記録を残さない
    void trimmingForgetsTheRecords()
    {
        QTemporaryDir dir;
        MistakeDeck deck(dir.path());
        const QString course = QString::fromLatin1(MistakeDeck::kCourseId);
        const auto question = [](int number) {
            MistakeQuestion q;
            // 局面のキーが違えばよい（1から順に、空きマスの並びで番号を表す）
            QString ranks;
            for (int bit = 0; bit < 9; ++bit) {
                ranks += (number >> bit) & 1 ? QStringLiteral("P8") : QStringLiteral("9");
                if (bit < 8) ranks += QLatin1Char('/');
            }
            q.sfen = ranks + (number >> 9 ? QStringLiteral(" w - 1") : QStringLiteral(" b - 1"));
            q.bestMove = QStringLiteral("7g7f");
            q.playedMove = QStringLiteral("2g2f");
            q.ply = number;
            return q;
        };
        QCOMPARE(deck.add({question(1)}), 1);
        const QString oldest = deck.entries().constFirst().key;
        QVERIFY(deck.progress()->recordPositionAttempt(course, oldest, true));

        QList<MistakeQuestion> more;
        for (int i = 2; i <= MistakeDeck::kMaxQuestions + 1; ++i) more.append(question(i));
        QCOMPARE(deck.add(more), MistakeDeck::kMaxQuestions);
        QCOMPARE(deck.count(), MistakeDeck::kMaxQuestions);
        const QList<MistakeDeck::Entry> entries = deck.entries();
        QVERIFY(std::none_of(entries.cbegin(), entries.cend(),
                             [&oldest](const MistakeDeck::Entry& entry) { return entry.key == oldest; }));
        QVERIFY(deck.progress()->coursePositionMastery(course).isEmpty());
    }

    // 解析が終わると、自分の名前と同じ側の悪手・疑問手だけが復習帳に入る
    void analysisAddsOwnMistakes()
    {
        QTemporaryDir dir;
        KifuAnalysisListModel model;
        populateSampleAnalysisModel(model);
        KifuBranchTree tree;
        KifuDocument document(&tree);
        GameSettings::kifuLibraryPlayerNames.set(QStringLiteral("別名, 後手花子"));

        EngineSlots engines;
        AppActivityState activity;
        KifuAnalysisSession analysis({&engines, &activity, nullptr});
        JosekiStudyUiController studyUi({});
        MistakeReviewController::Deps deps;
        deps.document = &document;
        deps.analysisModel = &model;
        deps.analysis = &analysis;
        deps.studyUi = &studyUi;
        deps.dataDirectory = dir.path();
        MistakeReviewController review(deps);

        const auto setPlayers = [&document](const QString& black, const QString& white) {
            document.editHeader({{QStringLiteral("先手"), black}, {QStringLiteral("後手"), white}});
        };
        setPlayers(QStringLiteral("先手太郎"), QStringLiteral("他人"));
        emit analysis.finished(true);
        QCOMPARE(review.deck().count(), 0);

        setPlayers(QStringLiteral("先手太郎"), QStringLiteral("後手花子"));
        emit analysis.finished(false); // 途中で止めた解析は入れない
        QCOMPARE(review.deck().count(), 0);
        AnalysisSettings::mistakeReviewAutoAdd.set(false);
        emit analysis.finished(true);
        QCOMPARE(review.deck().count(), 0);
        AnalysisSettings::mistakeReviewAutoAdd.set(true);
        emit analysis.finished(true);
        QCOMPARE(review.deck().count(), 2);
        QCOMPARE(review.deck().entries().constFirst().question.whiteName, QStringLiteral("後手花子"));

        // メニューからは、ほかの人の手や緩手も入れられる
        QMenu menu;
        review.addMenuItems(&menu, {2, 4});
        QVERIFY(!menu.findChild<QAction*>(QStringLiteral("mistakeReviewAddBlack"))->isEnabled());
        review.addRowItem(&menu, 3);
        menu.findChild<QAction*>(QStringLiteral("mistakeReviewAddRow"))->trigger();
        QCOMPARE(review.deck().count(), 3);
    }

    // 復習の画面: 今日の問題の数・始める・選んで解く。解いた記録は復習帳のコースに付く
    void reviewDialogStartsDueQuestions()
    {
        QTemporaryDir dir;
        KifuAnalysisListModel model;
        populateSampleAnalysisModel(model);
        MistakeDeck deck(dir.path());
        {
            MistakeReviewDialog empty(&deck, {});
            QVERIFY(!empty.findChild<QPushButton*>(QStringLiteral("mistakeReviewStart"))->isEnabled());
        }
        QCOMPARE(deck.add(MistakeQuestions::fromRows(model, {2, 3, 4})), 3);
        MistakeReviewDialog dialog(&deck, {QStringLiteral("後手花子")});
        auto* start = dialog.findChild<QPushButton*>(QStringLiteral("mistakeReviewStart"));
        auto* solve = dialog.findChild<QPushButton*>(QStringLiteral("mistakeReviewSolve"));
        auto* table = dialog.findChild<QTableWidget*>(QStringLiteral("mistakeReviewTable"));
        QCOMPARE(table->rowCount(), 3);
        QVERIFY(start->isEnabled() && !solve->isEnabled());

        QList<MistakeQuestion> asked;
        connect(&dialog, &MistakeReviewDialog::drillRequested, &dialog,
                [&asked](const QList<MistakeQuestion>& questions) { asked = questions; });
        start->click();
        QCOMPARE(asked.size(), 3);
        table->selectRow(1);
        solve->click();
        QCOMPARE(asked.size(), 1);

        const QString course = QString::fromLatin1(MistakeDeck::kCourseId);
        JosekiStudyCoordinator study;
        study.startPracticalDrill(MistakeQuestions::items(asked, course), deck.progress());
        QVERIFY(study.submitMove(*UsiMove::parse(asked.constFirst().bestMove)));
        QTRY_COMPARE(deck.progress()->coursePositionMastery(course).size(), 1);
        dialog.reload();
        const QList<MistakeDeck::Entry> entries = deck.entries();
        QVERIFY(!entries.constLast().due);
    }
};

QTEST_MAIN(TestKifuMistakeDrill)
#include "tst_kifu_mistake_drill.moc"
