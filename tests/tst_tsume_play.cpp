#include <QSettings>
#include "settingscommon.h"
#include "engine_profile_format_helper.h"
#include <QtTest>
#include <QFile>
#include <QSignalSpy>
#include <QProcess>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QDir>
#include <QSqlQuery>
#include "tsumeanalysisservice.h"
#include "tsumeevaluationcache.h"
#include "tsumemateengineclient.h"
#include "tsumehint.h"
#include "version.h"
#include "tsumeprogressrepository.h"
#include "tsumelinereplay.h"
#include <limits>
#include "tsumecollection.h"
#include "tsumecollectionsession.h"
#include "tsumecollectionwriter.h"
#include "tsumegamesession.h"
#include "usilineparser.h"

class TestTsumePlay : public QObject
{
    Q_OBJECT
    QList<TsumeProblem> problems;
    QTemporaryDir m_config;
    static QByteArray response(QProcess& process, const QByteArray& prefix)
    {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 10000) {
            while (process.canReadLine()) {
                const auto line = process.readLine().trimmed();
                if (line.startsWith(prefix)) return line;
            }
            process.waitForReadyRead(100);
        }
        return {};
    }
private slots:
    void builtInCacheKeyFollowsShidareVersion()
    {
        // 内蔵判定のキャッシュは Shidare の版ごとに分け、サブモジュール更新後に古い判定を使わない
        const QString key = TsumeAnalysisService::computeEngineKey({});
        QCOMPARE(key, QStringLiteral("shidare-%1-v1").arg(QLatin1String(SHIDARE_VERSION)));
        QVERIFY(key != QStringLiteral("shidare-1.0.0-v1"));
    }

    void cleanup()
    {
        qunsetenv("SHOGI_TEST_MATE_MODE");
        qunsetenv("SHOGI_TEST_EXPECT_THREADS");
        qunsetenv("SHOGI_TEST_EXPECT_HASH");
    }
    void initTestCase()
    {
        // 登録済みエンジンの設定を書く試験があるので、利用者の設定ファイルを使わない
        QVERIFY(m_config.isValid());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        QFile file(QFINDTESTDATA("fixtures/tsume_positions_with_moves.sfen"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto result = TsumeCollection::parse(QString::fromUtf8(file.readAll()));
        QVERIFY(result.invalidLines.isEmpty());
        problems = result.problems;
        QCOMPARE(problems.size(), 5);
    }
    void collectionFormats()
    {
        QFile file(QFINDTESTDATA("fixtures/tsume_positions.sfen"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto plain = TsumeCollection::parse(QString::fromUtf8(file.readAll()));
        QCOMPARE(plain.problems.size(), 5);
        for (qsizetype i = 0; i < problems.size(); ++i) {
            QCOMPARE(plain.problems[i].sfen, problems[i].sfen);
            QVERIFY(plain.problems[i].referenceMoves.isEmpty());
        }
        const QString line = problems.first().sfen;
        const auto prefixed = TsumeCollection::parse(QChar(0xfeff) + QStringLiteral("# comment\r\n\nposition sfen ")
            + line + QStringLiteral("\r\nsfen\t") + line + QLatin1Char('\n') + line);
        QCOMPARE(prefixed.problems.size(), 3);
        QCOMPARE(prefixed.problems.first().lineNumber, 3);
        QVERIFY(prefixed.invalidLines.isEmpty());
        QCOMPARE(prefixed.positionIds, QStringList(3, TsumeCollection::positionId(line)));
        // The trailing reference sequence must never be applied to the starting board.
        QCOMPARE(problems.first().referenceMoves.first(), QStringLiteral("3c5c+"));
        QCOMPARE(problems.first().sfen, plain.problems.first().sfen);
    }
    void malformedPositions()
    {
        const QStringList bad{
            QStringLiteral("9/9/9/9/9/9/9/9/9 b - 1"), // no defending king
            QStringLiteral("9/9/9/9/9/9/9/9/K8 b - 1"),
            QStringLiteral("kk7/9/9/9/9/9/9/9/9 b - 1"),
            QStringLiteral("k8/9/9/9/9/9/9/9/9 b 999999999999P 1"),
            QStringLiteral("k8/9/9/9/9/9/9/9/9 b 19P 1"),
            QStringLiteral("k8/9/9/9/9/9/9/9/9 b P0 1"),
            QStringLiteral("k8/9/9/9/9/9/9/9/+9 b - 1"),
            QStringLiteral("+k8/9/9/9/9/9/9/9/9 b - 1"),
            QStringLiteral("k8/9/9/9/9/9/9/9/9 b - 0"),
            problems.first().sfen + QStringLiteral(" garbage"),
            problems.first().sfen + QStringLiteral(" moves resign")};
        const auto result = TsumeCollection::parse(bad.join(QLatin1Char('\n')));
        QVERIFY(result.problems.isEmpty());
        QCOMPARE(result.invalidLines.size(), bad.size());
    }
    void canonicalIdentityAndMateLine()
    {
        const auto& problem = problems.first();
        QCOMPARE(TsumeCollection::positionId(problem.sfen), TsumeCollection::positionId(
                     problem.sfen.section(QLatin1Char(' '), 0, 2) + QStringLiteral(" 123")));
        // 持駒の記述順序の違いも同一局面として扱う。
        QString reordered = problem.sfen;
        reordered.replace(QStringLiteral("2b4g3s4n4l18p"), QStringLiteral("18p4l4n3s4g2b"));
        QCOMPARE(TsumeCollection::positionId(problem.sfen), TsumeCollection::positionId(reordered));
        const auto parsed = TsumeCollection::parse(problem.sfen + QStringLiteral("\ninvalid\n")
                                                  + reordered.section(QLatin1Char(' '), 0, 2) + QStringLiteral(" 123"));
        QCOMPARE(parsed.invalidLines, QList<int>{2});
        QCOMPARE(parsed.positionIds, QStringList(2, TsumeCollection::positionId(problem.sfen)));
        QCOMPARE(parsed.problems.last().lineNumber, 3);
        QVERIFY(TsumeCollection::validMateLine(problem.sfen, problem.referenceMoves));
        QVERIFY(!TsumeCollection::validMateLine(problem.sfen, problem.referenceMoves.mid(0, 3)));
        QVERIFY(!TsumeCollection::validMateLine(problem.sfen, {QStringLiteral("R*9i")}));
    }
    void solutionReplay_data()
    {
        QTest::addColumn<int>("index");
        QTest::addColumn<bool>("external");
        for (int i = 0; i <= 5; ++i) {
            QTest::newRow(qPrintable(QStringLiteral("internal-%1").arg(i))) << i << false;
            QTest::newRow(qPrintable(QStringLiteral("external-%1").arg(i))) << i << true;
        }
    }
    void solutionReplay()
    {
        QFETCH(int, index);
        QFETCH(bool, external);
        const QString sfen = index < 5 ? problems[index].sfen : QStringLiteral("9/9/9/9/9/9/1g7/2g6/K8 w r 1");
        const int plies = index < 5 ? 5 : 1;
        const auto real = qEnvironmentVariable("SHOGI_REAL_KOMORING");
        const QString engine = external ? (real.isEmpty() ? QStringLiteral(MOCK_MATE_EXECUTABLE) : real) : QString();
        QTemporaryDir data;
        TsumeProgressRepository repo(data.path());
        TsumeEvaluationCache cache(data.path());
        QVERIFY(repo.open() && cache.open());
        const QString engineKey = TsumeAnalysisService::computeEngineKey(engine);
        const auto id = TsumeCollection::positionId(sfen);
        // 旧形式の「手数のみ」のキャッシュでも手順を新たに取得する。
        cache.cache(id, engineKey, {TsumeEvaluation::Status::Mate, plies, {}, {}});
        TsumeLineReplay replay;
        replay.configure(sfen, engine, &cache);
        QSignalSpy positions(&replay, &TsumeLineReplay::positionChanged);
        replay.showSolution(std::numeric_limits<int>::max(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), 15000);
        QVERIFY2(replay.available(), qPrintable(replay.detail()));
        QCOMPARE(replay.totalPlies(), plies);
        QCOMPARE(replay.currentPly(), plies);
        shogi::Position terminal;
        QVERIFY(terminal.set_sfen(positions.last()[0].toString().toStdString(), true));
        QVERIFY(terminal.is_in_check(terminal.side_to_move()));
        QVERIFY(terminal.generate_legal_moves().empty());
        replay.showSolution(0, 1000);
        QCOMPARE(positions.last()[0].toString(), sfen);
        QVERIFY(positions.last()[1].toString().isEmpty());
        shogi::Position previous;
        QVERIFY(previous.set_sfen(sfen.toStdString(), true));
        QStringList moves;
        for (int ply = 1; ply <= plies; ++ply) {
            replay.showSolution(ply, 1000);
            const auto move = positions.last()[1].toString();
            moves.append(move);
            QVERIFY(previous.apply_usi_move(move.toStdString()));
            QCOMPARE(positions.last()[0].toString(), QString::fromStdString(previous.to_sfen()));
            QCOMPARE(replay.currentPly(), ply);
        }
        QVERIFY(TsumeCollection::validMateLine(sfen, moves));
        replay.showSolution(plies - 1, 1000);
        QCOMPARE(replay.currentPly(), plies - 1);
        replay.showSolution(-1, 1000);
        QCOMPARE(replay.currentPly(), 0);
        QCOMPARE(repo.progress(id).attempts, 0);
        QCOMPARE(repo.progress(id).solves, 0);
        const auto cached = cache.cached(id, engineKey);
        QVERIFY(cached);
        QCOMPARE(cached->pv, moves);
    }
    void solutionReplayFailureAndCancellation()
    {
        qputenv("SHOGI_TEST_MATE_MODE", "malformed");
        TsumeLineReplay replay;
        replay.configure(problems[0].sfen, QStringLiteral(MOCK_MATE_EXECUTABLE), nullptr);
        replay.showSolution(1, 1000);
        QTRY_VERIFY(!replay.loading());
        QVERIFY(!replay.available());
        QVERIFY(!replay.detail().isEmpty());
        qputenv("SHOGI_TEST_MATE_MODE", "slow");
        replay.configure(problems[0].sfen, QStringLiteral(MOCK_MATE_EXECUTABLE), nullptr);
        replay.showSolution(1, 5000);
        QTest::qWait(100);
        QVERIFY(replay.loading());
        replay.cancel();
        QVERIFY(!replay.loading());
        qunsetenv("SHOGI_TEST_MATE_MODE");
        replay.configure(problems[1].sfen, {}, nullptr);
        replay.showSolution(0, 5000);
        QSignalSpy positions(&replay, &TsumeLineReplay::positionChanged);
        QTRY_VERIFY(replay.available());
        QCOMPARE(positions.last()[0].toString(), problems[1].sfen);
        const int count = static_cast<int>(positions.size());
        QTest::qWait(2100);
        QCOMPARE(positions.size(), count);
        QCOMPARE(replay.currentPly(), 0);
    }
    void persistentProgressAndCache()
    {
        QTemporaryDir data, cache;
        QVERIFY(data.isValid() && cache.isValid());
        const auto id = TsumeCollection::positionId(problems.first().sfen);
        const TsumeEvaluation mate{TsumeEvaluation::Status::Mate, 5, problems.first().referenceMoves, {}};
        {
            TsumeProgressRepository repo(data.path());
            TsumeEvaluationCache evalCache(cache.path());
            QVERIFY2(repo.open(), qPrintable(repo.error()));
            QVERIFY(evalCache.open());
            QCOMPARE(repo.progress(id).attempts, 0);
            QVERIFY(!evalCache.cached(id, QStringLiteral("engine-A")));
            evalCache.cache(id, QStringLiteral("engine-A"), {});
            QVERIFY(!evalCache.cached(id, QStringLiteral("engine-A"))); // 判定不能は保存しない
            QVERIFY(repo.recordAttempt(id));
            QVERIFY(repo.recordSolved(id));
            QVERIFY(repo.recordAttempt(id)); // 再挑戦で正答済みを取り消さない
            QCOMPARE(repo.progress(id).attempts, 2);
            QCOMPARE(repo.progress(id).solves, 1);
            QVERIFY(!repo.progress(id).lastSolved.isEmpty());
            evalCache.cache(id, QStringLiteral("engine-A"), mate);
            QVERIFY(!evalCache.cached(id, QStringLiteral("engine-B")));
        }
        {
            TsumeProgressRepository repo(data.path());
            TsumeEvaluationCache evalCache(cache.path());
            QVERIFY(repo.open() && evalCache.open());
            QCOMPARE(repo.progress(id).solves, 1);
            const auto saved = evalCache.cached(id, QStringLiteral("engine-A"));
            QVERIFY(saved);
            QCOMPARE(saved->pv, mate.pv);
            evalCache.removeCached(id, QStringLiteral("engine-A"));
            QVERIFY(!evalCache.cached(id, QStringLiteral("engine-A")));
            QCOMPARE(repo.progress(id).attempts, 2);
        }
        QVERIFY(QFile::exists(data.filePath(QStringLiteral("tsume_progress.sqlite"))));
        QVERIFY(QFile::exists(cache.filePath(QStringLiteral("tsume_cache.sqlite"))));
        QVERIFY(!QFile::exists(data.filePath(QStringLiteral("tsume_cache.sqlite"))));
        // 再生成可能なキャッシュを削除しても履歴は残る。
        QVERIFY(QFile::remove(cache.filePath(QStringLiteral("tsume_cache.sqlite"))));
        TsumeProgressRepository uncached(data.path());
        QVERIFY(uncached.open());
        QCOMPARE(uncached.progress(id).solves, 1);
    }
    void batchedProgress()
    {
        QTemporaryDir data;
        TsumeProgressRepository store(data.path());
        QVERIFY(store.open());
        QStringList ids;
        for (int i = 0; i < 1003; ++i) {
            const auto id = QStringLiteral("position '%1").arg(i);
            ids.append(id);
            QVERIFY(store.recordAttempt(id));
        }
        QVERIFY(store.recordSolved(ids[500]));
        QVERIFY(store.recordAttempt(ids[1002]));
        QVERIFY(store.recordAttempt(QStringLiteral("not requested")));
        const auto result = store.progress(ids + QStringList{ids.first(), QStringLiteral("missing")});
        QCOMPARE(result.size(), ids.size());
        for (qsizetype i = 0; i < ids.size(); ++i) {
            QCOMPARE(result.value(ids[i]).attempts, i == 1002 ? 2 : 1);
            QCOMPARE(result.value(ids[i]).solves, i == 500 ? 1 : 0);
            QVERIFY(!result.value(ids[i]).lastAttempt.isEmpty());
        }
        QVERIFY(!result.value(ids[500]).lastSolved.isEmpty());
        QVERIFY(!result.contains(QStringLiteral("not requested")));
        QVERIFY(!result.contains(QStringLiteral("missing")));
        QVERIFY(store.progress(QStringList{}).isEmpty());
        TsumeProgressRepository second(data.path());
        QVERIFY(second.open());
        QVERIFY(second.recordSolved(ids.first()));
        QCOMPARE(store.progress(ids).value(ids.first()).solves, 1);
    }
    void resetProgressScopeAndPersistence()
    {
        QTemporaryDir data;
        QStringList ids;
        const QString other = QStringLiteral("other collection");
        const QString engine = QStringLiteral("engine-A");
        {
            TsumeProgressRepository repo(data.path());
            TsumeEvaluationCache cache(data.path());
            QVERIFY(repo.open() && cache.open());
            for (int i = 0; i < 1003; ++i) {
                const auto id = QStringLiteral("position '%1").arg(i);
                ids.append(id);
                QVERIFY(repo.recordAttempt(id));
                QVERIFY(repo.recordSolved(id));
            }
            QVERIFY(repo.recordAttempt(other));
            QVERIFY(repo.recordSolved(other));
            cache.cache(ids.first(), engine, {TsumeEvaluation::Status::NoMate, 0, {}, {}});
            QVERIFY(repo.resetProgress({}));
            QCOMPARE(repo.progress(ids).size(), ids.size());
            QVERIFY(repo.resetProgress(ids + QStringList{ids.first(), QStringLiteral("missing")}));
            QVERIFY(repo.error().isEmpty());
            QVERIFY(repo.progress(ids).isEmpty());
            QCOMPARE(repo.progress(other).attempts, 1);
            QCOMPARE(repo.progress(other).solves, 1);
            QVERIFY(!repo.progress(other).lastAttempt.isEmpty());
            QVERIFY(!repo.progress(other).lastSolved.isEmpty());
            QVERIFY(cache.cached(ids.first(), engine));
        }
        {
            TsumeProgressRepository reopened(data.path());
            TsumeEvaluationCache cache(data.path());
            QVERIFY(reopened.open() && cache.open());
            QVERIFY(reopened.progress(ids).isEmpty());
            const auto cleared = reopened.progress(ids.first());
            QCOMPARE(cleared.attempts, 0);
            QCOMPARE(cleared.solves, 0);
            QVERIFY(cleared.lastAttempt.isEmpty());
            QVERIFY(cleared.lastSolved.isEmpty());
            QCOMPARE(reopened.progress(other).solves, 1);
            QVERIFY(reopened.recordAttempt(ids.first()));
            QCOMPARE(reopened.progress(ids.first()).attempts, 1);
            QCOMPARE(reopened.progress(ids.first()).solves, 0);
            QVERIFY(reopened.resetAllProgress());
            QVERIFY(reopened.resetAllProgress()); // 空の履歴でも成功する。
            QVERIFY(reopened.error().isEmpty());
            QVERIFY(reopened.progress(ids + QStringList{other}).isEmpty());
            QVERIFY(cache.cached(ids.first(), engine));
        }
        TsumeProgressRepository reopened(data.path());
        QVERIFY(reopened.open());
        QVERIFY(reopened.progress(ids + QStringList{other}).isEmpty());
    }
    void resetProgressFailureIsAtomic()
    {
        QTemporaryDir data;
        TsumeProgressRepository store(data.path());
        QVERIFY(!store.resetProgress({QStringLiteral("first")}));
        QVERIFY(!store.error().isEmpty());
        QVERIFY(!store.resetAllProgress());
        QVERIFY(!store.error().isEmpty());
        QVERIFY(store.open());
        const QStringList ids{QStringLiteral("first"), QStringLiteral("second")};
        for (const auto& id : ids) QVERIFY(store.recordAttempt(id));
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("progress-reset-test"));
            db.setDatabaseName(data.filePath(QStringLiteral("tsume_progress.sqlite")));
            QVERIFY(db.open());
            QSqlQuery query(db);
            // 2件目の削除で失敗させ、すでに削除した1件目も復元されることを確認する。
            QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_reset BEFORE DELETE ON progress "
                                              "WHEN (SELECT COUNT(*) FROM progress)=1 "
                                              "BEGIN SELECT RAISE(ABORT, 'reset failed'); END")));
            QVERIFY(!store.resetProgress(ids));
            QVERIFY(store.error().contains(QStringLiteral("reset failed")));
            QCOMPARE(store.progress(ids).size(), 2);
            QVERIFY(!store.resetAllProgress());
            QVERIFY(store.error().contains(QStringLiteral("reset failed")));
            QCOMPARE(store.progress(ids).size(), 2);
            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_reset")));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("progress-reset-test"));
        QVERIFY(store.resetProgress(ids));
        QVERIFY(store.error().isEmpty());
        QVERIFY(store.progress(ids).isEmpty());
    }
    void verifiedCollections_data()
    {
        QTest::addColumn<int>("plies");
        QTest::addColumn<QString>("version");
        // リポジトリに収録している20261001版（3〜13手詰）・20261127版（15〜31手詰）・20261203版（33〜41手詰）・
        // 20261204版（43〜51手詰）・20261206版（53〜61手詰）・20261209版（63〜69手詰）を
        // 同梱の監査記録で認める。
        // 20260926版の監査記録もアプリに同梱するが、問題集ファイルは追跡対象外のためここでは読まない。
        const QString versionShort = QStringLiteral("20261001");
        for (int plies : {3, 5, 7, 9, 11, 13})
            QTest::newRow(qPrintable(QStringLiteral("%1/%2").arg(versionShort).arg(plies))) << plies << versionShort;
        const QString versionLong = QStringLiteral("20261127");
        for (int plies : {15, 17, 19, 21, 23, 25, 27, 29, 31})
            QTest::newRow(qPrintable(QStringLiteral("%1/%2").arg(versionLong).arg(plies))) << plies << versionLong;
        const QString versionLonger = QStringLiteral("20261203");
        for (int plies : {33, 35, 37, 39, 41})
            QTest::newRow(qPrintable(QStringLiteral("%1/%2").arg(versionLonger).arg(plies))) << plies << versionLonger;
        const QString version43 = QStringLiteral("20261204");
        for (int plies : {43, 45, 47, 49, 51})
            QTest::newRow(qPrintable(QStringLiteral("%1/%2").arg(version43).arg(plies))) << plies << version43;
        const QString version53 = QStringLiteral("20261206");
        for (int plies : {53, 55, 57, 59, 61})
            QTest::newRow(qPrintable(QStringLiteral("%1/%2").arg(version53).arg(plies))) << plies << version53;
        const QString version63 = QStringLiteral("20261209");
        for (int plies : {63, 65, 67, 69})
            QTest::newRow(qPrintable(QStringLiteral("%1/%2").arg(version63).arg(plies))) << plies << version63;
    }
    void verifiedCollections()
    {
        QFETCH(int, plies);
        QFETCH(QString, version);
        const auto path = QFINDTESTDATA("../data/tsumeshogi")
            + QStringLiteral("/tsume_%1ply_1000_%2.txt").arg(plies).arg(version);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto contents = file.readAll();
        const auto parsed = TsumeCollection::parse(QString::fromUtf8(contents));
        QCOMPARE(TsumeCollection::verifiedMateLength(contents, parsed), plies);
        QCOMPARE(parsed.problems.size(), 1000);
        QTemporaryDir data;
        TsumeEvaluationCache store(data.path());
        QVERIFY(store.open());
        store.setVerifiedCollection(contents, parsed);
        for (qsizetype i = 0; i < parsed.problems.size(); ++i) {
            const auto result = store.validatedCached(parsed.positionIds[i], QStringLiteral("engine-A"), true);
            QVERIFY(result);
            QCOMPARE(result->status, TsumeEvaluation::Status::Mate);
            QCOMPARE(result->plies, plies);
            QCOMPARE(result->pv, parsed.problems[i].referenceMoves);
        }
        // 改名・移動は影響しないが、コメントや改行だけの変更でも未検証扱いに戻す。
        const auto changed = contents + "\n# changed\n";
        const auto changedParsed = TsumeCollection::parse(QString::fromUtf8(changed));
        QCOMPARE(TsumeCollection::verifiedMateLength(changed, changedParsed), 0);
        const auto id = parsed.positionIds.first();
        store.setVerifiedCollection(changed, changedParsed);
        QVERIFY(!store.validatedCached(id, QStringLiteral("engine-A"), true));
        // 任意のファイル中の手順は、合法な詰み手順でも最短手数の証明にはならない。
        const auto& problem = problems.first();
        const auto ordinary = (problem.sfen + QStringLiteral(" moves ")
                               + problem.referenceMoves.join(QLatin1Char(' '))).toUtf8();
        store.setVerifiedCollection(ordinary, TsumeCollection::parse(QString::fromUtf8(ordinary)));
        QVERIFY(!store.validatedCached(TsumeCollection::positionId(problem.sfen), QStringLiteral("engine-A"), true));
    }
    void verifiedCollectionReuseAndReanalysis()
    {
        QFile file(QFINDTESTDATA("../data/tsumeshogi/tsume_13ply_1000_20261001.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto contents = file.readAll();
        const auto parsed = TsumeCollection::parse(QString::fromUtf8(contents));
        QTemporaryDir data;
        TsumeProgressRepository repo(data.path());
        TsumeEvaluationCache cache(data.path());
        QVERIFY(repo.open() && cache.open());
        cache.setVerifiedCollection(contents, parsed);
        // 探索に進むと必ず起動失敗するパスで、結果の再利用を確認する。
        const auto engine = data.filePath(QStringLiteral("missing-engine"));
        TsumeAnalysisService service;
        service.configure(engine, &cache);
        QList<TsumeEvaluation> results;
        const auto onResult = [&results](const TsumeEvaluation& r) { results.append(r); };
        const auto& problem = parsed.problems.first();
        auto handle = service.submitHandled(problem.sfen, 100, TsumeEvaluation::DetailLevel::FullLine,
                                            TsumeAnalysisService::Priority::Interactive, onResult);
        QVERIFY(results.isEmpty()); // キャッシュも非同期で配信する。
        QTRY_COMPARE(results.size(), 1);
        QCOMPARE(results.takeFirst().plies, 13);
        TsumeLineReplay replay;
        replay.configure(problem.sfen, engine, &cache);
        replay.showSolution(13, 100);
        QTRY_VERIFY(!replay.loading());
        QVERIFY(replay.available());
        QCOMPARE(replay.currentPly(), 13);
        TsumeGameSession session;
        session.configureEngine(engine, &cache, &repo);
        QVERIFY(session.start(problem.sfen));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        QCOMPARE(session.remainingPlies(), 13);
        const auto id = parsed.positionIds.first();
        // 挑戦の記録は対局（TsumeGameSession）が付ける。問題を開いただけでは数えず、最初の1手で、開始ごとに1回だけ
        QCOMPARE(repo.progress(id).attempts, 0);
        QVERIFY(session.play(problem.referenceMoves.first()));
        QCOMPARE(repo.progress(id).attempts, 1);
        QCOMPARE(repo.progress(id).solves, 0);
        session.undo();
        QVERIFY(session.play(problem.referenceMoves.first()));
        QCOMPARE(repo.progress(id).attempts, 1);   // 待ったの後の手は同じ挑戦
        QVERIFY(session.start(problem.sfen));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        QVERIFY(session.play(problem.referenceMoves.first()));
        QCOMPARE(repo.progress(id).attempts, 2);
        QVERIFY(session.start(problem.sfen));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        cache.removeCached(id, service.engineKey());
        QVERIFY(!cache.validatedCached(id, service.engineKey(), true));
        handle = service.submitHandled(problem.sfen, 100, TsumeEvaluation::DetailLevel::FullLine,
                                       TsumeAnalysisService::Priority::Interactive, onResult);
        QTRY_COMPARE(results.size(), 1);
        QCOMPARE(results.takeFirst().status, TsumeEvaluation::Status::Unknown);
        // 明示的な再判定後に得た結果は、通常のエンジン別キャッシュとして再利用する。
        cache.cache(id, service.engineKey(), {TsumeEvaluation::Status::Mate, 13, problem.referenceMoves, {}});
        QVERIFY(cache.validatedCached(id, service.engineKey(), true));
    }
    void validatedCacheInvalidation()
    {
        QTemporaryDir data;
        TsumeEvaluationCache store(data.path());
        QVERIFY(store.open());
        const auto& problem = problems.first();
        const auto id = TsumeCollection::positionId(problem.sfen);
        const auto engine = QStringLiteral("engine-A");
        store.cache(id, engine, {TsumeEvaluation::Status::Mate, 5, problem.referenceMoves, {}});
        QVERIFY(store.validatedCached(id, engine, true));
        QVERIFY(!store.validatedCached(id, QStringLiteral("engine-B"), true));
        store.cache(id, engine, {TsumeEvaluation::Status::Mate, 5, {}, {}});
        QVERIFY(store.validatedCached(id, engine, false));
        QVERIFY(!store.validatedCached(id, engine, true));
        store.cache(id, engine, {TsumeEvaluation::Status::Mate, 1, {QStringLiteral("R*9i")}, {}});
        QVERIFY(!store.validatedCached(id, engine, true));
        store.cache(id, engine, {TsumeEvaluation::Status::NoMate, 0, {}, {}});
        const auto noMate = store.validatedCached(id, engine, true);
        QVERIFY(noMate);
        QCOMPARE(noMate->status, TsumeEvaluation::Status::NoMate);
        store.removeCached(id, engine);
        QVERIFY(!store.validatedCached(id, engine, true));
    }
    void cacheCapacityAndStorageFailure()
    {
        QTemporaryDir data;
        TsumeEvaluationCache store(data.path());
        QVERIFY(store.open());
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("cache-capacity-test"));
            db.setDatabaseName(data.filePath(QStringLiteral("tsume_cache.sqlite")));
            QVERIFY(db.open());
            QVERIFY(db.transaction());
            QSqlQuery query(db);
            query.prepare(QStringLiteral("INSERT INTO evaluations VALUES(?, 'test', 2, 0, '[]', ?)"));
            for (int i = 0; i < 10010; ++i) {
                query.bindValue(0, QString::number(i));
                query.bindValue(1, i);
                QVERIFY(query.exec());
            }
            QVERIFY(db.commit());
            store.cache(QStringLiteral("recent"), QStringLiteral("test"), {TsumeEvaluation::Status::NoMate, 0, {}, {}});
            QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM evaluations")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), 10000);
            QVERIFY(store.cached(QStringLiteral("recent"), QStringLiteral("test")));
            QVERIFY(!store.cached(QStringLiteral("0"), QStringLiteral("test")));
            QVERIFY(QFile(data.filePath(QStringLiteral("tsume_cache.sqlite"))).size() <= 64 * 1024 * 1024);
        }
        QSqlDatabase::removeDatabase(QStringLiteral("cache-capacity-test"));
        QFile occupied(data.filePath(QStringLiteral("not-a-directory")));
        QVERIFY(occupied.open(QIODevice::WriteOnly));
        occupied.close();
        TsumeProgressRepository unavailable(occupied.fileName());
        QVERIFY(!unavailable.open());
        QVERIFY(!unavailable.error().isEmpty());
        QVERIFY(!unavailable.recordAttempt(QStringLiteral("position")));
    }
    void externalFailures_data()
    {
        QTest::addColumn<QByteArray>("mode");
        for (const auto* mode : {"unsupported", "crash", "slow", "malformed", "timeout"})
            QTest::newRow(mode) << QByteArray(mode);
    }
    void externalFailures()
    {
        QFETCH(QByteArray, mode);
        qputenv("SHOGI_TEST_MATE_MODE", mode);
        TsumeAnalysisService service;
        service.configure(QStringLiteral(MOCK_MATE_EXECUTABLE), nullptr);
        QList<TsumeEvaluation> results;
        auto handle = service.submitHandled(
            QStringLiteral("8k/6G2/7G1/9/9/9/9/9/9 b R 1"), 100, TsumeEvaluation::DetailLevel::LengthOnly,
            TsumeAnalysisService::Priority::Interactive,
            [&results](const TsumeEvaluation& r) { results.append(r); });
        QTRY_COMPARE(results.size(), 1);
        const auto result = results.first();
        QCOMPARE(result.status, TsumeEvaluation::Status::Unknown);
        QVERIFY(!result.detail.isEmpty());
        QTest::qWait(150);
        QCOMPARE(results.size(), 1);
    }
    /// 登録済みエンジンの保存済みの設定（ハッシュなど）を送り、最短手数の確認に必要な設定（スレッド数は1）だけ上書きする
    void externalUsesSavedEngineOptions()
    {
        using namespace EngineProfileFormat;
        const QString name = QStringLiteral("KomoringHeights mock");
        QSettings settings(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
        settings.beginWriteArray(EnginesGroupName, 1);
        settings.setArrayIndex(0);
        settings.setValue(EngineNameKey, name);
        settings.setValue(EnginePathKey, QStringLiteral(MOCK_MATE_EXECUTABLE));
        settings.endArray();
        const QList<QPair<QString, QString>> saved{{QStringLiteral("Threads"), QStringLiteral("4")},
                                                   {QStringLiteral("USI_Hash"), QStringLiteral("1024")},
                                                   {QStringLiteral("PostSearchLevel"), QStringLiteral("None")}};
        settings.beginWriteArray(engineOptionsGroup(name), static_cast<int>(saved.size()));
        for (qsizetype i = 0; i < saved.size(); ++i) {
            settings.setArrayIndex(static_cast<int>(i));
            settings.setValue(EngineOptionNameKey, saved.at(i).first);
            settings.setValue(EngineOptionTypeKey, i == 2 ? QStringLiteral("combo") : QStringLiteral("spin"));
            settings.setValue(EngineOptionValueKey, saved.at(i).second);
        }
        settings.endArray();
        settings.sync();

        // 保存したハッシュはそのまま届き、スレッド数は保存した4でなく1で届く（模擬エンジンはそれ以外を受け付けない）。
        // KomoringHeights 1.1.0 は、複数スレッドのまま続けて問い合わせると同じ局面への答えが変わる
        qputenv("SHOGI_TEST_EXPECT_THREADS", "1");
        qputenv("SHOGI_TEST_EXPECT_HASH", "1024");
        TsumeAnalysisService service;
        service.configure(QStringLiteral(MOCK_MATE_EXECUTABLE), nullptr);
        QList<TsumeEvaluation> results;
        auto handle = service.submitHandled(
            QStringLiteral("8k/6G2/7G1/9/9/9/9/9/9 b R 1"), 5000, TsumeEvaluation::DetailLevel::LengthOnly,
            TsumeAnalysisService::Priority::Interactive,
            [&results](const TsumeEvaluation& r) { results.append(r); });
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 10000);
        const auto result = results.first();
        QCOMPARE(result.status, TsumeEvaluation::Status::Mate);

        settings.remove(QString::fromLatin1(EnginesGroupName));
        settings.remove(name);
        settings.sync();
    }
    /// 検査・生成（CLI の verify-tsume・generate-tsume も）が使う共通の設定は1スレッドで、
    /// 呼び出し側が指定したスレッド数（grow-tsume の threads）はその代わりに届く
    void mateEngineThreads()
    {
        QVERIFY(TsumeMateEngineClient::requiredOptions().contains({QStringLiteral("Threads"), QStringLiteral("1")}));

        qputenv("SHOGI_TEST_EXPECT_THREADS", "3");
        TsumeMateEngineClient client;
        QSignalSpy ready(&client, &TsumeMateEngineClient::ready);
        QSignalSpy answered(&client, &TsumeMateEngineClient::answered);
        TsumeMateEngineClient::Config config;
        config.enginePath = QStringLiteral(MOCK_MATE_EXECUTABLE);
        config.threads = 3;
        client.start(config);
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 10000);
        QCOMPARE(client.ask(QStringLiteral("8k/6G2/7G1/9/9/9/9/9/9 b R 1"), 5000, true),
                 TsumeMateEngineClient::AskResult::Sent);
        QTRY_COMPARE_WITH_TIMEOUT(answered.size(), 1, 10000);
        QCOMPARE(qvariant_cast<MateAnswer>(answered.first()[0]).kind, MateAnswer::Kind::Mate);
        client.shutdown();
    }
    void externalCancellationAndCacheValidation()
    {
        TsumeAnalysisService service;
        QTemporaryDir data;
        TsumeEvaluationCache cache(data.path());
        QVERIFY(cache.open());
        const QString sfen = QStringLiteral("8k/6G2/7G1/9/9/9/9/9/9 b R 1");
        service.configure(QStringLiteral(MOCK_MATE_EXECUTABLE), &cache);
        const auto id = TsumeCollection::positionId(sfen);
        cache.cache(id, service.engineKey(), {TsumeEvaluation::Status::Mate, 1, {QStringLiteral("R*9i")}, {}});
        QList<TsumeEvaluation> results;
        const auto onResult = [&results](const TsumeEvaluation& r) { results.append(r); };
        auto handle = service.submitHandled(sfen, 3000, TsumeEvaluation::DetailLevel::LengthOnly,
                                            TsumeAnalysisService::Priority::Interactive, onResult);
        QTRY_COMPARE(results.size(), 1);
        auto result = results.takeFirst();
        QCOMPARE(result.status, TsumeEvaluation::Status::Mate);
        QVERIFY(TsumeCollection::validMateLine(sfen, result.pv)); // 壊れたキャッシュを再検証
        handle = service.submitHandled(sfen, 3000, TsumeEvaluation::DetailLevel::LengthOnly,
                                       TsumeAnalysisService::Priority::Interactive, onResult);
        handle.cancel(); // キャッシュの非同期配信も取り消す
        QTest::qWait(20);
        QVERIFY(results.isEmpty());
        service.cancelAll(); // 環境変数 slow を反映した新規プロセスを起動させる
        cache.removeCached(id, service.engineKey());
        qputenv("SHOGI_TEST_MATE_MODE", "slow");
        handle = service.submitHandled(sfen, 3000, TsumeEvaluation::DetailLevel::LengthOnly,
                                       TsumeAnalysisService::Priority::Interactive, onResult);
        QTest::qWait(50);
        handle.cancel();
        service.cancelAll();
        qunsetenv("SHOGI_TEST_MATE_MODE");
        handle = service.submitHandled(sfen, 3000, TsumeEvaluation::DetailLevel::LengthOnly,
                                       TsumeAnalysisService::Priority::Interactive, onResult);
        QTRY_COMPARE(results.size(), 1);
        QCOMPARE(results.first().status, TsumeEvaluation::Status::Mate);
        QTest::qWait(2100);
        QCOMPARE(results.size(), 1); // 古い応答が新局面に届かない
    }
    void externalDefense_data()
    {
        QTest::addColumn<int>("index");
        QTest::addColumn<QString>("move");
        QTest::addColumn<TsumeGameSession::State>("state");
        QTest::addColumn<TsumeGameSession::Outcome>("outcome");
        QTest::newRow("correct") << 0 << QStringLiteral("3c5c+") << TsumeGameSession::State::Ready << TsumeGameSession::Outcome::Solved;
        QTest::newRow("alternative") << 1 << QStringLiteral("R*9g") << TsumeGameSession::State::Ready << TsumeGameSession::Outcome::Solved;
        QTest::newRow("escape") << 2 << QStringLiteral("R*1i") << TsumeGameSession::State::Failed << TsumeGameSession::Outcome::NoMate;
        QTest::newRow("too-long") << 3 << QStringLiteral("S*4b") << TsumeGameSession::State::Failed << TsumeGameSession::Outcome::TooLong;
    }
    void externalDefense()
    {
        QFETCH(int, index);
        QFETCH(QString, move);
        QFETCH(TsumeGameSession::State, state);
        QFETCH(TsumeGameSession::Outcome, outcome);
        TsumeGameSession session;
        // 環境変数を指定すれば同じ回帰を実際のKomoringHeightsでも実行できる。
        const auto real = qEnvironmentVariable("SHOGI_REAL_KOMORING");
        session.configureEngine(real.isEmpty() ? QStringLiteral(MOCK_MATE_EXECUTABLE) : real);
        session.setTimeLimit(10000);
        QSignalSpy spy(&session, &TsumeGameSession::finished);
        QVERIFY(session.start(problems[index].sfen));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, 15000);
        QCOMPARE(session.remainingPlies(), 5);
        QVERIFY(session.play(move));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), state, 15000);
        QCOMPARE(session.sfen().section(QLatin1Char(' '), 1, 1), QStringLiteral("b"));
        if (state == TsumeGameSession::State::Failed) {
            QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(spy.last()[0]), outcome);
            QCOMPARE(spy.last()[1].toInt(), 3);
        } else QCOMPARE(session.remainingPlies(), 3);
        session.undo();
        QCOMPARE(session.state(), TsumeGameSession::State::Ready);
        QCOMPARE(session.sfen(), problems[index].sfen);
        QCOMPARE(session.remainingPlies(), 5);
    }
    void externalUnknownAndTerminalStates()
    {
        // 判定器が返した手順の上の手は応手を問い合わせないので、手順にない別解（金打ちと飛車打ちの
        // どちらでも5手で詰む問題）で応手の判定を起こす。
        const auto& problem = problems[1];
        TsumeAnalysisService service;
        service.configure(QStringLiteral(MOCK_MATE_EXECUTABLE), nullptr);
        QList<TsumeEvaluation> lines;
        auto handle = service.submitHandled(
            problem.sfen, 10000, TsumeEvaluation::DetailLevel::FullLine,
            TsumeAnalysisService::Priority::Interactive,
            [&lines](const TsumeEvaluation& r) { lines.append(r); });
        QTRY_COMPARE_WITH_TIMEOUT(lines.size(), 1, 15000);
        const QString known = lines.first().pv.value(0);
        QVERIFY(known == QStringLiteral("G*9g") || known == QStringLiteral("R*9g"));
        const QString alternative = known == QStringLiteral("G*9g") ? QStringLiteral("R*9g") : QStringLiteral("G*9g");

        TsumeGameSession session;
        session.configureEngine(QStringLiteral(MOCK_MATE_EXECUTABLE));
        QSignalSpy spy(&session, &TsumeGameSession::finished);
        QVERIFY(session.start(problem.sfen));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, 15000);
        // 次の問い合わせは別プロセスなので、途中だけ時間切れを再現できる。
        qputenv("SHOGI_TEST_MATE_MODE", "timeout");
        QVERIFY(session.play(alternative));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Paused);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(spy.last()[0]), TsumeGameSession::Outcome::Inconclusive);
        QVERIFY(session.sfen().contains(QStringLiteral(" w "))); // 未確認の応手を指さない
        qunsetenv("SHOGI_TEST_MATE_MODE");
        session.retry();
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        QCOMPARE(session.remainingPlies(), 3);
        QVERIFY(session.start(QStringLiteral("9/9/9/9/9/9/1g7/2g6/K8 w r 1")));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        QCOMPARE(session.remainingPlies(), 1);
        QVERIFY(session.play(QStringLiteral("R*9h")));
        QCOMPARE(session.state(), TsumeGameSession::State::Solved);
        QCOMPARE(session.remainingPlies(), 0);
        QVERIFY(session.start(QStringLiteral("k8/9/9/9/9/9/9/9/9 b - 1")));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Failed);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(spy.last()[0]), TsumeGameSession::Outcome::InvalidProblem);

        // 判定器が読めない問題に替えたら、前の問題のまま指せる状態を残さない（監査 2026-11-30 T9）
        QVERIFY(session.start(QStringLiteral("9/9/9/9/9/9/1g7/2g6/K8 w r 1")));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        const qsizetype before = spy.size();
        QVERIFY(!TsumeGameSession::readProblem(QStringLiteral("9/9/9/9/9/9/1g7/2g6/K8 w 0r 1")));
        QVERIFY(!session.start(QStringLiteral("9/9/9/9/9/9/1g7/2g6/K8 w 0r 1")));
        QCOMPARE(session.state(), TsumeGameSession::State::Failed);
        QCOMPARE(spy.size(), before + 1);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(spy.last()[0]), TsumeGameSession::Outcome::InvalidProblem);
        QVERIFY(!session.play(QStringLiteral("R*9h")));
    }
    void allFiveReferenceSolutions()
    {
        std::atomic_bool stop{false};
        for (const auto& problem : std::as_const(problems)) {
            shogi::Position position;
            QVERIFY(position.set_sfen(problem.sfen.toStdString(), true));
            const auto attacker = position.side_to_move();
            shogi::TsumeSearch solver;
            const auto result = solver.solve(position, attacker, 5, 5000, stop);
            QCOMPARE(result.status, shogi::TsumeStatus::Mate);
            QCOMPARE(result.plies, 5);
            for (const auto& move : problem.referenceMoves) QVERIFY(position.apply_usi_move(move.toStdString()));
            QVERIFY(position.is_in_check(position.side_to_move()));
            QVERIFY(position.generate_legal_moves().empty());
        }
    }
    void alternativeAndRefutation()
    {
        std::atomic_bool stop{false};
        shogi::TsumeSearch solver;
        shogi::Position p;
        QVERIFY(p.set_sfen(problems[1].sfen.toStdString(), true));
        QVERIFY(p.apply_usi_move("R*9g")); // alternative to the supplied G*9g
        auto result = solver.solve(p, shogi::Color::Black, 4, 5000, stop);
        QCOMPARE(result.status, shogi::TsumeStatus::Mate);
        QCOMPARE(result.plies, 4);
        QVERIFY(p.apply_usi_move(p.move_to_usi(result.move)));
        QVERIFY(p.set_sfen(problems[2].sfen.toStdString(), true));
        QVERIFY(p.apply_usi_move("R*1i"));
        result = solver.solve(p, shogi::Color::Black, 4, 5000, stop);
        QCOMPARE(result.status, shogi::TsumeStatus::NoMate);
        QCOMPARE(p.move_to_usi(result.move), std::string("1h1i"));
        QVERIFY(p.set_sfen(problems[3].sfen.toStdString(), true));
        QVERIFY(p.apply_usi_move("S*4b")); // seven-ply mate, not five
        result = solver.solve(p, shogi::Color::Black, 4, 5000, stop);
        QCOMPARE(result.status, shogi::TsumeStatus::Limit);
        QVERIFY(result.move.is_valid());
        result = solver.solve(p, shogi::Color::Black, 6, 5000, stop);
        QCOMPARE(result.status, shogi::TsumeStatus::Mate);
        QCOMPARE(result.plies, 6);
        stop.store(true);
        QCOMPARE(solver.solve(p, shogi::Color::Black, 6, 5000, stop).status, shogi::TsumeStatus::Cancelled);
    }
    void rulesAndWhiteAttacker()
    {
        shogi::Position p;
        // A pawn-drop mate is illegal; a rook drop on the same square is legal.
        QVERIFY(p.set_sfen("8k/6G2/7G1/9/9/9/9/9/9 b PR 1", true));
        QVERIFY(!p.apply_usi_move("P*1b"));
        QVERIFY(p.apply_usi_move("R*1b"));
        QVERIFY(p.generate_legal_moves().empty());
        QVERIFY(p.set_sfen("9/9/9/9/9/9/1g7/2g6/K8 w r 1", true));
        std::atomic_bool stop{false};
        shogi::TsumeSearch solver;
        const auto result = solver.solve(p, shogi::Color::White, 1, 1000, stop);
        QCOMPARE(result.status, shogi::TsumeStatus::Mate);
        QCOMPARE(result.plies, 1);
        // Ordinary shogi still requires both kings.
        QVERIFY(!p.set_sfen(problems.first().sfen.toStdString()));
        p.set_startpos();
        QCOMPARE(p.generate_legal_moves().size(), std::size_t(30));
    }
    void engineProtocol()
    {
        QProcess process;
        process.start(QStringLiteral(SHIDARE_EXECUTABLE), {});
        QVERIFY(process.waitForStarted());
        process.write("usi\n");
        QCOMPARE(response(process, "usiok"), QByteArray("usiok"));
        process.write("setoption name TsumeMode value true\nsetoption name USI_OwnBook value false\nisready\n");
        QCOMPARE(response(process, "readyok"), QByteArray("readyok"));
        process.write("position sfen " + problems.first().sfen.toUtf8() + "\ngo tsume attack depth 5 movetime 5000\n");
        QVERIFY(response(process, "tsume ").startsWith("tsume mate move 3c5c+ plies 5"));
        process.write("position sfen " + problems[2].sfen.toUtf8() + " moves R*1i\ngo tsume defense depth 4 movetime 5000\n");
        QVERIFY(response(process, "tsume ").startsWith("tsume nomate move 1h1i"));
        process.write("position sfen invalid\ngo tsume attack depth 5 movetime 5000\n");
        QCOMPARE(response(process, "tsume "), QByteArray("tsume invalid"));
        process.write("position sfen " + problems.first().sfen.toUtf8() + " moves 3c4c\ngo tsume defense depth 30 movetime 1\n");
        QVERIFY(response(process, "tsume ").startsWith("tsume timeout"));
        process.write("go tsume defense depth 30 movetime 600000\nstop\n");
        QVERIFY(response(process, "tsume ").startsWith("tsume cancelled"));
        process.write("quit\n");
        QVERIFY(process.waitForFinished());
        QCOMPARE(process.exitCode(), 0);
    }
    void sessionSolveAndUndo()
    {
        TsumeGameSession session;
        QSignalSpy outcomes(&session, &TsumeGameSession::finished);
        QVERIFY(session.start(problems.first().sfen));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        QCOMPARE(session.remainingPlies(), 5);
        QVERIFY(!session.play(QStringLiteral("3c3b"))); // non-check / illegal
        QCOMPARE(session.sfen(), problems.first().sfen);
        QVERIFY(session.play(QStringLiteral("3c5c+")));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        QCOMPARE(session.remainingPlies(), 3);
        session.undo();
        QCOMPARE(session.sfen(), problems.first().sfen);
        QCOMPARE(session.remainingPlies(), 5);
        // Follow the independently verified solution against Shidare's defense.
        for (const QString& move : {QStringLiteral("3c5c+"), QStringLiteral("1c4c"), QStringLiteral("4c4d")}) {
            QVERIFY(session.play(move));
            QTRY_VERIFY(session.state() != TsumeGameSession::State::Thinking);
        }
        QCOMPARE(session.state(), TsumeGameSession::State::Solved);
        QCOMPARE(outcomes.size(), 1);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(outcomes[0][0]), TsumeGameSession::Outcome::Solved);
    }
    void sessionWrongMoveAndSwitch()
    {
        TsumeGameSession session;
        QSignalSpy outcomes(&session, &TsumeGameSession::finished);
        for (int i = 0; i < 10; ++i) QVERIFY(session.start(problems[static_cast<qsizetype>(i % 5)].sfen));
        QVERIFY(session.start(problems[2].sfen));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        QVERIFY(session.play(QStringLiteral("R*1i")));
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Failed);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(outcomes.last()[0]), TsumeGameSession::Outcome::NoMate);
        QVERIFY(session.sfen().startsWith(QStringLiteral("9/9/9/9/9/9/7+S1/5G3/8k b")));
        session.undo();
        QCOMPARE(session.state(), TsumeGameSession::State::Ready);
        QCOMPARE(session.sfen(), problems[2].sfen);
        QVERIFY(session.start(problems[1].sfen));
        session.cancel();
        QCOMPARE(session.state(), TsumeGameSession::State::Paused);
        session.retry();
        QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
        QCOMPARE(session.sfen(), problems[1].sfen);
    }
    void deepBuiltInDefenseIsStableAndTimeoutExplains()
    {
        QFile file(QFINDTESTDATA("../data/tsumeshogi/tsume_31ply_1000_20261127.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto contents = file.readAll();
        const auto parsed = TsumeCollection::parse(QString::fromUtf8(contents));
        QCOMPARE(TsumeCollection::verifiedMateLength(contents, parsed), 31);
        QTemporaryDir data;
        TsumeEvaluationCache store(data.path());
        QVERIFY(store.open());
        // 手順が分かっていると応手を探索しない（verifiedLineRepliesWithoutSearch）ので、
        // 検証済みの問題集としては登録せず、手数だけを判定済みにして内蔵探索に応手を決めさせる。
        const QString engineKey = TsumeAnalysisService::computeEngineKey({});
        for (int problemIndex : {0, 13, 275}) {
            store.cache(parsed.positionIds[problemIndex], engineKey, {TsumeEvaluation::Status::Mate, 31, {}, {}});
        }

        // 合駒の多い 31 手詰（第1問・第14問）で、内蔵の判定（反復深化の探索と証明数探索のどちらの結論が
        // 先に出ても）が毎回同じ応手と手数を返すことを確認する。
        for (int problemIndex : {0, 13}) {
            const auto& problem = parsed.problems[problemIndex];
            for (int trial = 0; trial < 3; ++trial) {
                TsumeGameSession session;
                session.configureEngine({}, &store);
                session.setTimeLimit(5000);
                QSignalSpy positions(&session, &TsumeGameSession::positionChanged);
                QVERIFY(session.start(problem.sfen));
                QTRY_COMPARE(session.state(), TsumeGameSession::State::Ready);
                QCOMPARE(session.remainingPlies(), 31);
                QVERIFY(session.play(problem.referenceMoves[0]));
                QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, 6000);
                QCOMPARE(session.remainingPlies(), 29);
                QCOMPARE(positions.last()[1].toString(), problem.referenceMoves[1]);
            }
        }

        // 内蔵の判定が制限時間に達したときは補足文を添えて Inconclusive を返す。
        // 第276問で ３二-２二 と指した後は、詰まないことの確認に10秒以上かかる
        TsumeGameSession timeoutSession;
        timeoutSession.configureEngine({}, &store);
        timeoutSession.setTimeLimit(100);
        QSignalSpy outcomes(&timeoutSession, &TsumeGameSession::finished);
        const auto& heavy = parsed.problems[275];
        QVERIFY(timeoutSession.start(heavy.sfen));
        QTRY_COMPARE(timeoutSession.state(), TsumeGameSession::State::Ready);
        QVERIFY(timeoutSession.play(QStringLiteral("3b2b")));
        QTRY_COMPARE_WITH_TIMEOUT(timeoutSession.state(), TsumeGameSession::State::Paused, 5000);
        QCOMPARE(outcomes.size(), 1);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(outcomes.first()[0]),
                 TsumeGameSession::Outcome::Inconclusive);
        QVERIFY(timeoutSession.detail().contains(QStringLiteral("KomoringHeights")));
    }
    /// 31手詰の第35問は、正解の初手（３五と）の後の応手を内蔵探索が判定時間内に決められず、対局を進められなかった。
    /// 検証済みの正解手順の上を指している間は、探索せずに手順の応手を指す。
    void verifiedLineRepliesWithoutSearch()
    {
        QFile file(QFINDTESTDATA("../data/tsumeshogi/tsume_31ply_1000_20261127.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto contents = file.readAll();
        const auto parsed = TsumeCollection::parse(QString::fromUtf8(contents));
        QTemporaryDir data;
        TsumeProgressRepository repo(data.path());
        TsumeEvaluationCache cache(data.path());
        QVERIFY(repo.open() && cache.open());
        cache.setVerifiedCollection(contents, parsed);
        const auto& problem = parsed.problems[34];
        const QStringList& line = problem.referenceMoves;
        QCOMPARE(line.size(), 31);
        QCOMPARE(line[0], QStringLiteral("2f3e"));

        using State = TsumeGameSession::State;
        TsumeGameSession session;
        session.configureEngine({}, &cache, &repo);
        // 探索に進めば必ず時間切れになる判定時間
        session.setTimeLimit(100);
        QSignalSpy positions(&session, &TsumeGameSession::positionChanged);
        QSignalSpy outcomes(&session, &TsumeGameSession::finished);
        QVERIFY(session.start(problem.sfen));
        QTRY_COMPARE(session.state(), State::Ready);
        QCOMPARE(session.remainingPlies(), 31);

        // 応手は着手の処理から戻った後に届く（盤が攻め方の手を示してから玉方の手を示す）
        QVERIFY(session.play(line[0]));
        QCOMPARE(session.state(), State::Thinking);
        QCOMPARE(positions.last()[1].toString(), line[0]);
        QTRY_COMPARE(session.state(), State::Ready);
        QCOMPARE(positions.last()[1].toString(), line[1]);
        QCOMPARE(session.remainingPlies(), 29);
        QVERIFY(outcomes.isEmpty());

        // 一手戻しても手順の上にいる。最後まで手順どおりに指して詰ませる
        session.undo();
        QCOMPARE(session.sfen(), problem.sfen);
        QCOMPARE(session.remainingPlies(), 31);
        for (qsizetype ply = 0; ply < line.size(); ply += 2) {
            QVERIFY(session.play(line[ply]));
            QTRY_VERIFY(session.state() != State::Thinking);
            if (ply + 1 == line.size()) break;
            QCOMPARE(session.state(), State::Ready);
            QCOMPARE(positions.last()[1].toString(), line[ply + 1]);
            QCOMPARE(session.remainingPlies(), static_cast<int>(line.size() - ply - 2));
        }
        QCOMPARE(session.state(), State::Solved);
        QCOMPARE(outcomes.size(), 1);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(outcomes.first()[0]), TsumeGameSession::Outcome::Solved);
        QCOMPARE(repo.progress(parsed.positionIds[34]).solves, 1);
    }
    /// 手順が分かっていても、手順を外れた手は探索で判定する。外れた後は手順の応手を使わない。
    void knownLineDeviationIsSearched()
    {
        QTemporaryDir data;
        TsumeEvaluationCache store(data.path());
        QVERIFY(store.open());
        const QString engineKey = TsumeAnalysisService::computeEngineKey({});
        for (const auto& problem : std::as_const(problems)) {
            store.cache(TsumeCollection::positionId(problem.sfen), engineKey,
                        {TsumeEvaluation::Status::Mate, 5, problem.referenceMoves, {}});
        }
        using State = TsumeGameSession::State;
        TsumeGameSession session;
        session.configureEngine({}, &store);
        QSignalSpy positions(&session, &TsumeGameSession::positionChanged);
        QSignalSpy outcomes(&session, &TsumeGameSession::finished);

        // 逃れる手: 手順の初手は R*1g。R*1i には 1h1i で逃れる
        QVERIFY(session.start(problems[2].sfen));
        QTRY_COMPARE(session.state(), State::Ready);
        QVERIFY(session.play(QStringLiteral("R*1i")));
        QTRY_COMPARE(session.state(), State::Failed);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(outcomes.last()[0]), TsumeGameSession::Outcome::NoMate);
        QCOMPARE(positions.last()[1].toString(), QStringLiteral("1h1i"));
        // 戻せば手順の上に戻り、手順の手には手順の応手を指す
        session.undo();
        QCOMPARE(session.sfen(), problems[2].sfen);
        QVERIFY(session.play(QStringLiteral("R*1g")));
        QTRY_COMPARE(session.state(), State::Ready);
        QCOMPARE(positions.last()[1].toString(), QStringLiteral("1h2i"));
        QCOMPARE(session.remainingPlies(), 3);

        // 手順の途中で外れる: S*3b 4a4b の後、手順の R*4a ではなく R*5b（4b5b と取られ、残りの手数では詰まない）
        QVERIFY(session.start(problems[3].sfen));
        QTRY_COMPARE(session.state(), State::Ready);
        QVERIFY(session.play(QStringLiteral("S*3b")));
        QTRY_COMPARE(session.state(), State::Ready);
        QCOMPARE(positions.last()[1].toString(), QStringLiteral("4a4b"));
        const QString afterReply = session.sfen();
        outcomes.clear();
        QVERIFY(session.play(QStringLiteral("R*5b")));
        QTRY_COMPARE(session.state(), State::Failed);
        QCOMPARE(outcomes.size(), 1);
        QCOMPARE(qvariant_cast<TsumeGameSession::Outcome>(outcomes.first()[0]), TsumeGameSession::Outcome::TooLong);
        QCOMPARE(positions.last()[1].toString(), QStringLiteral("4b5b"));
        session.undo();
        QCOMPARE(session.sfen(), afterReply);
        QCOMPARE(session.remainingPlies(), 3);
        QVERIFY(session.play(QStringLiteral("R*4a")));
        QTRY_COMPARE(session.state(), State::Ready);
        QCOMPARE(positions.last()[1].toString(), QStringLiteral("4b5b"));
        QCOMPARE(session.remainingPlies(), 1);
        QVERIFY(session.play(QStringLiteral("4d5c+")));
        QTRY_COMPARE(session.state(), State::Solved);
    }

    /// 共有 TsumeAnalysisService による優先度調停・個別キャンセル・FirstMove ヒント・エンジンキー計算
    void sharedAnalysisServicePriorityAndFirstMoveHint()
    {
        const QString builtinKey1 = TsumeAnalysisService::computeEngineKey({});
        const QString builtinKey2 = TsumeAnalysisService::computeEngineKey({});
        QCOMPARE(builtinKey1, builtinKey2);
        QVERIFY(builtinKey1.startsWith(QStringLiteral("shidare-")));

        const QString mockPath = QStringLiteral(MOCK_MATE_EXECUTABLE);
        if (QFile::exists(mockPath)) {
            const QString extKey1 = TsumeAnalysisService::computeEngineKey(mockPath);
            const QString extKey2 = TsumeAnalysisService::computeEngineKey(mockPath);
            QCOMPARE(extKey1, extKey2);
            QVERIFY(extKey1.startsWith(QStringLiteral("komoring-minlength-infinite-alllegal-rootor-v1:")));
        }

        // 共有サービス上の2つのハンドル: 片方をキャンセルしても他方の結果が正しく届くこと
        TsumeAnalysisService shared;
        shared.configure({}, nullptr);
        QList<TsumeEvaluation> res1List;
        QList<TsumeEvaluation> res2List;
        auto h1 = shared.submitHandled(
            problems[0].sfen, 5000, TsumeEvaluation::DetailLevel::LengthOnly,
            TsumeAnalysisService::Priority::Background,
            [&res1List](const TsumeEvaluation& r) { res1List.append(r); });
        auto h2 = shared.submitHandled(
            problems[1].sfen, 5000, TsumeEvaluation::DetailLevel::FullLine,
            TsumeAnalysisService::Priority::Interactive,
            [&res2List](const TsumeEvaluation& r) { res2List.append(r); });
        h1.cancel();
        QTRY_COMPARE_WITH_TIMEOUT(res2List.size(), 1, 10000);
        QCOMPARE(res1List.size(), 0);
        const auto res2 = res2List.first();
        QCOMPARE(res2.status, TsumeEvaluation::Status::Mate);
        QCOMPARE(res2.plies, 5);
        QCOMPARE(res2.pv.size(), 5);
        QCOMPARE(res2.bestMove, res2.pv.first());

        // TsumeHint が共有サービス + FirstMove で最短初手を返すこと
        TsumeHint hint(&shared);
        QSignalSpy hintSpy(&hint, &TsumeHint::changed);
        hint.request(problems[2].sfen, std::nullopt, 5000);
        QCOMPARE(hint.state(), TsumeHint::State::Searching);
        QTRY_COMPARE_WITH_TIMEOUT(hint.state(), TsumeHint::State::Shown, 10000);
        QCOMPARE(hint.move(), problems[2].referenceMoves.first());
    }

    /// 永続化 2 分割シグナル・CollectionSession の pause/resume キュー維持・pageSize ガード・Appender・1 パス positionId
    void progressSplitPauseResumeAndAppender()
    {
        // 1 パス parse で TsumeProblem::positionId が positionIds と一致すること
        const QString collectionText = problems[0].sfen + QLatin1Char('\n') + problems[1].sfen + QLatin1Char('\n');
        const auto parsed = TsumeCollection::parse(collectionText);
        QCOMPARE(parsed.problems.size(), 2);
        QCOMPARE(parsed.problems[0].positionId, parsed.positionIds[0]);
        QCOMPARE(parsed.problems[1].positionId, parsed.positionIds[1]);

        // TsumeCollectionSession::page の pageSize <= 0 ガード
        const auto safePage = TsumeCollectionSession::page(10, 0, 1);
        QCOMPARE(safePage.pages, 10);
        QCOMPARE(safePage.begin, 0);
        QCOMPARE(safePage.end, 1);

        // TsumeProgressRepository のシグナル発火と WAL / user_version
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        TsumeProgressRepository repo(dir.path());
        QVERIFY(repo.open());
        QSignalSpy changedSpy(&repo, &TsumeProgressRepository::progressChanged);
        QSignalSpy resetSpy(&repo, &TsumeProgressRepository::progressReset);
        QVERIFY(repo.recordAttempt(parsed.positionIds[0]));
        QCOMPARE(changedSpy.count(), 1);
        QCOMPARE(changedSpy.first().first().toString(), parsed.positionIds[0]);
        QVERIFY(repo.resetProgress({parsed.positionIds[0]}));
        QCOMPARE(resetSpy.count(), 1);

        // TsumeCollectionWriter::Appender の初回ヘッダ・追記・line 統一
        const QString outPath = dir.filePath(QStringLiteral("out.txt"));
        {
            TsumeCollectionWriter::Appender appender;
            QString err;
            QVERIFY2(appender.open(outPath, {QStringLiteral("# header")}, &err), qPrintable(err));
            QVERIFY2(appender.append(problems[0].sfen, problems[0].referenceMoves, true, &err), qPrintable(err));
        }
        QFile outFile(outPath);
        QVERIFY(outFile.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString written = QString::fromUtf8(outFile.readAll());
        QVERIFY(written.startsWith(QStringLiteral("# header\n")));
        QVERIFY(written.contains(TsumeCollectionWriter::line(problems[0].sfen, problems[0].referenceMoves, true)));

        // TsumeCollectionSession::setPaused(true) -> false がキューを保持して完了すること
        const QString colPath = dir.filePath(QStringLiteral("col.txt"));
        {
            QFile f(colPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write(collectionText.toUtf8());
        }
        TsumeCollectionSession session;
        QVERIFY(session.load(colPath, nullptr, nullptr));
        session.setEngine({});
        session.setTimeoutMs(5000);
        session.evaluate({0, 1});
        session.setPaused(true);
        QTest::qWait(30);
        session.setPaused(false);
        QTRY_VERIFY_WITH_TIMEOUT(session.result(0).has_value() && session.result(1).has_value(), 10000);
        QCOMPARE(session.result(0)->status, TsumeEvaluation::Status::Mate);
        QCOMPARE(session.result(1)->status, TsumeEvaluation::Status::Mate);
    }

    /// 外部エンジンとして起動した Shidare が厳密最短検証・MultiPV・途中経過 info・AND ルート判定を満たすこと
    void externalShidarePassesShortestMateAndMultiPvInfo()
    {
        // 1. TsumeMateEngineClient(requireShortestMate=true) が Shidare を受け入れ、最短5手詰と不詰を返せること
        TsumeMateEngineClient client;
        QSignalSpy readySpy(&client, &TsumeMateEngineClient::ready);
        QSignalSpy unsupportedSpy(&client, &TsumeMateEngineClient::shortestMateUnsupported);
        QSignalSpy errorSpy(&client, &TsumeMateEngineClient::errorOccurred);
        QSignalSpy answeredSpy(&client, &TsumeMateEngineClient::answered);
        TsumeMateEngineClient::Config config;
        config.enginePath = QStringLiteral(SHIDARE_EXECUTABLE);
        config.requireShortestMate = true;
        config.threads = 1;
        client.start(config);
        QTRY_VERIFY_WITH_TIMEOUT(readySpy.count() == 1 || unsupportedSpy.count() > 0 || errorSpy.count() > 0, 10000);
        QCOMPARE(unsupportedSpy.count(), 0);
        QCOMPARE(errorSpy.count(), 0);
        QCOMPARE(readySpy.count(), 1);

        QCOMPARE(client.ask(problems[0].sfen, 10000, true), TsumeMateEngineClient::AskResult::Sent);
        QTRY_COMPARE_WITH_TIMEOUT(answeredSpy.count(), 1, 10000);
        const auto mateAns = qvariant_cast<MateAnswer>(answeredSpy.last().at(0));
        QCOMPARE(mateAns.kind, MateAnswer::Kind::Mate);
        QCOMPARE(mateAns.pv.size(), 5);
        QVERIFY(TsumeCollection::validMateLine(problems[0].sfen, mateAns.pv));

        QCOMPARE(client.ask(QStringLiteral("k8/9/9/9/9/9/9/9/9 b - 1"), 10000, true),
                 TsumeMateEngineClient::AskResult::Sent);
        QTRY_COMPARE_WITH_TIMEOUT(answeredSpy.count(), 2, 10000);
        QCOMPARE(qvariant_cast<MateAnswer>(answeredSpy.last().at(0)).kind, MateAnswer::Kind::NoMate);
        client.shutdown();

        // 2. go mate の MultiPV と RootIsAndNodeIfChecked=true の info 行を UsiLineParser が正しく解釈できること
        auto readUntilCheckmate = [](QProcess& proc) -> QList<QString> {
            QList<QString> out;
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < 10000) {
                while (proc.canReadLine()) {
                    const QString line = QString::fromUtf8(proc.readLine().trimmed());
                    out.append(line);
                    if (line == QLatin1String("checkmate") || line.startsWith(QLatin1String("checkmate "))) {
                        return out;
                    }
                }
                proc.waitForReadyRead(100);
            }
            return out;
        };

        QProcess process;
        process.start(QStringLiteral(SHIDARE_EXECUTABLE), {});
        QVERIFY(process.waitForStarted());
        process.write("usi\n");
        QCOMPARE(response(process, "usiok"), QByteArray("usiok"));
        process.write("setoption name MultiPV value 3\n"
                      "setoption name PostSearchLevel value MinLength\n"
                      "setoption name RootIsAndNodeIfChecked value true\n"
                      "setoption name NodesLimit value 0\n"
                      "isready\n");
        QCOMPARE(response(process, "readyok"), QByteArray("readyok"));

        // 余詰のある局面（複数初手で詰み）で multipv 1 / 2 以上の info 行が返ること
        process.write("position sfen 5k3/9/9/3+P1B1N1/9/9/9/9/9 b RSrb4g3s3n4l17p 1\ngo mate 5000\n");
        const QList<QString> multiLines = readUntilCheckmate(process);
        QVERIFY(!multiLines.isEmpty());
        QVERIFY(multiLines.last().startsWith(QStringLiteral("checkmate ")));
        QMap<int, UsiInfo> mateRows;
        for (const QString& line : multiLines) {
            if (!line.startsWith(QStringLiteral("info "))) continue;
            const auto parsed = UsiLineParser::parseInfo(line);
            if (parsed && parsed->score.isMate() && !parsed->pv.isEmpty()) {
                mateRows.insert(parsed->multipv, *parsed);
            }
        }
        QVERIFY(mateRows.contains(1));
        QVERIFY(mateRows.contains(2));
        QVERIFY(mateRows.value(1).score.mateWin);
        QVERIFY(mateRows.value(2).score.mateWin);
        QVERIFY(mateRows.value(1).pv.first() != mateRows.value(2).pv.first());

        // すでに詰んでいる AND ノード（0手詰）で score mate -0 と checkmate が返ること
        process.write("setoption name MultiPV value 1\n"
                      "position sfen 8k/6G2/7G1/9/9/9/9/9/9 b R 1 moves R*1b\ngo mate 5000\n");
        const QList<QString> zeroLines = readUntilCheckmate(process);
        QVERIFY(!zeroLines.isEmpty());
        QCOMPARE(zeroLines.last(), QStringLiteral("checkmate"));
        bool sawZeroMateInfo = false;
        for (const QString& line : zeroLines) {
            if (!line.startsWith(QStringLiteral("info "))) continue;
            const auto parsed = UsiLineParser::parseInfo(line);
            if (parsed && parsed->score.isMate() && parsed->score.mateCountKnown
                && !parsed->score.mateWin && parsed->score.value == 0) {
                sawZeroMateInfo = true;
            }
        }
        QVERIFY(sawZeroMateInfo);

        process.write("quit\n");
        QVERIFY(process.waitForFinished());
        QCOMPARE(process.exitCode(), 0);
    }
};
QTEST_GUILESS_MAIN(TestTsumePlay)
#include "tst_tsume_play.moc"
