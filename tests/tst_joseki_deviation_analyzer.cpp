/// @file tst_joseki_deviation_analyzer.cpp
/// @brief 定跡外の手に対する Shidare 簡易解析器（JosekiDeviationAnalyzer）の実エンジン結合テスト

#include <QtTest>

#include "enginemovevalidator.h"
#include "engineprocessmanager.h"
#include "josekideviationanalyzer.h"
#include "mock_engine_path.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QFileInfo>
#include <QScopeGuard>
#include <QSignalSpy>

#ifndef SHIDARE_EXECUTABLE
#error "SHIDARE_EXECUTABLE must be defined by CMake"
#endif

class TestJosekiDeviationAnalyzer : public QObject
{
    Q_OBJECT

private slots:
    void analyzesBlunderWithShidareAndReturnsLegalRefutation()
    {
        const QString shidarePath = QStringLiteral(SHIDARE_EXECUTABLE);
        QVERIFY2(QFileInfo::exists(shidarePath), qPrintable(shidarePath));

        // 原始棒銀で ▲３五銀(26) と歩の利きへタダで出る明らかな悪手を解析させる
        const QString beforeSfen = QStringLiteral(
            "ln1gk1snl/1rs3gb1/p1pppp1pp/6p2/1p5P1/7S1/PPPPPPP1P/1BG4R1/LNS1KG1NL b - 13");
        const QString blunder = QStringLiteral("2f3e");

        JosekiDeviationAnalyzer analyzer;
        analyzer.setEnginePathOverride(shidarePath, QStringLiteral("Shidare"));
        analyzer.setThinkMs(300);
        QVERIFY(analyzer.isAvailable());

        QSignalSpy startedSpy(&analyzer, &JosekiDeviationAnalyzer::analysisStarted);
        QSignalSpy readySpy(&analyzer, &JosekiDeviationAnalyzer::analysisReady);
        QSignalSpy failedSpy(&analyzer, &JosekiDeviationAnalyzer::analysisFailed);

        QVERIFY(analyzer.start(beforeSfen, blunder));
        QCOMPARE(startedSpy.count(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(readySpy.count() == 1 || failedSpy.count() > 0, 15000);
        QCOMPARE(failedSpy.count(), 0);
        QCOMPARE(readySpy.count(), 1);

        const auto result = readySpy.takeFirst().at(0).value<JosekiDeviationAnalyzer::Result>();
        QCOMPARE(result.playedMoveUsi, blunder);
        QCOMPARE(result.learnerSide, Turn::Black);
        QVERIFY(!result.bestMoveUsi.isEmpty());
        QVERIFY(result.scoreDiffCp.has_value());
        // 銀タダ捨てなので大幅マイナスになること
        QVERIFY2(*result.scoreDiffCp < -200,
                 qPrintable(QStringLiteral("Expected large drop for blunder, got %1").arg(*result.scoreDiffCp)));
        QVERIFY(!result.refutationPv.isEmpty());
        // 相手の反撃初手は △３五同歩（3d3e）で、全手が合法であること
        QCOMPARE(result.refutationPv.first(), QStringLiteral("3d3e"));

        auto sim = Position::fromSfen(result.afterSfen);
        QVERIFY(sim.has_value());
        for (const QString& mvStr : result.refutationPv) {
            const auto mv = UsiMove::parse(mvStr);
            QVERIFY(mv.has_value());
            QVERIFY(EngineMoveValidator::applyIfLegal(*sim, *mv));
        }
    }

    // 指し手でない答え（投了・宣言勝ち・引き分け。大文字小文字は問わない）を、おすすめの手や反撃の手にしない
    void specialBestMovesAreNotMoves_data()
    {
        QTest::addColumn<QByteArray>("answer");
        QTest::addColumn<QString>("expectedBest");
        QTest::newRow("move") << QByteArray("2g2f") << QStringLiteral("2g2f");
        QTest::newRow("resign") << QByteArray("resign") << QString();
        QTest::newRow("RESIGN") << QByteArray("RESIGN") << QString();
        QTest::newRow("win") << QByteArray("win") << QString();
        QTest::newRow("draw") << QByteArray("draw") << QString();
    }

    void specialBestMovesAreNotMoves()
    {
        QFETCH(QByteArray, answer);
        QFETCH(QString, expectedBest);
        qputenv("SBQ_MATCH_BESTMOVE", answer);
        const auto restore = qScopeGuard([] { qunsetenv("SBQ_MATCH_BESTMOVE"); });

        JosekiDeviationAnalyzer analyzer;
        analyzer.setEnginePathOverride(MockEnginePath::usiMatch(), QStringLiteral("Mock"));
        analyzer.setThinkMs(100);
        QSignalSpy readySpy(&analyzer, &JosekiDeviationAnalyzer::analysisReady);
        QSignalSpy failedSpy(&analyzer, &JosekiDeviationAnalyzer::analysisFailed);

        QVERIFY(analyzer.start(SfenUtils::hirateSfen(), QStringLiteral("7g7f")));
        QTRY_VERIFY_WITH_TIMEOUT(readySpy.count() == 1 || failedSpy.count() > 0, 15000);
        QCOMPARE(failedSpy.count(), 0);
        const auto result = readySpy.takeFirst().at(0).value<JosekiDeviationAnalyzer::Result>();
        QCOMPARE(result.bestMoveUsi, expectedBest);
        QVERIFY(result.refutationPv.isEmpty()); // 2g2f は後手の手ではない
    }

    // 投了する評価値を下げたエンジンは、指せる手があっても投了と答える。考えていた手を候補にする
    void resignKeepsTheMoveBeingConsidered()
    {
        qputenv("SBQ_MATCH_BESTMOVE", "resign");
        qputenv("SBQ_MATCH_INFO", "info depth 3 score cp -900 pv 2g2f 8c8d");
        const auto restore = qScopeGuard([] {
            qunsetenv("SBQ_MATCH_BESTMOVE");
            qunsetenv("SBQ_MATCH_INFO");
        });

        JosekiDeviationAnalyzer analyzer;
        analyzer.setEnginePathOverride(MockEnginePath::usiMatch(), QStringLiteral("Mock"));
        analyzer.setThinkMs(100);
        QSignalSpy readySpy(&analyzer, &JosekiDeviationAnalyzer::analysisReady);

        QVERIFY(analyzer.coach(SfenUtils::hirateSfen()));
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, 15000);
        const auto result = readySpy.takeFirst().at(0).value<JosekiDeviationAnalyzer::Result>();
        QCOMPARE(result.bestMoveUsi, QStringLiteral("2g2f"));
        QCOMPARE(result.bestPv, QStringList({QStringLiteral("2g2f"), QStringLiteral("8c8d")}));
        QCOMPARE(result.beforeScore, UsiScore::cp(-900));
    }

    // 詰みを点数に直した値（-30654 など）を、評価値の差として知らせない。良し悪しの判断には使える
    void mateHasNoCentipawnDifference()
    {
        JosekiDeviationAnalyzer analyzer;
        analyzer.setEnginePathOverride(QStringLiteral(SHIDARE_EXECUTABLE), QStringLiteral("Shidare"));
        analyzer.setThinkMs(300);
        QSignalSpy readySpy(&analyzer, &JosekiDeviationAnalyzer::analysisReady);

        // G*5b で1手詰。G*4b は詰みを逃す
        QVERIFY(analyzer.coach(QStringLiteral("4k4/9/4P4/9/9/9/9/9/4K4 b 2G 1"), QStringLiteral("G*4b")));
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, 15000);
        const auto result = readySpy.takeFirst().at(0).value<JosekiDeviationAnalyzer::Result>();
        QVERIFY(result.beforeScore.isMate() && result.beforeScore.mateWin);
        QVERIFY(!result.afterScore.isNone());
        QVERIFY(!result.scoreDiffCp.has_value());
        QVERIFY(result.comparableChange && *result.comparableChange < 0);
    }

    void cancelStopsRunningAnalysisCleanly()
    {
        const QString shidarePath = QStringLiteral(SHIDARE_EXECUTABLE);
        QVERIFY(QFileInfo::exists(shidarePath));

        JosekiDeviationAnalyzer analyzer;
        analyzer.setEnginePathOverride(shidarePath, QStringLiteral("Shidare"));
        analyzer.setThinkMs(2000);

        QSignalSpy readySpy(&analyzer, &JosekiDeviationAnalyzer::analysisReady);
        QSignalSpy failedSpy(&analyzer, &JosekiDeviationAnalyzer::analysisFailed);

        QVERIFY(analyzer.start(SfenUtils::hirateSfen(), QStringLiteral("7g7f")));
        QVERIFY(analyzer.isRunning());
        analyzer.cancel();
        QVERIFY(!analyzer.isRunning());
        QTest::qWait(150);
        QCOMPARE(readySpy.count(), 0);
        QCOMPARE(failedSpy.count(), 0);
    }

    void rejectsIllegalMoveWithoutLaunchingEngine()
    {
        JosekiDeviationAnalyzer analyzer;
        analyzer.setEnginePathOverride(QStringLiteral(SHIDARE_EXECUTABLE), QStringLiteral("Shidare"));

        QSignalSpy failedSpy(&analyzer, &JosekiDeviationAnalyzer::analysisFailed);
        QVERIFY(!analyzer.start(SfenUtils::hirateSfen(), QStringLiteral("7g7e")));
        QCOMPARE(failedSpy.count(), 1);
    }

    void cleanupTestCase()
    {
        EngineProcessManager::waitForRetiredProcesses(3000);
    }
};

QTEST_MAIN(TestJosekiDeviationAnalyzer)
#include "tst_joseki_deviation_analyzer.moc"
