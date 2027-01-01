/// @file tst_coach_session.cpp
/// @brief 指導盤の進行（CoachSession）の単体テスト。画面を作らずに、ヒントの段階・試した手・解説を確かめる

#include <QtTest>

#include "coachsession.h"
#include "josekideviationanalyzer.h"
#include "mock_engine_path.h"
#include "shogiposition.h"

#include <QSignalSpy>

class TestCoachSession : public QObject
{
    Q_OBJECT

    using State = CoachSnapshot::State;

    static QString opening()
    {
        return QStringLiteral("lnsgkgsnl/1r5b1/pppppp1pp/6p2/7P1/9/PPPPPPP1P/1B5R1/LNSGKGSNL w - 4");
    }

    static QStringList bestLine()
    {
        return {QStringLiteral("2b3c"), QStringLiteral("2e2d"), QStringLiteral("2c2d")};
    }

    /// 進行が使うエンジンを試験用に替える
    static JosekiDeviationAnalyzer* useMockEngine(CoachSession& session)
    {
        auto* engine = session.findChild<JosekiDeviationAnalyzer*>();
        engine->setEnginePathOverride(MockEnginePath::usiMatch(), QStringLiteral("Mock"));
        return engine;
    }

    /// 解析の答えが届いたことにする（本物のエンジンの答えは待たない）
    static void answer(JosekiDeviationAnalyzer* engine, const QString& sfen, const QStringList& best,
                       const UsiScore& before = {}, const UsiScore& after = {})
    {
        JosekiDeviationAnalyzer::Result result;
        result.beforeSfen = sfen;
        result.bestPv = best;
        result.beforeScore = before;
        result.afterScore = after;
        emit engine->analysisReady(result);
        engine->cancel();
    }

private slots:
    void hintsAreRevealedStepByStep()
    {
        CoachSession session;
        auto* engine = useMockEngine(session);
        QSignalSpy changed(&session, &CoachSession::changed);
        session.follow(opening(), false, false);
        QCOMPARE(changed.count(), 1);
        QVERIFY(session.canAsk() && session.canTry());
        QCOMPARE(session.snapshot().state, State::Ready);

        session.nextHint();
        QVERIFY(session.isSearching() && engine->isRunning());
        QVERIFY(!session.canAsk() && !session.canTry());
        QCOMPARE(session.snapshot().state, State::Analyzing);
        answer(engine, opening(), bestLine());
        for (int level = 1; level <= 3; ++level) {
            QCOMPARE(session.level(), level);
            QCOMPARE(session.snapshot().state, State::Hint);
            QCOMPARE(session.snapshot().hintLevel, level);
            QVERIFY(session.candidate() && !session.shownLesson());
            session.nextHint();
            QVERIFY(!session.isSearching()); // 候補手は覚えているので、調べ直さない
        }
        QCOMPARE(session.level(), CoachSnapshot::kAnswerLevel);
        QCOMPARE(session.shownLesson(), session.candidate());
        QCOMPARE(session.snapshot().state, State::Explained);

        // 答えを隠すと、始めから考え直せる
        QSignalSpy restarted(&session, &CoachSession::restarted);
        session.nextHint();
        QCOMPARE(restarted.count(), 1);
        QCOMPARE(session.level(), 0);
        QVERIFY(!session.candidate());
        QVERIFY(session.isFollowing(opening(), false, false));
    }

    void trialIsComparedWithTheCandidate()
    {
        CoachSession session;
        auto* engine = useMockEngine(session);
        session.follow(opening(), false, false);
        session.tryMove(QStringLiteral("8c8d"));
        answer(engine, opening(), bestLine(), UsiScore::cp(120), UsiScore::cp(-80));
        QVERIFY(session.isAlternativeSelected() && !session.trialMatches());
        QCOMPARE(session.shownLesson(), session.alternative());
        QCOMPARE(session.alternative()->moves.first(), QStringLiteral("8c8d"));
        QCOMPARE(session.candidateScore(), UsiScore::cp(120));
        QCOMPARE(session.trialScore(), UsiScore::cp(-80));

        // 受けの例は選んでいる手から作り、手を選び直すとやめる
        session.selectCandidate();
        QVERIFY(session.showExample());
        QVERIFY(session.isShowingExample());
        QCOMPARE(session.shownLesson()->moves.size(), 5);
        QCOMPARE(session.shownLesson()->moves.first(), QStringLiteral("2b3c"));
        session.selectAlternative();
        QVERIFY(!session.isShowingExample());
        QCOMPARE(session.shownLesson(), session.alternative());

        session.tryMove(QStringLiteral("2b3c"));
        answer(engine, opening(), bestLine(), UsiScore::cp(120), UsiScore::cp(110));
        QVERIFY(session.trialMatches() && !session.alternative());
        QVERIFY(session.candidateScore().isNone());
    }

    void explanationNeedsNoEngine()
    {
        const auto best = MoveLesson::make(opening(), bestLine());
        const auto played = MoveLesson::make(opening(), {QStringLiteral("8c8d")});
        QVERIFY(best && played);
        CoachSession session;
        auto* engine = useMockEngine(session);
        session.follow(Position::hirateSfen(), true, false);
        session.explain(*best, played);
        QCOMPARE(session.position(), opening());
        QVERIFY(session.isReview() && !session.isPlaying());
        QCOMPARE(session.shownLesson(), session.candidate());
        QVERIFY(!session.canTry());
        QVERIFY(!session.isFollowing(opening(), false, false));
        session.tryMove(QStringLiteral("8c8d"));
        QVERIFY(!engine->isRunning());
        session.selectAlternative();
        QCOMPARE(session.shownLesson()->moves.first(), QStringLiteral("8c8d"));
    }

    void waitingForTheOpponentAcceptsNothing()
    {
        CoachSession session;
        auto* engine = useMockEngine(session);
        session.follow(opening(), true, true);
        QVERIFY(!session.canAsk() && !session.canTry());
        QCOMPARE(session.snapshot().state, State::Waiting);
        session.tryMove(QStringLiteral("8c8d"));
        QVERIFY(!engine->isRunning() && !session.isSearching());
    }

    // 局面が替わった後に届いた前の局面の答えは使わない。替える・空にすると解析もやめる
    void changingThePositionDropsTheAnalysis()
    {
        CoachSession session;
        auto* engine = useMockEngine(session);
        session.follow(opening(), false, false);
        session.nextHint();
        QVERIFY(engine->isRunning());
        session.follow(Position::hirateSfen(), false, false);
        QVERIFY(!engine->isRunning() && !session.isSearching());
        answer(engine, opening(), bestLine());
        QVERIFY(!session.candidate());

        session.showAnswer();
        QVERIFY(engine->isRunning());
        session.reset();
        QVERIFY(!engine->isRunning());
        QVERIFY(session.position().isEmpty());
        QVERIFY(!session.canTry());
    }

    void failureStartsOver()
    {
        CoachSession session;
        auto* engine = useMockEngine(session);
        session.follow(opening(), false, false);
        session.showAnswer();
        engine->cancel();
        emit engine->analysisFailed(QStringLiteral("broken"));
        QCOMPARE(session.failure(), QStringLiteral("broken"));
        QCOMPARE(session.level(), 0);
        QVERIFY(session.canAsk());

        // 候補手を作れない答えも失敗にする。調べ直せば消える
        session.showAnswer();
        QVERIFY(session.failure().isEmpty());
        answer(engine, opening(), {});
        QVERIFY(!session.failure().isEmpty());
        session.showAnswer();
        answer(engine, opening(), bestLine());
        QVERIFY(session.failure().isEmpty() && session.shownLesson());
    }
};

QTEST_MAIN(TestCoachSession)
#include "tst_coach_session.moc"
