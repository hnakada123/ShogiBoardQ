/// @file tst_usiprotocolhandler.cpp
/// @brief UsiProtocolMachine（純粋状態機械）および UsiEngineSession（実プロセス統合）のユニットテスト

#include <QtTest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <algorithm>

#include "engineprocessmanager.h"
#include "kifupresentation.h"
#include "mock_engine_path.h"
#include "thinkinginfoformatter.h"
#include "usi.h"
#include "usienginesession.h"
#include "usiinfo.h"
#include "usilineparser.h"
#include "usimessages.h"
#include "usiprotocolmachine.h"

namespace {

UsiPosition usiPosition(const char* command)
{
    return UsiPosition::parse(QString::fromLatin1(command)).value_or(UsiPosition{});
}

UsiBestMove bestAt(const QSignalSpy& spy, qsizetype index)
{
    return qvariant_cast<UsiBestMove>(spy.at(index).at(0));
}

UsiGoTime byoyomi(qint64 btime, qint64 byoyomiMs)
{
    UsiGoTime time;
    time.btime = btime;
    time.byoyomi = byoyomiMs;
    time.useByoyomi = true;
    return time;
}

template <typename EffectT>
int countEffect(const UsiEffects& effects)
{
    return static_cast<int>(std::count_if(effects.begin(), effects.end(), [](const UsiEffect& e) {
        return std::holds_alternative<EffectT>(e);
    }));
}

template <typename EffectT>
const EffectT* firstEffect(const UsiEffects& effects)
{
    for (const UsiEffect& e : effects) {
        if (const auto* p = std::get_if<EffectT>(&e)) return p;
    }
    return nullptr;
}

QStringList commandsIn(const UsiEffects& effects)
{
    QStringList out;
    for (const UsiEffect& e : effects) {
        if (const auto* cmd = std::get_if<UsiEffectSendCommand>(&e)) out.append(cmd->command);
    }
    return out;
}

} // namespace

class TestUsiProtocolHandler : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;

private:
    static QString mockEngine()
    {
        return MockEnginePath::usiMatch();
    }

    static bool startSession(UsiEngineSession& session)
    {
        QSignalSpy ready(&session, &UsiEngineSession::ready);
        session.startAsync(mockEngine(), QStringLiteral("SessionTest"));
        return ready.wait(5000) || !ready.isEmpty();
    }

    static QStringList sentCommands(const QSignalSpy& spy)
    {
        QStringList sent;
        for (const auto& args : spy) sent.append(args.first().toString());
        return sent;
    }

    static UsiSearchRequest infiniteSearch(const char* command)
    {
        UsiSearchRequest request;
        request.position = usiPosition(command);
        request.go = UsiGo::infinite();
        return request;
    }

    static void makeMachineReady(UsiProtocolMachine& machine)
    {
        machine.beginStartup(5000, false);
        machine.onProcessStarted();
        machine.onLineReceived(QStringLiteral("usiok"), 0);
        machine.onLineReceived(QStringLiteral("readyok"), 0);
    }

    static UsiEffects startSearchOnMachine(UsiProtocolMachine& machine, const UsiPosition& pos, const UsiGo& go,
                                           qint64 nowMs = 100)
    {
        UsiSearchRequest req;
        req.position = pos;
        req.go = go;
        UsiEffects effects;
        const bool ok = machine.startSearch(req, false, nowMs, effects);
        Q_ASSERT(ok);
        return effects;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qRegisterMetaType<UsiInfo>();
        qRegisterMetaType<UsiBestMove>();
        qRegisterMetaType<UsiCheckmate>();
    }

    // ================================================================
    // 純粋状態機械 (UsiProtocolMachine) の状態遷移
    // ================================================================

    void initialState()
    {
        UsiProtocolMachine machine;
        QVERIFY(machine.isIdle());
        QVERIFY(!machine.isInitializing());
        QVERIFY(!machine.isInitialized());
        QVERIFY(!machine.isReady());
        QVERIFY(!machine.isSearching());
        QVERIFY(!machine.isPonderEnabled());
    }

    void stateFollowsLifecycle()
    {
        UsiProtocolMachine machine;
        auto e1 = machine.beginStartup(5000, false);
        QVERIFY(std::holds_alternative<UsiStateStartingProcess>(machine.state()));
        QVERIFY(machine.isInitializing());
        QVERIFY(!machine.isInitialized());
        QCOMPARE(firstEffect<UsiEffectArmTimer>(e1)->timeoutMs, 5000);

        auto e2 = machine.onProcessStarted();
        QVERIFY(std::holds_alternative<UsiStateHandshaking>(machine.state()));
        QCOMPARE(commandsIn(e2), QStringList({QStringLiteral("usi")}));

        auto e3 = machine.onLineReceived(QStringLiteral("usiok"), 10);
        QVERIFY(std::holds_alternative<UsiStateHandshaking>(machine.state()));
        QVERIFY(commandsIn(e3).contains(QStringLiteral("isready")));

        auto e4 = machine.onLineReceived(QStringLiteral("readyok"), 20);
        QVERIFY(machine.isReady());
        QVERIFY(machine.isInitialized());
        QCOMPARE(countEffect<UsiEffectEmitReady>(e4), 1);
        QCOMPARE(commandsIn(e4), QStringList({QStringLiteral("usinewgame")}));

        auto e5 = startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite(), 100);
        QVERIFY(std::holds_alternative<UsiStateSearching>(machine.state()));
        QCOMPARE(machine.searchMode(), UsiSearchMode::Main);
        QCOMPARE(commandsIn(e5), QStringList({QStringLiteral("position startpos"), QStringLiteral("go infinite")}));

        auto e6 = machine.stop();
        QVERIFY(std::holds_alternative<UsiStateStoppingUser>(machine.state()));
        QCOMPARE(commandsIn(e6), QStringList({QStringLiteral("stop")}));

        auto e7 = machine.onLineReceived(QStringLiteral("bestmove 7g7f"), 150);
        QVERIFY(machine.isReady());
        QCOMPARE(countEffect<UsiEffectEmitBestMove>(e7), 1);
        QCOMPARE(countEffect<UsiEffectEmitSearchEnded>(e7), 1);
        QVERIFY(firstEffect<UsiEffectEmitBestMove>(e7)->result.stopped);
        QCOMPARE(firstEffect<UsiEffectEmitBestMove>(e7)->result.elapsedMs, 50);

        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::mate(1000), 200);
        QCOMPARE(machine.searchMode(), UsiSearchMode::Mate);
        auto e8 = machine.onLineReceived(QStringLiteral("checkmate nomate"), 250);
        QVERIFY(machine.isReady());
        QCOMPARE(countEffect<UsiEffectEmitCheckmate>(e8), 1);

        auto e9 = machine.quit();
        QVERIFY(machine.isIdle());
        QCOMPARE(countEffect<UsiEffectStopProcess>(e9), 1);
    }

    void launchOptionsAreSentAfterUsiOk()
    {
        UsiProtocolMachine machine;
        EngineProfileStore::LaunchOptions launch;
        launch.options = {{QStringLiteral("Threads"), QStringLiteral("4"), false},
                          {QStringLiteral("ClearHash"), QString(), true},
                          {QStringLiteral("Unreported"), QStringLiteral("1"), false}};
        launch.ponderEnabled = true;
        launch.sendUnreportedPonder = false;
        machine.setLaunchOptions(launch);
        QVERIFY(machine.isPonderEnabled());

        machine.beginStartup(5000, false);
        machine.onProcessStarted();
        machine.onLineReceived(QStringLiteral("option name Threads type spin default 1 min 1 max 16"), 0);
        machine.onLineReceived(QStringLiteral("option name ClearHash type button"), 0);
        const UsiEffects effects = machine.onLineReceived(QStringLiteral("usiok"), 0);
        const QStringList sent = commandsIn(effects);
        QVERIFY(sent.contains(QStringLiteral("setoption name Threads value 4")));
        QVERIFY(sent.contains(QStringLiteral("setoption name ClearHash")));
        QVERIFY(!sent.join(QLatin1Char('\n')).contains(QStringLiteral("Unreported")));
        QVERIFY(!sent.join(QLatin1Char('\n')).contains(QStringLiteral("USI_Ponder")));
    }

    void ponderSendsTimeAndSwitchesOnHit()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        const UsiGoTime goTime = byoyomi(290000, 4750);
        const UsiEffects e1 = startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::ponder(goTime), 100);
        QCOMPARE(machine.searchMode(), UsiSearchMode::Ponder);
        QVERIFY(machine.isPondering());
        QCOMPARE(commandsIn(e1).last(), QStringLiteral("go ponder btime 290000 wtime 0 byoyomi 4750"));

        UsiEffects e2;
        QVERIFY(machine.sendPonderHit(180, e2));
        QCOMPARE(machine.searchMode(), UsiSearchMode::Main);
        QVERIFY(!machine.isPondering());
        QCOMPARE(commandsIn(e2), QStringList({QStringLiteral("ponderhit")}));

        const UsiEffects e3 = machine.onLineReceived(QStringLiteral("bestmove 7g7f"), 220);
        const auto* bm = firstEffect<UsiEffectEmitBestMove>(e3);
        QVERIFY(bm);
        QCOMPARE(bm->result.elapsedMs, 40);
        QVERIFY(!bm->result.pondering);
        QVERIFY(!bm->result.stopped);
    }

    void ponderSendsIncrements()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        UsiGoTime goTime;
        goTime.btime = 1000;
        goTime.wtime = 2000;
        goTime.binc = 300;
        goTime.winc = 400;
        const UsiEffects e = startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::ponder(goTime));
        QCOMPARE(commandsIn(e).last(), QStringLiteral("go ponder btime 1000 wtime 2000 binc 300 winc 400"));
    }

    void startSearchEmitsPositionAndSearchStarted()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        const UsiEffects e1 = startSearchOnMachine(machine, usiPosition("position startpos moves 7g7f"), UsiGo::infinite());
        QCOMPARE(commandsIn(e1), QStringList({QStringLiteral("position startpos moves 7g7f"), QStringLiteral("go infinite")}));
        const auto* posEv = firstEffect<UsiEffectEmitPositionChanged>(e1);
        QVERIFY(posEv);
        QCOMPARE(posEv->position.sideToMove(), Turn::White);
        QCOMPARE(posEv->position.lastMove()->toString(), QStringLiteral("7g7f"));
        QCOMPARE(countEffect<UsiEffectEmitSearchStarted>(e1), 1);
        machine.onLineReceived(QStringLiteral("bestmove 3c3d"), 200);

        const UsiEffects e2 = startSearchOnMachine(machine, usiPosition("position sfen 7k1/9/9/9/9/9/9/9/K8 b RS 1"),
                                                   UsiGo::mate(3000));
        QCOMPARE(commandsIn(e2).last(), QStringLiteral("go mate 3000"));
        machine.onLineReceived(QStringLiteral("checkmate nomate"), 300);

        const UsiEffects e3 = startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::mate(0));
        QCOMPARE(commandsIn(e3).last(), QStringLiteral("go mate infinite"));
    }

    void discardedPonderResultIsMarked()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::ponder({}));
        machine.stop();
        const UsiEffects e1 = machine.onLineReceived(QStringLiteral("bestmove resign"), 150);
        const auto* bm1 = firstEffect<UsiEffectEmitBestMove>(e1);
        QVERIFY(bm1);
        QVERIFY(bm1->result.pondering);
        QVERIFY(bm1->result.stopped);
        QCOMPARE(bm1->result.special, SpecialMove::Resign);

        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::ponder({}));
        UsiEffects hitEffects;
        QVERIFY(machine.sendPonderHit(200, hitEffects));
        const UsiEffects e2 = machine.onLineReceived(QStringLiteral("bestmove resign"), 250);
        const auto* bm2 = firstEffect<UsiEffectEmitBestMove>(e2);
        QVERIFY(bm2);
        QVERIFY(!bm2->result.pondering);
        QVERIFY(!bm2->result.stopped);
    }

    void stoppedPonderCannotBeHit_data()
    {
        QTest::addColumn<QString>("result");
        QTest::newRow("move") << QStringLiteral("bestmove 3c3d ponder 2f2e");
        QTest::newRow("resign") << QStringLiteral("bestmove resign");
        QTest::newRow("win") << QStringLiteral("bestmove win");
    }

    void stoppedPonderCannotBeHit()
    {
        QFETCH(QString, result);
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::ponder({}));
        const UsiEffects stop1 = machine.stop();
        QCOMPARE(commandsIn(stop1), QStringList({QStringLiteral("stop")}));
        QVERIFY(std::holds_alternative<UsiStateStoppingUser>(machine.state()));

        UsiEffects hitEffects;
        QVERIFY(!machine.sendPonderHit(150, hitEffects));
        QVERIFY(hitEffects.empty());
        QVERIFY(machine.stop().empty()); // stop は重複送信しない

        const UsiEffects fin = machine.onLineReceived(result, 200);
        const auto* bm = firstEffect<UsiEffectEmitBestMove>(fin);
        QVERIFY(bm);
        QVERIFY(bm->result.pondering);
        QVERIFY(machine.isReady());

        QVERIFY(!machine.sendPonderHit(250, hitEffects));
        QVERIFY(machine.stop().empty());
    }

    void infoLine_parsedAndForwardedOnlyWhileSearching()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        // 探索外で届いた info は無視する
        QVERIFY(machine.onLineReceived(QStringLiteral("info depth 10 score cp 50 pv 7g7f"), 0).empty());

        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite());
        const UsiEffects e1 = machine.onLineReceived(
            QStringLiteral("info depth 20 seldepth 30 score cp 150 nodes 1000000 nps 500000 pv 7g7f 3c3d 2g2f"), 10);
        const auto* infoEv = firstEffect<UsiEffectEmitInfo>(e1);
        QVERIFY(infoEv);
        QCOMPARE(infoEv->info.depth, 20);
        QCOMPARE(infoEv->info.seldepth, 30);
        QVERIFY(infoEv->info.score.isCp());
        QCOMPARE(infoEv->info.score.value, 150);
        QCOMPARE(infoEv->info.nodes, 1000000LL);
        QCOMPARE(infoEv->info.pv, QStringList({QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")}));

        const UsiEffects e2 = machine.onLineReceived(QStringLiteral("info string evaluation started"), 20);
        const auto* infoEv2 = firstEffect<UsiEffectEmitInfo>(e2);
        QVERIFY(infoEv2);
        QCOMPARE(infoEv2->info.string, QStringLiteral("evaluation started"));
        QVERIFY(!infoEv2->info.hasPv());
    }

    void bestmoveCarriesSearchScore()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite());
        machine.onLineReceived(QStringLiteral("info depth 5 multipv 1 score cp 80 pv 2g2f 8c8d"), 10);
        machine.onLineReceived(QStringLiteral("info depth 5 multipv 2 score cp -40 pv 7g7f"), 20);
        machine.onLineReceived(QStringLiteral("info depth 6 multipv 1 score mate 3 pv 2g2f"), 30);
        const UsiEffects e1 = machine.onLineReceived(QStringLiteral("bestmove 2g2f ponder 8c8d"), 40);
        const auto* bm1 = firstEffect<UsiEffectEmitBestMove>(e1);
        QVERIFY(bm1);
        QCOMPARE(bm1->result.move, QStringLiteral("2g2f"));
        QCOMPARE(bm1->result.ponder, QStringLiteral("8c8d"));
        QVERIFY(bm1->result.score.isMate());
        QCOMPARE(bm1->result.score.value, 3);
        QVERIFY(bm1->result.baseSfen.startsWith(QStringLiteral("lnsgkgsnl")));

        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite());
        const UsiEffects e2 = machine.onLineReceived(QStringLiteral("bestmove 7g7f"), 50);
        QVERIFY(firstEffect<UsiEffectEmitBestMove>(e2)->result.score.isNone());
    }

    void bestmove_variants_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("move");
        QTest::addColumn<QString>("ponder");
        QTest::addColumn<int>("special");
        QTest::newRow("normal") << "bestmove 7g7f" << "7g7f" << "" << int(SpecialMove::None);
        QTest::newRow("ponder") << "bestmove 7g7f ponder 3c3d" << "7g7f" << "3c3d" << int(SpecialMove::None);
        QTest::newRow("promotion") << "bestmove 7g7f+" << "7g7f+" << "" << int(SpecialMove::None);
        QTest::newRow("drop-ponder") << "bestmove P*5e ponder 5d5e" << "P*5e" << "5d5e" << int(SpecialMove::None);
        QTest::newRow("tab") << "bestmove\t7g7f\tponder\t3c3d" << "7g7f" << "3c3d" << int(SpecialMove::None);
        QTest::newRow("extra-tokens") << "bestmove 7g7f ponder 3c3d extra garbage" << "7g7f" << "3c3d"
                                      << int(SpecialMove::None);
        QTest::newRow("empty-ponder") << "bestmove 2g2f ponder " << "2g2f" << "" << int(SpecialMove::None);
        QTest::newRow("non-usi") << "bestmove INVALID_MOVE" << "INVALID_MOVE" << "" << int(SpecialMove::None);
        QTest::newRow("resign") << "bestmove resign" << "resign" << "" << int(SpecialMove::Resign);
        QTest::newRow("win") << "bestmove win" << "win" << "" << int(SpecialMove::Win);
        QTest::newRow("resign-upper") << "bestmove RESIGN" << "RESIGN" << "" << int(SpecialMove::Resign);
    }

    void bestmove_variants()
    {
        QFETCH(QString, line);
        QFETCH(QString, move);
        QFETCH(QString, ponder);
        QFETCH(int, special);
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite(), 100);
        const UsiEffects e = machine.onLineReceived(line, 100);
        const auto* bm = firstEffect<UsiEffectEmitBestMove>(e);
        QVERIFY(bm);
        QCOMPARE(countEffect<UsiEffectEmitError>(e), 0);
        QCOMPARE(bm->result.move, move);
        QCOMPARE(bm->result.ponder, ponder);
        QCOMPARE(int(bm->result.special), special);
        QCOMPARE(bm->result.elapsedMs, 0);
    }

    void bestmove_withoutMoveIsError_data()
    {
        QTest::addColumn<QString>("line");
        QTest::newRow("no-token") << QStringLiteral("bestmove");
        QTest::newRow("whitespace") << QStringLiteral("bestmove   ");
    }

    void bestmove_withoutMoveIsError()
    {
        QFETCH(QString, line);
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite());
        const UsiEffects e = machine.onLineReceived(line, 100);
        QCOMPARE(countEffect<UsiEffectEmitBestMove>(e), 0);
        QCOMPARE(countEffect<UsiEffectEmitError>(e), 1);
        QCOMPARE(machine.lastErrorKind(), UsiErrorKind::ProtocolError);
    }

    void strayBestmoveAndCheckmateIgnoredWhenNotSearching()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        QVERIFY(machine.onLineReceived(QStringLiteral("bestmove 7g7f"), 0).empty());
        QVERIFY(machine.onLineReceived(QStringLiteral("checkmate nomate"), 0).empty());
        QVERIFY(machine.isReady());
    }

    void emptyPositionIsNotSearched()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        UsiEffects effects;
        QVERIFY(!machine.requestSearch(UsiSearchRequest{}, 0, effects));
        QVERIFY(effects.empty());
        QVERIFY(!machine.isSearching());

        UsiEngineSession session;
        QVERIFY(!session.search(UsiSearchRequest{}));
        QVERIFY(!session.isSearching());
    }

    void checkmate_variants_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<int>("result");
        QTest::addColumn<QStringList>("pv");
        QTest::newRow("solved") << "checkmate 5e5d 4a3b 5d5c" << int(UsiCheckmate::Result::Mate)
                                << QStringList{"5e5d", "4a3b", "5d5c"};
        QTest::newRow("single") << "checkmate G*5b" << int(UsiCheckmate::Result::Mate) << QStringList{"G*5b"};
        QTest::newRow("nomate") << "checkmate nomate" << int(UsiCheckmate::Result::NoMate) << QStringList{};
        QTest::newRow("NOMATE") << "checkmate NOMATE" << int(UsiCheckmate::Result::NoMate) << QStringList{};
        QTest::newRow("notimplemented") << "checkmate NotImplemented" << int(UsiCheckmate::Result::NotImplemented)
                                        << QStringList{};
        QTest::newRow("timeout") << "checkmate timeout" << int(UsiCheckmate::Result::Unknown) << QStringList{};
        QTest::newRow("unknown") << "checkmate Unknown" << int(UsiCheckmate::Result::Unknown) << QStringList{};
        QTest::newRow("empty") << "checkmate" << int(UsiCheckmate::Result::Unknown) << QStringList{};
        QTest::newRow("whitespace") << "checkmate   " << int(UsiCheckmate::Result::Unknown) << QStringList{};
    }

    void checkmate_variants()
    {
        QFETCH(QString, line);
        QFETCH(int, result);
        QFETCH(QStringList, pv);
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::mate(1000));
        const UsiEffects e = machine.onLineReceived(line, 100);
        const auto* cm = firstEffect<UsiEffectEmitCheckmate>(e);
        QVERIFY(cm);
        QCOMPARE(int(cm->result.result), result);
        QCOMPARE(cm->result.pv, pv);
    }

    void checkmateAfterStopIsMarked()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::mate(0));
        machine.stop();
        const UsiEffects e = machine.onLineReceived(QStringLiteral("checkmate 5e5d"), 100);
        const auto* cm = firstEffect<UsiEffectEmitCheckmate>(e);
        QVERIFY(cm);
        QVERIFY(cm->result.stopped);
    }

    void initializationRequiresFreshResponses()
    {
        UsiProtocolMachine machine;
        QVERIFY(machine.onLineReceived(QStringLiteral("usiok"), 0).empty());
        QVERIFY(machine.onLineReceived(QStringLiteral("readyok"), 0).empty());

        machine.beginStartup(5000, false);
        machine.onProcessStarted();
        QVERIFY(machine.onLineReceived(QStringLiteral("readyok"), 0).empty());
        QVERIFY(machine.isInitializing());
        machine.onLineReceived(QStringLiteral("  usiok"), 0);
        QVERIFY(machine.isInitializing());
        const UsiEffects e = machine.onLineReceived(QStringLiteral("readyok "), 0);
        QCOMPARE(countEffect<UsiEffectEmitReady>(e), 1);
        QVERIFY(machine.isReady());
        QVERIFY(machine.onLineReceived(QStringLiteral("readyok"), 0).empty());
    }

    void initializationUntilUsiOk()
    {
        UsiProtocolMachine machine;
        machine.beginStartup(5000, true);
        const UsiEffects startE = machine.onProcessStarted();
        QCOMPARE(commandsIn(startE), QStringList({QStringLiteral("usi")}));

        machine.onLineReceived(QStringLiteral("id name Mock Engine 1.0"), 0);
        machine.onLineReceived(QStringLiteral("id author someone"), 0);
        machine.onLineReceived(QStringLiteral("option name Multi PV type spin default 1 min 1 max 500"), 0);
        machine.onLineReceived(QStringLiteral("option name Broken"), 0);
        const UsiEffects okE = machine.onLineReceived(QStringLiteral("usiok"), 0);
        QCOMPARE(countEffect<UsiEffectEmitReady>(okE), 1);
        QVERIFY(commandsIn(okE).isEmpty()); // isready を送らない
        QVERIFY(machine.isReady());
        QCOMPARE(machine.reportedEngineName(), QStringLiteral("Mock Engine 1.0"));
        QCOMPARE(machine.reportedEngineAuthor(), QStringLiteral("someone"));
        QCOMPARE(machine.reportedOptionLines(),
                 QStringList({QStringLiteral("option name Multi PV type spin default 1 min 1 max 500"),
                              QStringLiteral("option name Broken")}));
        const auto multiPv = machine.reportedOption(QStringLiteral("Multi PV"));
        QVERIFY(multiPv);
        QCOMPARE(multiPv->max, QStringLiteral("500"));
        QCOMPARE(multiPv->currentValue, QStringLiteral("1"));
        QVERIFY(!machine.reportedOption(QStringLiteral("Broken")));
    }

    void initializationTimeout_data()
    {
        QTest::addColumn<bool>("receivedUsiOk");
        QTest::newRow("usiok-timeout") << false;
        QTest::newRow("readyok-timeout") << true;
    }

    void initializationTimeout()
    {
        QFETCH(bool, receivedUsiOk);
        UsiProtocolMachine machine;
        machine.beginStartup(30, false);
        machine.onProcessStarted();
        if (receivedUsiOk) machine.onLineReceived(QStringLiteral("usiok"), 0);
        const UsiEffects e = machine.onPhaseTimerFired(QStringLiteral("mock"));
        QCOMPARE(countEffect<UsiEffectEmitError>(e), 1);
        QCOMPARE(countEffect<UsiEffectStopProcess>(e), 1);
        QCOMPARE(machine.lastErrorKind(), UsiErrorKind::HandshakeTimeout);
        QVERIFY(!machine.isInitializing());
        QVERIFY(!machine.isInitialized());
        // 期限後の応答を採用しない
        QVERIFY(machine.onLineReceived(QStringLiteral("usiok"), 0).empty());
        QVERIFY(machine.onLineReceived(QStringLiteral("readyok"), 0).empty());
    }

    /// readyok は usiok より長く待てる。エンジンは isready で評価関数を読み、大きな置換表を用意する
    void readyOkHasItsOwnTimeout()
    {
        const auto timerIn = [](const UsiEffects& effects) {
            int ms = -1;
            for (const UsiEffect& effect : effects)
                if (const auto* timer = std::get_if<UsiEffectArmTimer>(&effect)) ms = timer->timeoutMs;
            return ms;
        };
        UsiProtocolMachine machine;
        QCOMPARE(timerIn(machine.beginStartup(5000, false, 30000)), 5000);
        QCOMPARE(timerIn(machine.onProcessStarted()), 5000);
        QCOMPARE(timerIn(machine.onLineReceived(QStringLiteral("usiok"), 0)), 30000);

        // 決めなければ、usiok と同じ
        UsiProtocolMachine same;
        same.beginStartup(700, false);
        same.onProcessStarted();
        QCOMPARE(timerIn(same.onLineReceived(QStringLiteral("usiok"), 0)), 700);
    }

    void commandsAreFormatted()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        QCOMPARE(commandsIn(machine.sendSetOption(QStringLiteral("USI_Hash"), QStringLiteral("256"))),
                 QStringList({QStringLiteral("setoption name USI_Hash value 256")}));
        QCOMPARE(commandsIn(machine.sendGameOver(GameOverResult::Lose)),
                 QStringList({QStringLiteral("gameover lose")}));
        QCOMPARE(commandsIn(machine.sendConsoleCommand(QStringLiteral("d"))),
                 QStringList({QStringLiteral("d")}));
    }

    void unknownAndEmptyLinesAreIgnored_data()
    {
        QTest::addColumn<QString>("line");
        QTest::newRow("empty") << QString();
        QTest::newRow("whitespace") << QStringLiteral("   ");
        QTest::newRow("unknown") << QStringLiteral("unknowncommand some data");
        QTest::newRow("prefix") << QStringLiteral("bestmovex 7g7f");
        QTest::newRow("binary") << QStringLiteral("\x01\x02\x03");
        QTest::newRow("long") << QString(10000, QLatin1Char('x'));
    }

    void unknownAndEmptyLinesAreIgnored()
    {
        QFETCH(QString, line);
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        QVERIFY(machine.onLineReceived(line, 0).empty());
    }

    // ================================================================
    // Phase 2B 欠陥修正のリグレッションテスト
    // ================================================================

    /// 初期化後の recoverAfterTimeout(sendUsiNewGame=false) は Syncing へ移り、readyok で Ready へ戻る。
    /// タイムアウト・キャンセル後の遅延 readyok は全生存状態で消費される
    void readySyncAndUniversalStaleReadyOkConsumption()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);

        const UsiEffects e1 = machine.recoverAfterTimeout(500, 500, false);
        QVERIFY(machine.isSyncing());
        QCOMPARE(commandsIn(e1), QStringList({QStringLiteral("isready")}));
        const UsiEffects e2 = machine.onLineReceived(QStringLiteral("readyok"), 0);
        QVERIFY(machine.isReady());
        QCOMPARE(countEffect<UsiEffectEmitRecoveryFinished>(e2), 1);
        QVERIFY(firstEffect<UsiEffectEmitRecoveryFinished>(e2)->ok);
        QVERIFY(commandsIn(e2).isEmpty());

        // タイムアウト時は errorOccurred を出さず recoveryFinished(false) で Ready へ戻る
        (void)machine.recoverAfterTimeout(30, 30, false);
        const UsiEffects e4 = machine.onPhaseTimerFired(QStringLiteral("mock"));
        QVERIFY(machine.isReady());
        QCOMPARE(countEffect<UsiEffectEmitError>(e4), 0);
        QCOMPARE(countEffect<UsiEffectEmitRecoveryFinished>(e4), 1);
        QVERIFY(!firstEffect<UsiEffectEmitRecoveryFinished>(e4)->ok);

        // Ready 状態（あるいは探索中）で届いた遅延 readyok を消費し、次の Syncing を誤完了させない
        QVERIFY(machine.onLineReceived(QStringLiteral("readyok"), 0).empty());
        (void)machine.recoverAfterTimeout(500, 500, false);
        const UsiEffects e6 = machine.onLineReceived(QStringLiteral("readyok"), 0);
        QVERIFY(machine.isReady());
        QVERIFY(firstEffect<UsiEffectEmitRecoveryFinished>(e6)->ok);

        // Syncing 中の cancelCurrentOperation → 直後の次回 Syncing で 1つ目の readyok が消費される
        (void)machine.recoverAfterTimeout(500, 500, false);
        machine.cancelCurrentOperation();
        QVERIFY(machine.isReady());
        (void)machine.recoverAfterTimeout(500, 500, false);
        QVERIFY(machine.onLineReceived(QStringLiteral("readyok"), 0).empty());
        QVERIFY(machine.isSyncing());
        const UsiEffects e9 = machine.onLineReceived(QStringLiteral("readyok"), 0);
        QVERIFY(machine.isReady());
        QVERIFY(firstEffect<UsiEffectEmitRecoveryFinished>(e9)->ok);
    }

    /// cancelCurrentOperation() が探索中なら stop を1回だけ送り、kStopReplyMs タイマーを張る（ハング防止）
    void cancelCurrentOperationArmsStopTimeoutAndDeduplicatesStop()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite());

        const UsiEffects e1 = machine.cancelCurrentOperation();
        QVERIFY(std::holds_alternative<UsiStateStoppingCancel>(machine.state()));
        QCOMPARE(commandsIn(e1), QStringList({QStringLiteral("stop")}));
        QCOMPARE(firstEffect<UsiEffectArmTimer>(e1)->timeoutMs, UsiSearchRequest::kStopReplyMs);
        QCOMPARE(countEffect<UsiEffectEmitSearchDiscarded>(e1), 1);

        // 二重送信しない
        QVERIFY(commandsIn(machine.stop()).isEmpty());
        QVERIFY(commandsIn(machine.cancelCurrentOperation()).isEmpty());

        // 無応答のままタイマー満了すると StopTimeout でプロセス停止＋エラー
        const UsiEffects e2 = machine.onPhaseTimerFired(QStringLiteral("mock"));
        QCOMPARE(machine.lastErrorKind(), UsiErrorKind::StopTimeout);
        QCOMPARE(countEffect<UsiEffectStopProcess>(e2), 1);
        QCOMPARE(countEffect<UsiEffectEmitError>(e2), 1);
        QVERIFY(!machine.isSearching());
    }

    /// ソフト復旧中の stop タイムアウトはプロセスを止めてゾンビ Stopping を残さず recoveryFinished(false) を返す
    void recoveryStopTimeoutKillsHungProcessAndLeavesNoZombieStopping()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite());

        const UsiEffects e1 = machine.recoverAfterTimeout(500, 1000, true);
        QVERIFY(machine.isRecovering());
        QCOMPARE(commandsIn(e1), QStringList({QStringLiteral("stop")}));
        QCOMPARE(firstEffect<UsiEffectArmTimer>(e1)->timeoutMs, 500);

        const UsiEffects e2 = machine.onPhaseTimerFired(QStringLiteral("mock"));
        QVERIFY(!machine.isRecovering());
        QVERIFY(!machine.isSearching());
        QCOMPARE(countEffect<UsiEffectStopProcess>(e2), 1);
        QCOMPARE(countEffect<UsiEffectEmitError>(e2), 0);
        QCOMPARE(countEffect<UsiEffectEmitRecoveryFinished>(e2), 1);
        QVERIFY(!firstEffect<UsiEffectEmitRecoveryFinished>(e2)->ok);
    }

    /// finishGame は探索中なら stop → gameover → StopProcess を原子的に発行する
    void finishGameStopsSearchSendsGameOverAndQuits()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::infinite());

        const UsiEffects e = machine.finishGame(GameOverResult::Lose);
        QCOMPARE(commandsIn(e), QStringList({QStringLiteral("stop"), QStringLiteral("gameover lose")}));
        QCOMPARE(countEffect<UsiEffectStopProcess>(e), 1);
        QCOMPARE(countEffect<UsiEffectEmitSearchDiscarded>(e), 1);
        QVERIFY(machine.isIdle());
    }

    /// 詰み探索の resetHashBefore は前の探索完了後・次探索の position 直前に usinewgame を送る
    void mateSearchResetHashBeforeRunsAfterPreviousSearchEnds()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::mate(1000));

        UsiEffects reqEffects;
        QVERIFY(machine.requestSearch(UsiSearchRequest::mate(usiPosition("position startpos moves 7g7f"), 1000, true),
                                      150, reqEffects));
        // 前の探索が止まるまでは usinewgame を送らない
        QVERIFY(std::holds_alternative<UsiStateStoppingForNext>(machine.state()));
        QCOMPARE(commandsIn(reqEffects), QStringList({QStringLiteral("stop")}));

        const UsiEffects finEffects = machine.onLineReceived(QStringLiteral("checkmate nomate"), 200);
        const auto* queued = firstEffect<UsiEffectStartQueuedSearch>(finEffects);
        QVERIFY(queued);
        QVERIFY(queued->queued.request.sendUsiNewGameBefore);

        UsiEffects startEffects;
        QVERIFY(machine.startSearch(queued->queued.request, false, 210, startEffects));
        QCOMPARE(commandsIn(startEffects),
                 QStringList({QStringLiteral("usinewgame"), QStringLiteral("position startpos moves 7g7f"),
                              QStringLiteral("go mate 1000")}));
    }

    /// ponderhit に応答期限を渡すと単一フェーズタイマーが張られ、無応答時は searchTimedOut が通知される
    void ponderHitArmsSinglePhaseTimer()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        startSearchOnMachine(machine, usiPosition("position startpos"), UsiGo::ponder({}), 100);
        UsiEffects hitEffects;
        QVERIFY(machine.sendPonderHit(150, hitEffects, 2500));
        QCOMPARE(commandsIn(hitEffects), QStringList({QStringLiteral("ponderhit")}));
        const auto* arm = firstEffect<UsiEffectArmTimer>(hitEffects);
        QVERIFY(arm);
        QCOMPARE(arm->timeoutMs, 2500);

        const UsiEffects timeoutEffects = machine.onPhaseTimerFired(QStringLiteral("mock"));
        QCOMPARE(countEffect<UsiEffectEmitSearchTimedOut>(timeoutEffects), 1);
    }

    // ================================================================
    // フォーマッタ連携 & 実プロセス統合 (UsiEngineSession)
    // ================================================================

    void abandonedSearchDropsBufferedInfo()
    {
        Usi engine;
        UsiEngineSession* session = engine.session();
        session->simulateReadyForTesting();
        QSignalSpy rows(engine.thinking(), &ThinkingInfoFormatter::thinkingInfoUpdated);
        QVERIFY(session->search(infiniteSearch("position startpos")));
        session->injectLineForTesting(QStringLiteral("info depth 3 multipv 1 score cp 10 pv 7g7f"));
        session->cancelSearch();
        QTest::qWait(200);
        QCOMPARE(rows.count(), 0);

        session->injectLineForTesting(QStringLiteral("bestmove 7g7f"));
        QVERIFY(session->search(infiniteSearch("position startpos moves 7g7f")));
        session->injectLineForTesting(QStringLiteral("info depth 3 multipv 1 score cp 10 pv 3c3d"));
        QTRY_COMPARE(rows.count(), 1);
    }

    void ponderPvUsesPredictedMoveForSameSquare()
    {
        ThinkingInfoFormatter formatter;
        formatter.setSearchPosition(usiPosition("position sfen 4k4/9/9/4p4/9/9/9/4R4/4K4 w - 1 moves 5d5e"));
        QSignalSpy rows(&formatter, &ThinkingInfoFormatter::thinkingInfoUpdated);
        formatter.processInfo(*UsiLineParser::parseInfo(QStringLiteral("info depth 3 score cp 500 pv 5h5e 5a4b")));
        QCOMPARE(rows.count(), 1);
        const auto row = qvariant_cast<ThinkingInfoRow>(rows.at(0).at(0));
        const QString pv = KifuPresentation::pv(row.pv);
        QVERIFY2(pv.startsWith(QStringLiteral("▲同飛(58)")), qPrintable(pv));
    }

    void checkmate_solved_addsThinkingRow()
    {
        UsiEngineSession session;
        session.simulateReadyForTesting();
        ThinkingInfoFormatter formatter;
        connect(&session, &UsiEngineSession::positionChanged, &formatter, &ThinkingInfoFormatter::setSearchPosition);
        connect(&session, &UsiEngineSession::checkmateReceived, &formatter, &ThinkingInfoFormatter::presentCheckmate);
        QSignalSpy rows(&formatter, &ThinkingInfoFormatter::thinkingInfoUpdated);

        QVERIFY(session.search(UsiSearchRequest::mate(usiPosition("position sfen 7k1/9/9/9/9/9/9/9/K8 b RS 1"), 1000)));
        session.injectLineForTesting(QStringLiteral("checkmate S*1b 2a3a R*2a"));

        QCOMPARE(rows.count(), 1);
        const auto row = qvariant_cast<ThinkingInfoRow>(rows.at(0).at(0));
        QVERIFY(row.score.isMate());
        QCOMPARE(row.score.value, 3);
        QCOMPARE(KifuPresentation::pv(row.pv), QStringLiteral("▲１二銀打△３一玉(21)▲２一飛打"));
        QCOMPARE(row.pv.usiText(), QStringLiteral("S*1b 2a3a R*2a"));
    }

    void sessionSearchWhileSearchingKeepsLatest()
    {
        qputenv("SBQ_MATCH_REPLY_DELAY_MS", "5000");
        UsiEngineSession session;
        QVERIFY(startSession(session));
        QSignalSpy commands(session.process(), &EngineProcessManager::commandSent);
        QSignalSpy bestmove(&session, &UsiEngineSession::bestMoveReceived);
        QVERIFY(session.search(infiniteSearch("position startpos")));
        QVERIFY(session.search(infiniteSearch("position startpos moves 7g7f")));
        UsiSearchRequest latest = infiniteSearch("position startpos moves 2g2f");
        latest.options = {{QStringLiteral("MultiPV"), QStringLiteral("2")}};
        QVERIFY(session.search(latest));
        QTRY_VERIFY(sentCommands(commands).contains(QStringLiteral("position startpos moves 2g2f")));
        session.stop();
        QTRY_COMPARE(bestmove.count(), 1);
        qunsetenv("SBQ_MATCH_REPLY_DELAY_MS");
        QVERIFY(bestAt(bestmove, 0).baseSfen.contains(QStringLiteral("PPPPPPP1P")));
        const QStringList sent = sentCommands(commands);
        QCOMPARE(sent, QStringList({QStringLiteral("position startpos"), QStringLiteral("go infinite"),
                                    QStringLiteral("stop"), QStringLiteral("setoption name MultiPV value 2"),
                                    QStringLiteral("position startpos moves 2g2f"), QStringLiteral("go infinite"),
                                    QStringLiteral("stop")}));
    }

    void sessionStopBeforeQueuedSearchStarts()
    {
        UsiEngineSession session;
        QSignalSpy ready(&session, &UsiEngineSession::ready);
        session.startAsync(mockEngine(), QStringLiteral("SessionTest"));
        QVERIFY(session.isInitializing());
        QSignalSpy commands(session.process(), &EngineProcessManager::commandSent);
        QSignalSpy bestmove(&session, &UsiEngineSession::bestMoveReceived);
        qputenv("SBQ_MATCH_REPLY_DELAY_MS", "5000");
        QVERIFY(session.search(infiniteSearch("position startpos")));
        session.stop();
        QTRY_COMPARE(bestmove.count(), 1);
        qunsetenv("SBQ_MATCH_REPLY_DELAY_MS");
        const QStringList sent = sentCommands(commands);
        const qsizetype go = sent.indexOf(QStringLiteral("go infinite"));
        QVERIFY(go > 0);
        QCOMPARE(sent.at(go + 1), QStringLiteral("stop"));
        QVERIFY(bestAt(bestmove, 0).stopped);
    }

    void sessionCancelSearchDropsResult()
    {
        qputenv("SBQ_MATCH_REPLY_DELAY_MS", "5000");
        UsiEngineSession session;
        QVERIFY(startSession(session));
        QSignalSpy bestmove(&session, &UsiEngineSession::bestMoveReceived);
        QSignalSpy ended(&session, &UsiEngineSession::searchEnded);
        QVERIFY(session.search(infiniteSearch("position startpos")));
        session.cancelSearch();
        QTRY_COMPARE(ended.count(), 1);
        qunsetenv("SBQ_MATCH_REPLY_DELAY_MS");
        QCOMPARE(bestmove.count(), 0);
        QVERIFY(!session.isSearching());
    }

    void sessionUnansweredStopIsError()
    {
        qputenv("SBQ_MATCH_REPLY_DELAY_MS", "60000");
        qputenv("SBQ_MATCH_STOP_DELAY_MS", "60000");
        UsiEngineSession session;
        QVERIFY(startSession(session));
        QSignalSpy errors(&session, &UsiEngineSession::errorOccurred);
        QVERIFY(session.search(infiniteSearch("position startpos")));
        QVERIFY(session.search(infiniteSearch("position startpos moves 7g7f")));
        QTRY_VERIFY_WITH_TIMEOUT(errors.count() == 1, UsiSearchRequest::kStopReplyMs + 3000);
        qunsetenv("SBQ_MATCH_REPLY_DELAY_MS");
        qunsetenv("SBQ_MATCH_STOP_DELAY_MS");
        QVERIFY(!session.isRunning() || !session.isSearching());
    }

    void sessionSoftRecoveryReusesProcessAfterTimeout()
    {
        qputenv("SBQ_MATCH_REPLY_DELAY_MS", "5000");
        UsiEngineSession session;
        QVERIFY(startSession(session));
        QSignalSpy errors(&session, &UsiEngineSession::errorOccurred);
        QSignalSpy recovered(&session, &UsiEngineSession::recoveryFinished);
        QSignalSpy bestmove(&session, &UsiEngineSession::bestMoveReceived);

        QVERIFY(session.search(infiniteSearch("position startpos")));
        session.recoverAfterTimeoutAsync(2000, 2000, true);
        QTRY_COMPARE_WITH_TIMEOUT(recovered.count(), 1, 5000);
        qunsetenv("SBQ_MATCH_REPLY_DELAY_MS");

        QVERIFY(recovered.first().first().toBool());
        QCOMPARE(errors.count(), 0);
        QCOMPARE(bestmove.count(), 0);
        QVERIFY(session.isRunning());
        QVERIFY(session.isReady());

        QVERIFY(session.search(infiniteSearch("position startpos")));
        QTRY_COMPARE_WITH_TIMEOUT(bestmove.count(), 1, 5000);
        QCOMPARE(errors.count(), 0);
    }

    /// finishGame と quit は実際に送った quit を commandSent で通知し、重複・未起動・破棄時は通知しない
    void sessionFinishGameAndQuitEmitQuitCommand()
    {
        {
            UsiEngineSession session;
            QVERIFY(startSession(session));
            QSignalSpy commands(session.process(), &EngineProcessManager::commandSent);
            session.finishGame(GameOverResult::Win);
            session.quit();
            session.process()->stopProcessAsync();
            QCOMPARE(sentCommands(commands),
                     QStringList({QStringLiteral("gameover win"), QStringLiteral("quit")}));
        }
        {
            UsiEngineSession session;
            QVERIFY(startSession(session));
            QSignalSpy commands(session.process(), &EngineProcessManager::commandSent);
            session.quit();
            QCOMPARE(sentCommands(commands), QStringList({QStringLiteral("quit")}));
        }
        {
            EngineProcessManager idle;
            QSignalSpy commands(&idle, &EngineProcessManager::commandSent);
            idle.stopProcessAsync();
            QCOMPARE(commands.count(), 0);
        }
        {
            auto process = std::make_unique<EngineProcessManager>();
            QSignalSpy started(process.get(), &EngineProcessManager::processStarted);
            QVERIFY(process->startProcessAsync(mockEngine()));
            QTRY_COMPARE_WITH_TIMEOUT(started.count(), 1, 5000);
            QSignalSpy commands(process.get(), &EngineProcessManager::commandSent);
            process.reset();
            QCOMPARE(commands.count(), 0);
        }
    }

    /// 不正なオプション名（" value " や制御文字）や制御文字入りの値は setoption 送信を拒否する（監査 2026-12-06 I2）
    void rejectsUnsafeSetOptionNameAndValue()
    {
        UsiProtocolMachine machine;
        makeMachineReady(machine);
        QVERIFY(commandsIn(machine.sendSetOption(QStringLiteral("Foo value Bar"), QStringLiteral("1"))).isEmpty());
        QVERIFY(commandsIn(machine.sendSetOption(QStringLiteral("USI_Hash\nquit"), QStringLiteral("16"))).isEmpty());
        QVERIFY(commandsIn(machine.sendSetOption(QStringLiteral("USI_Hash"), QStringLiteral("16\nquit"))).isEmpty());
        QVERIFY(commandsIn(machine.sendSetOption(QStringLiteral("USI_Hash"), QStringLiteral("16") + QChar(u'\0'))).isEmpty());
    }

    /// 初期化中の setoption/consoleCommand は FIFO 順で状態機械が保持し、Ready 時のトークンで再入を防御する
    void initPendingCommandsPreserveOrderAndTokenGuardsReentry()
    {
        UsiProtocolMachine machine;
        machine.beginStartup(5000, false);
        QVERIFY(machine.sendSetOption(QStringLiteral("MultiPV"), QStringLiteral("2")).empty());
        QVERIFY(machine.sendConsoleCommand(QStringLiteral("d")).empty());
        machine.onProcessStarted();
        QVERIFY(machine.sendSetOption(QStringLiteral("USI_Hash"), QStringLiteral("64")).empty());

        UsiEffects reqE;
        QVERIFY(machine.requestSearch(infiniteSearch("position startpos"), 0, reqE));
        QVERIFY(reqE.empty());

        machine.onLineReceived(QStringLiteral("usiok"), 10);
        const UsiEffects readyE = machine.onLineReceived(QStringLiteral("readyok"), 20);
        QCOMPARE(commandsIn(readyE), QStringList({QStringLiteral("usinewgame"),
                                                  QStringLiteral("setoption name MultiPV value 2"),
                                                  QStringLiteral("d"),
                                                  QStringLiteral("setoption name USI_Hash value 64")}));
        QCOMPARE(countEffect<UsiEffectEmitReady>(readyE), 1);
        const auto* queued = firstEffect<UsiEffectStartQueuedSearch>(readyE);
        QVERIFY(queued);
        QVERIFY(queued->queued.token != 0);

        // ready() スロット内での stop() 再入が pendingStop に反映される
        QVERIFY(machine.stop().empty());
        const std::optional<bool> stopFlag = machine.takePendingStart(queued->queued.token);
        QVERIFY(stopFlag.has_value());
        QVERIFY(*stopFlag);
        // 二重消費は拒否される
        QVERIFY(!machine.takePendingStart(queued->queued.token).has_value());

        // cancelSearch() 再入は開始予定トークンを無効化する
        UsiEffects defE;
        QVERIFY(machine.requestDeferredSearch(42, defE));
        const auto* defQueued = firstEffect<UsiEffectStartQueuedSearch>(defE);
        QVERIFY(defQueued);
        QVERIFY(machine.cancelSearch().empty());
        QVERIFY(!machine.takePendingStart(defQueued->queued.token).has_value());
    }

    /// StartingProcess 中のプロセスエラーは同期 EmitError ではなく LaunchFailed へ遅延遷移し、重複通知しない
    void startingProcessErrorDefersToLaunchFailed()
    {
        UsiProtocolMachine machine;
        machine.beginStartup(5000, false);
        const UsiEffects e1 = machine.onProcessError(UsiErrorKind::LaunchFailed, QStringLiteral("missing"));
        QVERIFY(std::holds_alternative<UsiStateLaunchFailed>(machine.state()));
        QCOMPARE(countEffect<UsiEffectEmitError>(e1), 0);
        QCOMPARE(countEffect<UsiEffectScheduleLaunchFailure>(e1), 1);
        // 既に LaunchFailed なら onLaunchFailed は no-op
        QVERIFY(machine.onLaunchFailed(UsiErrorKind::LaunchFailed, QStringLiteral("fallback")).empty());

        const UsiEffects e2 = machine.deliverLaunchFailure();
        QCOMPARE(countEffect<UsiEffectEmitError>(e2), 1);
        QCOMPARE(firstEffect<UsiEffectEmitError>(e2)->message, QStringLiteral("missing"));
        QVERIFY(std::holds_alternative<UsiStateFailed>(machine.state()));
    }

    /// searchDeferred() は初期化完了直後に最新依頼を解決し、初期化中の stop() 要求も引き継ぐ
    void sessionSearchDeferredResolvesOnReadyAndHonorsStop()
    {
        qputenv("SBQ_MATCH_REPLY_DELAY_MS", "5000");
        UsiEngineSession session;
        session.startAsync(mockEngine(), QStringLiteral("SessionTest"));
        QVERIFY(session.isInitializing());
        QSignalSpy bestmove(&session, &UsiEngineSession::bestMoveReceived);
        int resolveCount = 0;
        QVERIFY(session.searchDeferred([&resolveCount]() -> std::optional<UsiSearchRequest> {
            ++resolveCount;
            return infiniteSearch("position startpos");
        }));
        QCOMPARE(resolveCount, 0);
        session.stop();
        QTRY_COMPARE_WITH_TIMEOUT(bestmove.count(), 1, 5000);
        qunsetenv("SBQ_MATCH_REPLY_DELAY_MS");
        QCOMPARE(resolveCount, 1);
        QVERIFY(bestAt(bestmove, 0).stopped);
    }
};

QTEST_MAIN(TestUsiProtocolHandler)
#include "tst_usiprotocolhandler.moc"
