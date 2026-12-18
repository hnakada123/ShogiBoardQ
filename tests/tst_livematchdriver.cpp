/// @file tst_livematchdriver.cpp
/// @brief LiveMatchDriver（ローカル・CSA・P2P 共通対局ランタイム）のユニットテスト

#include <QtTest>
#include <QSignalSpy>

#include "appactivitystate.h"
#include "gameboard.h"
#include "livematchdriver.h"
#include "matchrecordsink.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiclock.h"

namespace {

class RecordingSink final : public MatchRecordSink
{
public:
    QStringList* events = nullptr;
    QList<RecordEntry> records;
    int undoneCount = 0;
    bool finishedAutoSave = false;
    int finishCalls = 0;

    void beginRecord(const MatchRecordStart&) override
    {
        if (events) events->append(QStringLiteral("beginRecord"));
    }
    bool canAppendRecord() const override { return true; }
    void appendRecord(const RecordEntry& entry) override
    {
        if (events) events->append(QStringLiteral("appendRecord"));
        records.append(entry);
    }
    bool canUndoRecords(int count) const override { return records.size() >= count; }
    void undoRecords(int count) override
    {
        if (events) events->append(QStringLiteral("undoRecords"));
        undoneCount += count;
        records.resize(records.size() - count);
    }
    void finishRecord(bool autoSave) override
    {
        if (events) events->append(QStringLiteral("finishRecord"));
        ++finishCalls;
        finishedAutoSave = autoSave;
    }
};

} // namespace

class TestLiveMatchDriver : public QObject
{
    Q_OBJECT

private slots:
    void beginMatch_ordersRecordBeforeActivityLease()
    {
        GameBoard board;
        ShogiClock clock;
        AppActivityState activity;
        QStringList events;
        RecordingSink sink;
        sink.events = &events;

        connect(&activity, &AppActivityState::changed, this, [&events, &activity]() {
            events.append(QStringLiteral("activity:%1").arg(static_cast<int>(activity.activity())));
        });

        LiveMatchDriver driver({&board, &clock, &activity, this});
        driver.setRecordSink(&sink);

        // 再開局面（1手指し済み）を用意する
        GameBoard prep;
        prep.newGame(SfenUtils::hirateSfen());
        const auto firstMove = prep.applyMove(*UsiMove::parse(u"7g7f"), BoardSquare{});
        QVERIFY(firstMove.has_value());

        LiveMatchDriver::StartParams params;
        params.activity = AppActivityState::Activity::DuringCsaGame;
        params.clockMode = LiveMatchDriver::ClockMode::Mirror;
        params.initialRecord.startSfen = SfenUtils::hirateSfen();
        params.initialRecord.entries.append(*firstMove);
        params.recordStart = MatchRecordStart{SfenUtils::hirateSfen(), {}, TimeControl{}, {}, {}};
        params.timeControl.black.mainMs = 60000;
        params.timeControl.white.mainMs = 60000;
        params.loseOnTimeout = true; // Mirror モードでは自動強制 false
        params.initialRemainingMs = std::pair<qint64, qint64>{55000, 60000};
        params.initialTurn = Turn::White;
        params.startClockImmediately = false;
        params.resetBoardWithNewGame = false;
        driver.beginMatch(params);

        QCOMPARE(events, QStringList({
            QStringLiteral("beginRecord"),
            QStringLiteral("appendRecord"),
            QStringLiteral("activity:%1").arg(static_cast<int>(AppActivityState::Activity::DuringCsaGame)),
        }));
        QCOMPARE(driver.currentPly(), 1);
        QCOMPARE(clock.remainingMs(Turn::Black), 55000LL);
        QCOMPARE(clock.remainingMs(Turn::White), 60000LL);
        QCOMPARE(board.board()->currentPlayer(), Turn::White);
    }

    void commitMirrorMove_accumulatesSpentTimeInO1AndBatchesClockNotifications()
    {
        GameBoard board;
        ShogiClock clock;
        AppActivityState activity;
        RecordingSink sink;
        LiveMatchDriver driver({&board, &clock, &activity, this});
        driver.setRecordSink(&sink);

        LiveMatchDriver::StartParams start;
        start.activity = AppActivityState::Activity::DuringP2pGame;
        start.clockMode = LiveMatchDriver::ClockMode::Mirror;
        start.initialRecord.startSfen = SfenUtils::hirateSfen();
        start.timeControl.black.mainMs = 60000;
        start.timeControl.white.mainMs = 60000;
        driver.beginMatch(start);

        QSignalSpy timeUpdated(&clock, &ShogiClock::timeUpdated);
        QSignalSpy sounds(&board, &GameBoard::piecePlaced);

        // 先手 1手目 (2000ms)
        LiveMatchDriver::MirrorMoveParams m1;
        m1.move = *UsiMove::parse(u"7g7f");
        m1.validateLegality = true;
        m1.spentMs = 2000;
        m1.clock = {std::pair<qint64, qint64>{58000, 60000}, Turn::White, true};
        m1.notifyPieceSound = true;
        const auto c1 = driver.commitMirrorMove(m1);
        QVERIFY(c1.has_value());
        QCOMPARE(timeUpdated.count(), 1);
        QCOMPARE(sounds.count(), 1);
        QCOMPARE(driver.spentTotalMs(Turn::Black), 2000LL);
        QCOMPARE(driver.spentTotalMs(Turn::White), 0LL);

        // 不正手は拒否され、状態・累計・シンクを汚さない
        LiveMatchDriver::MirrorMoveParams illegal;
        illegal.move = *UsiMove::parse(u"7g7f");
        illegal.validateLegality = true;
        illegal.spentMs = 5000;
        illegal.clock = {std::pair<qint64, qint64>{58000, 55000}, Turn::Black, true};
        QVERIFY(!driver.commitMirrorMove(illegal).has_value());
        QCOMPARE(driver.currentPly(), 1);
        QCOMPARE(driver.spentTotalMs(Turn::White), 0LL);

        // 後手 2手目 (3000ms)、先手 3手目 (4000ms) → 先手累計 6000ms
        LiveMatchDriver::MirrorMoveParams m2;
        m2.move = *UsiMove::parse(u"3c3d");
        m2.spentMs = 3000;
        m2.clock = {std::pair<qint64, qint64>{58000, 57000}, Turn::Black, true};
        m2.notifyPieceSound = false;
        QVERIFY(driver.commitMirrorMove(m2).has_value());
        QCOMPARE(sounds.count(), 1);

        LiveMatchDriver::MirrorMoveParams m3;
        m3.move = *UsiMove::parse(u"2g2f");
        m3.spentMs = 4000;
        m3.clock = {std::pair<qint64, qint64>{54000, 57000}, Turn::White, true};
        QVERIFY(driver.commitMirrorMove(m3).has_value());
        QCOMPARE(driver.spentTotalMs(Turn::Black), 6000LL);
        QCOMPARE(driver.spentTotalMs(Turn::White), 3000LL);
        QCOMPARE(sink.records.size(), 3);
        QCOMPARE(sink.records.last().time.toText(), QStringLiteral("00:04/00:00:06"));
        QVERIFY(driver.usiPosition().has_value());
        QCOMPARE(driver.usiPosition()->command(), QStringLiteral("position startpos moves 7g7f 3c3d 2g2f"));
    }

    void finishMatch_isIdempotentAndPreservesOrder()
    {
        GameBoard board;
        ShogiClock clock;
        AppActivityState activity;
        QStringList events;
        RecordingSink sink;
        sink.events = &events;

        LiveMatchDriver driver({&board, &clock, &activity, this});
        driver.setRecordSink(&sink);

        LiveMatchDriver::StartParams start;
        start.activity = AppActivityState::Activity::DuringP2pGame;
        start.initialRecord.startSfen = SfenUtils::hirateSfen();
        driver.beginMatch(start);

        connect(&activity, &AppActivityState::changed, this, [&events, &activity]() {
            if (activity.activity() == AppActivityState::Activity::Idle) {
                events.append(QStringLiteral("activityIdle"));
            }
        });

        const MatchGameEndInfo info{MatchCause::Resignation, Turn::Black};
        const auto runFinish = [&]() {
            if (!driver.beginFinish()) return false;
            events.append(QStringLiteral("beforeAppend"));
            driver.appendEndingRecord(info, Turn::Black, /*commitClock=*/false, /*requireCanAppend=*/false);
            events.append(QStringLiteral("beforeFinish"));
            driver.completeFinish(/*autoSave=*/true, /*releaseActivity=*/true);
            return true;
        };

        QVERIFY(runFinish());
        QCOMPARE(events, QStringList({
            QStringLiteral("beforeAppend"),
            QStringLiteral("appendRecord"),
            QStringLiteral("beforeFinish"),
            QStringLiteral("finishRecord"),
            QStringLiteral("activityIdle"),
        }));
        QVERIFY(sink.finishedAutoSave);
        QCOMPARE(sink.finishCalls, 1);

        // 2回目は冪等に無視される
        events.clear();
        QVERIFY(!runFinish());
        QVERIFY(events.isEmpty());
        QCOMPARE(sink.finishCalls, 1);
    }

    void finishSteps_supportExplicitEndingEntryAndClockGameOver()
    {
        GameBoard board;
        ShogiClock clock;
        AppActivityState activity;
        RecordingSink sink;
        LiveMatchDriver driver({&board, &clock, &activity, this});
        driver.setRecordSink(&sink);

        LiveMatchDriver::StartParams start;
        start.activity = AppActivityState::Activity::DuringCsaGame;
        start.initialRecord.startSfen = SfenUtils::hirateSfen();
        driver.beginMatch(start);

        QVERIFY(driver.beginFinish(/*markClockGameOver=*/true));
        QVERIFY(clock.isGameOver());
        const RecordEntry explicitEntry = RecordEntry::ending(TerminalType::Resign, Turn::White);
        driver.appendEndingRecord(explicitEntry);
        driver.completeFinish(/*autoSave=*/false, /*releaseActivity=*/false);

        QCOMPARE(sink.records.size(), 1);
        QCOMPARE(sink.records.first().terminal, TerminalType::Resign);
        QCOMPARE(sink.records.first().mover, Turn::White);
        QVERIFY(!sink.finishedAutoSave);
        QCOMPARE(sink.finishCalls, 1);
        QCOMPARE(activity.activity(), AppActivityState::Activity::DuringCsaGame);
    }

    void undoPlies_restoresBoardRecordClockAndSinkAtomically()
    {
        GameBoard board;
        ShogiClock clock;
        AppActivityState activity;
        RecordingSink sink;
        LiveMatchDriver driver({&board, &clock, &activity, this});
        driver.setRecordSink(&sink);

        LiveMatchDriver::StartParams start;
        start.initialRecord.startSfen = SfenUtils::hirateSfen();
        driver.beginMatch(start);

        const auto e1 = board.applyMove(*UsiMove::parse(u"7g7f"), driver.lastMoveDestination());
        QVERIFY(e1 && driver.commitLocalMove(*e1));
        const auto e2 = board.applyMove(*UsiMove::parse(u"3c3d"), driver.lastMoveDestination());
        QVERIFY(e2 && driver.commitLocalMove(*e2));
        QCOMPARE(driver.currentPly(), 2);
        QCOMPARE(sink.records.size(), 2);

        QSignalSpy timeUpdated(&clock, &ShogiClock::timeUpdated);
        QVERIFY(driver.undoPlies(2));
        QCOMPARE(timeUpdated.count(), 1);
        QVERIFY(!driver.undoPlies(1));
        QCOMPARE(timeUpdated.count(), 1);
        QCOMPARE(driver.currentPly(), 0);
        QCOMPARE(sink.records.size(), 0);
        QCOMPARE(sink.undoneCount, 2);
        QCOMPARE(board.board()->position().toSfen(board.board()->currentPlayer(), 1), SfenUtils::hirateSfen());
        QVERIFY(driver.usiPosition().has_value());
        QCOMPARE(driver.usiPosition()->moves(), QStringList());
        QCOMPARE(driver.checkSennichite(), SennichiteDetector::Result::None);
    }

    /// インクリメンタル保持している UsiPosition と千日手履歴が commit / undo を通じて RecordLine と完全一致する
    void incrementalUsiPositionAndSennichiteTrackMoves()
    {
        GameBoard board;
        LiveMatchDriver driver({&board, nullptr, nullptr, this});

        LiveMatchDriver::StartParams start;
        start.initialRecord.startSfen = SfenUtils::hirateSfen();
        driver.beginMatch(start);

        const QStringList cycle = {
            QStringLiteral("2h3h"), QStringLiteral("8b7b"),
            QStringLiteral("3h2h"), QStringLiteral("7b8b"),
        };
        for (int rep = 0; rep < 3; ++rep) {
            for (const QString& token : cycle) {
                const auto mv = UsiMove::parse(token);
                QVERIFY(mv.has_value());
                const auto entry = board.applyMove(*mv, driver.lastMoveDestination());
                QVERIFY(entry && driver.commitLocalMove(*entry));
                QCOMPARE(driver.usiPosition(), driver.record().usiPosition(driver.currentPly()));
            }
        }
        // 3 サイクル（12 手）で開始局面が 4 回目 → 通常千日手
        QCOMPARE(driver.checkSennichite(), SennichiteDetector::Result::Draw);

        // 1 手戻すと千日手解消、UsiPosition も一致
        QVERIFY(driver.undoPlies(1));
        QCOMPARE(driver.usiPosition(), driver.record().usiPosition(driver.currentPly()));
        QCOMPARE(driver.checkSennichite(), SennichiteDetector::Result::None);
    }
};

QTEST_MAIN(TestLiveMatchDriver)
#include "tst_livematchdriver.moc"
