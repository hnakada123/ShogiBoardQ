#include <QtTest>
#include <QProcess>
#include <QSemaphore>
#include <QSignalSpy>

#include "mateoracle.h"
#include "matequeryloop.h"
#include "tsumecertificationpipeline.h"
#include "tsumelocalsolver.h"
#include "tsumemateengineclient.h"
#include "tsumepositionops.h"
#include "tsumeshogigenerator.h"
#include "tsumeshogiverifier.h"
#include "tsumeverificationjob.h"
#include "usienginesession.h"
#include <position.h>
#include <tsume.h>

#include <atomic>
#include <iterator>
#include <set>

namespace {
const QString kUnique = QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b N 1");
// kUnique に1三歩を足した局面。N*2c の即詰は変わらず、1二歩成などの王手が加わるので検査に問い合わせが要る。
// 1二桂と1三歩の除去は内蔵探索の事前選別を通ってエンジンに送られる（他の除去は選別で却下される）
const QString kUniqueDecorated = QStringLiteral("7nk/7nn/8P/9/9/9/9/9/9 b N 1");
const QString kSecond = QStringLiteral("9/9/9/R8/9/9/1k2+S4/9/3+N5 b RG2b3g3s3n4l18p 1");
const QString kThird = QStringLiteral("9/9/9/9/9/9/7+S1/5G2k/9 b RSr2b3g2s4n4l18p 1");
const QString kFourth = QStringLiteral("5k3/9/9/3+P1B1N1/9/9/9/9/9 b RSrb4g3s3n4l17p 1");
// 初手 3c3b+ だけが詰む3手詰。2a1a の後は 3b2b と 2c2b の2通りで詰む（KomoringHeights 1.1.0 で照合済み）。
const QString kFinalTwo = QStringLiteral("7k1/9/6L+S1/9/9/9/9/9/9 b 2r2b4g3s4n3l18p 1");
// 初手 7e7b だけが詰む5手詰。8b への合駒が最長抵抗（あと3手）で、9b9c は1手で詰む変化だが詰手が2通りある
// （変化別詰）。KomoringHeights 1.1.0 で最終手許容なら合格と照合済み。
const QString kVariation = QStringLiteral("3+P5/k8/9/9/1G+R6/9/9/9/9 b Sr2b3g3s4n4l17p 1");
using Status = TsumeshogiVerifier::Status;
using Reply = TsumeshogiVerifier::Reply;

QString after(const QString& sfen, const QString& moves)
{
    shogi::Position position;
    if (!position.set_sfen(sfen.toStdString(), true)) qFatal("Invalid fixture");
    for (const auto& move : moves.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (!position.apply_usi_move(move.toStdString())) qFatal("Invalid fixture move");
    return QString::fromStdString(position.to_sfen());
}

// 深さ制限はUnknown。有限探索のLimitを不詰証明へ変換しない。
// 探索は深さ5手までなので時間は限らない（時間で打ち切ると、Debug ビルドなど遅い環境だけ答えが Unknown に変わる）
constexpr int kNoTimeLimit = 0;
Reply solve(const QString& sfen, QStringList& pv)
{
    shogi::Position position;
    if (!position.set_sfen(sfen.toStdString(), true)) return Reply::Unknown;
    const auto attacker = position.side_to_move();
    std::atomic_bool stop{false};
    shogi::TsumeSearch search;
    auto result = search.solve(position, attacker, 5, kNoTimeLimit, stop);
    if (result.status == shogi::TsumeStatus::NoMate) return Reply::NoMate;
    if (result.status != shogi::TsumeStatus::Mate) return Reply::Unknown;
    int remaining = result.plies;
    while (remaining > 0) {
        if (!result.move.is_valid()) return Reply::Unknown;
        pv.append(QString::fromStdString(position.move_to_usi(result.move)));
        position.do_move(result.move);
        --remaining;
        result = search.solve(position, attacker, remaining, kNoTimeLimit, stop);
        if (result.status != shogi::TsumeStatus::Mate) return Reply::Unknown;
    }
    return Reply::Mate;
}

Status run(TsumeshogiVerifier& verifier, bool unknownOnly = false)
{
    for (int queries = 0; queries < 2000 && verifier.result().status == Status::Running; ++queries) {
        const QString sfen = verifier.nextPosition();
        if (sfen.isEmpty()) continue;
        QStringList pv;
        const auto reply = unknownOnly ? Reply::Unknown : solve(sfen, pv);
        verifier.submit(reply, pv);
    }
    return verifier.result().status;
}

// 採択方針の検査専用の代用エンジン。深さ5で詰みが見つからない局面を不詰として答える。
// 実エンジンでの照合は komoringIntegration() で行う。
Reply scripted(const QString& sfen, QStringList& pv)
{
    const auto reply = solve(sfen, pv);
    return reply == Reply::Unknown ? Reply::NoMate : reply;
}

Status runScripted(TsumeshogiVerifier& verifier)
{
    for (int queries = 0; queries < 2000 && verifier.result().status == Status::Running; ++queries) {
        const QString sfen = verifier.nextPosition();
        if (sfen.isEmpty()) continue;
        QStringList pv;
        const auto reply = scripted(sfen, pv);
        verifier.submit(reply, pv);
    }
    return verifier.result().status;
}
}

class TestTsumeshogiVerification : public QObject
{
    Q_OBJECT
    using Stage = TsumeCertificationPipeline::Stage;

    /// 生成器を、エンジン（スタブ）が準備できて候補を待っている状態にする
    static void prepare(TsumeshogiGenerator& generator, int target = 1)
    {
        generator.m_settings.targetMoves = target;
        generator.m_settings.maxPositionsToFind = 1;
        generator.m_settings.timeoutMs = 5000;
        generator.m_useBuiltin = false;
        generator.m_running = false;
        generator.createClient();
        TsumeMateEngineClient::Config config;
        config.useBuiltinSolver = false;
        generator.m_client->start(config);
        // スタブは ready() を自動送出しないため、m_running=false の間に client を Ready 状態へ進める
        emit generator.m_client->oracle()->session()->ready();
        generator.m_running = true;
        generator.m_elapsedTimer.start();
    }

    static TsumeCertificationPipeline::Policy jobPolicy(int target, bool allowFinal = true, int timeoutMs = 5000)
    {
        return TsumeCertificationPipeline::Policy::candidate(target, timeoutMs, allowFinal);
    }

    static MateAnswer mate(const QStringList& pv) { return {MateAnswer::Kind::Mate, pv}; }
    static MateAnswer noMate() { return {MateAnswer::Kind::NoMate, {}}; }
    static MateAnswer unknown() { return {MateAnswer::Kind::Unknown, {}}; }
    /// 代用エンジン（scripted）の答え
    static MateAnswer scriptedAnswer(const QString& sfen)
    {
        QStringList pv;
        return scripted(sfen, pv) == Reply::Mate ? mate(pv) : noMate();
    }

    /// 検査中の問い合わせに一律の答えを返して検査を終える
    static void answerVerification(TsumeCertificationPipeline& job, const MateAnswer& answer)
    {
        const auto verifying = [&job]() { return job.stage() == Stage::VerifyBase || job.stage() == Stage::VerifyTrimmed; };
        for (int i = 0; i < 1000 && verifying(); ++i) {
            // 検査を終えると、同じ呼び出しで次の段階（除去）の問い合わせが返る。それには答えない
            if (job.nextQuery() && verifying()) job.submit(answer, 0);
        }
    }

    /// 候補を代用エンジンの答えで最後まで進める。送った問い合わせの段階を stages に残す
    static void driveScripted(TsumeCertificationPipeline& job, QList<Stage>* stages = nullptr)
    {
        for (int i = 0; i < 5000 && !job.isDone(); ++i) {
            const std::optional<MateQuery> query = job.nextQuery();
            if (!query) continue;
            if (stages) stages->append(job.stage());
            job.submit(scriptedAnswer(query->sfen), 0);
        }
    }

    /// kUniqueDecorated の候補を、元局面の検査を通して除去の段階まで進める
    static void toTrimming(TsumeCertificationPipeline& job)
    {
        QVERIFY(job.nextQuery());
        job.submit(mate({QStringLiteral("N*2c")}), 0);
        QCOMPARE(job.stage(), Stage::VerifyBase);
        answerVerification(job, noMate()); // 1二歩成などの別の王手を不詰として検査を通す
        QCOMPARE(job.stage(), Stage::TrimProbe);
    }

private slots:
    void rejectsKnownAlternatives_data()
    {
        QTest::addColumn<QString>("sfen");
        QTest::addColumn<int>("plies");
        QTest::newRow("second-root") << kSecond << 5;
        QTest::newRow("fourth-root") << kFourth << 5;
        QTest::newRow("fourth-middle") << after(kFourth, QStringLiteral("S*3b 4a4b")) << 3;
        QTest::newRow("fourth-last") << after(kFourth, QStringLiteral("S*3b 4a4b R*4a 4b5b")) << 1;
    }
    void rejectsKnownAlternatives()
    {
        QFETCH(QString, sfen);
        QFETCH(int, plies);
        TsumeshogiVerifier verifier;
        verifier.start(sfen, plies);
        QCOMPARE(run(verifier), Status::Multiple);
    }
    void reportsWhereTheAlternativeIs_data()
    {
        QTest::addColumn<QString>("sfen");
        QTest::addColumn<QString>("line");
        QTest::addColumn<int>("cookPly");
        QTest::addColumn<QString>("cookMove");
        // 同梱の5・7手詰の攻方に、玉方の持ち駒を1枚渡した局面。初手は唯一で、途中の手に余詰がある
        // 作意 8a7b+ も余詰 B*1f（〜B*4c）も残りの5手で詰む（1筋先頭の合法手生成では B*1f が先に見つかる）
        QTest::newRow("third-move") << QStringLiteral("1S1ks4/9/4R4/9/9/9/9/9/9 b Brb4g2s4n4l18p 1")
                                    << QStringLiteral("5c6c+ 5a6b 8a7b+ 6a5a 6c6b 5a4a S*3b") << 2 << QStringLiteral("B*1f");
        // 先に見つかる手は残りの3手より長い手数で詰む。残りの手数どおりに詰む手を作意として返す
        QTest::newRow("longer-move-found-first") << QStringLiteral("1g7/k1S6/B8/s8/2G6/N8/9/9/9 b Rrb2g2s3n4l18p 1")
                                                 << QStringLiteral("7b8a 9b9c G*9b 9c8c 7e8d") << 2 << QStringLiteral("7e8d");
        QTest::newRow("longer-promotion-found-first") << QStringLiteral("1p7/9/2k6/2B1G4/1G1B5/9/9/9/9 b N2r2g4s3n4l17p 1")
                                                      << QStringLiteral("5d6c 7c8b 7d8c+ 8b9a 8c9b") << 2
                                                      << QStringLiteral("7d9b+");
    }
    void reportsWhereTheAlternativeIs()
    {
        // 余詰の修復は、余詰のある局面までの手順と、残す手（作意）・消す手（余詰）を使う。
        // 作意は残りの手数どおりに詰む手で、見つけた順では決めない
        QFETCH(QString, sfen);
        QFETCH(QString, line);
        QFETCH(int, cookPly);
        QFETCH(QString, cookMove);
        const QStringList pv = line.split(QLatin1Char(' '));
        TsumeshogiVerifier verifier;
        verifier.start(sfen, static_cast<int>(pv.size()));
        QCOMPARE(runScripted(verifier), Status::Multiple);
        const auto& result = verifier.result();
        QCOMPARE(result.cookPly, cookPly);
        QCOMPARE(result.cookPath, pv.first(cookPly));
        QCOMPARE(result.mainMove, pv.at(cookPly));
        QCOMPARE(result.cookMove, cookMove);
    }
    void acceptsIndependentlyCheckedSingleMove()
    {
        // 攻駒は持桂1枚だけ。王手はN*2cのみ。玉方の全応手は0（python-shogiでも確認）。
        TsumeshogiVerifier verifier;
        verifier.start(kUnique, 1);
        QCOMPARE(run(verifier, true), Status::Unique);
        QCOMPARE(verifier.result().pv, QStringList{QStringLiteral("N*2c")});
        verifier.start(kUnique, 3);
        QCOMPARE(run(verifier, true), Status::WrongLength);
    }
    void longerAlternativeIsNotDiscarded()
    {
        // S*3b（5手）とS*4b（7手）だけの証明を供給。他の手はUnknownのまま。
        std::set<QString> selected;
        for (const auto& move : {QStringLiteral("S*3b"), QStringLiteral("S*4b")}) {
            shogi::Position position;
            QVERIFY(position.set_sfen(after(kFourth, move).toStdString(), true));
            for (const auto& defense : position.generate_legal_moves()) {
                auto child = position;
                child.do_move(defense);
                selected.insert(QString::fromStdString(child.to_sfen()));
            }
        }
        TsumeshogiVerifier verifier;
        verifier.start(kFourth, 5);
        bool sawLongPv = false;
        for (int i = 0; i < 2000 && verifier.result().status == Status::Running; ++i) {
            const auto query = verifier.nextPosition();
            if (query.isEmpty()) continue;
            QStringList pv;
            const auto reply = selected.count(query) ? solve(query, pv) : Reply::Unknown;
            sawLongPv |= reply == Reply::Mate && pv.size() == 5;
            verifier.submit(reply, pv);
        }
        QVERIFY(sawLongPv);
        QCOMPARE(verifier.result().status, Status::Multiple);
        // 初手の余詰は、手順なしで返す。残りの手数どおりに詰む S*3b が作意、長い S*4b が余詰
        QCOMPARE(verifier.result().cookPly, 0);
        QVERIFY(verifier.result().cookPath.isEmpty());
        QCOMPARE(verifier.result().mainMove, QStringLiteral("S*3b"));
        QCOMPARE(verifier.result().cookMove, QStringLiteral("S*4b"));
    }
    void promotionAndNonPromotionAreDistinct()
    {
        // 即詰みは3b3aと3b3a+の2手（python-shogiでも全合法手を列挙して確認）。
        TsumeshogiVerifier verifier;
        verifier.start(QStringLiteral("8k/6Rnn/9/9/9/9/9/9/9 b - 1"), 1);
        QCOMPARE(run(verifier, true), Status::Multiple);
        // 根の局面は最終手でも複数解を許容しない（1手詰の初手）
        verifier.start(QStringLiteral("8k/6Rnn/9/9/9/9/9/9/9 b - 1"), 1, {true});
        QCOMPARE(run(verifier, true), Status::Multiple);
    }
    void finalMoveAlternativesFollowOption()
    {
        TsumeshogiVerifier verifier;
        verifier.start(kFinalTwo, 3, {true});
        QCOMPARE(runScripted(verifier), Status::Unique);
        QCOMPARE(verifier.result().pv.size(), 3);
        QCOMPARE(verifier.result().pv[0], QStringLiteral("3c3b+"));
        QCOMPARE(verifier.result().pv[1], QStringLiteral("2a1a"));
        verifier.start(kFinalTwo, 3, {false});
        QCOMPARE(runScripted(verifier), Status::Multiple);
        // 既定値は許容
        verifier.start(kFinalTwo, 3);
        QCOMPARE(runScripted(verifier), Status::Unique);
    }
    void optionalNoSurplusCheck()
    {
        TsumeshogiVerifier verifier;
        verifier.start(kUnique, 1, {true, true});
        QCOMPARE(run(verifier, true), Status::Unique);
        QCOMPARE(verifier.result().checkedMatePositions, 1);
        const auto surplus = QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b NL 1");
        verifier.start(surplus, 1, {true, true});
        QCOMPARE(runScripted(verifier), Status::Surplus);
        verifier.start(surplus, 1);
        QCOMPARE(runScripted(verifier), Status::Unique);
        // 最終手複数解の省略経路でも持駒を確認する。
        verifier.start(kFinalTwo, 3, {true, true});
        QCOMPARE(runScripted(verifier), Status::Unique);
        QVERIFY(verifier.result().checkedMatePositions >= 2);
        // 旧3手詰19番。途中で取った金が詰め上がりに残る。
        const auto finalSurplus = QStringLiteral("2kg5/9/1+R2+R4/9/9/9/9/9/9 b 2b3g4s4n4l18p 1");
        verifier.start(finalSurplus, 3, {true, true});
        QCOMPARE(runScripted(verifier), Status::Surplus);
    }
    void rejectsSurplusInAnotherLongestDefense()
    {
        // 保存手順は駒余りなし。別の同手数の応手（合駒）も省略せず検査する。
        const auto sfen = QStringLiteral("2+R6/9/9/9/9/9/9/k8/2B6 b rb4g4s4n4l18p 1");
        shogi::Position terminal;
        QVERIFY(terminal.set_sfen(after(sfen, QStringLiteral("7a7h 9h9i 7h8h")).toStdString(), true));
        QVERIFY(terminal.generate_legal_moves().empty());
        for (int piece = 1; piece <= 7; ++piece)
            QCOMPARE(terminal.hand_count(shogi::Color::Black, static_cast<shogi::PieceType>(piece)), 0);
        TsumeshogiVerifier verifier;
        verifier.start(sfen, 3, {true});
        QCOMPARE(runScripted(verifier), Status::Unique);
        verifier.start(sfen, 3, {true, true});
        QCOMPARE(runScripted(verifier), Status::Surplus);
    }
    void acceptsAlternativesInShorterVariations()
    {
        // 変化 9b9c には即詰が2手あるが、主手順ではないので余詰と数えない
        shogi::Position variation;
        QVERIFY(variation.set_sfen(after(kVariation, QStringLiteral("7e7b 9b9c")).toStdString(), true));
        int mates = 0;
        for (const auto& move : variation.generate_checking_moves()) {
            auto next = variation;
            next.do_move(move);
            if (next.generate_legal_moves().empty()) ++mates;
        }
        QVERIFY(mates >= 2);
        TsumeshogiVerifier verifier;
        verifier.start(kVariation, 5, {true});
        QCOMPARE(runScripted(verifier), Status::Unique);
        QCOMPARE(verifier.result().pv.size(), 5);
        QCOMPARE(verifier.result().pv[0], QStringLiteral("7e7b"));
    }
    void everyExitCancelsPrefetch_data()
    {
        QTest::addColumn<int>("exitPath");
        QTest::newRow("stop") << 0;
        QTest::newRow("target-reached") << 1;
        QTest::newRow("engine-error") << 2;
    }
    void everyExitCancelsPrefetch()
    {
        QFETCH(int, exitPath);
        TsumeshogiGenerator generator;
        QSignalSpy found(&generator, &TsumeshogiGenerator::positionFound);
        for (int cycle = 0; cycle < 10; ++cycle) {
            prepare(generator);
            QSemaphore started;
            QSemaphore release;
            CancelFlag cancel;
            generator.m_batchTask.start(
                [&started, &release, &cancel](CancelFlag cancelFlag) {
                    cancel = cancelFlag;
                    started.release();
                    release.acquire();
                    return TsumeLocalSolver::ScreenBatch{};
                },
                []() { return TsumeLocalSolver::ScreenBatch{}; });
            QVERIFY(started.tryAcquire(1, 5000));
            QPointer<MateOracle> engine = generator.m_client->oracle();
            QVERIFY(!engine.isNull());
            if (exitPath == 0) generator.stop();
            else if (exitPath == 1) {
                // 採択した候補で上限に届く
                auto job = std::make_unique<TsumeCertificationPipeline>(kUnique, jobPolicy(1));
                driveScripted(*job);
                QVERIFY(job->outcome());
                generator.m_job = std::move(job);
                generator.onCandidateFinished();
                QCOMPARE(found.size(), cycle + 1);
            } else generator.onEngineError(QStringLiteral("test engine failure"));
            QVERIFY(!generator.isRunning());
            // ワーカーが保持する同じフラグを検査。QFuture::cancel だけでは探索は止まらない。
            QVERIFY(cancel && cancel->load());
            QVERIFY(generator.m_batchTask.wasWatcherCanceled());
            release.release();
            generator.m_batchTask.cancelAndWait();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QVERIFY(engine.isNull());
            QVERIFY(generator.m_foundSfens.isEmpty());
        }
    }

    void batchCountsGeneratedPositionsAndKeepsOnlyCandidates()
    {
        TsumeshogiGenerator generator;
        QSignalSpy progress(&generator, &TsumeshogiGenerator::progressUpdated);
        prepare(generator, 3);
        generator.m_settings.posGenSettings.maxAttackPieces = 4;
        generator.m_job = std::make_unique<TsumeCertificationPipeline>(kUnique, jobPolicy(1));   // 調べている候補がある
        generator.startBatchGeneration();
        QVERIFY(generator.m_batchTask.isPending());
        QTRY_VERIFY_WITH_TIMEOUT(progress.size() == 1, 30000);
        // 進捗には候補以外も含む生成局面数を通知し、キューには事前選別を通った局面だけを積む
        QVERIFY(generator.m_generatedCount >= 1);
        QCOMPARE(progress.size(), 1);
        QCOMPARE(progress[0][0].toInt(), generator.m_generatedCount);
        QVERIFY(generator.m_positionQueue.size() <= 8);
        const std::atomic_bool noStop{false};
        TsumeLocalSolver::ScreenLimits limits;
        limits.timeLimitMs = limits.alternativeTimeLimitMs = 3000;
        limits.alternativeExtraPlies = 2;
        // 時間切れのまま通した局面は制限を広げると除外されうるため、食い違いはその数までに限る
        QStringList rejected;
        TsumeLocalSolver solver;
        for (const QString& sfen : std::as_const(generator.m_positionQueue)) {
            const auto verdict = solver.screenForTarget(sfen, 3, limits, noStop, 2);
            if (verdict != TsumeLocalSolver::ScreenVerdict::Candidate
                && verdict != TsumeLocalSolver::ScreenVerdict::Unknown) {
                rejected.append(sfen);
            }
        }
        QVERIFY2(rejected.size() <= generator.m_screenUnknownCount,
                 qPrintable(rejected.join(QStringLiteral(", "))));
        generator.stop();
    }
    void trimmingSkipsRemovalsRejectedByScreening()
    {
        // kFinalTwo は初手 3c3b+ の3手詰。香か成銀を除くと3手で詰まないので、除去候補はエンジンに送られない
        TsumeCertificationPipeline job(kFinalTwo, jobPolicy(3, true));
        QList<Stage> stages;
        driveScripted(job, &stages);
        QCOMPARE(job.stage(), Stage::Certified);
        QVERIFY(!stages.contains(Stage::TrimProbe));
        QCOMPARE(job.outcome()->sfen, kFinalTwo);
        QCOMPARE(job.outcome()->pv.size(), 3);
    }
    void generatorPassesFinalMoveOption_data()
    {
        QTest::addColumn<bool>("allow");
        QTest::newRow("allow") << true;
        QTest::newRow("strict") << false;
    }
    void generatorPassesFinalMoveOption()
    {
        QFETCH(bool, allow);
        TsumeCertificationPipeline job(kFinalTwo, jobPolicy(3, allow));
        driveScripted(job);
        if (allow) {
            // 香・成銀の除去は内蔵探索で却下されるので、検査合格後にそのまま採択する
            QCOMPARE(job.stage(), Stage::Certified);
            QCOMPARE(job.outcome()->sfen, kFinalTwo);
            QCOMPARE(job.rejectedCount(), 0);
        } else {
            QCOMPARE(job.stage(), Stage::Rejected);
            QVERIFY(!job.outcome());
            QCOMPARE(job.rejectedCount(), 1);
            QCOMPARE(job.inconclusiveCount(), 0);
        }
    }
    /// 生成器は候補の処理の段階を進捗として知らせ、棄却の数を集計する
    void generatorRelaysCandidateProgress()
    {
        TsumeshogiGenerator generator;
        QSignalSpy found(&generator, &TsumeshogiGenerator::positionFound);
        QSignalSpy verification(&generator, &TsumeshogiGenerator::verificationProgress);
        QSignalSpy phases(&generator, &TsumeshogiGenerator::searchPhaseStarted);
        QSignalSpy stats(&generator, &TsumeshogiGenerator::verificationStatsUpdated);
        prepare(generator, 3);
        generator.m_settings.allowFinalMoveAlternatives = false;
        generator.m_settings.maxPositionsToFind = 0;
        generator.m_positionQueue = {kFinalTwo, kUnique, kUnique, kUnique};
        generator.startNextCandidate();
        QVERIFY(generator.m_job);
        auto* oracle = generator.m_client->oracle();
        QVERIFY(oracle != nullptr);
        auto* session = oracle->session();
        // 最初の候補を終えて探索に戻るまで答える
        for (int i = 0; i < 1000 && phases.isEmpty(); ++i) {
            QCoreApplication::processEvents();
            if (!oracle->isAsking()) continue;
            const QString query = session->positions.last().mid(QStringLiteral("position sfen ").size());
            QStringList pv;
            UsiCheckmate reply;
            reply.result = scripted(query, pv) == Reply::Mate ? UsiCheckmate::Result::Mate : UsiCheckmate::Result::NoMate;
            reply.pv = pv;
            emit session->checkmateReceived(reply);
        }
        QCOMPARE(found.size(), 0);
        QVERIFY(!verification.isEmpty());
        QCOMPARE(verification.first().first().toInt(), 1);
        QCOMPARE(phases.size(), 1);   // 検査まで進んだ候補を終えて探索に戻った
        QCOMPARE(stats.size(), 1);
        QCOMPARE(stats[0][0].toInt(), 1);
        generator.stop();
    }
    void komoringIntegration()
    {
        const QString enginePath = qEnvironmentVariable("SHOGIBOARDQ_TEST_KOMORING");
        if (enginePath.isEmpty()) QSKIP("Set SHOGIBOARDQ_TEST_KOMORING for the optional real-engine test");
        QProcess engine;
        engine.start(enginePath, {});
        QVERIFY(engine.waitForStarted());
        const auto send = [&engine](const QString& line) {
            engine.write(line.toUtf8() + '\n');
            return engine.waitForBytesWritten();
        };
        const auto read = [&engine](const QString& prefix) {
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < 15000) {
                while (engine.canReadLine()) {
                    const QString line = QString::fromUtf8(engine.readLine()).trimmed();
                    if (line.startsWith(prefix)) return line;
                }
                if (engine.state() == QProcess::NotRunning) break;
                engine.waitForReadyRead(50);
            }
            return QString{};
        };
        QVERIFY(send(QStringLiteral("usi")));
        QCOMPARE(read(QStringLiteral("usiok")), QStringLiteral("usiok"));
        QVERIFY(send(QStringLiteral("setoption name Threads value 1")));
        QVERIFY(send(QStringLiteral("setoption name USI_Hash value 128")));
        QVERIFY(send(QStringLiteral("setoption name PostSearchLevel value MinLength")));
        QVERIFY(send(QStringLiteral("setoption name GenerateAllLegalMoves value true")));
        QVERIFY(send(QStringLiteral("setoption name MultiPV value 1")));
        QVERIFY(send(QStringLiteral("isready")));
        QCOMPARE(read(QStringLiteral("readyok")), QStringLiteral("readyok"));
        struct Case { QString sfen; int plies; bool allowFinal; Status expected; };
        const Case cases[]{
            {kSecond, 5, true, Status::Multiple},
            {kThird, 5, true, Status::Unique},
            {kFourth, 5, true, Status::Multiple},
            {kUnique, 1, true, Status::Unique},
            {kFinalTwo, 3, true, Status::Unique},
            {kFinalTwo, 3, false, Status::Multiple},
            {kVariation, 5, true, Status::Unique},
        };
        for (std::size_t i = 0; i < std::size(cases); ++i) {
            TsumeshogiVerifier verifier;
            verifier.start(cases[i].sfen, cases[i].plies, {cases[i].allowFinal});
            QElapsedTimer timer;
            timer.start();
            int queries = 0;
            while (verifier.result().status == Status::Running) {
                if (timer.elapsed() >= 30000) verifier.abort();
                const QString query = verifier.nextPosition();
                if (query.isEmpty()) continue;
                ++queries;
                QVERIFY(send(QStringLiteral("position sfen ") + query));
                QVERIFY(send(QStringLiteral("go mate 1000")));
                const QString reply = read(QStringLiteral("checkmate "));
                QVERIFY2(!reply.isEmpty(), "Missing checkmate response");
                const QString value = reply.mid(10);
                if (value == QStringLiteral("nomate")) verifier.submit(Reply::NoMate);
                else if (value == QStringLiteral("timeout") || value == QStringLiteral("notimplemented"))
                    verifier.submit(Reply::Unknown);
                else verifier.submit(Reply::Mate, value.split(QLatin1Char(' '), Qt::SkipEmptyParts));
            }
            qInfo() << "Komoring case" << i << "queries" << queries << "ms" << timer.elapsed();
            QCOMPARE(verifier.result().status, cases[i].expected);
            if (cases[i].expected == Status::Unique)
                QCOMPARE(verifier.result().pv.size(), cases[i].plies);
        }
        QVERIFY(send(QStringLiteral("quit")));
        QVERIFY(engine.waitForFinished());
    }
    void inconclusiveAndInvalidRepliesNeverPass()
    {
        TsumeshogiVerifier verifier;
        verifier.start(kSecond, 5);
        const auto query = verifier.nextPosition();
        QVERIFY(!query.isEmpty());
        verifier.submit(Reply::Mate, {QStringLiteral("7g7f")}); // 不正なPV
        QCOMPARE(run(verifier, true), Status::Unknown);
        verifier.start(kSecond, 5);
        verifier.abort();
        QCOMPARE(verifier.result().status, Status::Unknown);
        QVERIFY(verifier.nextPosition().isEmpty());
        verifier.start(QStringLiteral("invalid"), 5);
        QCOMPARE(verifier.result().status, Status::Invalid);
    }
    void noMateAndNonCheckingMoves()
    {
        TsumeshogiVerifier verifier;
        verifier.start(QStringLiteral("k8/9/9/9/9/9/9/9/9 b - 1"), 1);
        QCOMPARE(run(verifier), Status::NoMate);
    }
    void stopBeforeVerificationDoesNotPublish()
    {
        TsumeCertificationPipeline job(kUnique, jobPolicy(1));
        QVERIFY(job.nextQuery());
        job.submit(mate({QStringLiteral("N*2c")}), 0);
        QCOMPARE(job.stage(), Stage::VerifyBase);
        job.abort();
        QVERIFY(!job.nextQuery());
        job.submit(mate({QStringLiteral("N*2c")}), 0);
        QCOMPARE(job.stage(), Stage::Rejected);
        QVERIFY(!job.outcome());
    }
    void trimmingStopDoesNotPublishIncompleteBase()
    {
        TsumeCertificationPipeline job(kUniqueDecorated, jobPolicy(1));
        toTrimming(job);
        // 2一桂・2二桂の除去は内蔵探索で却下され、最初にエンジンへ送られるのは1二桂を除いた局面
        const std::optional<MateQuery> trim = job.nextQuery();
        QVERIFY(trim);
        QVERIFY(trim->sfen != kUniqueDecorated);
        job.submit(mate({QStringLiteral("N*2c")}), 0); // 除去後の1手PVだけでは未検証
        QCOMPARE(job.stage(), Stage::VerifyTrimmed);
        job.abort();
        QVERIFY(!job.outcome());
    }
    void inconclusiveTrimRejectsEntireCandidate()
    {
        TsumeCertificationPipeline job(kUniqueDecorated, jobPolicy(1));
        toTrimming(job);
        QVERIFY(job.nextQuery());
        job.submit(mate({QStringLiteral("N*2c")}), 0); // 1二桂を除いた局面の候補PV
        answerVerification(job, unknown());           // 除去後の検査は判定不能
        // 「除去不能」と解釈せず、局面全体を採択から外す
        QCOMPARE(job.stage(), Stage::Rejected);
        QCOMPARE(job.inconclusiveCount(), 1);
        QVERIFY(!job.outcome());
    }
    void timeoutAndLateResponseDoNotCertify()
    {
        const QStringList pv{QStringLiteral("G*9g"), QStringLiteral("8g8h"), QStringLiteral("R*8g"),
                             QStringLiteral("8h9i"), QStringLiteral("9g9h")};
        TsumeCertificationPipeline job(kSecond, jobPolicy(5, true, 1000));
        QVERIFY(job.nextQuery());
        job.submit(mate(pv), 0);
        QCOMPARE(job.stage(), Stage::VerifyBase);
        QVERIFY(job.nextQuery());
        // stop後の遅延応答は不明として扱う
        UsiCheckmate late;
        late.result = UsiCheckmate::Result::Mate;
        late.pv = {QStringLiteral("N*2c")};
        late.stopped = true;
        QCOMPARE(MateAnswer::fromCheckmate(late).kind, MateAnswer::Kind::Unknown);
        job.submit(MateAnswer::fromCheckmate(late), 1000); // 検査の総予算を使い切った
        QVERIFY(!job.nextQuery());
        QCOMPARE(job.stage(), Stage::Rejected);
        QCOMPARE(job.inconclusiveCount(), 1);
        QVERIFY(!job.outcome());
    }
    void verificationBudgetLimitsEachQuery()
    {
        TsumeVerificationJob job(kSecond, 5, {}, 2500);
        const std::optional<MateQuery> first = job.nextQuery();
        QVERIFY(first);
        QCOMPARE(first->limitMs, TsumeVerificationJob::kQueryMaxMs);
        job.submit(unknown(), 2000);
        std::optional<MateQuery> second;
        for (int i = 0; i < 100 && !second && !job.isDone(); ++i) second = job.nextQuery();
        QVERIFY(second);
        QCOMPARE(second->limitMs, 500);   // 残りの総予算まで
        job.submit(unknown(), 500);
        QVERIFY(!job.nextQuery());
        QVERIFY(job.isDone());
        QCOMPARE(job.result().status, Status::Unknown);
        QCOMPARE(job.queries(), 2);
    }
    /// 1局面だけを調べるとき（CLI の verify-tsume）は、上限で答えの出なかった所だけを、総予算の残りで長く調べ直す
    void unansweredQueriesAreRetriedLonger()
    {
        using OnTimeout = TsumeVerificationJob::OnTimeout;
        // 1回目は、詰みと答えるはずの問い合わせの答えが出ない。上限の延びた問い合わせが来たら、答えずに返す
        struct Pass {
            QStringList answered;
            QStringList unanswered;
            std::optional<MateQuery> retry;
        };
        const auto firstPass = [](TsumeVerificationJob& job) {
            Pass pass;
            for (int i = 0; i < 10000 && !job.isDone(); ++i) {
                const std::optional<MateQuery> query = job.nextQuery();
                if (!query) continue;
                if (query->limitMs > TsumeVerificationJob::kQueryMaxMs) {
                    pass.retry = query;
                    break;
                }
                const MateAnswer answer = scriptedAnswer(query->sfen);
                const bool timedOut = answer.kind == MateAnswer::Kind::Mate;
                (timedOut ? pass.unanswered : pass.answered).append(query->sfen);
                job.submit(timedOut ? unknown() : answer, timedOut && pass.unanswered.size() == 1 ? 1000 : 0);
            }
            return pass;
        };

        TsumeVerificationJob retrying(kSecond, 5, {}, 60000, TsumeVerificationJob::kQueryMaxMs, OnTimeout::RetryLonger);
        const Pass pass = firstPass(retrying);
        QVERIFY(!pass.unanswered.isEmpty() && pass.retry);
        QVERIFY(pass.unanswered.contains(pass.retry->sfen));
        QCOMPARE(pass.retry->limitMs, TsumeVerificationJob::kQueryMaxMs * TsumeVerificationJob::kRetryFactor);
        QVERIFY(!retrying.isDone());
        // 今度は答えが出る。すでに答えの出た問い合わせは繰り返さず、初めから全部答えたときと同じ結果になる
        retrying.submit(scriptedAnswer(pass.retry->sfen), 3000);
        for (int i = 0; i < 10000 && !retrying.isDone(); ++i) {
            const std::optional<MateQuery> query = retrying.nextQuery();
            if (!query) continue;
            QVERIFY(!pass.answered.contains(query->sfen));
            retrying.submit(scriptedAnswer(query->sfen), 0);
        }
        TsumeVerificationJob answered(kSecond, 5, {}, 60000);
        for (int i = 0; i < 10000 && !answered.isDone(); ++i) {
            if (const std::optional<MateQuery> query = answered.nextQuery()) answered.submit(scriptedAnswer(query->sfen), 0);
        }
        QVERIFY(answered.result().status != Status::Unknown);
        QCOMPARE(retrying.result().status, answered.result().status);
        QCOMPARE(retrying.result().pv, answered.result().pv);

        // 詰将棋生成は調べ直さない
        TsumeVerificationJob generating(kSecond, 5, {}, 60000);
        QVERIFY(!firstPass(generating).retry);
        QCOMPARE(generating.result().status, Status::Unknown);

        // 残りの時間が前の上限より短ければ、調べ直しても答えは出ない
        TsumeVerificationJob spent(kSecond, 5, {}, 1900, TsumeVerificationJob::kQueryMaxMs, OnTimeout::RetryLonger);
        QVERIFY(!firstPass(spent).retry);
        QCOMPARE(spent.result().status, Status::Unknown);

        // 打ち切った後は始め直さない
        TsumeVerificationJob aborted(kSecond, 5, {}, 60000, TsumeVerificationJob::kQueryMaxMs, OnTimeout::RetryLonger);
        QVERIFY(aborted.nextQuery());
        aborted.submit(unknown(), 1000);
        aborted.abort();
        QVERIFY(!aborted.nextQuery());
        QVERIFY(aborted.isDone());
        QCOMPARE(aborted.result().status, Status::Unknown);
    }
    void untrimmedCertificateNeverPublishes()
    {
        TsumeCertificationPipeline job(kUniqueDecorated, jobPolicy(1));
        toTrimming(job);
        // 詰みの証明が同じでも、除去候補を全て確認する前は採択しない
        QVERIFY(!job.outcome());
        QVERIFY(!job.isDone());
    }
    void allExitPathsRequireCertificate_data()
    {
        QTest::addColumn<int>("exitPath");
        QTest::newRow("stop") << 1;
        QTest::newRow("engine-error") << 2;
        QTest::newRow("unresponsive") << 3;
        QTest::newRow("unsupported") << 4;
    }
    void allExitPathsRequireCertificate()
    {
        QFETCH(int, exitPath);
        TsumeshogiGenerator generator;
        QSignalSpy found(&generator, &TsumeshogiGenerator::positionFound);
        QSignalSpy finished(&generator, &TsumeshogiGenerator::finished);
        prepare(generator);
        auto job = std::make_unique<TsumeCertificationPipeline>(kUniqueDecorated, jobPolicy(1));
        toTrimming(*job);
        generator.m_job = std::move(job);
        if (exitPath == 1) generator.stop();
        if (exitPath == 2) generator.onEngineError(QStringLiteral("test error"));
        if (exitPath == 3) generator.onNoResponse();
        if (exitPath == 4) generator.onUnsupported();
        QCOMPARE(found.size(), 0);
        QCOMPARE(finished.size(), 1);
        QVERIFY(!generator.m_job);
        generator.stop();
    }
    void provenMateCannotBeRejectedByContradictoryNoMate()
    {
        TsumeCertificationPipeline job(kUniqueDecorated, jobPolicy(1));
        toTrimming(job);
        // 1二桂を除いた局面は内蔵探索で1手詰と確かめてある。食い違う不詰の答えでは駒を残さない
        QVERIFY(job.nextQuery());
        job.submit(noMate(), 0);
        QCOMPARE(job.stage(), Stage::Rejected);
        QCOMPARE(job.inconclusiveCount(), 1);
        QVERIFY(!job.outcome());
    }
    void unresolvedTrimmingNeverPublishes_data()
    {
        QTest::addColumn<int>("failure");
        QTest::newRow("timeout") << 0;
        QTest::newRow("different-pv-length") << 1;
        QTest::newRow("late-response") << 2;
        QTest::newRow("stop") << 3;
    }
    void unresolvedTrimmingNeverPublishes()
    {
        QFETCH(int, failure);
        TsumeCertificationPipeline job(kUniqueDecorated, jobPolicy(1));
        toTrimming(job);
        QVERIFY(job.nextQuery());
        if (failure == 0) job.submit(unknown(), 0);
        if (failure == 1) job.submit(mate({QStringLiteral("N*2c"), QStringLiteral("1a1b"), QStringLiteral("2c1a+")}), 0);
        if (failure == 2) {
            UsiCheckmate late;
            late.result = UsiCheckmate::Result::NoMate;
            late.stopped = true;
            job.submit(MateAnswer::fromCheckmate(late), 0);
        }
        if (failure == 3) job.abort();
        QCOMPARE(job.stage(), Stage::Rejected);
        QVERIFY(!job.outcome());
    }
    void problem703RemovalPreservesMateLine()
    {
        const QString original = QStringLiteral("9/9/5N3/9/9/9/9/8+R/5k1L1 b Gr2b3g4s3n3l18p 1");
        const QString noKnight = QStringLiteral("9/9/9/9/9/9/9/8+R/5k1L1 b Gr2b3g4s4n3l18p 1");
        const QString noLance = QStringLiteral("9/9/5N3/9/9/9/9/8+R/5k3 b Gr2b3g4s3n4l18p 1");
        const QString neither = QStringLiteral("9/9/9/9/9/9/9/8+R/5k3 b Gr2b3g4s4n4l18p 1");
        const auto removals = TsumePositionOps::onePieceRemovedSfens(original);
        QVERIFY(removals.contains(noKnight));
        QVERIFY(removals.contains(noLance));
        QVERIFY(TsumePositionOps::onePieceRemovedSfens(noKnight).contains(neither));
        for (const auto& sfen : {original, noKnight, noLance, neither}) {
            shogi::Position position;
            QVERIFY(position.set_sfen(sfen.toStdString(), true));
            const auto moves = QStringLiteral("G*4h 4i5i 4h5h 5i6i 5h6h 6i7i 6h7h 7i8i 7h8h 8i9i 8h9h 9i8i 1h8h")
                                   .split(QLatin1Char(' '));
            for (const auto& move : moves) {
                const bool attacking = position.side_to_move() == shogi::Color::Black;
                QVERIFY(position.apply_usi_move(move.toStdString()));
                if (attacking) QVERIFY(position.is_in_check(shogi::Color::White));
            }
            QVERIFY(position.generate_legal_moves().empty());
        }
    }

    void builtinRandomGeneratorFindsMateWithoutExternalEngine()
    {
        TsumeshogiGenerator generator;
        QSignalSpy found(&generator, &TsumeshogiGenerator::positionFound);
        QSignalSpy finished(&generator, &TsumeshogiGenerator::finished);
        QSignalSpy errors(&generator, &TsumeshogiGenerator::errorOccurred);

        TsumeshogiGenerator::Settings settings;
        settings.enginePath.clear();
        settings.engineName = QStringLiteral("内蔵詰み探索（df-pn）");
        settings.targetMoves = 1;
        settings.timeoutMs = 3000;
        settings.maxPositionsToFind = 1;
        settings.allowFinalMoveAlternatives = false;
        settings.posGenSettings.maxAttackPieces = 3;
        settings.posGenSettings.maxDefendPieces = 1;
        settings.posGenSettings.attackRange = 2;

        generator.start(settings);
        QTRY_VERIFY_WITH_TIMEOUT(finished.size() == 1, 15000);
        QCOMPARE(errors.size(), 0);
        QCOMPARE(found.size(), 1);
        const QString sfen = found.at(0).at(0).toString();
        const QStringList pv = found.at(0).at(1).toStringList();
        QCOMPARE(pv.size(), 1);
        QVERIFY(TsumePositionOps::validateMateLine(sfen, pv).valid);
    }
};

QTEST_GUILESS_MAIN(TestTsumeshogiVerification)
#include "tst_tsumeshogi_verification.moc"
