/// @file tst_analysisflow.cpp
/// @brief 棋譜解析（KifuAnalysisController・KifuAnalysisSession・EngineAnalysisRunner）と検討の開始（ConsiderationUiController）のテスト
///
/// 解析の開始・中止・完了・エラーの状態遷移（動作状態と実行中か）と、局面の列の実行器（CLI と共通）、
/// 検討タブの設定で検討を始める流れを確かめる。

#include <QTest>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTableView>
#include <QTemporaryDir>
#include "engineprocessmanager.h"
#include <QSignalSpy>
#include <QSettings>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>
#include <memory>
#include <numeric>

#include "analysisresultspanel.h"
#include "analysissession.h"
#include "analysissettings.h"
#include "dialogfontscale.h"
#include "fontsizehelper.h"
#include "appactivitystate.h"
#include "boardviewerwidget.h"
#include "considerationpanel.h"
#include "considerationuicontroller.h"
#include "engineslots.h"
#include "engine_profile_format_helper.h"
#include "evaluationchartwidget.h"
#include "evaluationgraphpresenter.h"
#include "evaluationseries.h"
#include "kifuanalysiscontroller.h"
#include "kifuanalysisdialog.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysissession.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "branchtree_test_util.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "notificationpresenter.h"
#include "pvboardcontroller.h"
#include "pvboarddialog.h"
#include "settingscommon.h"
#include "sfenutils.h"
#include "shogiclock.h"
#include "shogienginethinkingmodel.h"
#include "test_replay.h"
#include "usienginesession.h"
#include "usi.h"
#include "enginestatusmodel.h"
#include "mateoracle.h"
#include "usimodelbinding.h"
#include "header_drag_helper.h"
#include "checkable_action.h"
#include "mock_engine_path.h"

namespace {
/// 検討・詰み探索のセッションと、それが使うエンジンの枠
struct AnalysisHarness {
    ShogiClock clock;
    AppActivityState activity;
    EngineSlots engines;
    AnalysisSession session{AnalysisSession::Deps{&engines, &activity}};
};

void writeEngineSettings(const QString& path, const QString& name)
{
    using namespace EngineProfileFormat;
    QSettings settings(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
    settings.clear();
    settings.beginWriteArray(EnginesGroupName);
    settings.setArrayIndex(0);
    settings.setValue(QString::fromLatin1(EnginePathKey), path);
    settings.setValue(QString::fromLatin1(EngineNameKey), name);
    settings.endArray();
    settings.sync();
}

QString mockEngine()
{
    return MockEnginePath::usiMatch();
}

/// テスト用エンジンの振る舞いを変える環境変数を、このスコープの間だけ置く（起動するときに読まれる）
class ScopedEnv
{
public:
    ScopedEnv(const char* name, const char* value) : m_name(name) { qputenv(name, value); }
    ~ScopedEnv() { qunsetenv(m_name.constData()); }
    Q_DISABLE_COPY(ScopedEnv)

private:
    QByteArray m_name;
};
} // namespace

/// 平手から2手の棋譜（表示中の手順）と、棋譜解析の部品
class TestHelper
{
public:
    QStringList sfenRecord;
    QStringList usiMoves{QStringLiteral("7g7f"), QStringLiteral("3c3d")};
    KifuBranchTree tree;
    KifuNavigationState nav{&tree};
    KifuNavigationController navController{&nav};
    AppActivityState activity;
    KifuAnalysisListModel analysisModel;
    AnalysisResultsPanel resultsPanel;
    EvaluationChartWidget evalChart;
    EvaluationGraphPresenter evalGraph{{&evalChart, &nav, nullptr}};
    EngineStatusModel logModel;
    ShogiEngineThinkingModel thinkingModel;
    ShogiClock clock;
    EngineSlots engines;
    Usi* usi = nullptr;
    std::unique_ptr<KifuAnalysisSession> session;   ///< controller() が作る解析の実行
    /// 棋譜解析の知らせ（NotificationPresenter。ダイアログを出さずに記録する）
    NotificationPresenter::ScopedCapture capture;

    TestHelper()
    {
        writeEngineSettings(mockEngine(), QStringLiteral("AnalysisTest"));
        sfenRecord = TestReplay::buildSfenRecord(SfenUtils::hirateSfen(), usiMoves, false);
        const QList<ShogiMove> moves = TestReplay::buildGameMoves(SfenUtils::hirateSfen(), usiMoves);
        tree.setRootSfen(sfenRecord.first());
        KifuBranchNode* node = tree.root();
        for (int i = 0; i < moves.size(); ++i) node = TestTree::addMove(tree, node, moves.at(i), usiMoves.at(i), sfenRecord.at(i + 1));
        usi = new Usi();
        new UsiModelBinding(usi, {&logModel, &thinkingModel});
        // 本体と同じく、評価値グラフの解析の点は解析した手順の手へ移る（合成ルートの接続）
        QObject::connect(&evalChart, &EvaluationChartWidget::analysisPlyClicked,
                         &navController, &KifuNavigationController::goToPlyOnLine);
    }

    ~TestHelper() { delete usi; }

    /// エンジンが1行返したことにする
    void engineReplies(const QString& line) const
    {
        usi->session()->injectLineForTesting(line);
    }

    RecordLine line() const { return KifuBranchTree::toRecordLine(tree.mainLine()); }
    /// index 番の手順（KifuBranchTree::allLines()）の末尾の手の ID
    int lineEnd(int index = 0) const { return tree.allLines().at(index).leaf->nodeId(); }
    /// 本譜を解析する依頼（エンジンと範囲は呼ぶ側が決める）
    KifuAnalysisRequest request() const
    {
        KifuAnalysisRequest r;
        r.line = line();
        return r;
    }

    /// 解析の実行（borrowEngine ならテスト用のエンジンを使い、そうでなければ枠 E1 に作る）と画面
    std::unique_ptr<KifuAnalysisController> controller(bool borrowEngine = true, PvBoardController* pvBoards = nullptr)
    {
        session = std::make_unique<KifuAnalysisSession>(
            KifuAnalysisSession::Deps{&engines, &activity, borrowEngine ? usi : nullptr});
        KifuAnalysisController::Deps d;
        d.session = session.get();
        d.analysisModel = &analysisModel;
        d.resultsPanel = &resultsPanel;
        d.evalGraph = &evalGraph;
        d.navState = &nav;
        d.navController = &navController;
        d.pvBoards = pvBoards;
        return std::make_unique<KifuAnalysisController>(d);
    }

    /// 送った position・setoption の行
    static QStringList sentCommands(const QSignalSpy& commands, const QString& prefix)
    {
        QStringList sent;
        for (const auto& args : std::as_const(commands)) {
            if (args.first().toString().startsWith(prefix)) sent << args.first().toString();
        }
        return sent;
    }

    /// 条件ダイアログの既定値（全局面）で解析を始める
    bool startAnalysis(KifuAnalysisController& ctrl)
    {
        KifuAnalysisDialog dialog;
        dialog.setMaxPly(static_cast<int>(usiMoves.size()));
        return ctrl.startFromDialog(dialog);
    }

    QString lastError() const { return capture.notices().isEmpty() ? QString() : capture.notices().last(); }

private:
    Q_DISABLE_COPY(TestHelper)
};

// ======================================================================

class TestAnalysisFlow : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;
    TestHelper* m_timeoutHelper = nullptr;   ///< timeOutAtSecondPly で応答なしにする解析

public:
    /// 2つ目の局面を始めたところで、エンジンが stop に答えなかったことにする
    void timeOutAtSecondPly(int ply)
    {
        if (ply == 1 && m_timeoutHelper) emit m_timeoutHelper->usi->session()->searchTimedOut();
    }

private slots:
    /// 解析の実行は画面なしで進み、依頼の手順の写しを持つ。解析中は動作状態を「棋譜解析中」にする
    void sessionRunsWithoutUiAndOwnsSnapshot()
    {
        TestHelper h;
        KifuAnalysisRequest request = h.request();
        request.enginePath = MockEnginePath::usiMatch();
        request.engineName = QStringLiteral("HeadlessAnalysis");
        request.options.endPly = 2;
        KifuAnalysisSession session({nullptr, &h.activity, h.usi});
        QSignalSpy positions(&session, &KifuAnalysisSession::plyStarted);
        QSignalSpy results(&session, &KifuAnalysisSession::plyAnalyzed);
        QSignalSpy finished(&session, &KifuAnalysisSession::finished);
        auto* process = h.usi->findChild<EngineProcessManager*>();
        QVERIFY(process);
        QSignalSpy commands(process, &EngineProcessManager::commandSent);
        QVERIFY(session.start(request));
        request.line = RecordLine{};
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::DuringAnalysis);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
        QCOMPARE(positions.size(), 3);
        QCOMPARE(results.size(), 3);
        QVERIFY(finished.first().first().toBool());   // 範囲の全局面を解析した
        QCOMPARE(results.last().first().value<PlyAnalysis>().ply, 2);
        // 局面は開始局面からの手順で送る（千日手の判断材料。CLI の analyze-kifu と同じ RecordLine::usiPositions）
        QCOMPARE(TestHelper::sentCommands(commands, QStringLiteral("position ")),
                 (QStringList{QStringLiteral("position startpos"), QStringLiteral("position startpos moves 7g7f"),
                              QStringLiteral("position startpos moves 7g7f 3c3d")}));
        // 候補手の数は送らない（エンジンの設定のまま。結果は最善の読み筋で決める）
        QVERIFY(TestHelper::sentCommands(commands, QStringLiteral("setoption name MultiPV")).isEmpty());
        QCOMPARE(session.request().line.sfens(), h.sfenRecord);
        QVERIFY(!session.isRunning());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
        session.stop();
        emit h.usi->session()->ready();
        h.engineReplies(QStringLiteral("bestmove 7g7f"));
        QCOMPARE(finished.size(), 1);
        QCOMPARE(results.size(), 3);
    }

    /// 局面の列の実行器（CLI の analyze・analyze-kifu と共通）: 候補手の数は依頼したときだけ送り、stop は
    /// 解析中の局面の bestmove を待ってその結果を返してから終える（残りの局面は解析しない）
    void runnerSendsMultiPvAndStopsAfterCurrentPosition()
    {
        TestHelper h;
        EngineAnalysisRunner runner(h.usi->session());
        QSignalSpy started(&runner, &EngineAnalysisRunner::positionStarted);
        QSignalSpy results(&runner, &EngineAnalysisRunner::positionFinished);
        QSignalSpy finished(&runner, &EngineAnalysisRunner::finished);
        auto* process = h.usi->findChild<EngineProcessManager*>();
        QVERIFY(process);
        QSignalSpy commands(process, &EngineProcessManager::commandSent);
        EngineAnalysisRunner::Request request;
        request.enginePath = mockEngine();
        request.engineName = QStringLiteral("RunnerTest");
        request.positions = h.line().usiPositions(1, 2);
        request.firstPly = 1;
        request.thinkMs = 60000;   // stop を送るまで考え続ける
        request.multiPv = 2;
        // 最初の局面を始めたところで止める（エンジンの答えの速さによらない）
        connect(&runner, &EngineAnalysisRunner::positionStarted, &runner, &EngineAnalysisRunner::stop);
        runner.start(request);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
        QCOMPARE(started.first().first().toInt(), 1);
        QVERIFY(finished.first().first().toBool());   // 止めた
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().first().value<PlyAnalysis>().ply, 1);
        QCOMPARE(started.size(), 1);
        QVERIFY(runner.isStopRequested());
        QVERIFY(!runner.isRunning());
        QCOMPARE(TestHelper::sentCommands(commands, QStringLiteral("setoption name MultiPV")),
                 QStringList{QStringLiteral("setoption name MultiPV value 2")});
        QCOMPARE(TestHelper::sentCommands(commands, QStringLiteral("position ")),
                 QStringList{QStringLiteral("position startpos moves 7g7f")});
    }

    /// 手順をたどれず局面も読めない手数（指せない手と壊れた SFEN）はエンジンに送らずに飛ばし、
    /// 前の局面の結果をその手数の結果にしない（U5）。ほかの手数は局面だけで送る
    /// stop の後に bestmove を返さないエンジンは、待つ上限で打ち切ってエラーにする（種別は ReplyTimeout）
    void runnerAbandonsEngineThatIgnoresStop()
    {
        const ScopedEnv ignoreStop("SBQ_MATCH_IGNORE_MATE", "1");     // stop に答えない
        const ScopedEnv noReply("SBQ_MATCH_REPLY_DELAY_MS", "60000"); // 自分からは bestmove を返さない
        TestHelper h;
        EngineAnalysisRunner runner(h.usi->session());
        QSignalSpy results(&runner, &EngineAnalysisRunner::positionFinished);
        QSignalSpy finished(&runner, &EngineAnalysisRunner::finished);
        QSignalSpy errors(&runner, &EngineAnalysisRunner::errorOccurred);
        EngineAnalysisRunner::Request request;
        request.enginePath = mockEngine();
        request.engineName = QStringLiteral("SilentAnalysis");
        request.positions = h.line().usiPositions(0, 0);
        request.thinkMs = 100;
        request.replyTimeoutMs = 300;
        runner.start(request);
        QTRY_COMPARE_WITH_TIMEOUT(errors.size(), 1, 5000);
        QCOMPARE(errors.first().at(0).value<EngineAnalysisRunner::ErrorKind>(),
                 EngineAnalysisRunner::ErrorKind::ReplyTimeout);
        QVERIFY(!runner.isRunning());
        QCOMPARE(results.size(), 0);
        QCOMPARE(finished.size(), 0);
    }

    /// 棋譜解析も CLI と同じく打ち切る。訳した理由を出し、それまでの結果の表を残して待機に戻る
    void timedOutAnalysisKeepsResultsAndShowsReason()
    {
        TestHelper h;
        auto ctrl = h.controller();
        m_timeoutHelper = &h;
        connect(h.session.get(), &KifuAnalysisSession::plyStarted, this, &TestAnalysisFlow::timeOutAtSecondPly);
        QVERIFY(h.startAnalysis(*ctrl));
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 5000);
        m_timeoutHelper = nullptr;
        QVERIFY2(h.lastError().contains(QStringLiteral("停止の指示に10秒以内に応答しませんでした")), qPrintable(h.lastError()));
        QCOMPARE(h.analysisModel.rowCount(), 1);   // 1つ目の局面の結果は残る
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    void sessionSkipsUnreadablePositions()
    {
        TestHelper h;
        KifuAnalysisRequest request = h.request();
        request.line.entries[0].move.move = *UsiMove::parse(QStringLiteral("5e5d"));
        request.line.entries[0].sfen = QStringLiteral("broken");
        request.enginePath = MockEnginePath::usiMatch();
        request.engineName = QStringLiteral("SkipAnalysis");
        request.options.endPly = 2;
        KifuAnalysisSession session({nullptr, &h.activity, h.usi});
        QSignalSpy results(&session, &KifuAnalysisSession::plyAnalyzed);
        QSignalSpy finished(&session, &KifuAnalysisSession::finished);
        QVERIFY(session.start(request));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
        QList<int> plies;
        for (const auto& args : std::as_const(results)) plies << args.first().value<PlyAnalysis>().ply;
        QCOMPARE(plies, (QList<int>{0, 2}));
        QVERIFY(finished.first().first().toBool());
    }

    void stoppedSessionIgnoresInitializationAndResults()
    {
        TestHelper h;
        KifuAnalysisRequest request = h.request();
        request.enginePath = MockEnginePath::usiMatch();
        KifuAnalysisSession session({nullptr, &h.activity, h.usi});
        QSignalSpy positions(&session, &KifuAnalysisSession::plyStarted);
        QSignalSpy finished(&session, &KifuAnalysisSession::finished);
        QVERIFY(session.start(request));
        session.stop();
        emit h.usi->session()->ready();
        h.engineReplies(QStringLiteral("bestmove 7g7f"));
        QCOMPARE(positions.size(), 0);
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().first().toBool());
        QVERIFY(!session.isRunning());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    /// ほかの処理がエンジンの枠を取ったら、解析をやめて待機に戻す
    void revokedEngineStopsSession()
    {
        TestHelper h;
        KifuAnalysisRequest request = h.request();
        request.enginePath = mockEngine();
        request.engineName = QStringLiteral("RevokedAnalysis");
        KifuAnalysisSession session({&h.engines, &h.activity, nullptr});
        QSignalSpy finished(&session, &KifuAnalysisSession::finished);
        QVERIFY(session.start(request));
        QVERIFY(h.engines.engineInSlot(1));
        EngineLease other = h.engines.acquire(this, 1, QStringLiteral("Other"));
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().first().toBool());
        QVERIFY(!session.isRunning());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    /// 詰み探索に答えないエンジンは、制限時間＋余裕で stop し、その後も答えなければ打ち切る（U3）
    void unresponsiveMateSearchIsAbandoned()
    {
        qputenv("SBQ_MATCH_IGNORE_MATE", "1");
        AnalysisHarness h;
        AnalysisOptions options;
        options.mode = AnalysisOptions::Mode::Tsume;
        options.enginePath = mockEngine();
        options.engineName = QStringLiteral("SilentMate");
        options.position = *UsiPosition::parse(QStringLiteral("position sfen 7k1/9/9/9/9/9/9/9/K8 b RS 1"));
        options.byoyomiMs = 100;
        QSignalSpy messages(&h.session, &AnalysisSession::messageRequested);
        QVERIFY(h.session.start(options));
        const int limitMs = 100 + UsiSearchRequest::kMateStopMarginMs + UsiSearchRequest::kStopReplyMs;
        QTRY_VERIFY_WITH_TIMEOUT(messages.count() == 1, limitMs + 4000);
        qunsetenv("SBQ_MATCH_IGNORE_MATE");
        QVERIFY(messages.last().at(1).toString().contains(QStringLiteral("応答")));
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    /// go mate に bestmove で答えるエンジン（テスト用エンジンの既定の振る舞い）でも、詰みの問い合わせは
    /// 待ち続けずに「判定できなかった」で終わる。GUI の詰み探索も CLI と同じ MateOracle を通る（監査 M1・U2）
    void mateSearchAnsweredWithBestMoveEnds()
    {
        const UsiPosition position = *UsiPosition::parse(QStringLiteral("position sfen 7k1/9/9/9/9/9/9/9/K8 b RS 1"));
        {
            // CLI の詰み探索・詰将棋の検査と生成の経路（MateOracle が接続を持つ）
            MateOracle oracle;
            QSignalSpy ready(&oracle, &MateOracle::ready);
            QSignalSpy answered(&oracle, &MateOracle::answered);
            QSignalSpy timedOut(&oracle, &MateOracle::timedOut);
            oracle.start(mockEngine(), QStringLiteral("BestMoveMate"));
            QVERIFY(oracle.ask(position, 60000));
            QTRY_VERIFY_WITH_TIMEOUT(answered.count() == 1, 5000);
            QCOMPARE(answered.first().first().value<MateAnswer>().kind, MateAnswer::Kind::Unknown);
            QVERIFY(!oracle.isAsking());
            QCOMPARE(timedOut.count(), 0);
            QCOMPARE(ready.count(), 1);
        }
        // GUI の詰み探索（枠のエンジンの接続を借りる）
        AnalysisHarness h;
        AnalysisOptions options;
        options.mode = AnalysisOptions::Mode::Tsume;
        options.enginePath = mockEngine();
        options.engineName = QStringLiteral("BestMoveMate");
        options.position = position;
        options.byoyomiMs = 60000;
        QSignalSpy messages(&h.session, &AnalysisSession::messageRequested);
        QVERIFY(h.session.start(options));
        QVERIFY(h.session.isTsumeSearching());
        QTRY_VERIFY_WITH_TIMEOUT(messages.count() == 1, 5000);
        QVERIFY(messages.last().at(1).toString().contains(QStringLiteral("判定できません")));
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
        // 詰み探索を終えるとエンジンの枠を空ける
        QVERIFY(!h.session.engine());
    }

    /// 検討のやり直しは、探索していなければすぐ始め、探索中なら stop で止めてから最後の依頼だけを始める
    void considerationRestartKeepsLatestAndStopCancelsQueuedWork()
    {
        AnalysisHarness h;
        AnalysisSession& session = h.session;
        AnalysisOptions options;
        options.mode = AnalysisOptions::Mode::Consideration;
        options.enginePath = MockEnginePath::usiMatch();
        options.engineName = QStringLiteral("RestartTest");
        options.position = *UsiPosition::parse(QStringLiteral("position startpos"));
        QSignalSpy waiting(&session, &AnalysisSession::considerationWaitingStarted);
        QSignalSpy ended(&session, &AnalysisSession::considerationModeEnded);
        QVERIFY(session.start(options));
        QVERIFY(session.engine());
        auto* process = session.engine()->findChild<EngineProcessManager*>();
        QVERIFY(process);
        QSignalSpy commands(process, &EngineProcessManager::commandSent);
        QTRY_VERIFY_WITH_TIMEOUT(waiting.count() == 1, 5000);
        commands.clear();
        QVERIFY(session.updatePosition(*UsiPosition::parse(QStringLiteral("position startpos moves 7g7f"))));
        QVERIFY(session.updatePosition(*UsiPosition::parse(QStringLiteral("position startpos moves 2g2f"))));
        session.updateMultiPV(3);
        QTRY_VERIFY_WITH_TIMEOUT(waiting.count() == 2, 5000);
        QStringList sent;
        for (const auto& args : std::as_const(commands)) sent.append(args.first().toString());
        // 待っている間の最初の変更はすぐ探索し、次の変更で止める（その結果は捨てる）
        QCOMPARE(sent.count(QStringLiteral("position startpos moves 7g7f")), 1);
        const qsizetype stop = sent.indexOf(QStringLiteral("stop"));
        QVERIFY(stop > sent.indexOf(QStringLiteral("position startpos moves 7g7f")));
        // 止めている間の依頼は最後の1つ（局面 2g2f・候補手 3）だけを、止めた後で送る
        QCOMPARE(sent.count(QStringLiteral("position startpos moves 2g2f")), 1);
        QCOMPARE(sent.count(QStringLiteral("go infinite")), 2);
        QCOMPARE(sent.count(QStringLiteral("setoption name MultiPV value 3")), 1);
        QVERIFY(sent.indexOf(QStringLiteral("setoption name MultiPV value 3")) > stop);
        QVERIFY(sent.indexOf(QStringLiteral("position startpos moves 2g2f")) > stop);
        QVERIFY(session.updatePosition(*UsiPosition::parse(QStringLiteral("position startpos moves 7g7f 3c3d"))));
        session.stop();
        QCoreApplication::processEvents();
        QCOMPARE(ended.count(), 1);
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
        QVERIFY(!session.engine());
        session.stop();
        QCOMPARE(ended.count(), 1);
    }

    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
    }

    // === 棋譜解析の状態 ===

    void initialState()
    {
        TestHelper h;
        auto ctrl = h.controller();
        QVERIFY(!ctrl->isRunning());
        ctrl->stop();   // 解析していなければ何もしない
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    /// 解析中は動作状態を「棋譜解析中」にし、中止で待機に戻す
    void startAndStopFollowActivity()
    {
        TestHelper h;
        auto ctrl = h.controller();
        QVERIFY(h.startAnalysis(*ctrl));
        QVERIFY(ctrl->isRunning());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::DuringAnalysis);
        ctrl->stop();
        QVERIFY(!ctrl->isRunning());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
        ctrl->stop();
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    /// 解析中に始め直すと、前の解析を止めて新しい解析を始める
    void startWhileRunningRestarts()
    {
        TestHelper h;
        auto ctrl = h.controller();
        QVERIFY(h.startAnalysis(*ctrl));
        QVERIFY(h.startAnalysis(*ctrl));
        QVERIFY(ctrl->isRunning());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::DuringAnalysis);
        ctrl->stop();
        QVERIFY(!ctrl->isRunning());
    }

    /// 最後まで解析すると結果の表が埋まり、解析している手へ棋譜が移り、待機に戻る
    /// 結果の表は、利用者が見出しの境目をドラッグした列の幅だけを保存し、次に作る表でその幅にする
    void resultsColumnWidthIsRestored()
    {
        const ListSetting<int> saved = AnalysisSettings::kifuAnalysisColumnWidths();
        saved.set({});
        {
            KifuAnalysisListModel model;
            AnalysisResultsPanel panel;
            panel.setModel(&model);
            panel.resize(900, 300);
            panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&panel));
            HeaderDrag::resizeSection(panel.view()->horizontalHeader(), KifuAnalysisListModel::CandidateColumn, 77);
            QCOMPARE(saved().value(KifuAnalysisListModel::CandidateColumn), 77);
            QCOMPARE(saved().value(KifuAnalysisListModel::MoveColumn), 0);
        }
        KifuAnalysisListModel model;
        AnalysisResultsPanel restored;
        restored.setModel(&model);
        restored.resize(900, 300);
        restored.show();
        QVERIFY(QTest::qWaitForWindowExposed(&restored));
        QTRY_COMPARE(restored.view()->columnWidth(KifuAnalysisListModel::CandidateColumn), 77);
        saved.set({});
    }

    /// 自動の列幅は文字の大きさに合わせて広がり、A- で元の幅に戻る（A+ で広げた幅を下限にしない）
    void resultsAutoColumnsShrinkWithFont()
    {
        AnalysisSettings::kifuAnalysisColumnWidths().set({});
        AnalysisSettings::kifuAnalysisResultsFontSize.set(10);
        KifuAnalysisListModel model;
        AnalysisResultsPanel panel;
        panel.setModel(&model);
        for (int ply = 1; ply <= 3; ++ply) {
            KifuAnalysisRow row;
            row.ply = ply;
            row.move = QStringLiteral("▲７六歩(77)");
            row.candidateMove = QStringLiteral("△３四歩(33)");
            row.depth = 20;
            model.appendRow(row);
        }
        panel.resize(1400, 300);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QTableView* view = panel.view();
        const auto widths = [view]() {
            QList<int> result;
            for (int col = 0; col < KifuAnalysisListModel::PvColumn; ++col) result.append(view->columnWidth(col));
            return result;
        };
        const auto total = [](const QList<int>& list) { return std::accumulate(list.cbegin(), list.cend(), 0); };
        QTest::qWait(20);  // 行を足した後の測り直し（次のイベントループ）
        const QList<int> initial = widths();
        auto* increase = panel.findChild<QPushButton*>(QStringLiteral("analysisFontIncrease"));
        auto* decrease = panel.findChild<QPushButton*>(QStringLiteral("analysisFontDecrease"));
        QVERIFY(increase && decrease);
        for (int i = 0; i < 8; ++i) increase->click();
        const int enlarged = AnalysisSettings::kifuAnalysisResultsFontSize();
        QVERIFY(enlarged > 10);
        QTRY_VERIFY(total(widths()) > total(initial));
        // 上限で止まった分は数えず、同じ大きさまで戻す
        for (int i = 0; i < 8 && AnalysisSettings::kifuAnalysisResultsFontSize() > 10; ++i) decrease->click();
        QCOMPARE(AnalysisSettings::kifuAnalysisResultsFontSize(), 10);
        QTRY_COMPARE(widths(), initial);
        AnalysisSettings::kifuAnalysisResultsFontSize.remove();
    }

    /// 棋譜解析ダイアログは前回の思考時間と範囲を戻し、accept で範囲と思考時間を決めて保存する。
    /// accept を直接呼んでも「解析開始」と同じで、エンジンが無ければ閉じない
    void dialogAcceptDecidesAndSavesConditions()
    {
        writeEngineSettings(mockEngine(), QStringLiteral("MockEngine"));
        AnalysisSettings::kifuAnalysisByoyomiSec.set(4);
        AnalysisSettings::kifuAnalysisFullRange.set(false);
        AnalysisSettings::kifuAnalysisStartPly.set(1);
        AnalysisSettings::kifuAnalysisEndPly.set(2);
        {
            KifuAnalysisDialog dialog;
            dialog.setMaxPly(5);
            auto* time = dialog.findChild<QSpinBox*>(QStringLiteral("byoyomiSec"));
            auto* range = dialog.findChild<QRadioButton*>(QStringLiteral("radioButtonRangePosition"));
            auto* full = dialog.findChild<QRadioButton*>(QStringLiteral("radioButtonInitPosition"));
            auto* start = dialog.findChild<QSpinBox*>(QStringLiteral("spinBoxStartPly"));
            auto* end = dialog.findChild<QSpinBox*>(QStringLiteral("spinBoxEndPly"));
            QVERIFY(time && range && full && start && end);
            QCOMPARE(time->value(), 4);
            QVERIFY(range->isChecked());
            QVERIFY(start->isEnabled());
            QCOMPARE(start->value(), 1);
            QCOMPARE(end->value(), 2);

            time->setValue(7);
            end->setValue(3);
            dialog.accept();
            QCOMPARE(dialog.result(), int(QDialog::Accepted));
            QCOMPARE(dialog.options().startPly, 1);
            QCOMPARE(dialog.options().endPly, 3);
            QCOMPARE(dialog.options().movetimeMs, 7000);
            QCOMPARE(AnalysisSettings::kifuAnalysisByoyomiSec(), 7);
            QVERIFY(!AnalysisSettings::kifuAnalysisFullRange());
            QCOMPARE(AnalysisSettings::kifuAnalysisEndPly(), 3);
        }
        {
            KifuAnalysisDialog dialog;
            dialog.setMaxPly(5);
            dialog.findChild<QRadioButton*>(QStringLiteral("radioButtonInitPosition"))->setChecked(true);
            QVERIFY(!dialog.findChild<QSpinBox*>(QStringLiteral("spinBoxStartPly"))->isEnabled());
            dialog.accept();
            QCOMPARE(dialog.options().startPly, 0);
            QCOMPARE(dialog.options().endPly, 5);
            QVERIFY(AnalysisSettings::kifuAnalysisFullRange());
        }
        SettingsCommon::openSettings().remove(QStringLiteral("Engines"));
        {
            KifuAnalysisDialog dialog;
            dialog.setMaxPly(5);
            dialog.findChild<QSpinBox*>(QStringLiteral("byoyomiSec"))->setValue(9);
            dialog.accept();
            QCOMPARE(dialog.result(), int(QDialog::Rejected));
            QCOMPARE(AnalysisSettings::kifuAnalysisByoyomiSec(), 7);
        }
        for (const auto* setting : {&AnalysisSettings::kifuAnalysisByoyomiSec, &AnalysisSettings::kifuAnalysisStartPly,
                                    &AnalysisSettings::kifuAnalysisEndPly})
            setting->remove();
        AnalysisSettings::kifuAnalysisFullRange.remove();
    }

    /// 棋譜解析ダイアログと結果ドックの文字の大きさは別々に保存する（片方の A+ がもう片方を変えない）。
    /// 以前の版が共有していたキー（KifuAnalysis/fontSize）の値は結果ドックが引き継ぐ
    void dialogAndResultsKeepSeparateFontSizes()
    {
        QCOMPARE(QByteArray(AnalysisSettings::kifuAnalysisResultsFontSize.key()), QByteArray("KifuAnalysis/fontSize"));
        AnalysisSettings::kifuAnalysisDialogFontSize.remove();
        AnalysisSettings::kifuAnalysisResultsFontSize.set(13);  // 以前の版が保存した値
        {
            AnalysisResultsPanel panel;
            auto* increase = panel.findChild<QPushButton*>(QStringLiteral("analysisFontIncrease"));
            QVERIFY(increase);
            increase->click();
            QCOMPARE(AnalysisSettings::kifuAnalysisResultsFontSize(), 14);
            QVERIFY(!AnalysisSettings::kifuAnalysisDialogFontSize.isSaved());
        }
        {
            KifuAnalysisDialog dialog;
            DialogFontScale* scale = nullptr;  // Q_OBJECT のない部品なので findChild では探せない
            const QList<QWidget*> children = dialog.findChildren<QWidget*>();
            for (QWidget* child : children) {
                if (auto* found = dynamic_cast<DialogFontScale*>(child)) scale = found;
            }
            auto* increase = dialog.findChild<QPushButton*>(QStringLiteral("btnFontIncrease"));
            QVERIFY(scale && increase);
            // ダイアログは結果ドックの 14pt ではなく、ダイアログの元の大きさから始める
            const int initial = scale->fontSize()->fontSize();
            QCOMPARE(initial, qMax(8, dialog.font().pointSize()));
            QVERIFY(initial != 14);
            increase->click();
            QCOMPARE(AnalysisSettings::kifuAnalysisDialogFontSize(), initial + 1);
            QCOMPARE(AnalysisSettings::kifuAnalysisResultsFontSize(), 14);
        }
        AnalysisSettings::kifuAnalysisDialogFontSize.remove();
        AnalysisSettings::kifuAnalysisResultsFontSize.remove();
    }

    void analysisRunsToCompletion()
    {
        TestHelper h;
        auto ctrl = h.controller();
        QVERIFY(h.startAnalysis(*ctrl));
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 7000);
        QCOMPARE(h.analysisModel.rowCount(), 3);
        QCOMPARE(h.nav.currentPly(), 2);
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
        QVERIFY(h.lastError().isEmpty());
    }

    /// 解析中の「表示」で確定済みの読み筋を開き、盤面を操作している間も残りの解析が進む。
    void resultsOpenPvBoardWhileAnalysisContinues()
    {
        const ScopedEnv noReply("SBQ_MATCH_REPLY_DELAY_MS", "60000");
        TestHelper h;
        KifuDocument document(&h.tree);
        PvBoardController pvBoards({&h.nav, &document, &h.activity, nullptr}, &h.resultsPanel);
        auto ctrl = h.controller(true, &pvBoards);
        QSignalSpy started(h.session.get(), &KifuAnalysisSession::plyStarted);
        QSignalSpy selected(&h.resultsPanel, &AnalysisResultsPanel::rowSelected);
        h.resultsPanel.resize(1200, 400);
        h.resultsPanel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&h.resultsPanel));

        KifuAnalysisRequest request = h.request();
        request.enginePath = mockEngine();
        request.options.movetimeMs = 60000;
        QVERIFY(ctrl->start(request, {h.lineEnd(), {}}));
        QTRY_COMPARE_WITH_TIMEOUT(started.size(), 1, 5000);
        h.engineReplies(QStringLiteral("info depth 10 score cp 30 pv 7g7f 3c3d"));
        // 現局面だけの思考を終えて、次の局面の解析を待つ。
        h.usi->session()->stop();
        QTRY_COMPARE_WITH_TIMEOUT(started.size(), 2, 5000);
        h.usi->session()->stop();
        QTRY_COMPARE_WITH_TIMEOUT(started.size(), 3, 5000);
        QCOMPARE(h.analysisModel.rowCount(), 2);
        QCOMPARE(h.nav.currentPly(), 2);

        // 1手目の行の「盤面」は、行に出している読み筋（指す前の開始局面からの読み筋）を開く
        auto* view = h.resultsPanel.view();
        QVERIFY(view->model()->index(0, KifuAnalysisListModel::BoardColumn).data().toString().isEmpty());
        const QModelIndex board = view->model()->index(1, KifuAnalysisListModel::BoardColumn);
        view->scrollTo(board);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(board).center());
        auto* dialog = h.resultsPanel.findChild<PvBoardDialog*>();
        QVERIFY(dialog);
        QVERIFY(dialog->isVisible());
        QVERIFY(!dialog->isModal());
        QVERIFY(ctrl->isRunning());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::DuringAnalysis);
        QCOMPARE(h.nav.currentPly(), 2);
        QCOMPARE(selected.size(), 0);
        QVERIFY(h.resultsPanel.isFollowing());

        auto* viewer = dialog->findChild<BoardViewerWidget*>();
        QVERIFY(viewer);
        QCOMPARE(viewer->currentSfen(), h.sfenRecord.at(0));
        viewer->setCurrentIndex(1);
        QCOMPARE(viewer->currentSfen(), h.sfenRecord.at(1));

        // ウィンドウを開いたまま解析が完了しても、読み筋の表示局面は変わらない。
        h.usi->session()->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 5000);
        QCOMPARE(h.analysisModel.rowCount(), 3);
        QCOMPARE(h.resultsPanel.runState(), AnalysisResultsPanel::RunState::Completed);
        QVERIFY(dialog->isVisible());
        QCOMPARE(viewer->currentSfen(), h.sfenRecord.at(1));
        QCOMPARE(selected.size(), 0);
        QVERIFY(h.lastError().isEmpty());
        dialog->close();
    }

    /// 解析中に棋譜を移ると、解析を続けたまま追うのをやめる。「解析を追う」で解析している局面へ戻る
    void browsingWhileAnalyzing()
    {
        const ScopedEnv noReply("SBQ_MATCH_REPLY_DELAY_MS", "60000");
        TestHelper h;
        auto ctrl = h.controller();
        h.resultsPanel.resize(900, 500);
        h.resultsPanel.show();
        QSignalSpy started(h.session.get(), &KifuAnalysisSession::plyStarted);
        KifuAnalysisRequest request = h.request();
        request.enginePath = mockEngine();
        request.options.movetimeMs = 60000;
        auto* follow = h.resultsPanel.findChild<QPushButton*>(QStringLiteral("analysisFollowButton"));
        QVERIFY(follow && !follow->isVisible());
        QVERIFY(ctrl->start(request, {h.lineEnd(), {}}));
        QVERIFY(follow->isVisible() && follow->isChecked());
        QTRY_COMPARE_WITH_TIMEOUT(started.size(), 1, 5000);
        h.usi->session()->stop();
        QTRY_COMPARE_WITH_TIMEOUT(started.size(), 2, 5000);
        QCOMPARE(h.nav.currentPly(), 1);
        QVERIFY(h.resultsPanel.isFollowing());

        // 済んだ開始局面へ戻る: 解析は続き、次の局面に進んでも表示は動かない
        h.navController.onPrevClicked();
        QCOMPARE(h.nav.currentPly(), 0);
        QVERIFY(ctrl->isRunning());
        QVERIFY(!follow->isChecked());
        QCOMPARE(h.resultsPanel.view()->currentIndex().row(), 0);
        h.usi->session()->stop();
        QTRY_COMPARE_WITH_TIMEOUT(started.size(), 3, 5000);
        QCOMPARE(h.nav.currentPly(), 0);
        QCOMPARE(h.analysisModel.rowCount(), 2);
        QCOMPARE(h.resultsPanel.view()->currentIndex().row(), 0);

        // 解析を追っている間に、選んである最後の行を押しても、その手へ移る
        follow->click();
        QCOMPARE(h.nav.currentPly(), 2);
        auto* view = h.resultsPanel.view();
        const QModelIndex lastRow = view->model()->index(1, KifuAnalysisListModel::MoveColumn);
        QCOMPARE(view->currentIndex().row(), 1);
        view->scrollTo(lastRow);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(lastRow).center());
        QCOMPARE(h.nav.currentPly(), 1);
        QVERIFY(!follow->isChecked());

        // 「解析を追う」で、解析している局面と最後に確定した行へ戻る
        follow->click();
        QVERIFY(h.resultsPanel.isFollowing());
        QCOMPARE(h.nav.currentPly(), 2);
        QCOMPARE(h.resultsPanel.view()->currentIndex().row(), 1);
        h.usi->session()->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 5000);
        QCOMPARE(h.nav.currentPly(), 2);
        QCOMPARE(h.resultsPanel.view()->currentIndex().row(), 2);
        QVERIFY(!follow->isVisible());
    }

    void resultsFollowRecordAndGraphSelection_data()
    {
        QTest::addColumn<int>("startPly");
        QTest::newRow("full-range") << 0;
        QTest::newRow("partial-range") << 1;
    }

    /// 棋譜欄・グラフからの移動で解析結果の選択も動き、選択の通知が循環しない。
    void resultsFollowRecordAndGraphSelection()
    {
        QFETCH(int, startPly);
        TestHelper h;
        auto ctrl = h.controller();
        KifuAnalysisRequest request = h.request();
        request.enginePath = mockEngine();
        request.options.startPly = startPly;
        QVERIFY(ctrl->start(request, {h.lineEnd(), {}}));
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 7000);
        auto* view = h.resultsPanel.view();
        QCOMPARE(view->currentIndex().row(), 2 - startPly);
        QSignalSpy selected(&h.resultsPanel, &AnalysisResultsPanel::rowSelected);
        QSignalSpy changed(&h.nav, &KifuNavigationState::changed);

        h.navController.selectRecordRow(startPly);
        QCOMPARE(view->currentIndex().row(), 0);
        QCOMPARE(view->selectionModel()->selectedRows().size(), 1);
        QCOMPARE(view->selectionModel()->selectedRows().first().row(), 0);
        QCOMPARE(h.evalChart.currentPly(), startPly);
        QCOMPARE(selected.count(), 0);
        QCOMPARE(changed.count(), 1);

        emit h.evalChart.analysisPlyClicked(h.lineEnd(), 2);
        QCOMPARE(view->currentIndex().row(), 2 - startPly);
        QCOMPARE(view->selectionModel()->selectedRows().first().row(), 2 - startPly);
        QCOMPARE(h.nav.currentPly(), 2);
        QCOMPARE(h.evalChart.currentPly(), 2);
        QCOMPARE(selected.count(), 0);
        QCOMPARE(changed.count(), 2);

        // 解析結果から棋譜・グラフへの移動も維持する。
        view->setCurrentIndex(view->model()->index(0, 0));
        QCOMPARE(h.nav.currentPly(), startPly);
        QCOMPARE(h.evalChart.currentPly(), startPly);
        QCOMPARE(selected.count(), 1);
        QCOMPARE(changed.count(), 3);
    }

    void resultsClearSelectionOutsideAnalyzedRange()
    {
        TestHelper h;
        auto ctrl = h.controller();
        KifuAnalysisRequest request = h.request();
        request.enginePath = mockEngine();
        request.options.startPly = 1;
        request.options.endPly = 1;
        QVERIFY(ctrl->start(request, {h.lineEnd(), {}}));
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 7000);
        auto* view = h.resultsPanel.view();
        QSignalSpy selected(&h.resultsPanel, &AnalysisResultsPanel::rowSelected);
        for (const int ply : {0, 2}) {
            h.navController.selectRecordRow(ply);
            QVERIFY(!view->currentIndex().isValid());
            QVERIFY(view->selectionModel()->selectedRows().isEmpty());
            h.navController.selectRecordRow(1);
            QCOMPARE(view->currentIndex().row(), 0);
            QCOMPARE(view->selectionModel()->selectedRows().size(), 1);
        }
        QCOMPARE(selected.count(), 0);
    }

    void resultsSelectionFollowsAnalyzedBranch()
    {
        TestHelper h;
        auto* first = TestTree::findByPlyOnMainLine(h.tree, 1);
        const QStringList branchMoves{QStringLiteral("8c8d")};
        const auto sfens = TestReplay::buildSfenRecord(first->sfen(), branchMoves, false);
        const auto moves = TestReplay::buildGameMoves(first->sfen(), branchMoves);
        TestTree::addMove(h.tree, first, moves.first(), branchMoves.first(), sfens.last());
        auto ctrl = h.controller();
        KifuAnalysisRequest request;
        request.line = KifuBranchTree::toRecordLine(h.tree.allLines().at(1).nodes());
        request.options.startPly = 1;
        request.enginePath = mockEngine();
        QVERIFY(ctrl->start(request, {h.lineEnd(1), {}}));
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 7000);
        auto* view = h.resultsPanel.view();
        QCOMPARE(view->currentIndex().row(), 1);
        QSignalSpy selected(&h.resultsPanel, &AnalysisResultsPanel::rowSelected);

        const int mainEnd = h.lineEnd(0);
        const int branchEnd = h.lineEnd(1);
        h.navController.goToPlyOnLine(mainEnd, 2);
        QVERIFY(!view->currentIndex().isValid());
        QVERIFY(view->selectionModel()->selectedRows().isEmpty());
        h.navController.goToPlyOnLine(branchEnd, 1);
        QCOMPARE(view->currentIndex().row(), 0);
        QCOMPARE(h.nav.currentLineIndex(), 1);
        h.navController.goToPlyOnLine(mainEnd, 2);
        emit h.evalChart.analysisPlyClicked(branchEnd, 2);
        QCOMPARE(view->currentIndex().row(), 1);
        QCOMPARE(h.nav.currentLineIndex(), 1);
        QCOMPARE(h.evalChart.currentPly(), 2);
        QCOMPARE(selected.count(), 0);
    }

    /// 解析の後に分岐を本譜にしても、結果の行・グラフの点は解析した手順へ移る（手順の番号は変わる）
    void resultsKeepAnalyzedLineAfterBranchEditing()
    {
        TestHelper h;
        auto* first = TestTree::findByPlyOnMainLine(h.tree, 1);
        const QStringList branchMoves{QStringLiteral("8c8d")};
        const auto sfens = TestReplay::buildSfenRecord(first->sfen(), branchMoves, false);
        const auto moves = TestReplay::buildGameMoves(first->sfen(), branchMoves);
        KifuBranchNode* branch = TestTree::addMove(h.tree, first, moves.first(), branchMoves.first(), sfens.last());
        h.navController.goToPlyOnLine(branch->nodeId(), 2);
        auto ctrl = h.controller();
        QVERIFY(h.startAnalysis(*ctrl));
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 7000);
        QCOMPARE(h.evalGraph.series()->analysisLineEnd(), branch->nodeId());
        QCOMPARE(h.evalGraph.series()->analysisLineName(), QStringLiteral("分岐 1"));

        // 分岐を本譜にすると、解析した手順は0番になる。グラフの見出しも付け直す
        QVERIFY(h.tree.moveChild(branch, 0));
        QCOMPARE(h.evalGraph.series()->analysisLineName(), QStringLiteral("本譜"));
        h.navController.goToPlyOnLine(h.lineEnd(1), 2);   // 元の本譜（今は1番）へ
        h.resultsPanel.view()->setCurrentIndex(h.resultsPanel.view()->model()->index(2, 0));
        QCOMPARE(h.nav.currentNode(), branch);
        h.navController.goToPlyOnLine(h.lineEnd(1), 2);
        emit h.evalChart.analysisPlyClicked(h.evalGraph.series()->analysisLineEnd(), 1);
        QCOMPARE(h.nav.currentNode(), first);
        QCOMPARE(h.nav.currentLineIndex(), 0);

        // 解析した手順を消すと移らず、見出しも外す
        QVERIFY(h.tree.removeSubtree(branch));
        QVERIFY(h.evalGraph.series()->analysisLineName().isEmpty());
        const KifuBranchNode* before = h.nav.currentNode();
        emit h.evalChart.analysisPlyClicked(h.evalGraph.series()->analysisLineEnd(), 2);
        QCOMPARE(h.nav.currentNode(), before);
    }

    // === エラー ===

    void startWithEmptyLineReportsError()
    {
        TestHelper h;
        auto ctrl = h.controller();
        QVERIFY(!ctrl->start(KifuAnalysisRequest{}));
        QVERIFY(!ctrl->isRunning());
        QVERIFY(h.lastError().contains(QStringLiteral("棋譜データ")));
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    /// エンジンを渡さなければ、解析ごとにエンジンを作って使う
    void startWithoutEngineOwnsOne()
    {
        TestHelper h;
        auto ctrl = h.controller(/*borrowEngine=*/false);
        QVERIFY(h.startAnalysis(*ctrl));
        QVERIFY(ctrl->isRunning());
        QVERIFY(h.lastError().isEmpty());
        ctrl->stop();
        QVERIFY(!ctrl->isRunning());
    }

    /// 結果が出る前に止めても「解析中止」の状態文を残し、結果を消したときだけ初めの案内に戻す
    void stopBeforeFirstResultKeepsStoppedStatus()
    {
        TestHelper h;
        auto ctrl = h.controller();
        QVERIFY(h.startAnalysis(*ctrl));
        auto* status = h.resultsPanel.findChild<QLabel*>(QStringLiteral("analysisStatusLabel"));
        QVERIFY(status);
        QVERIFY(status->text().contains(QStringLiteral("解析中")));
        ctrl->stop();
        QTRY_VERIFY(!ctrl->isRunning());
        QVERIFY2(status->text().contains(QStringLiteral("解析中止")), qPrintable(status->text()));
        h.analysisModel.clear();
        QVERIFY2(!status->text().contains(QStringLiteral("解析中止")), qPrintable(status->text()));
    }

    void startWithEngineInitFailure()
    {
        TestHelper h;
        auto ctrl = h.controller();
        writeEngineSettings(QStringLiteral("/missing/engine"), QStringLiteral("Missing"));
        h.startAnalysis(*ctrl);
        QTRY_VERIFY_WITH_TIMEOUT(!ctrl->isRunning(), 5000);
        QVERIFY(!h.lastError().isEmpty());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    void engineErrorStopsAnalysis()
    {
        TestHelper h;
        auto ctrl = h.controller();
        QVERIFY(h.startAnalysis(*ctrl));
        Q_EMIT h.usi->session()->errorOccurred(QStringLiteral("Engine crashed"));
        QVERIFY(!ctrl->isRunning());
        QVERIFY(h.lastError().contains(QStringLiteral("Engine crashed")));
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    // === 検討の開始（検討タブの設定を1回読んで、表示中の局面で始める） ===

    void considerationStartsWithTabSettings()
    {
        writeEngineSettings(mockEngine(), QStringLiteral("StoredEngine"));
        AnalysisHarness h;
        KifuBranchTree tree;
        tree.setRootSfen(SfenUtils::hirateSfen());
        const QString after = TestReplay::buildSfenRecord(SfenUtils::hirateSfen(), {QStringLiteral("7g7f")}, false).at(1);
        KifuBranchNode* first = TestTree::addMove(tree, tree.root(), TestReplay::buildGameMoves(SfenUtils::hirateSfen(),
                                             {QStringLiteral("7g7f")}).first(), QStringLiteral("▲７六歩(77)"), after);
        KifuNavigationState nav(&tree);
        nav.setCurrentNode(first);

        ShogiEngineThinkingModel considerationModel;
        CheckableAction arrows(true);
        ConsiderationPanel tab(&arrows);
        tab.setConsiderationThinkingModel(&considerationModel);
        // 利用者と同じく画面の欄で条件を変える
        tab.findChild<QRadioButton*>(QStringLiteral("considerationTimed"))->setChecked(true);
        tab.findChild<QSpinBox*>(QStringLiteral("considerationSeconds"))->setValue(15);
        tab.findChild<QComboBox*>(QStringLiteral("considerationMultiPV"))->setCurrentIndex(3);
        const ConsiderationSettings settings = tab.settings();
        QVERIFY(!settings.unlimitedTime);
        QCOMPARE(settings.byoyomiSec, 15);
        QCOMPARE(settings.multiPV, 4);

        ConsiderationUiController::Deps deps;
        deps.considerationPanel = &tab;
        deps.session = &h.session;
        deps.navState = &nav;
        ConsiderationUiController controller(deps);
        controller.startConsideration();

        QCOMPARE(h.activity.activity(), AppActivityState::Activity::DuringConsideration);
        QVERIFY(h.session.isConsidering());
        QVERIFY(h.session.engine());
        // 設定を書き戻さない（タブの値はそのまま）
        QCOMPARE(tab.settings(), settings);
        auto* process = h.session.engine()->findChild<EngineProcessManager*>();
        QVERIFY(process);
        QSignalSpy commands(process, &EngineProcessManager::commandSent);
        QTRY_VERIFY_WITH_TIMEOUT(!h.session.engine()->isInitializing(), 5000);
        QStringList sent;
        for (const auto& args : commands) sent.append(args.first().toString());
        QVERIFY2(sent.contains(QStringLiteral("position startpos moves 7g7f")), qPrintable(sent.join('\n')));
        QVERIFY(sent.contains(QStringLiteral("setoption name MultiPV value 4")));
        h.session.stop();
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    /// 登録の無いエンジンが選ばれていれば、検討を始めずに知らせる
    void considerationWithUnknownEngineReportsError()
    {
        writeEngineSettings(mockEngine(), QStringLiteral("StoredEngine"));
        AnalysisHarness h;
        KifuBranchTree tree;
        tree.setRootSfen(SfenUtils::hirateSfen());
        KifuNavigationState nav(&tree);
        CheckableAction arrows(true);
        ConsiderationPanel tab(&arrows);
        writeEngineSettings(mockEngine(), QStringLiteral("RenamedEngine"));   // タブの一覧を作った後に登録が変わった

        ConsiderationUiController::Deps deps;
        deps.considerationPanel = &tab;
        deps.session = &h.session;
        deps.navState = &nav;
        ConsiderationUiController controller(deps);
        NotificationPresenter::ScopedCapture capture;
        controller.startConsideration();
        QCOMPARE(capture.notices().size(), 1);
        QVERIFY(capture.notices().last().contains(QStringLiteral("検討エンジン")));
        QVERIFY(!h.session.isConsidering());
        QCOMPARE(h.activity.activity(), AppActivityState::Activity::Idle);
    }

    /// L6: 範囲外の multipv は PlyAnalysisCollector で最善手として採用されない
    void collectorIgnoresNonPrimaryMultiPv()
    {
        PlyAnalysisCollector collector;
        const auto pos = UsiPosition::fromSfen(SfenUtils::hirateSfen());
        QVERIFY(pos.has_value());
        collector.begin(0, *pos);

        UsiInfo primary;
        primary.depth = 10;
        primary.multipv = 1;
        primary.score = UsiScore::cp(120);
        primary.pv = {QStringLiteral("7g7f"), QStringLiteral("3c3d")};
        collector.addInfo(primary);

        UsiInfo bogus;
        bogus.depth = 99;
        bogus.multipv = 999999;
        bogus.score = UsiScore::cp(-9999);
        bogus.pv = {QStringLiteral("2g2f")};
        collector.addInfo(bogus);

        UsiBestMove best;
        best.move = QStringLiteral("7g7f");
        best.score = primary.score;
        const PlyAnalysis result = collector.finish(best);
        QCOMPARE(result.depth, 10);
        QCOMPARE(result.pv.usiText(), QStringLiteral("7g7f 3c3d"));
    }
};

QTEST_MAIN(TestAnalysisFlow)
#include "tst_analysisflow.moc"
