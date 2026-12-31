/// @file tst_tsumeshogi_retrograde.cpp
/// @brief 詰み局面からの逆算・盤面編集・余詰リペア・厳密証明・チェックポイント再開・CLI grow-tsume のテスト

#include <QtTest>

#include "clicommandspecs.h"
#include "retrogradefrontier.h"
#include "tsumecertificationpipeline.h"
#include "tsumecertificationserializer.h"
#include "tsumecollection.h"
#include "tsumeeditboard.h"
#include "tsumeeditrandom.h"
#include "tsumeexonsplicer.h"
#include "tsumefirstmovecheck.h"
#include "tsumegeneratorlimits.h"
#include "tsumegeneratorrunner.h"
#include "tsumeimmunefilter.h"
#include "tsumelineio.h"
#include "tsumelinemetrics.h"
#include "tsumelocalsolver.h"
#include "tsumematecache.h"
#include "tsumemutationpatterns.h"
#include "tsumepositionedits.h"
#include "tsumepositionops.h"
#include "tsumeproblemline.h"
#include "tsumeretrogradebeam.h"
#include "tsumeretrogradebeamserializer.h"
#include "tsumeretrogradecheckpoint.h"
#include "tsumeretrogradegenerator.h"
#include "tsumeretrogradeops.h"
#include "tsumeretrogradeportfolio.h"
#include "tsumeretrogradescreener.h"
#include "tsumeshogisettings.h"
#include "tsumeshogiverifier.h"
#include "tsumesplicerunner.h"

#include <position.h>
#include <tsume.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <atomic>
#include <random>
#include <sstream>
#include <type_traits>
#include <vector>

// AddressSanitizer 付きのビルドか（GCC・新しい Clang は __SANITIZE_ADDRESS__、それより前の Clang は __has_feature）
#if defined(__SANITIZE_ADDRESS__)
#define SBQ_TEST_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SBQ_TEST_ASAN 1
#endif
#endif

namespace {
#ifdef SBQ_TEST_ASAN
constexpr bool kSanitizerBuild = true;
#else
constexpr bool kSanitizerBuild = false;
#endif
constexpr const char* kSlowGrowthSkip = "サニタイザー付きのビルドでは時間内に見つからなかった（停止は確かめた）";

const QString kUnique1 = QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b N 1");
const QString kUnique1Decorated = QStringLiteral("7nk/7nn/8P/9/9/9/9/9/9 b N 1");
const QString kFinalTwo3 = QStringLiteral("7k1/9/6L+S1/9/9/9/9/9/9 b 2r2b4g3s4n3l18p 1");
const QString kSurplus1 = QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b NL 1");
const QString kSurplus3 = QStringLiteral("2kg5/9/1+R2+R4/9/9/9/9/9/9 b 2b3g4s4n4l18p 1");
const QString kCook5 = QStringLiteral("5k3/9/9/3+P1B1N1/9/9/9/9/9 b RSrb4g3s3n4l17p 1");
const QString kVariation5 = QStringLiteral("3+P5/k8/9/9/1G+R6/9/9/9/9 b Sr2b3g3s4n4l17p 1");

MateAnswer solveWithShidare(const QString& sfen, int maxPlies = 7)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return {MateAnswer::Kind::Unknown, {}};
    const auto attacker = pos.side_to_move();
    std::atomic_bool stop{false};
    shogi::TsumeSearch search;
    auto res = search.solve(pos, attacker, maxPlies, 0, stop);
    if (res.status == shogi::TsumeStatus::NoMate || res.status == shogi::TsumeStatus::Limit) {
        return {MateAnswer::Kind::NoMate, {}};
    }
    if (res.status != shogi::TsumeStatus::Mate) return {MateAnswer::Kind::Unknown, {}};
    QStringList pv;
    int remaining = res.plies;
    while (remaining > 0) {
        if (!res.move.is_valid()) return {MateAnswer::Kind::Unknown, {}};
        pv.append(QString::fromStdString(pos.move_to_usi(res.move)));
        pos.do_move(res.move);
        --remaining;
        if (remaining > 0) {
            res = search.solve(pos, attacker, remaining, 0, stop);
            if (res.status != shogi::TsumeStatus::Mate) return {MateAnswer::Kind::Unknown, {}};
        }
    }
    return {MateAnswer::Kind::Mate, pv};
}

void driveCertifier(TsumeCertificationPipeline& cert, int maxSteps = 5000, int maxPlies = 7)
{
    for (int i = 0; i < maxSteps && !cert.isDone(); ++i) {
        const auto query = cert.nextQuery();
        if (!query) continue;
        cert.submit(solveWithShidare(query->sfen, maxPlies), 1);
    }
}

QString mockRetroEnginePath()
{
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + QStringLiteral("/mock_retro_engine.exe");
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/mock_retro_engine");
#endif
}

QString cliExecutablePath()
{
#ifdef SHOGIBOARDQ_CLI_PATH
    return QStringLiteral(SHOGIBOARDQ_CLI_PATH);
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/../shogiboardq-cli");
#endif
}
} // namespace

class TestTsumeshogiRetrograde : public QObject
{
    Q_OBJECT

    /// 5手詰を育てる設定（育成は内蔵探索で進むので、エンジンへ送るのは厳密証明の問い合わせだけになる）
    static TsumeRetrogradeGenerator::Settings shortGrowSettings()
    {
        TsumeRetrogradeGenerator::Settings s;
        s.enginePath = mockRetroEnginePath();
        s.engineName = QStringLiteral("MockRetro");
        s.targetMoves = 5;
        s.maxPositionsToFind = 1;
        s.beamWidth = 8;
        s.branchFactor = 16;
        s.maxAttackPieces = 8;
        s.maxDefendPieces = 5;
        s.stepTimeoutMs = 300;
        s.verifyQueryTimeoutMs = 500;
        s.verifyBudgetMs = 60000;
        s.rngSeed = 42;
        return s;
    }

    /// サニタイザー付きのビルドで、生成が waitMs の間に終わらないので止めたか。止めて終わったときだけ true（使う試験は
    /// 残りを飛ばす。止めても終わらなければ false で、続く待ちが失敗にする）。ほかのビルドではいつも false。
    /// 候補のふるい分け（TsumeRetrogradeScreener）は1局面 5 ミリ秒で探索を打ち切り、時間切れの候補の大半を捨てる。遅い
    /// サニタイザー付きでは合格するはずの候補もここで落ち、種を決めても、見つかるまでの時間が大きくばらつく
    static bool gaveUpInSanitizerBuild(TsumeRetrogradeGenerator& gen, const QSignalSpy& finishedSpy, int waitMs)
    {
        if (!kSanitizerBuild) return false;
        const auto finished = [&finishedSpy]() { return finishedSpy.size() == 1; };
        if (QTest::qWaitFor(finished, waitMs)) return false;
        gen.stop();
        return QTest::qWaitFor(finished, 10000);
    }

private slots:
    void cleanup()
    {
        // 模擬エンジンの応答しない動作は、使った試験だけにとどめる
        qunsetenv("SHOGI_MOCK_RETRO_HANG");
    }

    /// 乱数からの値の選び方は、どの OS・標準ライブラリでも同じ（同じ種なら同じ生成になる）。std::uniform_int_distribution や
    /// std::shuffle は標準ライブラリごとに選び方が違い、macOS だけ endToEndGrowAndResumeWithMockEngine が長い探索に
    /// 入っていた
    void randomChoicesAreTheSameOnEveryPlatform()
    {
        std::mt19937_64 rng(42);
        std::vector<int> picked;
        for (int i = 0; i < 8; ++i) picked.push_back(TsumeEditRandom::randInt(rng, -5, 94));
        QCOMPARE(picked, (std::vector<int>{70, 58, 70, 8, 85, 4, 52, 32}));
        std::vector<int> even{0, 1, 2, 3, 4, 5, 6, 7};
        TsumeEditRandom::shuffleList(even, rng);
        QCOMPARE(even, (std::vector<int>{5, 2, 0, 6, 3, 7, 1, 4}));
        std::vector<int> odd{0, 1, 2, 3, 4, 5, 6};
        TsumeEditRandom::shuffleList(odd, rng);
        QCOMPARE(odd, (std::vector<int>{0, 2, 4, 1, 5, 3, 6}));
        QCOMPARE(TsumeEditRandom::randUnit(rng), 0.94569848660247902);
        // 要素が無い・1つだけの並べ替えと、範囲が1つだけの整数は、乱数を進めない
        const std::mt19937_64 before = rng;
        std::vector<int> none;
        std::vector<int> single{7};
        TsumeEditRandom::shuffleList(none, rng);
        TsumeEditRandom::shuffleList(single, rng);
        QCOMPARE(TsumeEditRandom::randInt(rng, 3, 3), 3);
        QVERIFY(rng == before);
        // 64ビットの範囲（偏る分の引き直しがある）
        std::mt19937_64 wide(42);
        for (const quint64 expected : {10447620639193590304ULL, 10405972518350806087ULL, 1885340489403866746ULL}) {
            QCOMPARE(static_cast<quint64>(TsumeEditRandom::randBelow(wide, 0xC000000000000000ULL)), expected);
        }
    }

    void mateEndingsAreValidAndReversible()
    {
        TsumeRetrogradeOps::Limits limits;
        limits.maxAttackPieces = 12;
        limits.maxDefendPieces = 8;
        std::mt19937_64 rng(12345);

        const QStringList endings = TsumeRetrogradeOps::generateMateEndings(limits, 12, rng);
        QVERIFY2(endings.size() >= 8, qPrintable(QStringLiteral("Only generated %1 mate endings").arg(endings.size())));

        for (const QString& ending : endings) {
            QVERIFY2(TsumeRetrogradeOps::isMateEnding(ending), qPrintable(ending));
            shogi::Position pos;
            QVERIFY(pos.set_sfen(ending.toStdString(), true));
            // 攻方持駒は常にゼロ（駒余りなし収束）
            for (int kind = 1; kind <= 7; ++kind) {
                QCOMPARE(pos.hand_count(shogi::Color::Black, static_cast<shogi::PieceType>(kind)), 0);
            }
            const auto onePly = TsumeRetrogradeOps::reverseFromMateEnding(ending, limits, 6, rng);
            QVERIFY2(!onePly.isEmpty(), qPrintable(ending));
            for (const auto& cand : onePly) {
                QVERIFY(!cand.intendedFirstMove.isEmpty());
                QVERIFY(TsumeCollection::validMateLine(cand.sfen, {cand.intendedFirstMove}));
            }
        }
    }

    void predecessorsRoundtripStrictly()
    {
        TsumeRetrogradeOps::Limits limits;
        limits.maxAttackPieces = 20;
        limits.maxDefendPieces = 14;
        std::mt19937_64 rng(20261127);

        // 1. 詰み上がり局面→1手詰→3手詰候補の2段階逆算
        const QStringList endings = TsumeRetrogradeOps::generateMateEndings(limits, 6, rng);
        QVERIFY(!endings.isEmpty());
        int totalPreds = 0;
        for (const QString& ending : endings) {
            const auto onePlies = TsumeRetrogradeOps::reverseFromMateEnding(ending, limits, 3, rng);
            for (const auto& one : onePlies) {
                const auto preds = TsumeRetrogradeOps::generatePredecessors(one.sfen, limits, 12, rng);
                for (const auto& cand : preds) {
                    shogi::Position pos;
                    QVERIFY2(pos.set_sfen(cand.sfen.toStdString(), true), qPrintable(cand.sfen));
                    QCOMPARE(pos.side_to_move(), shogi::Color::Black);
                    QVERIFY(!pos.is_in_check(shogi::Color::White));
                    QVERIFY(!cand.intendedFirstMove.isEmpty());
                    QVERIFY(pos.apply_usi_move(cand.intendedFirstMove.toStdString()));
                    QVERIFY(pos.is_in_check(shogi::Color::White));
                    ++totalPreds;
                }
            }
        }
        QVERIFY2(totalPreds >= 10, qPrintable(QStringLiteral("Only got %1 predecessors").arg(totalPreds)));

        // 2. 到達不能な1手詰（kUnique1: 1〜2段目の桂で玉が完全封鎖）は安全に0件を返すこと
        const QString norm1 = TsumeRetrogradeOps::normalizeProblemSfen(kUnique1, true);
        QVERIFY(!norm1.isEmpty());
        QCOMPARE(TsumeRetrogradeOps::generatePredecessors(norm1, limits, 10, rng).size(), 0);

        // 3. 3手詰・5手詰の既知局面からの逆算（玉移動・捨駒・合駒など）
        const auto preds3 = TsumeRetrogradeOps::generatePredecessors(kFinalTwo3, limits, 30, rng);
        QVERIFY2(preds3.size() >= 5, qPrintable(QStringLiteral("Got only %1 predecessors for kFinalTwo3").arg(preds3.size())));
        const auto preds5 = TsumeRetrogradeOps::generatePredecessors(kVariation5, limits, 30, rng);
        QVERIFY2(preds5.size() >= 5, qPrintable(QStringLiteral("Got only %1 predecessors for kVariation5").arg(preds5.size())));
    }

    void learnedMutationTransfersBoardAndHandChangesOnlyWithMatchingMoves()
    {
        // 手順は差分抽出用。編集結果は手順なしの候補として通常の評価に回す。
        TsumeMutationPatterns patterns;
        const QStringList before = QStringLiteral("1i1h 5a4a S*4b 4a5a 1h1g").split(QLatin1Char(' '));
        const QStringList after = QStringLiteral("1i2h 5a4a G*4b 4a5a 1h1g").split(QLatin1Char(' '));
        patterns.observe(QStringLiteral("4k4/9/9/9/9/9/9/9/8G b S 1"), before);
        patterns.observe(QStringLiteral("4k4/9/9/9/9/9/9/9/8S b G 1"), after);
        const QString third = QStringLiteral("4k4/9/9/9/9/9/9/7P1/8G b S 1");
        const auto expected = TsumeRetrogradeOps::normalizeProblemSfen(
            QStringLiteral("4k4/9/9/9/9/9/9/7P1/8S b G 1"), true);
        QVERIFY(!expected.isEmpty());
        std::mt19937_64 rng(42);
        TsumeEditBoard::Limits limits;
        QCOMPARE(patterns.propose(third, before, limits, 4, rng), QStringList{expected});
        QVERIFY(patterns.propose(third, after, limits, 4, rng).isEmpty());
        limits.maxAttackPieces = 2;
        QVERIFY(patterns.propose(third, before, limits, 4, rng).isEmpty());
    }

    void frequentCookPrefersAPieceThatCannotPlayTheAlternative()
    {
        const QString start = QStringLiteral("7k1/9/7G1/9/9/9/9/9/9 b - 1");
        const TsumeEditBoard::Cook cook{{}, QStringLiteral("2c2b"), QStringLiteral("2c1b")};
        TsumeRetrogradeBeam beam;
        TsumeRetrogradeBeam::Config config;
        config.targetMoves = 71;
        beam.reset(config);
        beam.seedRng(42);
        beam.noteCookPair(cook.cookMove, cook.mainMove);
        beam.addToRepairQueue(start, cook, 71);
        beam.expandNextBatch();
        QCOMPARE(beam.stats().frequentRepairs, 1);
        QVERIFY(beam.hasEvalItems());
        const auto item = beam.takeEvalItem();
        QCOMPARE(item.tag, QStringLiteral("repair_frequent_kind"));
        shogi::Position pos;
        QVERIFY(pos.set_sfen(item.sfen.toStdString(), true));
        QVERIFY(!pos.apply_usi_move("2c1b"));
        QVERIFY(pos.apply_usi_move("2c2b"));
        QVERIFY(pos.is_in_check(shogi::Color::White));
        beam.reset(config);
        beam.addToRepairQueue(start, cook, 71);
        beam.expandNextBatch();
        QCOMPARE(beam.stats().frequentRepairs, 0);
    }

    void cookRepairsGenerateValidCandidates()
    {
        TsumeRetrogradeOps::Limits limits;
        limits.maxAttackPieces = 20;
        limits.maxDefendPieces = 14;
        std::mt19937_64 rng(777);

        // kCook5 は S*3b と S*4b の両方で詰む余詰局面
        const auto repairs = TsumePositionEdits::generateCookRepairs(
            kCook5, {{}, QStringLiteral("S*3b"), QStringLiteral("S*4b")}, limits, 20, rng);
        QVERIFY2(!repairs.isEmpty(), "Expected cook repair candidates");

        bool foundFixedOrBlocked = false;
        for (const auto& cand : repairs) {
            shogi::Position pos;
            QVERIFY(pos.set_sfen(cand.sfen.toStdString(), true));
            QVERIFY(!pos.is_in_check(shogi::Color::White));
            // 本命の初手 S*3b が依然として合法王手であること
            shogi::Position afterMain = pos;
            QVERIFY(afterMain.apply_usi_move("S*3b"));
            QVERIFY(afterMain.is_in_check(shogi::Color::White));
            // 余詰初手 S*4b が打てなくなっているか、4bに守り駒が利いている候補が存在すること
            shogi::Position afterCook = pos;
            if (!afterCook.apply_usi_move("S*4b")) {
                foundFixedOrBlocked = true;
            } else {
                const auto sq4b = shogi::square_from_usi("4b");
                if (sq4b && pos.is_square_attacked(*sq4b, shogi::Color::White)) {
                    foundFixedOrBlocked = true;
                }
            }
        }
        QVERIFY(foundFixedOrBlocked);
    }

    void cookRepairsIgnoreKingDrop()
    {
        // 途中保存の余詰の手には「K*5e」も書ける。王は持ち駒の種類でないので、持ち駒を減らす修復の対象にしない
        // （以前は持ち駒の枚数の配列の外を読んでいた。_GLIBCXX_ASSERTIONS のビルドでは abort した）
        TsumeRetrogradeOps::Limits limits;
        std::mt19937_64 rng(1);
        for (const QString& cook : {QStringLiteral("K*5e"), QStringLiteral("k*5e")}) {
            const auto repairs = TsumePositionEdits::generateCookRepairs(
                QStringLiteral("4k4/9/9/9/9/9/9/9/5R3 b - 1"), {{}, QStringLiteral("4i5i"), cook}, limits, 8, rng);
            for (const auto& cand : repairs) QVERIFY(cand.tag != QStringLiteral("repair_trim_hand"));
        }
    }

    void cookRepairsPullEditsBackToStart()
    {
        // 開始局面から G*4a 5a4a と進むと kCook5（S*3b と S*4b の両方で詰む）になる。
        // 3手目の余詰の修復は、余詰のある局面の編集を開始局面に戻した候補を返す
        const QString start = QStringLiteral("4k4/9/9/3+P1B1N1/9/9/9/9/9 b RGSrb3g3s3n4l17p 1");
        const QStringList path{QStringLiteral("G*4a"), QStringLiteral("5a4a")};
        {
            shogi::Position reached;
            QVERIFY(reached.set_sfen(start.toStdString(), true));
            for (const QString& move : path) QVERIFY(reached.apply_usi_move(move.toStdString()));
            QCOMPARE(TsumePositionOps::toSfenMoveOne(reached), kCook5);
        }
        TsumeRetrogradeOps::Limits limits;
        std::mt19937_64 rng(777);
        const auto repairs = TsumePositionEdits::generateCookRepairs(
            start, {path, QStringLiteral("S*3b"), QStringLiteral("S*4b")}, limits, 20, rng);
        QVERIFY2(!repairs.isEmpty(), "Expected cook repair candidates for a cook at the third move");

        bool occupiesDropSquare = false;
        bool blocksCook = false;
        for (const auto& cand : repairs) {
            QVERIFY(cand.sfen != start);
            QCOMPARE(cand.intendedFirstMove, path.first());
            shogi::Position pos;
            QVERIFY(pos.set_sfen(cand.sfen.toStdString(), true));
            QVERIFY(!pos.is_in_check(shogi::Color::White));
            // 編集した開始局面から、同じ手順を王手の連続のまま指せる
            QVERIFY2(pos.apply_usi_move("G*4a"), qPrintable(cand.sfen));
            QVERIFY2(pos.is_in_check(shogi::Color::White), qPrintable(cand.sfen));
            QVERIFY2(pos.apply_usi_move("5a4a"), qPrintable(cand.sfen));
            // 余詰のあった局面で、作意の S*3b は王手として指せる
            shogi::Position afterMain = pos;
            QVERIFY2(afterMain.apply_usi_move("S*3b"), qPrintable(cand.sfen));
            QVERIFY(afterMain.is_in_check(shogi::Color::White));
            shogi::Position afterCook = pos;
            const auto sq4b = shogi::square_from_usi("4b");
            if (!afterCook.apply_usi_move("S*4b") || (sq4b && pos.is_square_attacked(*sq4b, shogi::Color::White))) {
                blocksCook = true;
            }
            occupiesDropSquare |= cand.tag == QStringLiteral("repair_occupy_drop");
        }
        QVERIFY(occupiesDropSquare);
        QVERIFY(blocksCook);

        // 手順を開始局面から指せない・攻方の手番で終わらない余詰には、候補を作らない
        QVERIFY(TsumePositionEdits::generateCookRepairs(
                    start, {{QStringLiteral("G*4a"), QStringLiteral("5a6a")}, QStringLiteral("S*3b"), QStringLiteral("S*4b")},
                    limits, 20, rng).isEmpty());
        QVERIFY(TsumePositionEdits::generateCookRepairs(
                    start, {{QStringLiteral("G*4a")}, QStringLiteral("S*3b"), QStringLiteral("S*4b")}, limits, 20, rng).isEmpty());
        // 王手にならない攻方の手を含む手順も同じ
        QVERIFY(TsumePositionEdits::generateCookRepairs(
                    start, {{QStringLiteral("G*9i"), QStringLiteral("5a4a")}, QStringLiteral("S*3b"), QStringLiteral("S*4b")},
                    limits, 20, rng).isEmpty());
    }

    void cookRepairsDropEditsThatBreakThePath()
    {
        // R*5e 5a4a の後の局面で、5e4e（作意）のほかに 5e5a+（余詰）がある、と渡す。
        // 余詰の経路（5d・5c・5b）を塞ぐ駒は、開始局面に戻すと初手 R*5e の王手も遮るので、候補にしない
        const QString start = QStringLiteral("4k4/9/9/9/9/9/9/9/9 b Rr2b4g4s4n4l18p 1");
        const QStringList path{QStringLiteral("R*5e"), QStringLiteral("5a4a")};
        const QString cookPosition = QStringLiteral("5k3/9/9/9/4R4/9/9/9/9 b r2b4g4s4n4l18p 1");
        TsumeRetrogradeOps::Limits limits;
        const auto count = [](const QList<TsumePositionEdits::Candidate>& list, const QString& tag) {
            return std::count_if(list.cbegin(), list.cend(), [&](const auto& cand) { return cand.tag == tag; });
        };

        std::mt19937_64 rng(5);
        const auto atStart = TsumePositionEdits::generateCookRepairs(
            start, {path, QStringLiteral("5e4e"), QStringLiteral("5e5a+")}, limits, 40, rng);
        QVERIFY(!atStart.isEmpty());
        QCOMPARE(count(atStart, QStringLiteral("repair_block_line")), 0);
        QVERIFY(count(atStart, QStringLiteral("repair_guard_cook")) > 0);
        for (const auto& cand : atStart) {
            shogi::Position pos;
            QVERIFY(pos.set_sfen(cand.sfen.toStdString(), true));
            QVERIFY2(pos.apply_usi_move("R*5e") && pos.is_in_check(shogi::Color::White), qPrintable(cand.sfen));
            QVERIFY2(pos.apply_usi_move("5a4a"), qPrintable(cand.sfen));
            QVERIFY2(pos.apply_usi_move("5e4e") && pos.is_in_check(shogi::Color::White), qPrintable(cand.sfen));
        }

        // 同じ余詰を、その局面の初手の余詰として渡せば、経路を塞ぐ候補も出る
        std::mt19937_64 rng2(5);
        const auto atCook = TsumePositionEdits::generateCookRepairs(
            cookPosition, {{}, QStringLiteral("5e4e"), QStringLiteral("5e5a+")}, limits, 40, rng2);
        QVERIFY(count(atCook, QStringLiteral("repair_block_line")) > 0);
    }

    void cookRepairsPromoteThePieceThatMayOrMayNotPromote()
    {
        // 6f8d 5a4b の後、8d5a+ と 8d5a のどちらも王手になる。動く角を初めから馬にすれば成・不成を選べない。
        // 角は手順の中で 6f から 8d へ動いているので、開始局面では 6f の角を馬に替える
        const QString start = QStringLiteral("4k4/9/9/9/9/3B5/9/9/9 b 2rb4g4s4n4l18p 1");
        const QStringList path{QStringLiteral("6f8d"), QStringLiteral("5a4b")};
        TsumeRetrogradeOps::Limits limits;
        std::mt19937_64 rng(3);
        const auto repairs = TsumePositionEdits::generateCookRepairs(
            start, {path, QStringLiteral("8d5a+"), QStringLiteral("8d5a")}, limits, 20, rng);
        const auto promoted = std::find_if(repairs.cbegin(), repairs.cend(), [](const auto& cand) {
            return cand.tag == QStringLiteral("repair_promote_piece");
        });
        QVERIFY(promoted != repairs.cend());
        QCOMPARE(promoted->sfen, QStringLiteral("4k4/9/9/9/9/3+B5/9/9/9 b 2rb4g4s4n4l18p 1"));
        shogi::Position pos;
        QVERIFY(pos.set_sfen(promoted->sfen.toStdString(), true));
        QVERIFY(pos.apply_usi_move("6f8d") && pos.is_in_check(shogi::Color::White));
        QVERIFY(pos.apply_usi_move("5a4b"));
        QVERIFY(!shogi::Position(pos).apply_usi_move("8d5a+"));
        QVERIFY(pos.apply_usi_move("8d5a") && pos.is_in_check(shogi::Color::White));

        // 初手の余詰でも同じ（作意の手は、成りを書かない手になる）
        std::mt19937_64 rng2(3);
        const auto first = TsumePositionEdits::generateCookRepairs(
            QStringLiteral("9/5k3/9/1B7/9/9/9/9/9 b 2rb4g4s4n4l18p 1"),
            {{}, QStringLiteral("8d5a+"), QStringLiteral("8d5a")}, limits, 20, rng2);
        const auto firstPromoted = std::find_if(first.cbegin(), first.cend(), [](const auto& cand) {
            return cand.tag == QStringLiteral("repair_promote_piece");
        });
        QVERIFY(firstPromoted != first.cend());
        QCOMPARE(firstPromoted->sfen, QStringLiteral("9/5k3/9/1+B7/9/9/9/9/9 b 2rb4g4s4n4l18p 1"));
        QCOMPARE(firstPromoted->intendedFirstMove, QStringLiteral("8d5a"));
    }

    void repairQueueKeepsTheCookPathAcrossCheckpoints()
    {
        const QString start = QStringLiteral("4k4/9/9/3+P1B1N1/9/9/9/9/9 b RGSrb3g3s3n4l17p 1");
        const QStringList path{QStringLiteral("G*4a"), QStringLiteral("5a4a")};
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = 7;
        TsumeRetrogradeBeam beam;
        beam.reset(cfg);
        beam.addToRepairQueue(start, {path, QStringLiteral("S*3b"), QStringLiteral("S*4b")}, 7);
        // 同じ局面の、別の位置の余詰は別の件。同じ件は重ねない
        beam.addToRepairQueue(start, {{}, QStringLiteral("G*4a"), QStringLiteral("S*4b")}, 7);
        beam.addToRepairQueue(start, {path, QStringLiteral("S*3b"), QStringLiteral("S*4b")}, 7);
        QCOMPARE(beam.repairQueueSize(), 2);

        QJsonObject saved;
        TsumeRetrogradeBeamSerializer::writeJson(beam, saved, 0, std::nullopt);
        const QJsonArray savedQueue = saved.value(QStringLiteral("repair_queue")).toArray();
        QCOMPARE(savedQueue.size(), 2);
        QCOMPARE(savedQueue.at(0).toObject().value(QStringLiteral("path")).toArray(), QJsonArray::fromStringList(path));
        QVERIFY(!savedQueue.at(1).toObject().contains(QStringLiteral("path")));

        TsumeRetrogradeBeam restored;
        restored.reset(cfg);
        TsumeRetrogradeBeamSerializer::readJson(restored, saved);
        QCOMPARE(restored.repairQueueSize(), 2);
        QJsonObject again;
        TsumeRetrogradeBeamSerializer::writeJson(restored, again, 0, std::nullopt);
        QCOMPARE(again.value(QStringLiteral("repair_queue")), saved.value(QStringLiteral("repair_queue")));

        // 手順が手の並びでない・攻方の手番で終わらない・目標手数以上の件は読まない
        const auto withPath = [&](const QJsonArray& badPath) {
            QJsonObject item = savedQueue.at(0).toObject();
            item[QStringLiteral("path")] = badPath;
            QJsonObject root;
            root[QStringLiteral("repair_queue")] = QJsonArray{item, savedQueue.at(1)};
            TsumeRetrogradeBeam loaded;
            loaded.reset(cfg);
            TsumeRetrogradeBeamSerializer::readJson(loaded, root);
            return loaded.repairQueueSize();
        };
        QCOMPARE(withPath(QJsonArray{QStringLiteral("G*4a"), QStringLiteral("not-a-move")}), 1);
        QCOMPARE(withPath(QJsonArray{QStringLiteral("G*4a")}), 1);
        QCOMPARE(withPath(QJsonArray{QStringLiteral("G*4a"), 5}), 1);
        QJsonArray tooLong;
        for (int i = 0; i < 8; ++i) tooLong.append(QStringLiteral("5a4a"));
        QCOMPARE(withPath(tooLong), 1);
    }

    void repairQueueTriesFirstMoveCooksFirstAndDeepCooksOnce()
    {
        // 途中の余詰の修復候補は厳密証明まで進んでから落ちることが多いので、同じ手数なら初手の余詰を先に試し、
        // 途中の余詰は1回だけ試す
        const QString deepStart = QStringLiteral("4k4/9/9/3+P1B1N1/9/9/9/9/9 b RGSrb3g3s3n4l17p 1");
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = 7;
        TsumeRetrogradeBeam beam;
        beam.reset(cfg);
        beam.seedRng(1);
        // 途中の余詰（玉は5一）を先に、初手の余詰（玉は4一）を後に入れる
        beam.addToRepairQueue(deepStart, {{QStringLiteral("G*4a"), QStringLiteral("5a4a")}, QStringLiteral("S*3b"),
                                          QStringLiteral("S*4b")}, 7);
        beam.addToRepairQueue(kCook5, {{}, QStringLiteral("S*3b"), QStringLiteral("S*4b")}, 7);

        // 評価待ちに入った修復候補の玉の位置で、どちらの件から作ったかを見分ける
        const auto kingsOfNextBatch = [&beam]() {
            QSet<QString> kings;
            beam.expandNextBatch();
            while (beam.hasEvalItems()) {
                const auto item = beam.takeEvalItem();
                shogi::Position pos;
                if (!item.fromRepair || !pos.set_sfen(item.sfen.toStdString(), true)) {
                    kings.insert(QStringLiteral("?"));
                    continue;
                }
                for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
                    const int piece = pos.piece_at(sq);
                    if (!shogi::is_empty(piece) && shogi::piece_type(piece) == shogi::PieceType::King
                        && shogi::piece_color(piece) == shogi::Color::White) {
                        kings.insert(QString::fromStdString(shogi::square_to_usi(sq)));
                    }
                }
            }
            return kings;
        };
        QCOMPARE(kingsOfNextBatch(), QSet<QString>{QStringLiteral("4a")});
        QCOMPARE(beam.repairQueueSize(), 2);
        QCOMPARE(kingsOfNextBatch(), QSet<QString>{QStringLiteral("5a")});
        QCOMPARE(beam.repairQueueSize(), 1);
        // 初手の余詰の2回目
        kingsOfNextBatch();
        QCOMPARE(beam.repairQueueSize(), 0);
    }

    void sliceToTargetLengthWorks()
    {
        const MateAnswer ans5 = solveWithShidare(kVariation5, 5);
        QCOMPARE(ans5.kind, MateAnswer::Kind::Mate);
        const QStringList& pv5 = ans5.pv;
        QCOMPARE(pv5.size(), 5);
        QVERIFY(TsumeCollection::validMateLine(kVariation5, pv5));

        const auto sliced3 = TsumeRetrogradeOps::sliceToTargetLength(kVariation5, pv5, 3);
        QVERIFY(sliced3.has_value());
        QCOMPARE(sliced3->pv.size(), 3);
        QCOMPARE(sliced3->pv, pv5.mid(2));
        QVERIFY(TsumeCollection::validMateLine(sliced3->sfen, sliced3->pv));

        const auto sliced1 = TsumeRetrogradeOps::sliceToTargetLength(kVariation5, pv5, 1);
        QVERIFY(sliced1.has_value());
        QCOMPARE(sliced1->pv.size(), 1);
        QVERIFY(TsumeCollection::validMateLine(sliced1->sfen, sliced1->pv));

        QVERIFY(!TsumeRetrogradeOps::sliceToTargetLength(kVariation5, pv5, 4).has_value());
        QVERIFY(!TsumeRetrogradeOps::sliceToTargetLength(kVariation5, pv5, 7).has_value());
    }

    void strictCertifierEnforcesNoFinalAltNoSurplusAndMinimalPieces()
    {
        // 1. 最終手余詰あり局面：厳密（allowFinal=false）は Multiple で棄却、許容（true）は Certified
        {
            const auto p = TsumeCertificationPipeline::Policy::strict(3, 1800000, 15000, false, true);
            TsumeCertificationPipeline cert(kFinalTwo3, p);
            driveCertifier(cert);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::Rejected);
            QCOMPARE(cert.rejectionReason(), TsumeCertificationPipeline::RejectionReason::Multiple);
        }
        {
            const auto p = TsumeCertificationPipeline::Policy::strict(3, 1800000, 15000, true, true);
            TsumeCertificationPipeline cert(kFinalTwo3, p);
            driveCertifier(cert);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::Certified);
            QVERIFY(cert.outcome().has_value());
            QCOMPARE(cert.outcome()->pv.size(), 3);
        }

        // 2. 駒余りあり局面（1手・3手）：requireNoSurplus=true で Surplus 棄却
        {
            const auto p = TsumeCertificationPipeline::Policy::strict(1, 1800000, 15000, false, true);
            TsumeCertificationPipeline cert(kSurplus1, p);
            driveCertifier(cert);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::Rejected);
            QCOMPARE(cert.rejectionReason(), TsumeCertificationPipeline::RejectionReason::Surplus);
        }
        {
            const auto p = TsumeCertificationPipeline::Policy::strict(3, 1800000, 15000, true, true);
            TsumeCertificationPipeline cert(kSurplus3, p);
            driveCertifier(cert);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::Rejected);
            QCOMPARE(cert.rejectionReason(), TsumeCertificationPipeline::RejectionReason::Surplus);
        }

        // 3. 不要駒付き局面（kUnique1Decorated）：不要駒1三歩が自動除去されて Certified
        {
            const QString normDecorated = TsumeRetrogradeOps::normalizeProblemSfen(kUnique1Decorated, true);
            const auto p = TsumeCertificationPipeline::Policy::strict(1, 1800000, 15000, false, true);
            TsumeCertificationPipeline cert(normDecorated, p);
            driveCertifier(cert);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::Certified);
            QVERIFY(cert.outcome().has_value());
            QVERIFY(cert.outcome()->removedPieces >= 1);
            QCOMPARE(cert.outcome()->pv, QStringList{QStringLiteral("N*2c")});
            // 最終局面から1枚でも除くと1手詰にならないこと
            for (const QString& rem : TsumePositionOps::onePieceRemovedSfens(cert.outcome()->sfen)) {
                const auto ans = solveWithShidare(rem, 3);
                QVERIFY(ans.kind != MateAnswer::Kind::Mate || ans.pv.size() != 1);
            }
        }
    }

    void strictCertifierCheckpointResumeReachesSameVerdict()
    {
        const QString normDecorated = TsumeRetrogradeOps::normalizeProblemSfen(kUnique1Decorated, true);
        const auto p = TsumeCertificationPipeline::Policy::strict(1, 1800000, 15000, false, true);

        TsumeCertificationPipeline first(normDecorated, p);
        // 2クエリだけ進めて途中保存
        for (int i = 0; i < 2 && !first.isDone(); ++i) {
            const auto q = first.nextQuery();
            QVERIFY(q.has_value());
            first.submit(solveWithShidare(q->sfen, 5), 2);
        }
        QVERIFY(!first.isDone());
        const QJsonObject saved = TsumeCertificationSerializer::toJson(first);

        // 復元して最後まで完走
        auto restored = TsumeCertificationSerializer::fromJson(saved, p);
        QVERIFY(restored != nullptr);
        driveCertifier(*restored);
        QCOMPARE(restored->stage(), TsumeCertificationPipeline::Stage::Certified);
        QVERIFY(restored->outcome().has_value());
        QCOMPARE(restored->outcome()->pv, QStringList{QStringLiteral("N*2c")});
    }

    void checkpointRestoreRejectsUnverifiedCertifierState()
    {
        // 途中保存は人から受け取ることもある。不要駒の検査の途中から続けるのは、基の局面と目標手数の
        // 詰み手順が確かめられたときだけで、1枚除いた候補は基の局面から作り直す（空の一覧ですぐ採択しない）
        const auto p = TsumeCertificationPipeline::Policy::strict(1);
        const QString base = TsumeRetrogradeOps::normalizeProblemSfen(kUnique1Decorated, true);
        QVERIFY(!base.isEmpty());

        QJsonObject json;
        json[QStringLiteral("stage")] = QStringLiteral("trim_probe");
        json[QStringLiteral("candidate_sfen")] = base;
        json[QStringLiteral("base_sfen")] = base + QStringLiteral("\nposition startpos moves 7g7f");
        json[QStringLiteral("base_pv")] = QJsonArray{QStringLiteral("NOT-A-MOVE")};
        json[QStringLiteral("trim_positions")] = QJsonArray{};
        auto forged = TsumeCertificationSerializer::fromJson(json, p);
        QVERIFY(forged != nullptr);
        QCOMPARE(forged->stage(), TsumeCertificationPipeline::Stage::CheckBase);

        json[QStringLiteral("base_sfen")] = base;
        json[QStringLiteral("base_pv")] = QJsonArray{QStringLiteral("N*2c")};
        auto resumed = TsumeCertificationSerializer::fromJson(json, p);
        QVERIFY(resumed != nullptr);
        QCOMPARE(resumed->stage(), TsumeCertificationPipeline::Stage::TrimProbe);
        QCOMPARE(resumed->trimTotal(), static_cast<int>(TsumePositionOps::onePieceRemovedSfens(base).size()));
        QVERIFY(resumed->trimTotal() > 0);

        // 問題の局面として読めない候補は戻さない
        json[QStringLiteral("candidate_sfen")] = QStringLiteral("<b>not a position</b>");
        QVERIFY(TsumeCertificationSerializer::fromJson(json, p) == nullptr);
    }

    void checkpointRestoreDropsInvalidBeamState()
    {
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = 1;
        const QString valid = TsumeRetrogradeOps::normalizeProblemSfen(kUnique1Decorated, true);
        const auto found = [](const QString& sfen, const QStringList& pv) {
            QJsonObject o;
            o[QStringLiteral("sfen")] = sfen;
            o[QStringLiteral("pv")] = QJsonArray::fromStringList(pv);
            o[QStringLiteral("removed_pieces")] = 2147483647;
            return o;
        };
        QJsonObject root;
        root[QStringLiteral("found_positions")] = QJsonArray{
            found(valid, {QStringLiteral("N*2c")}),
            found(valid + QStringLiteral("\n# injected"), {QStringLiteral("N*2c")}),
            found(QStringLiteral("<img src=\"x.png\">"), {QStringLiteral("N*2c")}),
            found(valid, {QStringLiteral("N*2c"), QStringLiteral("1a1b"), QStringLiteral("N*1c")}),
        };
        QJsonObject repair;
        repair[QStringLiteral("sfen")] = valid;
        repair[QStringLiteral("cook_move")] = QStringLiteral("not-a-move");
        repair[QStringLiteral("plies")] = 2147483647;
        root[QStringLiteral("repair_queue")] = QJsonArray{repair};

        TsumeRetrogradeBeam beam;
        beam.reset(cfg);
        TsumeRetrogradeBeamSerializer::readJson(beam, root);
        QCOMPARE(beam.foundPositions().size(), 1);
        QCOMPARE(beam.foundPositions().first().sfen, valid);
        QCOMPARE(beam.repairQueueSize(), 0);

        // 詰みの手数は目標手数の範囲だけを覚える（2147483647 手で手数の和があふれない）
        TsumeMateCache cache;
        cache.loadJson(QJsonArray{QJsonArray{valid, QStringLiteral("m"), 2147483647},
                                  QJsonArray{valid + QStringLiteral(" x"), QStringLiteral("m"), 0}});
        QVERIFY(cache.empty());
        // 要素1つの QJsonArray{QJsonArray{...}} は、MSVC では内側の配列の写しになり入れ子にならないので、足して作る
        QJsonArray oneEntry;
        oneEntry.append(QJsonArray{valid, QStringLiteral("m"), 1});
        cache.loadJson(oneEntry);
        QVERIFY(cache.find(valid.toStdString()) != nullptr);
    }

    void supports101PliesAndVerifierCacheSeeding()
    {
        // 101手（最大301手）が各コンポーネントで受理されること
        QVERIFY(TsumeshogiSettings::GeneratorLimits::isTargetMoves(101));
        QVERIFY(TsumeshogiSettings::GeneratorLimits::isTargetMoves(301));
        QVERIFY(!TsumeshogiSettings::GeneratorLimits::isTargetMoves(100));

        const OperationSpec* growSpec = CliCommandSpecs::find(QStringLiteral("grow-tsume"));
        QVERIFY(growSpec != nullptr);
        QString err;
        const auto parsed = CliCommandSpecs::parse(
            *growSpec,
            {QStringLiteral("--engine"), QStringLiteral("KomoringHeights"),
             QStringLiteral("--target-moves"), QStringLiteral("101"),
             QStringLiteral("--max-positions"), QStringLiteral("1")},
            &err);
        QVERIFY2(parsed.has_value(), qPrintable(err));
        QCOMPARE(parsed->value(QStringLiteral("target_moves")).toInt(), 101);
        QCOMPARE(parsed->value(QStringLiteral("allow_final_move_alternatives")).toBool(true), false);
        QCOMPARE(parsed->value(QStringLiteral("require_no_surplus")).toBool(false), true);
        QCOMPARE(parsed->value(QStringLiteral("strict_min_length")).toBool(false), true);

        // TsumeshogiVerifier に 101手設定と拡張上限・キャッシュ注入が効くこと
        TsumeshogiVerifier::Options opt;
        opt.allowFinalMoveAlternatives = false;
        opt.requireNoSurplus = true;
        opt.maxVisitedNodes = 200000;
        opt.maxCacheEntries = 200000;
        TsumeshogiVerifier verifier;
        verifier.start(kFinalTwo3, 101, opt);
        QCOMPARE(verifier.result().status, TsumeshogiVerifier::Status::Running);
        QVERIFY(!verifier.nextPosition().isEmpty());

        // キャッシュ注入で問い合わせ数が削減されること
        TsumeshogiVerifier v1;
        TsumeMateCache sharedCache;
        v1.start(kFinalTwo3, 3, {true, true, 10000, 10000, true});
        v1.attachSharedCache(&sharedCache);
        int queriesFirst = 0;
        while (v1.result().status == TsumeshogiVerifier::Status::Running) {
            const QString q = v1.nextPosition();
            if (q.isEmpty()) continue;
            ++queriesFirst;
            const auto ans = solveWithShidare(q, 5);
            v1.submit(ans.kind == MateAnswer::Kind::Mate ? TsumeshogiVerifier::Reply::Mate
                                                         : TsumeshogiVerifier::Reply::NoMate,
                      ans.pv);
        }
        QCOMPARE(v1.result().status, TsumeshogiVerifier::Status::Unique);
        QVERIFY(queriesFirst > 0);
        QVERIFY(!sharedCache.empty());

        TsumeshogiVerifier v2;
        v2.start(kFinalTwo3, 3, {true, true, 10000, 10000, true});
        v2.attachSharedCache(&sharedCache);
        int queriesSecond = 0;
        while (v2.result().status == TsumeshogiVerifier::Status::Running) {
            const QString q = v2.nextPosition();
            if (q.isEmpty()) continue;
            ++queriesSecond;
            const auto ans = solveWithShidare(q, 5);
            v2.submit(ans.kind == MateAnswer::Kind::Mate ? TsumeshogiVerifier::Reply::Mate
                                                         : TsumeshogiVerifier::Reply::NoMate,
                      ans.pv);
        }
        QCOMPARE(v2.result().status, TsumeshogiVerifier::Status::Unique);
        QCOMPARE(queriesSecond, 0);
    }

    void endToEndGrowAndResumeWithMockEngine()
    {
        const QString engine = mockRetroEnginePath();
        QVERIFY2(QFile::exists(engine), qPrintable(engine));

        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString checkpoint = tempDir.filePath(QStringLiteral("grow_cp.json"));

        // 0手詰み局面から 5手詰（完全厳密：最終手余詰なし・駒余りなし・不要駒なし）を完全自動生成
        TsumeRetrogradeGenerator::Settings s;
        s.enginePath = engine;
        s.engineName = QStringLiteral("MockRetro");
        s.targetMoves = 5;
        s.maxPositionsToFind = 1;
        s.beamWidth = 8;
        s.branchFactor = 16;
        s.maxAttackPieces = 8;
        s.maxDefendPieces = 5;
        s.stepTimeoutMs = 1500;
        s.verifyQueryTimeoutMs = 3000;
        s.verifyBudgetMs = 60000;
        s.allowFinalMoveAlternatives = false;
        s.requireNoSurplus = true;
        s.strictMinLength = true;
        s.checkpointPath = checkpoint;
        s.checkpointIntervalSec = 5;
        // Shidare の反復深化やビーム展開順・逆算 1 パス化のタイブレークで特定シードは長い経路（60秒超）に入る。
        // 負荷のかかった CTest でも 60 秒以内に安定して 2 題（再開含む）を完走できる種を選ぶ。
        s.rngSeed = 5;

        TsumeRetrogradeGenerator gen;
        QSignalSpy foundSpy(&gen, &TsumeRetrogradeGenerator::positionFound);
        QSignalSpy finishedSpy(&gen, &TsumeRetrogradeGenerator::finished);
        QSignalSpy errorSpy(&gen, &TsumeRetrogradeGenerator::errorOccurred);

        QVERIFY(gen.start(s));
        if (gaveUpInSanitizerBuild(gen, finishedSpy, 60000)) {
            QCOMPARE(errorSpy.size(), 0);
            QSKIP(kSlowGrowthSkip);
        }
        QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.size() == 1, 60000);
        QCOMPARE(errorSpy.size(), 0);
        QCOMPARE(foundSpy.size(), 1);
        const QString foundSfen = foundSpy.at(0).at(0).toString();
        const QStringList foundPv = foundSpy.at(0).at(1).toStringList();
        QCOMPARE(foundPv.size(), 5);
        QVERIFY(TsumeCollection::validMateLine(foundSfen, foundPv));
        QVERIFY(QFile::exists(checkpoint));

        // 独立検証：全主手順完全一意（最終手も含む）・駒余りなし・不要駒なし
        const auto verifyPolicy = TsumeCertificationPipeline::Policy::strict(5, 1800000, 15000, false, true);
        TsumeCertificationPipeline independent(foundSfen, verifyPolicy);
        driveCertifier(independent, 5000, 7);
        QCOMPARE(independent.stage(), TsumeCertificationPipeline::Stage::Certified);
        QVERIFY(independent.outcome().has_value());
        QCOMPARE(independent.outcome()->removedPieces, 0); // すでに不要駒ゼロであること

        // 途中保存したチェックポイントから、さらに2問目を求めて再開できること
        s.resumeFromCheckpoint = true;
        s.maxPositionsToFind = 2;
        TsumeRetrogradeGenerator resumed;
        QSignalSpy resumedFound(&resumed, &TsumeRetrogradeGenerator::positionFound);
        QSignalSpy resumedFinished(&resumed, &TsumeRetrogradeGenerator::finished);
        QSignalSpy resumedError(&resumed, &TsumeRetrogradeGenerator::errorOccurred);
        QVERIFY(resumed.start(s));
        if (gaveUpInSanitizerBuild(resumed, resumedFinished, 60000)) {
            QCOMPARE(resumedError.size(), 0);
            QSKIP(kSlowGrowthSkip);
        }
        QTRY_VERIFY_WITH_TIMEOUT(resumedFinished.size() == 1, 60000);
        QCOMPARE(resumedError.size(), 0);
        QCOMPARE(resumedFound.size(), 1);
        QCOMPARE(resumed.progress().found, 2);
        QCOMPARE(resumed.foundPositions().size(), 2);
        QCOMPARE(resumed.foundPositions().at(0).sfen, foundSfen);
        QVERIFY(resumed.foundPositions().at(1).sfen != foundSfen);
    }

    /// 詰みの問い合わせに答えないエンジンでは、再起動を繰り返し続けずに、応答しないと知らせて止まる。
    /// 以前は、再起動のたびに連続回数を 0 に戻していたので、止まらなかった。
    void unresponsiveEngineStopsTheRun()
    {
        QVERIFY2(QFile::exists(mockRetroEnginePath()), qPrintable(mockRetroEnginePath()));
        qputenv("SHOGI_MOCK_RETRO_HANG", "all");

        TsumeRetrogradeGenerator gen;
        QSignalSpy foundSpy(&gen, &TsumeRetrogradeGenerator::positionFound);
        QSignalSpy finishedSpy(&gen, &TsumeRetrogradeGenerator::finished);
        QSignalSpy errorSpy(&gen, &TsumeRetrogradeGenerator::errorOccurred);
        QVERIFY(gen.start(shortGrowSettings()));
        // 期限切れ5回（0.5秒ずつ）の後、1手詰の問い合わせにも答えないことを約10秒で確かめて止まる
        QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.size() == 1, 60000);
        QCOMPARE(finishedSpy.at(0).at(0).toBool(), false);
        QCOMPARE(errorSpy.size(), 1);
        QVERIFY2(errorSpy.at(0).at(0).toString().contains(QStringLiteral("応答しない")),
                 qPrintable(errorSpy.at(0).at(0).toString()));
        QCOMPARE(foundSpy.size(), 0);
        QVERIFY(!gen.isRunning());
        QCOMPARE(gen.progress().engineRestarts, 5);
    }

    /// 厳密証明の探索が期限までに終わらないだけ（制限時間つきの問い合わせには答える）なら、
    /// 期限切れが何回続いても、エンジンが生きていることを確かめて続ける。
    void strictTimeoutsDoNotStopAResponsiveEngine()
    {
        QVERIFY2(QFile::exists(mockRetroEnginePath()), qPrintable(mockRetroEnginePath()));
        qputenv("SHOGI_MOCK_RETRO_HANG", "infinite");

        TsumeRetrogradeGenerator gen;
        QSignalSpy foundSpy(&gen, &TsumeRetrogradeGenerator::positionFound);
        QSignalSpy finishedSpy(&gen, &TsumeRetrogradeGenerator::finished);
        QSignalSpy errorSpy(&gen, &TsumeRetrogradeGenerator::errorOccurred);
        QVERIFY(gen.start(shortGrowSettings()));
        // 確かめる回数（5回）を超えても止まらない
        QTRY_VERIFY_WITH_TIMEOUT(gen.progress().engineRestarts >= 8, 60000);
        QVERIFY(gen.isRunning());
        QCOMPARE(errorSpy.size(), 0);
        QCOMPARE(finishedSpy.size(), 0);
        QCOMPARE(foundSpy.size(), 0);   // 厳密証明が終わらないので採択はない

        gen.stop();
        QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.size() == 1, 10000);
        QCOMPARE(finishedSpy.at(0).at(0).toBool(), true);
        QCOMPARE(errorSpy.size(), 0);
    }

    void cliGrowTsume5OutputAnd101Resume()
    {
        const QString cli = cliExecutablePath();
        const QString engine = mockRetroEnginePath();
        QVERIFY2(QFile::exists(cli), qPrintable(cli));
        QVERIFY2(QFile::exists(engine), qPrintable(engine));

        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        // テスト用設定ディレクトリに KomoringHeights 互換モックを登録
        const QString configHome = tempDir.filePath(QStringLiteral("cfg"));
        QDir().mkpath(configHome + QStringLiteral("/ShogiBoardQ"));
        {
            QSettings reg(configHome + QStringLiteral("/ShogiBoardQ/ShogiBoardQ.ini"), QSettings::IniFormat);
            reg.beginWriteArray(QStringLiteral("Engines"));
            reg.setArrayIndex(0);
            reg.setValue(QStringLiteral("name"), QStringLiteral("MockRetro"));
            reg.setValue(QStringLiteral("path"), engine);
            reg.endArray();
            reg.sync();
        }

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("SHOGIBOARDQ_CONFIG_HOME"), configHome);
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), configHome);
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));

        // A. 5手詰を完全自動生成して --output ファイルと --checkpoint へ書き出す
        {
            const QString cp5 = tempDir.filePath(QStringLiteral("cp5.json"));
            const QString out5 = tempDir.filePath(QStringLiteral("out5.txt"));
            QProcess proc;
            proc.setProcessEnvironment(env);
            proc.start(cli, {
                QStringLiteral("grow-tsume"),
                QStringLiteral("--engine"), QStringLiteral("MockRetro"),
                QStringLiteral("--target-moves"), QStringLiteral("5"),
                QStringLiteral("--max-positions"), QStringLiteral("1"),
                QStringLiteral("--max-attack"), QStringLiteral("8"),
                QStringLiteral("--max-defend"), QStringLiteral("5"),
                QStringLiteral("--beam-width"), QStringLiteral("8"),
                QStringLiteral("--branch-factor"), QStringLiteral("16"),
                QStringLiteral("--checkpoint"), cp5,
                QStringLiteral("--output"), out5,
                // 生成手順のタイブレークにより所要時間が大きく変わるため、短時間で1題できる種を使う。
                QStringLiteral("--rng-seed"), QStringLiteral("2")
            });
            QVERIFY(proc.waitForStarted(5000));
            const bool finishedOk = proc.waitForFinished(60000);
            const QString stdoutText = QString::fromUtf8(proc.readAllStandardOutput());
            QVERIFY2(finishedOk, qPrintable(stdoutText));
            QCOMPARE(proc.exitCode(), 0);
            QVERIFY2(stdoutText.contains(QStringLiteral("\"event\":\"position\"")), qPrintable(stdoutText));
            QVERIFY2(stdoutText.contains(QStringLiteral("\"event\":\"finished\"")), qPrintable(stdoutText));
            QVERIFY(QFile::exists(cp5));
            QFile outFile(out5);
            QVERIFY(outFile.open(QIODevice::ReadOnly | QIODevice::Text));
            const QString content = QString::fromUtf8(outFile.readAll());
            QVERIFY2(content.contains(QStringLiteral(" moves ")), qPrintable(content));
            const auto parsedCollection = TsumeCollection::parse(content);
            QCOMPARE(parsedCollection.problems.size(), 1);
            QCOMPARE(parsedCollection.problems.first().referenceMoves.size(), 5);
            QVERIFY(TsumeCollection::validMateLine(parsedCollection.problems.first().sfen,
                                                   parsedCollection.problems.first().referenceMoves));
        }

        // B. 101手目標で起動 → stop でチェックポイント保存 → --resume で再開 → stop で再保存
        const QString checkpoint = tempDir.filePath(QStringLiteral("cp101.json"));
        const QString outputFile = tempDir.filePath(QStringLiteral("out101.txt"));
        {
            QProcess proc;
            proc.setProcessEnvironment(env);
            proc.start(cli, {
                QStringLiteral("grow-tsume"),
                QStringLiteral("--engine"), QStringLiteral("MockRetro"),
                QStringLiteral("--target-moves"), QStringLiteral("101"),
                QStringLiteral("--max-positions"), QStringLiteral("1"),
                QStringLiteral("--step-timeout-ms"), QStringLiteral("200"),
                QStringLiteral("--checkpoint"), checkpoint,
                QStringLiteral("--output"), outputFile,
                QStringLiteral("--rng-seed"), QStringLiteral("101"),
                QStringLiteral("--stdin-control")
            });
            QVERIFY(proc.waitForStarted(5000));
            QTest::qWait(800);
            proc.write("stop\n");
            proc.closeWriteChannel();
            QVERIFY(proc.waitForFinished(15000));
            QCOMPARE(proc.exitCode(), 0);
            const QString stdoutText = QString::fromUtf8(proc.readAllStandardOutput());
            QVERIFY2(stdoutText.contains(QStringLiteral("\"event\":\"started\"")), qPrintable(stdoutText));
            QVERIFY2(stdoutText.contains(QStringLiteral("\"target_moves\":101")), qPrintable(stdoutText));
            QVERIFY2(stdoutText.contains(QStringLiteral("\"event\":\"checkpoint\"")), qPrintable(stdoutText));
            QVERIFY2(stdoutText.contains(QStringLiteral("\"event\":\"finished\"")), qPrintable(stdoutText));
            QVERIFY(QFile::exists(checkpoint));
        }

        {
            QProcess proc;
            proc.setProcessEnvironment(env);
            proc.start(cli, {
                QStringLiteral("grow-tsume"),
                QStringLiteral("--engine"), QStringLiteral("MockRetro"),
                QStringLiteral("--target-moves"), QStringLiteral("101"),
                QStringLiteral("--max-positions"), QStringLiteral("1"),
                QStringLiteral("--step-timeout-ms"), QStringLiteral("200"),
                QStringLiteral("--checkpoint"), checkpoint,
                QStringLiteral("--resume"),
                QStringLiteral("--output"), outputFile,
                QStringLiteral("--stdin-control")
            });
            QVERIFY(proc.waitForStarted(5000));
            QTest::qWait(600);
            proc.write("stop\n");
            proc.closeWriteChannel();
            QVERIFY(proc.waitForFinished(15000));
            QCOMPARE(proc.exitCode(), 0);
            const QString stdoutText = QString::fromUtf8(proc.readAllStandardOutput());
            QVERIFY2(stdoutText.contains(QStringLiteral("\"resume\":true")), qPrintable(stdoutText));
            QVERIFY2(stdoutText.contains(QStringLiteral("\"event\":\"finished\"")), qPrintable(stdoutText));
        }

        // C. 再開でも種のファイルを読む（読めない指定を黙って無視しない）
        {
            QProcess proc;
            proc.setProcessEnvironment(env);
            proc.start(cli, {
                QStringLiteral("grow-tsume"),
                QStringLiteral("--engine"), QStringLiteral("MockRetro"),
                QStringLiteral("--target-moves"), QStringLiteral("101"),
                QStringLiteral("--checkpoint"), checkpoint,
                QStringLiteral("--resume"),
                QStringLiteral("--seed-file"), tempDir.filePath(QStringLiteral("missing_seeds.txt")),
                QStringLiteral("--stdin-control")
            });
            QVERIFY(proc.waitForStarted(5000));
            proc.closeWriteChannel();
            QVERIFY(proc.waitForFinished(15000));
            const QString stdoutText = QString::fromUtf8(proc.readAllStandardOutput());
            QVERIFY2(proc.exitCode() != 0, qPrintable(stdoutText));
            QVERIFY2(stdoutText.contains(QStringLiteral("missing_seeds.txt")), qPrintable(stdoutText));
        }
    }

    void screenCandidateExtractsPvForLongTarget()
    {
        std::mt19937_64 rng(42);
        std::atomic_bool stop{false};
        MateAnswer solved;
        TsumeLocalSolver solver;
        // 目標25手設定で3手詰足場（kFinalTwo3）をふるい分けた際、PVが正しく抽出され Solved になること
        const auto outcome = TsumeRetrogradeScreener::screen(
            solver, kFinalTwo3, 25, 3, 1, false, 1000, rng, stop, &solved);
        QCOMPARE(outcome, TsumeRetrogradeScreener::Outcome::Solved);
        QCOMPARE(solved.kind, MateAnswer::Kind::Mate);
        QCOMPARE(solved.pv.size(), 3);
        QVERIFY(TsumeCollection::validMateLine(kFinalTwo3, solved.pv));
    }

    void firstMoveCheckResetsUnresolvedPerAlternative()
    {
        // 空PVは安全に nullopt
        TsumeLineMetrics::Metrics emptyMetrics;
        emptyMetrics.plies = 17;
        QVERIFY(!TsumeFirstMoveCheck::begin(kVariation5, {}, emptyMetrics, false).has_value());

        // 複数王手があり、各別王手に応手が複数ある局面（玉周囲が広く即詰ではない）
        const QString sfen = QStringLiteral("4k4/9/4G4/9/9/9/9/9/9 b G 1");
        const QStringList mainPv{QStringLiteral("G*5b")};
        TsumeLineMetrics::Metrics metrics;
        metrics.plies = 17; // 15手超にして外部問い合わせ経路を通す
        auto check = TsumeFirstMoveCheck::begin(sfen, mainPv, metrics, false);
        QVERIFY(check.has_value());
        QVERIFY(!check->verdict().has_value());

        const auto noCache = [](const QString&) -> const MateAnswer* { return nullptr; };
        // 別初手 #0: 応手0 で Unknown → 応手1 で NoMate（反駁確定）
        const auto q0 = check->nextQuery(noCache);
        QVERIFY(q0.has_value());
        check->submit({MateAnswer::Kind::Unknown, {}});
        const auto q1 = check->nextQuery(noCache);
        QVERIFY(q1.has_value());
        check->submit({MateAnswer::Kind::NoMate, {}});

        // 別初手 #1: すべての応手に Mate を返す → 前の別初手の Unknown に引きずられず余詰を検出すること
        bool detected = false;
        for (int i = 0; i < 64; ++i) {
            const auto q = check->nextQuery(noCache);
            if (!q) {
                detected = check->verdict().has_value() && !check->verdict()->cookMove.isEmpty();
                break;
            }
            check->submit({MateAnswer::Kind::Mate, {QStringLiteral("G*5b")}});
        }
        QVERIFY(detected);
    }

    void beamLayerAcceptsDoesNotInsertEmptyLayer()
    {
        TsumeRetrogradeBeam beam;
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = 15;
        cfg.beamWidth = 8;
        beam.reset(cfg);
        QVERIFY(beam.isEmpty());

        TsumeLineMetrics::Metrics metrics;
        metrics.plies = 9;
        QVERIFY(beam.layerAccepts(metrics));
        // layerAccepts 呼び出しで空層が m_frontier に作られないこと
        QVERIFY(beam.isEmpty());
        QCOMPARE(beam.frontierNodeCount(), 0);
    }

    void structuralSignatureUses3x3BlocksAndHandlesMissingKing()
    {
        // 先手玉のみで後手玉が不在の局面（set_sfen は受理するが find_king(White) == -1）
        const QString missingWhiteKing = QStringLiteral("9/9/9/9/9/9/9/9/4K4 b G 1");
        const QString sigMissing = TsumeLineMetrics::structuralSignature(missingWhiteKing, {QStringLiteral("G*5b")});
        QVERIFY2(sigMissing.startsWith(QStringLiteral("k-1-1|p1|")), qPrintable(sigMissing));

        // 3段目(row=2)と4段目(row=3)は3x3ブロック境界(2/3=0 vs 3/3=1)で別ブロックになること
        const QString row2 = QStringLiteral("9/9/4k4/9/9/9/9/9/9 b G 1");
        const QString row3 = QStringLiteral("9/9/9/4k4/9/9/9/9/9 b G 1");
        const QString sig2 = TsumeLineMetrics::structuralSignature(row2, {QStringLiteral("G*5b")});
        const QString sig3 = TsumeLineMetrics::structuralSignature(row3, {QStringLiteral("G*5b")});
        QVERIFY2(sig2.startsWith(QStringLiteral("k01|")), qPrintable(sig2));
        QVERIFY2(sig3.startsWith(QStringLiteral("k11|")), qPrintable(sig3));
    }

    void shidareBoardKeyAndMutationApis()
    {
        shogi::Position pos;
        QVERIFY(pos.set_sfen(kVariation5.toStdString(), true));
        const std::uint64_t origBoardKey = pos.board_key();
        const std::uint64_t origPosKey = pos.position_key();

        // 持ち駒のみを変更すると position_key は変わるが board_key は不変
        QVERIFY(pos.set_hand_count(shogi::Color::Black, shogi::PieceType::Gold, 2));
        QCOMPARE(pos.board_key(), origBoardKey);
        QVERIFY(pos.position_key() != origPosKey);
        QVERIFY(pos.set_hand_count(shogi::Color::Black, shogi::PieceType::Gold, 0));
        QCOMPARE(pos.position_key(), origPosKey);

        // 境界チェック（不正な駒種・負数・19以上は拒否）
        QVERIFY(!pos.set_hand_count(shogi::Color::Black, shogi::PieceType::King, 1));
        QVERIFY(!pos.set_hand_count(shogi::Color::Black, shogi::PieceType::Empty, 1));
        QVERIFY(!pos.set_hand_count(shogi::Color::Black, shogi::PieceType::ProPawn, 1));
        QVERIFY(!pos.set_hand_count(shogi::Color::Black, shogi::PieceType::Pawn, -1));
        QVERIFY(!pos.set_hand_count(shogi::Color::Black, shogi::PieceType::Pawn, 19));
        QVERIFY(pos.set_hand_count(shogi::Color::Black, shogi::PieceType::Pawn, 18));
        QVERIFY(pos.set_hand_count(shogi::Color::Black, shogi::PieceType::Pawn, 0));

        // make_move / unmake_move で board_key がフレッシュ set_sfen と完全一致
        std::vector<shogi::Move> checks;
        pos.generate_checking_moves(checks);
        QVERIFY(!checks.empty());
        for (const shogi::Move& mv : checks) {
            shogi::MoveUndo undo;
            pos.make_move(mv, undo);
            const std::string noPly = pos.to_sfen_without_ply();
            QCOMPARE(pos.to_sfen(), noPly + " 2");
            shogi::Position fresh;
            QVERIFY(fresh.set_sfen(pos.to_sfen(), true));
            QCOMPARE(pos.board_key(), fresh.board_key());
            QCOMPARE(pos.position_key(), fresh.position_key());
            pos.unmake_move(mv, undo);
            QCOMPARE(pos.board_key(), origBoardKey);
            QCOMPARE(pos.position_key(), origPosKey);
        }

        // clear_board + set_piece + set_side_to_move でも board_key がフレッシュ set_sfen と一致
        shogi::Position built;
        built.clear_board();
        built.set_piece(shogi::make_square(0, 4), shogi::Color::White, shogi::PieceType::King);
        built.set_piece(shogi::make_square(2, 4), shogi::Color::Black, shogi::PieceType::Gold);
        built.set_side_to_move(shogi::Color::White);
        shogi::Position parsed;
        QVERIFY(parsed.set_sfen("4k4/9/4G4/9/9/9/9/9/9 w - 1", true));
        QCOMPARE(built.board_key(), parsed.board_key());
        QCOMPARE(built.position_key(), parsed.position_key());
    }

    void tsumeMateCacheSharedAndPlyLess()
    {
        TsumeMateCache cache(16);
        const QString sfenPly1 = QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b N 1");
        const QString sfenPly9 = QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b N 9");

        // Unknown は登録拒否
        QVERIFY(!cache.insert(sfenPly1.toStdString(), {TsumeMateCache::Reply::Unknown, 0}));
        QCOMPARE(cache.size(), std::size_t{0});

        // ply 違いでも同一キーでヒット
        QVERIFY(cache.insert(sfenPly1.toStdString(), {TsumeMateCache::Reply::Mate, 1}));
        const TsumeMateCache::Entry* hit = cache.find(sfenPly9.toStdString());
        QVERIFY(hit != nullptr);
        QCOMPARE(hit->reply, TsumeMateCache::Reply::Mate);
        QCOMPARE(hit->len, 1);

        // 2 つの TsumeshogiVerifier 間で非所有共有キャッシュが機能し、2 回目は問い合わせが大幅削減されること
        TsumeMateCache shared(1024);
        int firstQueries = 0;
        TsumeshogiVerifier::Options opts;
        opts.allowFinalMoveAlternatives = false;
        opts.requireNoSurplus = true;
        {
            TsumeshogiVerifier v1;
            v1.start(kVariation5, 5, opts);
            v1.attachSharedCache(&shared);
            while (v1.result().status == TsumeshogiVerifier::Status::Running) {
                const QString q = v1.nextPosition();
                if (q.isEmpty()) continue;
                ++firstQueries;
                const MateAnswer ans = solveWithShidare(q, 7);
                if (ans.kind == MateAnswer::Kind::Mate) v1.submit(TsumeshogiVerifier::Reply::Mate, ans.pv);
                else if (ans.kind == MateAnswer::Kind::NoMate) v1.submit(TsumeshogiVerifier::Reply::NoMate);
                else v1.submit(TsumeshogiVerifier::Reply::Unknown);
            }
            QVERIFY(v1.result().status != TsumeshogiVerifier::Status::Running);
            QVERIFY(firstQueries > 0);
            QVERIFY(!shared.empty());
        }
        {
            TsumeshogiVerifier v2;
            v2.start(kVariation5, 5, opts);
            v2.attachSharedCache(&shared);
            int secondQueries = 0;
            while (v2.result().status == TsumeshogiVerifier::Status::Running) {
                const QString q = v2.nextPosition();
                if (q.isEmpty()) continue;
                ++secondQueries;
                const MateAnswer ans = solveWithShidare(q, 7);
                if (ans.kind == MateAnswer::Kind::Mate) v2.submit(TsumeshogiVerifier::Reply::Mate, ans.pv);
                else if (ans.kind == MateAnswer::Kind::NoMate) v2.submit(TsumeshogiVerifier::Reply::NoMate);
                else v2.submit(TsumeshogiVerifier::Reply::Unknown);
            }
            QVERIFY(v2.result().status != TsumeshogiVerifier::Status::Running);
            QVERIFY2(secondQueries < firstQueries,
                     qPrintable(QStringLiteral("second=%1 first=%2").arg(secondQueries).arg(firstQueries)));
        }
    }

    void tsumePositionOpsSymmetryAndValidateLine()
    {
        // 先手攻め 1手詰（駒余り 1 枚あり）
        const auto blackCheck = TsumePositionOps::validateMateLine(kSurplus1, {QStringLiteral("N*2c")});
        QVERIFY(blackCheck.valid);
        QCOMPARE(blackCheck.plies, 1);
        QCOMPARE(blackCheck.surplusCount, 1);
        QVERIFY(blackCheck.terminalPosition.is_in_check(shogi::Color::White));
        QVERIFY(!blackCheck.terminalPosition.has_legal_move());

        // 後手攻め 1手詰（先手玉 5i、後手金 5g、後手持駒 金1枚＋香1枚 → G*5h で詰み・駒余り 1）
        const QString whiteAttackSfen = QStringLiteral("9/9/9/9/9/9/4g4/9/4K4 w gl 1");
        const auto whiteCheck = TsumePositionOps::validateMateLine(whiteAttackSfen, {QStringLiteral("G*5h")});
        QVERIFY(whiteCheck.valid);
        QCOMPARE(whiteCheck.plies, 1);
        QCOMPARE(whiteCheck.surplusCount, 1);
        QVERIFY(whiteCheck.terminalPosition.is_in_check(shogi::Color::Black));
        QVERIFY(!whiteCheck.terminalPosition.has_legal_move());

        // onePieceRemoved の先後対称性: 後手攻めでは後手の盤上駒・持駒が先手（玉方）持駒へ移る
        shogi::Position wPos;
        QVERIFY(wPos.set_sfen(whiteAttackSfen.toStdString(), true));
        const auto removed = TsumePositionOps::onePieceRemoved(wPos);
        // 盤上の 5g 金(1) + 持駒の金(1) + 持駒の香(1) = 3 パターン
        QCOMPARE(static_cast<int>(removed.size()), 3);
        for (const shogi::Position& p : removed) {
            QCOMPARE(p.side_to_move(), shogi::Color::White);
            const int blackHandTotal = p.hand_count(shogi::Color::Black, shogi::PieceType::Gold)
                + p.hand_count(shogi::Color::Black, shogi::PieceType::Lance);
            QCOMPARE(blackHandTotal, 1);
        }

        // checkingPieceTypesFor に ProLance / ProKnight が含まれること（金と同じ動きで王手できるマス）
        shogi::Position kingOnly;
        QVERIFY(kingOnly.set_sfen("4k4/9/9/9/9/9/9/9/9 b - 1", true));
        const int kingSq = kingOnly.find_king(shogi::Color::White);
        const int frontSq = shogi::make_square(1, 4); // 5b（後手玉 5a の真下）
        const auto types = TsumeEditBoard::checkingPieceTypesFor(frontSq, kingSq, kingOnly);
        QVERIFY(std::find(types.begin(), types.end(), shogi::PieceType::ProLance) != types.end());
        QVERIFY(std::find(types.begin(), types.end(), shogi::PieceType::ProKnight) != types.end());
    }

    void checkpointV2ValidatesFlagsAndRejectsV1()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString v1Path = dir.filePath(QStringLiteral("old_v1.json"));
        const QString v2Path = dir.filePath(QStringLiteral("new_v2.json"));

        TsumeRetrogradeGenerator::Settings s = shortGrowSettings();
        s.targetMoves = 5;
        s.addRemainingToDefenderHand = true;
        s.strictMinLength = true;

        // 1. version 1 は安全に拒否されること
        QJsonObject v1 = TsumeRetrogradeCheckpoint::begin(s);
        v1[QStringLiteral("checkpoint_version")] = 1;
        QVERIFY(TsumeRetrogradeCheckpoint::save(v1Path, v1));
        QString err;
        QVERIFY(!TsumeRetrogradeCheckpoint::load(v1Path, s, &err).has_value());
        QVERIFY(!err.isEmpty());

        // 2. version 2 で add_remaining_to_defender_hand / strict_min_length 不一致が拒否されること
        QJsonObject v2 = TsumeRetrogradeCheckpoint::begin(s);
        QCOMPARE(v2.value(QStringLiteral("checkpoint_version")).toInt(), 2);
        TsumeRetrogradeBeam beam;
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = s.targetMoves;
        beam.reset(cfg);
        beam.seedRng(123456);
        beam.enqueueForCertification(kUnique1, {QStringLiteral("N*2c")}, false);
        TsumeRetrogradeBeamSerializer::writeJson(beam, v2, 42, std::nullopt);
        const std::uint64_t expectedNextRand = beam.rng()();
        QVERIFY(TsumeRetrogradeCheckpoint::save(v2Path, v2));

        TsumeRetrogradeGenerator::Settings mismatchHand = s;
        mismatchHand.addRemainingToDefenderHand = false;
        err.clear();
        QVERIFY(!TsumeRetrogradeCheckpoint::load(v2Path, mismatchHand, &err).has_value());
        QVERIFY(!err.isEmpty());

        TsumeRetrogradeGenerator::Settings mismatchStrict = s;
        mismatchStrict.strictMinLength = false;
        err.clear();
        QVERIFY(!TsumeRetrogradeCheckpoint::load(v2Path, mismatchStrict, &err).has_value());
        QVERIFY(!err.isEmpty());

        // 3. 一致する設定ではロードでき、allowTrimOnReject=false と mt19937_64 ストリーム状態が厳密復元されること
        const auto loaded = TsumeRetrogradeCheckpoint::load(v2Path, s, &err);
        QVERIFY2(loaded.has_value(), qPrintable(err));
        TsumeRetrogradeBeam restored;
        restored.reset(cfg);
        TsumeRetrogradeBeamSerializer::readJson(restored, *loaded);
        const auto item = restored.takePendingCertify();
        QVERIFY(item.has_value());
        QCOMPARE(item->sfen, kUnique1);
        QCOMPARE(item->allowTrimOnReject, false);
        QCOMPARE(restored.rng()(), expectedNextRand);
    }

    void checkpointWriteDoesNotFollowLinks()
    {
#ifndef Q_OS_UNIX
        QSKIP("Unix だけで名前の置き換えを確かめる");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString victim = dir.filePath(QStringLiteral("victim.txt"));
        {
            QFile file(victim);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("victim"), 6);
        }
        const auto contents = [](const QString& path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };

        // 保存先のリンクは断る（リンク先を書き換えない）
        const QString linked = dir.filePath(QStringLiteral("linked.json"));
        QVERIFY(QFile::link(victim, linked));
        TsumeRetrogradeGenerator::Settings s = shortGrowSettings();
        QString error;
        QVERIFY(!TsumeRetrogradeCheckpoint::save(linked, TsumeRetrogradeCheckpoint::begin(s), &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(contents(victim), QByteArray("victim"));

        // 確かめた後にリンクを置かれても、writeFile はリンクをたどらず上書き自体を拒否する（L3 / 監査 2026-11-30 T7）
        const QString path = dir.filePath(QStringLiteral("cp.json"));
        QVERIFY(QFile::link(victim, path));
        QVERIFY(!TsumeRetrogradeCheckpoint::writeFile(path, "{}", &error));
        QCOMPARE(contents(victim), QByteArray("victim"));
        QVERIFY(QFile::remove(path));
        QVERIFY2(TsumeRetrogradeCheckpoint::writeFile(path, "{}", &error), qPrintable(error));
        QVERIFY(!QFileInfo(path).isSymLink());
        QCOMPARE(contents(path), QByteArray("{}"));

        // 前の途中保存の権限を引き継ぎ、一時ファイルを残さない
        QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QVERIFY(TsumeRetrogradeCheckpoint::save(path, TsumeRetrogradeCheckpoint::begin(s), &error));
        QCOMPARE(QFile::permissions(path) & (QFileDevice::ReadGroup | QFileDevice::ReadOther), QFileDevice::Permissions());
        QVERIFY(TsumeRetrogradeCheckpoint::load(path, s, &error).has_value());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden | QDir::System).size(), 3);
#endif
    }

    void checkpointRejectsDegenerateRngState()
    {
        // 0 だけを返す乱数の状態は戻さず、種と回数から作り直す（戻すと一様分布の棄却が終わらない）
        const auto stateText = [](std::uint64_t first, std::size_t position) {
            QStringList words{QString::number(first)};
            for (std::size_t i = 1; i < std::mt19937_64::state_size; ++i) words.append(QStringLiteral("0"));
            words.append(QString::number(position));
            return words.join(QLatin1Char(' '));
        };
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = 5;
        const QList<QString> degenerate{
            stateText(0, std::mt19937_64::state_size),
            // 先頭の語の下位31ビットだけは周期に効かない。最初の1回は 0 以外を返すが、その後は 0 だけになる
            stateText(0x7fffffffULL, 0),
        };
        for (const QString& state : degenerate) {
            QJsonObject rng;
            rng[QStringLiteral("seed")] = QStringLiteral("42");
            rng[QStringLiteral("draws")] = QStringLiteral("0");
            rng[QStringLiteral("state")] = state;
            QJsonObject root;
            root[QStringLiteral("rng")] = rng;
            TsumeRetrogradeBeam beam;
            beam.reset(cfg);
            TsumeRetrogradeBeamSerializer::readJson(beam, root);
            std::mt19937_64 expected(42);
            QCOMPARE(beam.rng()(), expected());
        }

        // 1語だけ 0 でない状態は周期の上にあるので、そのまま戻す
        QJsonObject rng;
        rng[QStringLiteral("seed")] = QStringLiteral("42");
        rng[QStringLiteral("state")] = stateText(0x80000000ULL, std::mt19937_64::state_size);
        QJsonObject root;
        root[QStringLiteral("rng")] = rng;
        TsumeRetrogradeBeam beam;
        beam.reset(cfg);
        TsumeRetrogradeBeamSerializer::readJson(beam, root);
        std::mt19937_64 restored;
        std::istringstream stream(rng.value(QStringLiteral("state")).toString().toStdString());
        QVERIFY(static_cast<bool>(stream >> restored));
        QCOMPARE(beam.rng()(), restored());
    }

    void diversityKeysMatchIntegerTupleOrder()
    {
        // 左右反転時に相対筋が -8 と +8（あるいは -2 と +2）になる局面で、
        // 文字列辞書順（"-2" < "-8"）ではなく整数タプル比較（-8 < -2）で正規化されること。
        const QString leftSfen = QStringLiteral("8k/9/9/9/9/9/9/9/9 b P 1");   // 玉 1a (file=1)
        const QString rightSfen = QStringLiteral("k8/9/9/9/9/9/9/9/9 b P 1");  // 玉 9a (file=9)
        const QStringList leftPv{QStringLiteral("9b8b"), QStringLiteral("1a2a"), QStringLiteral("P*2b")};
        const QStringList rightPv{QStringLiteral("1b2b"), QStringLiteral("9a8a"), QStringLiteral("P*8b")};

        const QStringList leftKeys = TsumeLineMetrics::diversityKeys(leftSfen, leftPv);
        const QStringList rightKeys = TsumeLineMetrics::diversityKeys(rightSfen, rightPv);
        QCOMPARE(leftKeys.size(), 2);
        QCOMPARE(rightKeys.size(), 2);
        // 玉原点相対 prefix キーは左右鏡像で完全一致し、先頭移動の fx は負側（-8）が選ばれること
        QCOMPARE(leftKeys.at(0), rightKeys.at(0));
        QVERIFY2(leftKeys.at(0).contains(QStringLiteral("M-8,1>-7,10")), qPrintable(leftKeys.at(0)));
    }

    void diversityKeysMaskOneMiddleMoveInLinearSize()
    {
        // 1手を伏せた中間手順のキーは、伏せた手だけが違う手順どうしで一致し、2手違えば一致しない。
        // キーは手順の長さによらない大きさ（以前は伏せた手順の文字列で、手数の2乗のメモリを使った）
        const QString sfen = QStringLiteral("8k/9/9/9/9/9/9/9/9 b G 1");
        const auto line = [](int plies, const QList<int>& changed) {
            QStringList pv{QStringLiteral("G*1b"), QStringLiteral("1a1b")};
            for (int i = 2; i < plies; ++i) {
                pv.append(changed.contains(i) ? QStringLiteral("5e5d") : QStringLiteral("1b2b"));
            }
            return pv;
        };
        const int plies = TsumeGeneratorLimits::kMaxTargetMoves;
        const QStringList base = TsumeLineMetrics::diversityKeys(sfen, line(plies, {}));
        QCOMPARE(base.size(), 2 + (plies - 3));
        for (qsizetype i = 2; i < base.size(); ++i) QVERIFY2(base.at(i).size() < 64, qPrintable(base.at(i)));

        const auto shared = [&base](const QStringList& other) {
            QStringList keys;
            for (qsizetype i = 2; i < other.size(); ++i) {
                if (base.contains(other.at(i))) keys.append(other.at(i));
            }
            return keys;
        };
        // 手順の 21 手目（中間手順の 19 番目）だけが違う
        const QStringList oneChanged = shared(TsumeLineMetrics::diversityKeys(sfen, line(plies, {20})));
        QCOMPARE(oneChanged.size(), 1);
        QVERIFY2(oneChanged.first().startsWith(QStringLiteral("%1|C18|").arg(plies)), qPrintable(oneChanged.first()));
        QVERIFY(shared(TsumeLineMetrics::diversityKeys(sfen, line(plies, {20, 40}))).isEmpty());

        // 生成できる手数より長い手順はキーを作らない
        QVERIFY(TsumeLineMetrics::diversityKeys(sfen, line(plies + 2, {})).isEmpty());
    }

    void readInputLinesLimitsLinesAndMoves()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto write = [&dir](const QString& name, const QByteArray& contents) {
            QString path = dir.filePath(name);
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size()) return QString();
            return path;
        };

        const QString normal = write(QStringLiteral("normal.txt"),
                                     "# comment\n\n8k/9/9/9/9/9/9/9/9 b G 1 moves G*1b\n4k4/9/9/9/9/9/9/9/9 b G 1\n");
        QString error;
        const auto lines = TsumeLineIo::readInputLines(normal, &error);
        QVERIFY2(lines.has_value(), qPrintable(error));
        QCOMPARE(lines->size(), 2);

        QByteArray manyLines;
        for (int i = 0; i <= TsumeGeneratorLimits::kMaxInputLines; ++i) manyLines += "4k4/9/9/9/9/9/9/9/9 b G 1\n";
        error.clear();
        QVERIFY(!TsumeLineIo::readInputLines(write(QStringLiteral("lines.txt"), manyLines), &error));
        QVERIFY(!error.isEmpty());

        QByteArray longLine = "8k/9/9/9/9/9/9/9/9 b G 1 moves";
        for (qint64 i = 0; i <= TsumeGeneratorLimits::kMaxInputMoves; ++i) longLine += " 1a1b";
        error.clear();
        QVERIFY(!TsumeLineIo::readInputLines(write(QStringLiteral("moves.txt"), longLine), &error));
        QVERIFY(!error.isEmpty());
    }

    void causalZeroModeAndEfficiencyMetricsScoreCorrectly()
    {
        // 1. 成・不成の両方が王手になり、かつ玉方に取られる移動（銀が 4c -> 5b で成/不成とも王手かつ玉に取られる）
        const QString promZeroSfen = QStringLiteral("4k4/9/4S4/9/9/9/9/9/9 b 2r2b4g3s4n4l18p 1");
        QVERIFY(TsumeRetrogradeOps::hasImmediatePromotionZeroMode(promZeroSfen, QStringLiteral("5c5b+")));
        QVERIFY(TsumeRetrogradeOps::hasImmediatePromotionZeroMode(promZeroSfen, QStringLiteral("5c5b")));
        // 駒打ちや非敵陣移動はゼロモードにならない
        QVERIFY(!TsumeRetrogradeOps::hasImmediatePromotionZeroMode(kUnique1, QStringLiteral("N*2c")));

        // 2. analyzeLine が promotionZeroModes と nonKingCausalRatio を算出し、scoreNode が適切に反映すること
        // 1手目の銀移動 1c2b+ は成/不成とも 1a 玉へ王手になり、2手目 3a2b（玉方銀）で即捕獲されるゼロモード
        const QString zeroModeLineSfen = QStringLiteral("6slk/9/7GS/9/9/9/9/9/9 b G2r2b2g2s4n3l18p 1");
        const auto mWithZero = TsumeLineMetrics::analyzeLine(
            zeroModeLineSfen, {QStringLiteral("1c2b+"), QStringLiteral("3a2b"), QStringLiteral("G*1b")});
        QVERIFY(mWithZero.has_value());
        QCOMPARE(mWithZero->promotionZeroModes, 1);
        QVERIFY(mWithZero->nonKingCausalRatio >= 0.0 && mWithZero->nonKingCausalRatio <= 1.0);

        TsumeLineMetrics::Metrics base;
        base.plies = 21;
        base.surplusCount = 0;
        base.finalImmediateMates = 1;
        base.attackPieces = 7;
        base.defendBoardPieces = 2;
        base.promotionZeroModes = 0;
        base.nonKingCausalRatio = 1.0;

        TsumeLineMetrics::Metrics withZero = base;
        withZero.promotionZeroModes = 1;

        TsumeLineMetrics::Metrics lowCausal = base;
        lowCausal.nonKingCausalRatio = 0.2;

        TsumeLineMetrics::Metrics lowEff = base;
        lowEff.attackPieces = 16;

        TsumeLineMetrics::ScoreOptions opts;
        opts.targetMoves = 31;
        QVERIFY(TsumeLineMetrics::scoreNode(base, opts) > TsumeLineMetrics::scoreNode(withZero, opts));
        QVERIFY(TsumeLineMetrics::scoreNode(base, opts) > TsumeLineMetrics::scoreNode(lowCausal, opts));
        QVERIFY(TsumeLineMetrics::scoreNode(base, opts) > TsumeLineMetrics::scoreNode(lowEff, opts));
    }

    void exonSplicerUnwindsAndGeneratesValidChimeras()
    {
        const QString donor7 = QStringLiteral(
            "1k7/9/2R6/+N8/9/9/9/9/9 b Pr2b4g4s3n4l17p 1 moves P*8b 8a8b 9d8c 8b9a 7c7a+ P*8a 8c8b");
        const QString suffix5 = QStringLiteral(
            "3+B5/1k7/2Rr5/9/9/9/9/9/9 b b4g4s4n4l18p 1 moves 6a8c 8b9a 7c7a+ P*8a 8c8b");

        TsumeExonSplicer::ExonIndex index;
        QVERIFY(index.addDonorLine(donor7, 2, 4));
        QCOMPARE(index.donorCount(), 1);
        QVERIFY(index.exonCount() >= 1);
        QVERIFY(index.junctionKeyCount() >= 1);

        TsumeExonSplicer::Options opts;
        opts.targetMoves = 7;
        opts.maxCandidates = 8;
        opts.limits.maxAttackPieces = 20;
        opts.limits.maxDefendPieces = 14;
        opts.limits.maxTotalBoardPieces = 30;

        std::mt19937_64 rng(20261205);
        const auto spliced = index.spliceOntoLine(suffix5, opts, rng);
        QVERIFY2(!spliced.isEmpty(), "Expected at least one 5+2 spliced 7-ply chimera");
        const auto& cand = spliced.first();
        QCOMPARE(cand.expectedPlies, 7);
        QCOMPARE(cand.prefixPlies, 2);
        QCOMPARE(cand.suffixPlies, 5);
        QCOMPARE(cand.expectedPrefix, (QStringList{QStringLiteral("P*8b"), QStringLiteral("8a8b")}));

        // 先頭手順 + 後半手順で完全合法な7手詰になることを検証
        const QStringList fullPv = cand.expectedPrefix
            + QStringList{QStringLiteral("6a8c"), QStringLiteral("8b9a"), QStringLiteral("7c7a+"),
                          QStringLiteral("P*8a"), QStringLiteral("8c8b")};
        QVERIFY(TsumeCollection::validMateLine(cand.sfen, fullPv));

        // TsumeRetrogradeBeam にドナーを登録して expandNode から exon_splice 候補が供給されることも確認
        TsumeRetrogradeBeam beam;
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = 7;
        cfg.beamWidth = 8;
        cfg.branchFactor = 16;
        beam.reset(cfg);
        beam.seedRng(77);
        beam.addSeedLine(suffix5);
        beam.addDonorLine(donor7);
        QVERIFY(beam.exonCount() >= 1);
        beam.expandNextBatch();
        bool sawSplice = false;
        while (beam.hasEvalItems()) {
            const auto item = beam.takeEvalItem();
            if (item.tag.startsWith(QLatin1String("exon_splice"))) {
                sawSplice = true;
                break;
            }
        }
        QVERIFY2(sawSplice, "Expected TsumeRetrogradeBeam::expandNextBatch to emit exon_splice candidates");
    }

    void spliceDefersPredictedMatchesAndHonorsLiveExclusions()
    {
        TsumeSpliceRunner::Config cfg;
        cfg.donorLines.append(QStringLiteral(
            "9/9/9/9/9/S1g6/S8/k1+L6/1gB6 b L2rb2g2s4n2l18p 1 moves L*9i 9h9i 9g8h 9i9h 9f8g 7f8g 8h8g 9h9i G*9h"));
        cfg.suffixLines.append(QStringLiteral(
            "9/9/9/9/9/9/2S+S5/9/kgG6 b S2r2b2gs4n4l18p 1 moves S*8h 9i9h 7i8i 9h8i G*9i 8i7h 6g6h"));
        cfg.targetMoves = 9;
        cfg.rngSeed = 42;
        cfg.verify = true;
        cfg.enableInfix = false;
        cfg.enableFbaMultihop = false;
        std::atomic_bool stop{false};
        TsumeSpliceRunner::Callbacks callbacks;
        QString candidate;
        callbacks.onPositionFound = [&](const TsumeSpliceRunner::FoundRecord& rec) {
            candidate = rec.candidate.sfen;
            return true;
        };
        TsumeSpliceRunner baseline(cfg);
        QVERIFY(baseline.run(stop, callbacks).found > 0);
        QVERIFY(!candidate.isEmpty());

        // 予想手順が同じ別の初形。後回しにした候補にも厳密検査を行う。
        cfg.excludeLines.append(QStringLiteral(
            "9/9/9/9/9/9/2S+S5/9/kgG6 b S2r2b2gs4n4l18p 1 moves L*9i 9h9i S*8h 9i9h 7i8i 9h8i G*9i 8i7h 6g6h"));
        TsumeSpliceRunner withSimilar(cfg);
        const auto stats = withSimilar.run(stop);
        QVERIFY(stats.deferredSimilar > 0);
        QVERIFY(stats.skippedSimilar > 0);

        cfg.excludeLines.clear();
        TsumeSpliceRunner withLive(cfg);
        callbacks.onPoll = [&]() { withLive.addExcludeLine(candidate); };
        QCOMPARE(withLive.run(stop, callbacks).found, 0);
    }

    void cliSpliceTsumeGeneratesAndVerifies()
    {
        // CLI 仕様表に splice-tsume および grow-tsume の donor_file があること
        const OperationSpec* spliceSpec = CliCommandSpecs::find(QStringLiteral("splice-tsume"));
        QVERIFY(spliceSpec != nullptr);
        const OperationSpec* growSpec = CliCommandSpecs::find(QStringLiteral("grow-tsume"));
        QVERIFY(growSpec != nullptr);
        bool hasDonorParam = false;
        for (const ParamSpec& p : growSpec->params) {
            if (p.name == QLatin1String("donor_file")) {
                hasDonorParam = true;
                break;
            }
        }
        QVERIFY(hasDonorParam);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString donorPath = dir.filePath(QStringLiteral("donors.txt"));
        const QString suffixPath = dir.filePath(QStringLiteral("suffixes.txt"));
        const QString outPath = dir.filePath(QStringLiteral("spliced_7ply.txt"));

        auto writeText = [](const QString& path, const QByteArray& content) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(content) == content.size();
        };
        QVERIFY(writeText(donorPath,
            "9/9/9/9/9/S1g6/S8/k1+L6/1gB6 b L2rb2g2s4n2l18p 1 moves L*9i 9h9i 9g8h 9i9h 9f8g 7f8g 8h8g 9h9i G*9h\n"));
        QVERIFY(writeText(suffixPath,
            "9/9/9/9/9/9/2S+S5/9/kgG6 b S2r2b2gs4n4l18p 1 moves S*8h 9i9h 7i8i 9h8i G*9i 8i7h 6g6h\n"));

        // 内蔵証明数探索による --verify 厳密証明モードで実際に異系統9手詰キメラを生成・厳密検証
        QProcess proc;
        proc.start(cliExecutablePath(), {
            QStringLiteral("splice-tsume"),
            QStringLiteral("--suffix-file"), suffixPath,
            QStringLiteral("--donor-file"), donorPath,
            QStringLiteral("--target-moves"), QStringLiteral("9"),
            QStringLiteral("--max-positions"), QStringLiteral("5"),
            QStringLiteral("--verify"),
            QStringLiteral("--rng-seed"), QStringLiteral("42"),
            QStringLiteral("--output-path"), outPath,
        });
        QVERIFY(proc.waitForStarted(10000));
        QVERIFY(proc.waitForFinished(30000));
        QCOMPARE(proc.exitCode(), 0);

        const QList<QByteArray> lines = proc.readAllStandardOutput().split('\n');
        bool sawStarted = false;
        bool sawFinished = false;
        int foundPositions = 0;
        for (const QByteArray& raw : lines) {
            const QByteArray trimmed = raw.trimmed();
            if (trimmed.isEmpty()) continue;
            const QJsonDocument doc = QJsonDocument::fromJson(trimmed);
            QVERIFY(doc.isObject());
            const QJsonObject obj = doc.object();
            const QString ev = obj.value(QStringLiteral("event")).toString();
            if (ev == QLatin1String("started")) sawStarted = true;
            else if (ev == QLatin1String("finished")) sawFinished = true;
            else if (ev == QLatin1String("position")) {
                ++foundPositions;
                QCOMPARE(obj.value(QStringLiteral("plies")).toInt(), 9);
                QVERIFY(obj.value(QStringLiteral("cross_lineage")).toBool());
                const QString sfen = obj.value(QStringLiteral("sfen")).toString();
                QStringList pv;
                for (const auto& mv : obj.value(QStringLiteral("pv")).toArray()) pv.append(mv.toString());
                QCOMPARE(pv.size(), 9);
                QVERIFY(TsumeCollection::validMateLine(sfen, pv));
            }
        }
        QVERIFY(sawStarted);
        QVERIFY(sawFinished);
        QVERIFY2(foundPositions >= 1, "Expected splice-tsume --verify to certify at least one 9-ply chimera");

        // 出力ファイルにも正しく追記されていること
        QFile outFile(outPath);
        QVERIFY(outFile.open(QIODevice::ReadOnly));
        const QString outText = QString::fromUtf8(outFile.readAll());
        QVERIFY(outText.contains(QLatin1String(" moves ")));
    }

    void zeroLossGrowthAndWellTemperedCvBeamBehavior()
    {
        // 1. zeroLossOnly オプションでは全逆算候補の攻方総駒数が元局面以下になること
        auto countAtk = [](const QString& sfen) {
            shogi::Position p;
            if (!TsumePositionOps::loadSingleKingProblem(sfen, p)) return -1;
            int cnt = 0;
            for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
                if (p.piece_at(sq) > 0) ++cnt;
            }
            for (int k = 1; k <= 7; ++k) {
                cnt += p.hand_count(shogi::Color::Black, static_cast<shogi::PieceType>(k));
            }
            return cnt;
        };

        const QString baseSfen = QStringLiteral("7k1/9/6L+S1/9/9/9/9/9/9 b 2r2b4g3s4n3l18p 1");
        const int baseAtk = countAtk(baseSfen);
        QCOMPARE(baseAtk, 2);

        TsumeRetrogradeOps::Limits limits;
        limits.maxAttackPieces = 10;
        limits.maxDefendPieces = 6;
        limits.maxTotalBoardPieces = 20;
        std::mt19937_64 rng(20261205);

        TsumeRetrogradeOps::PredecessorOptions zlOpts;
        zlOpts.zeroLossOnly = true;
        const auto zlCands = TsumeRetrogradeOps::generatePredecessors(baseSfen, limits, 16, rng, zlOpts);
        QVERIFY2(!zlCands.isEmpty(), "Expected zero-loss predecessors from a sparse 3-ply position");
        for (const auto& cand : zlCands) {
            const int atk = countAtk(cand.sfen);
            QVERIFY2(atk >= 0 && atk <= baseAtk,
                     qPrintable(QStringLiteral("Zero-loss candidate increased attack pieces: %1 > %2 (%3)")
                                    .arg(atk).arg(baseAtk).arg(cand.tag)));
        }

        // 2. preferZeroLoss=true のスコアが疎・低捨て駒を高捨て駒より強く優遇し、CV ビンが分離されること
        TsumeLineMetrics::Metrics sparse;
        sparse.plies = 21;
        sparse.attackPieces = 5;
        sparse.defendBoardPieces = 2;
        sparse.sacrifices = 2;
        sparse.zeroLossMoves = 9;
        sparse.sacrificeRatio = 2.0 / 11.0;
        sparse.pieceEfficiency = 21.0 / 5.0;
        sparse.initialKingFile = 7;

        TsumeLineMetrics::Metrics dense = sparse;
        dense.attackPieces = 12;
        dense.sacrifices = 7;
        dense.zeroLossMoves = 4;
        dense.sacrificeRatio = 7.0 / 11.0;
        dense.pieceEfficiency = 21.0 / 12.0;
        dense.initialKingFile = 1;

        QVERIFY(TsumeLineMetrics::collectiveVariableBin(sparse) != TsumeLineMetrics::collectiveVariableBin(dense));
        TsumeLineMetrics::ScoreOptions spScoreOpts;
        spScoreOpts.targetMoves = 31;
        spScoreOpts.firstMoveUnique = true;
        spScoreOpts.preferZeroLoss = true;
        QVERIFY(TsumeLineMetrics::scoreNode(sparse, spScoreOpts) > TsumeLineMetrics::scoreNode(dense, spScoreOpts) + 40.0);

        // 3. Well-Tempered CV メタダイナミクスが単調増加しつつ上限 45.0 を厳守し、チェックポイント保存/復元できること
        const MateAnswer solvedBase = solveWithShidare(baseSfen, 3);
        QCOMPARE(solvedBase.kind, MateAnswer::Kind::Mate);
        QCOMPARE(solvedBase.pv.size(), 3);
        const QString seedLine = baseSfen + QStringLiteral(" moves ") + solvedBase.pv.join(QLatin1Char(' '));
        const auto seedMetrics = TsumeLineMetrics::analyzeLine(baseSfen, solvedBase.pv);
        QVERIFY(seedMetrics.has_value());
        const int seedBin = TsumeLineMetrics::collectiveVariableBin(*seedMetrics);

        TsumeRetrogradeBeam beam;
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = 9;
        cfg.beamWidth = 8;
        cfg.branchFactor = 8;
        cfg.hasSeedLines = true;
        cfg.preferZeroLoss = true;
        cfg.enableWellTemperedCv = true;
        beam.reset(cfg);
        beam.seedRng(123);
        beam.addSeedLine(seedLine);
        QCOMPARE(beam.cvBiasFor(seedBin), 0.0);

        double prevBias = 0.0;
        for (int i = 0; i < 40; ++i) {
            beam.expandNextBatch();
            while (beam.hasEvalItems()) (void)beam.takeEvalItem();
            const double curBias = beam.cvBiasFor(seedBin);
            QVERIFY(curBias >= prevBias);
            QVERIFY2(curBias <= 45.0001, qPrintable(QStringLiteral("Well-tempered CV bias exceeded cap: %1").arg(curBias)));
            prevBias = curBias;
        }
        QVERIFY(prevBias > 20.0);
        QCOMPARE(beam.occupiedCvBins(), 1);

        QJsonObject cp;
        TsumeRetrogradeBeamSerializer::writeJson(beam, cp, 100, std::nullopt);
        QVERIFY(cp.contains(QStringLiteral("cv_bias")));

        TsumeRetrogradeBeam restored;
        restored.reset(cfg);
        TsumeRetrogradeBeamSerializer::readJson(restored, cp);
        QVERIFY(std::abs(restored.cvBiasFor(seedBin) - prevBias) < 1e-6);
    }

    void exonSplicerMirrorZeroLossAndIterativeCli()
    {
        // 1. 9筋側のドナーを鏡像登録し、1筋側へ鏡像反転した後半局面へ鏡像キメラ接合できること
        const QString donorLeft = QStringLiteral(
            "9/9/9/9/9/S1g6/S8/k1+L6/1gB6 b L2rb2g2s4n2l18p 1 moves L*9i 9h9i 9g8h 9i9h 9f8g 7f8g 8h8g 9h9i G*9h");
        const QString suffixRightMirrored = QStringLiteral(
            "9/9/9/9/9/9/5+SS2/9/6Ggk b S2r2b2gs4n4l18p 1 moves S*2h 1i1h 3i2i 1h2i G*1i 2i3h 4g4h");

        TsumeExonSplicer::ExonIndex idxNoMirror;
        QVERIFY(idxNoMirror.addDonorLine(donorLeft, 2, 4, false));
        TsumeExonSplicer::ExonIndex idxMirror;
        QVERIFY(idxMirror.addDonorLine(donorLeft, 2, 4, true));
        QVERIFY(idxMirror.exonCount() > idxNoMirror.exonCount());

        TsumeExonSplicer::Options opts;
        opts.targetMoves = 9;
        opts.maxCandidates = 8;
        opts.preferCrossLineage = true;
        opts.preferZeroLoss = true;
        opts.limits.maxAttackPieces = 20;
        opts.limits.maxDefendPieces = 14;
        opts.limits.maxTotalBoardPieces = 30;
        std::mt19937_64 rng(99);

        const auto noneWithoutMirror = idxNoMirror.spliceOntoLine(suffixRightMirrored, opts, rng);
        QVERIFY(noneWithoutMirror.isEmpty());
        const auto mirroredChimeras = idxMirror.spliceOntoLine(suffixRightMirrored, opts, rng);
        QVERIFY2(!mirroredChimeras.isEmpty(), "Expected mirrored donor exon to splice onto opposite-side suffix");
        QVERIFY(mirroredChimeras.first().mirroredDonor);
        QVERIFY(mirroredChimeras.first().crossLineage);

        // 2. CLI splice-tsume --iterations 2 --verify --prefer-zero-loss で反復ラウンドイベントと厳密解が出ること
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString donorPath = dir.filePath(QStringLiteral("donors.txt"));
        const QString suffixPath = dir.filePath(QStringLiteral("suffixes.txt"));
        auto writeText = [](const QString& path, const QByteArray& content) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(content) == content.size();
        };
        QVERIFY(writeText(donorPath, (donorLeft + QLatin1Char('\n')).toUtf8()));
        QVERIFY(writeText(suffixPath, (suffixRightMirrored + QLatin1Char('\n')).toUtf8()));

        QProcess proc;
        proc.start(cliExecutablePath(), {
            QStringLiteral("splice-tsume"),
            QStringLiteral("--suffix-file"), suffixPath,
            QStringLiteral("--donor-file"), donorPath,
            QStringLiteral("--min-target-moves"), QStringLiteral("9"),
            QStringLiteral("--max-target-moves"), QStringLiteral("15"),
            QStringLiteral("--iterations"), QStringLiteral("2"),
            QStringLiteral("--prefer-zero-loss"),
            QStringLiteral("--max-positions"), QStringLiteral("5"),
            QStringLiteral("--verify"),
            QStringLiteral("--rng-seed"), QStringLiteral("42"),
        });
        QVERIFY(proc.waitForStarted(10000));
        QVERIFY(proc.waitForFinished(30000));
        QCOMPARE(proc.exitCode(), 0);

        bool sawRoundFinished = false;
        bool sawMirroredCertified = false;
        for (const QByteArray& raw : proc.readAllStandardOutput().split('\n')) {
            const QByteArray trimmed = raw.trimmed();
            if (trimmed.isEmpty()) continue;
            const QJsonObject obj = QJsonDocument::fromJson(trimmed).object();
            const QString ev = obj.value(QStringLiteral("event")).toString();
            if (ev == QLatin1String("round_finished")) sawRoundFinished = true;
            if (ev == QLatin1String("position") && obj.value(QStringLiteral("mirrored_donor")).toBool()) {
                sawMirroredCertified = true;
                QVERIFY(obj.value(QStringLiteral("efficiency")).toDouble() > 0.0);
            }
        }
        QVERIFY(sawRoundFinished);
        QVERIFY(sawMirroredCertified);
    }

    void localSolverHybridCookCheckAbove63Plies()
    {
        // 63手超（plies=65）の指定でも TsumeLocalSolver::quickCookCheck がスキップされず、
        // 1手即詰のない局面でも内蔵 df-pn（4096手対応）で複数手余詰を検出できること
        const MateAnswer solved5 = solveWithShidare(kCook5, 5);
        QCOMPARE(solved5.kind, MateAnswer::Kind::Mate);
        QCOMPARE(solved5.pv.size(), 5);

        std::atomic_bool stop{false};
        TsumeLocalSolver solver;
        const QString cook = solver.quickCookCheck(kCook5, solved5.pv.first(), 65, 30, stop);
        QVERIFY2(!cook.isEmpty(), "Expected 65-ply quickCookCheck to detect cook via built-in df-pn");
        QVERIFY(cook != solved5.pv.first());
    }

    void immuneFilterSoundConfluenceAndEpitopeLibrary()
    {
        // 1. 自然免疫（detectSoundConfluence）：厳密証明済みの同梱11手詰50題で偽陽性 0% であること
        const QString dataPath = QFINDTESTDATA("../data/tsumeshogi/tsume_11ply_1000_20261001.txt");
        QVERIFY2(!dataPath.isEmpty(), "Missing bundled 11-ply collection");
        QFile file(dataPath);
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
        int checkedStrict = 0;
        while (!file.atEnd() && checkedStrict < 50) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
            const qsizetype mIdx = line.indexOf(QLatin1String(" moves "));
            if (mIdx < 0) continue;
            const QString sfen = line.left(mIdx).trimmed();
            const QStringList pv = line.mid(mIdx + 7).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            const auto conf = TsumeImmuneFilter::detectSoundConfluence(sfen, pv, true);
            QVERIFY2(conf.ply < 0, qPrintable(QStringLiteral("False positive confluence on strict 11-ply: %1").arg(sfen)));
            ++checkedStrict;
        }
        QCOMPARE(checkedStrict, 50);

        // 2. 1手成・不成合流余詰を k=0 で数学的に厳密検出できること（1c1b と 1c1b+ のみが合法王手で 1a1b 後に完全合流）
        const QString promoConfluenceSfen = QStringLiteral("7nk/6G1g/8L/8P/9/9/9/9/9 b P 1");
        const QStringList promoPv = {QStringLiteral("1c1b"), QStringLiteral("1a1b"), QStringLiteral("G*2b")};
        const auto promoConf = TsumeImmuneFilter::detectSoundConfluence(promoConfluenceSfen, promoPv, true, true);
        QCOMPARE(promoConf.ply, 0);
        QCOMPARE(promoConf.mainMove, QStringLiteral("1c1b"));
        QCOMPARE(promoConf.cookMove, QStringLiteral("1c1b+"));
        QVERIFY(!promoConf.isTwoPly);

        // 3. 最終手非限定（複数即詰）：最終手非限定不許可時は k=2 で検出、許可時は偽陽性なし
        const MateAnswer finalTwo = solveWithShidare(kFinalTwo3, 3);
        QCOMPARE(finalTwo.kind, MateAnswer::Kind::Mate);
        const auto finalConfAllowed = TsumeImmuneFilter::detectSoundConfluence(kFinalTwo3, finalTwo.pv, true, true);
        QCOMPARE(finalConfAllowed.ply, -1);
        const auto finalConfStrict = TsumeImmuneFilter::detectSoundConfluence(kFinalTwo3, finalTwo.pv, true, false);
        QCOMPARE(finalConfStrict.ply, 2);
        QVERIFY(!finalConfStrict.cookMove.isEmpty());
        QVERIFY(finalConfStrict.cookMove != finalConfStrict.mainMove);

        // 4. 獲得免疫（EpitopeLibrary）：学習・双方向一致・持駒単調支配・5x5局所性・シリアライズ往復・不正トークン拒否
        TsumeImmuneFilter::EpitopeLibrary lib;
        const QString token = lib.learnFromLine(promoConfluenceSfen, {}, QStringLiteral("1c1b"), QStringLiteral("1c1b+"));
        QVERIFY(!token.isEmpty());
        QCOMPARE(lib.size(), 1);
        // 同一エピトープの再学習は空を返し増えない
        QVERIFY(lib.learnFromLine(promoConfluenceSfen, {}, QStringLiteral("1c1b+"), QStringLiteral("1c1b")).isEmpty());
        QCOMPARE(lib.size(), 1);

        // PV の初手が 1c1b でも 1c1b+ でも一致（PV非依存の双方向照合）
        QVERIFY(lib.matchesLine(promoConfluenceSfen, promoPv));
        QVERIFY(lib.matchesLine(promoConfluenceSfen,
                                {QStringLiteral("1c1b+"), QStringLiteral("1a1b"), QStringLiteral("G*2b")}));
        // 攻方持駒を増やしても単調支配（総駒数保存→玉方持駒減少）で一致、減らすと不一致
        QVERIFY(lib.matchesLine(QStringLiteral("7nk/6G1g/8L/8P/9/9/9/9/9 b PS 1"), promoPv));
        QVERIFY(!lib.matchesLine(QStringLiteral("7nk/6G1g/8L/8P/9/9/9/9/9 b - 1"), promoPv));
        // 数学的健全性：盤面が1マスでも異なれば（枠外9i銀・9i角・2a香いずれも）偽陽性を起こさない
        QVERIFY(!lib.matchesLine(QStringLiteral("7nk/6G1g/8L/8P/9/9/9/9/S8 b P 1"), promoPv));
        QVERIFY(!lib.matchesLine(QStringLiteral("7nk/6G1g/8L/8P/9/9/9/9/B8 b P 1"), promoPv));
        QVERIFY(!lib.matchesLine(QStringLiteral("7lk/6G1g/8L/8P/9/9/9/9/9 b P 1"), promoPv));
        // 1手詰（最終手のみ）に対して allowFinalMoveAlternatives=true ならスキップ、false なら一致
        QVERIFY(!lib.matchesLine(promoConfluenceSfen, {QStringLiteral("1c1b")}, true));
        QVERIFY(lib.matchesLine(promoConfluenceSfen, {QStringLiteral("1c1b")}, false));

        // エクスポート→別インスタンスへの addSerialized 往復と不正トークン検証
        const QStringList exported = lib.exportSerialized();
        QCOMPARE(exported.size(), 1);
        TsumeImmuneFilter::EpitopeLibrary restored;
        QVERIFY(restored.addSerialized(exported.first()));
        QCOMPARE(restored.size(), 1);
        QVERIFY(restored.matchesLine(promoConfluenceSfen, promoPv));
        QVERIFY(!restored.addSerialized(QStringLiteral("bad_token")));
        QVERIFY(!restored.addSerialized(QStringLiteral("not_a_valid_board|00000000000000|1c1b|1c1b+")));
        QVERIFY(!restored.addSerialized(QStringLiteral("7nk/6G1g/8L/8P/9/9/9/9/9|ff000000000000|1c1b|1c1b+")));
        QVERIFY(!restored.addSerialized(QStringLiteral("7nk/6G1g/8L/8P/9/9/9/9/9|00000000000000|1c1b|1c1b")));
    }

    void retrogradePortfolioEconomicsAndCheckpoint()
    {
        TsumeRetrogradePortfolio pf;
        const auto featEdge = TsumeRetrogradePortfolio::SpatialFeature::make(1, 1, 14, 6, 0.5, 2.0);
        const auto featNearEdge = TsumeRetrogradePortfolio::SpatialFeature::make(1, 2, 13, 6, 0.45, 2.2);
        const auto featCenter = TsumeRetrogradePortfolio::SpatialFeature::make(5, 3, 6, 2, 0.1, 4.5);
        pf.registerLineageFeature(QStringLiteral("L_edge"), featEdge);
        pf.registerLineageFeature(QStringLiteral("L_near"), featNearEdge);
        pf.registerLineageFeature(QStringLiteral("L_center"), featCenter);

        TsumeRetrogradePortfolio::Query qEdge{
            QStringLiteral("L_edge"), featEdge, 21, 51, 1, 14, 6, 2.0, 20};
        TsumeRetrogradePortfolio::Query qNear{
            QStringLiteral("L_near"), featNearEdge, 21, 51, 1, 13, 6, 2.2, 20};
        TsumeRetrogradePortfolio::Query qCenter{
            QStringLiteral("L_center"), featCenter, 21, 51, 5, 6, 2, 4.5, 20};

        // 展開前でもリアルオプション（疎・高効率）＋空間補助（4-9筋）により中央玉が有利
        const double centerBefore = pf.scoreAdjustment(qCenter);
        const double edgeBefore = pf.scoreAdjustment(qEdge);
        QVERIFY2(centerBefore > edgeBefore + 15.0,
                 qPrintable(QStringLiteral("Expected center=%1 >> edge=%2").arg(centerBefore).arg(edgeBefore)));

        // 1筋・L_edge に展開が集中すると共分散ペナルティ＋ピグー混雑課金が効く
        for (int i = 0; i < 8; ++i) {
            pf.recordExpansion(QStringLiteral("L_edge"), 1);
        }
        const double edgeAfter = pf.scoreAdjustment(qEdge);
        const double nearAfter = pf.scoreAdjustment(qNear);
        const double centerAfter = pf.scoreAdjustment(qCenter);
        QVERIFY(edgeAfter < edgeBefore - 30.0);
        QVERIFY(nearAfter < centerAfter - 40.0);
        QCOMPARE(pf.totalExpansions(), 8);

        // JSON 往復で完全に復元されること（展開履歴＋空間特徴セントロイド両方）
        const QJsonObject saved = pf.toJson();
        TsumeRetrogradePortfolio restored;
        restored.loadJson(saved);
        QCOMPARE(restored.totalExpansions(), 8);
        QCOMPARE(restored.trackedLineages(), 1);
        QVERIFY(std::abs(restored.scoreAdjustment(qEdge) - edgeAfter) < 1e-9);
        QVERIFY(std::abs(restored.scoreAdjustment(qNear) - nearAfter) < 1e-9);
        QVERIFY(std::abs(restored.scoreAdjustment(qCenter) - centerAfter) < 1e-9);

        // TsumeRetrogradeBeam のチェックポイント保存・復元および旧チェックポイント後方互換
        const QString seedLine = QStringLiteral(
            "9/9/9/9/9/9/5+SS2/9/6Ggk b S2r2b2gs4n4l18p 1 moves S*2h 1i1h 3i2i 1h2i G*1i 2i3h 4g4h");
        TsumeRetrogradeBeam beam;
        TsumeRetrogradeBeam::Config cfg;
        cfg.targetMoves = 11;
        cfg.beamWidth = 8;
        cfg.branchFactor = 8;
        cfg.hasSeedLines = true;
        cfg.enablePortfolioEconomics = true;
        beam.reset(cfg);
        beam.seedRng(77);
        beam.addSeedLine(seedLine);
        for (int i = 0; i < 6; ++i) {
            beam.expandNextBatch();
            while (beam.hasEvalItems()) (void)beam.takeEvalItem();
        }
        QJsonObject cp;
        TsumeRetrogradeBeamSerializer::writeJson(beam, cp, 100, std::nullopt);
        QVERIFY(cp.contains(QStringLiteral("portfolio_state")));
        TsumeRetrogradeBeam restoredBeam;
        restoredBeam.reset(cfg);
        TsumeRetrogradeBeamSerializer::readJson(restoredBeam, cp);
        QCOMPARE(restoredBeam.frontierNodeCount(), beam.frontierNodeCount());

        // portfolio_state のない旧チェックポイントでも問題なく読み込めること
        QJsonObject legacyCp = cp;
        legacyCp.remove(QStringLiteral("portfolio_state"));
        TsumeRetrogradeBeam legacyBeam;
        legacyBeam.reset(cfg);
        TsumeRetrogradeBeamSerializer::readJson(legacyBeam, legacyCp);
        QCOMPARE(legacyBeam.frontierNodeCount(), beam.frontierNodeCount());
    }

    void exonSplicerInfixAndFbaTwoHop()
    {
        const QString dataPath = QFINDTESTDATA("../data/tsumeshogi/tsume_15ply_1000_20261127.txt");
        QVERIFY2(!dataPath.isEmpty(), "Missing bundled 15-ply collection");
        QFile file(dataPath);
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
        QStringList lines;
        while (!file.atEnd() && lines.size() < 400) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
            if (line.contains(QLatin1String(" moves "))) lines.append(line);
        }
        QCOMPARE(lines.size(), 400);

        TsumeExonSplicer::ExonIndex idx;
        for (const QString& l : lines) {
            idx.addDonorLine(l, 2, 10, true);
        }
        QVERIFY2(idx.intronCount() > 50, qPrintable(QStringLiteral("introns=%1").arg(idx.intronCount())));

        TsumeExonSplicer::Options opts;
        opts.targetMoves = 0;
        opts.minTargetMoves = 17;
        opts.maxTargetMoves = 35;
        opts.maxCandidates = 12;
        opts.limits.maxAttackPieces = 20;
        opts.limits.maxDefendPieces = 14;
        opts.limits.maxTotalBoardPieces = 32;
        std::mt19937_64 rng(2026);

        int infixCount = 0;
        int fbaCount = 0;
        for (int i = 0; i < 200 && (infixCount == 0 || fbaCount == 0); ++i) {
            if (infixCount == 0) {
                const auto inf = idx.spliceInfixOntoLine(lines.at(i), opts, rng);
                for (const auto& c : inf) {
                    QCOMPARE(c.spliceMode, QStringLiteral("infix"));
                    QVERIFY(c.infixCutPly >= 2 && c.infixCutPly % 2 == 0);
                    QCOMPARE(c.expectedPlies, c.suffixPlies + c.prefixPlies);
                    shogi::Position pos;
                    QVERIFY(TsumePositionOps::loadSingleKingProblem(c.sfen, pos));
                    for (int k = 0; k < c.expectedPrefix.size(); ++k) {
                        QVERIFY(pos.apply_usi_move(c.expectedPrefix.at(k).toStdString()));
                        if (k % 2 == 0) QVERIFY(pos.is_in_check(shogi::Color::White));
                    }
                    ++infixCount;
                }
            }
            if (fbaCount == 0) {
                const auto fba = idx.spliceFbaTwoHopOntoLine(lines.at(i), opts, rng);
                for (const auto& c : fba) {
                    QCOMPARE(c.spliceMode, QStringLiteral("fba_2hop"));
                    QCOMPARE(c.hops, 2);
                    QCOMPARE(c.expectedPrefix.size(), c.prefixPlies);
                    QCOMPARE(c.expectedPlies, c.suffixPlies + c.prefixPlies);
                    shogi::Position pos;
                    QVERIFY(TsumePositionOps::loadSingleKingProblem(c.sfen, pos));
                    for (int k = 0; k < c.expectedPrefix.size(); ++k) {
                        QVERIFY(pos.apply_usi_move(c.expectedPrefix.at(k).toStdString()));
                        if (k % 2 == 0) QVERIFY(pos.is_in_check(shogi::Color::White));
                    }
                    ++fbaCount;
                }
            }
        }
        QVERIFY2(infixCount > 0, "Expected at least one CFG Infix-Splice candidate");
        QVERIFY2(fbaCount > 0, "Expected at least one FBA 2-hop splice candidate");
    }

    void lineMetricsMdlLogicalDepthAndGen2Cli()
    {
        // 1. MDL / 論理的深度（LDI）は analyzeComplexity() で算出され、疎局面が過密局面より高 LDI であること
        const QString sparseSfen = QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b N 1");
        const QString denseSfen = QStringLiteral("7nk/7nn/8P/7PP/6PPP/9/9/9/9 b N 1");
        const QStringList pv1 = {QStringLiteral("N*2c")};
        const auto mSparse = TsumeLineMetrics::analyzeLine(sparseSfen, pv1);
        const auto mDense = TsumeLineMetrics::analyzeLine(denseSfen, pv1);
        QVERIFY(mSparse.has_value());
        QVERIFY(mDense.has_value());
        QCOMPARE(mSparse->initialKingFile, 1);
        QCOMPARE(mSparse->initialKingRank, 1);

        const auto cSparse = TsumeLineMetrics::analyzeComplexity(sparseSfen, pv1);
        const auto cDense = TsumeLineMetrics::analyzeComplexity(denseSfen, pv1);
        QVERIFY(cSparse.has_value());
        QVERIFY(cDense.has_value());
        QVERIFY(cSparse->positionMdlBits > 0.0);
        QVERIFY(cSparse->logicalDepthIndex > 0.0);
        QVERIFY(cDense->positionMdlBits > cSparse->positionMdlBits);
        QVERIFY(cSparse->logicalDepthIndex > cDense->logicalDepthIndex);

        // Exp 8 の知見に従い、MDL / 論理的深度は ComplexityMetrics へ分離済みであり
        // scoreNode() は型レベルで ComplexityMetrics を受け取れない（ホットパス Metrics から除外）
        static_assert(!std::is_convertible_v<TsumeLineMetrics::ComplexityMetrics, TsumeLineMetrics::Metrics>);
        TsumeLineMetrics::ScoreOptions sOpts;
        sOpts.targetMoves = 11;
        QCOMPARE(TsumeLineMetrics::scoreNode(*mSparse, sOpts), TsumeLineMetrics::scoreNode(*mSparse, sOpts));

        // 2. CLI splice-tsume で Gen-2 フラグおよび JSONL フィールドが出力されること
        const QString donorLeft = QStringLiteral(
            "9/9/9/9/9/S1g6/S8/k1+L6/1gB6 b L2rb2g2s4n2l18p 1 moves L*9i 9h9i 9g8h 9i9h 9f8g 7f8g 8h8g 9h9i G*9h");
        const QString suffixRight = QStringLiteral(
            "9/9/9/9/9/9/5+SS2/9/6Ggk b S2r2b2gs4n4l18p 1 moves S*2h 1i1h 3i2i 1h2i G*1i 2i3h 4g4h");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString donorPath = dir.filePath(QStringLiteral("d.txt"));
        const QString suffixPath = dir.filePath(QStringLiteral("s.txt"));
        auto writeFile = [](const QString& path, const QByteArray& body) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(body) == body.size();
        };
        QVERIFY(writeFile(donorPath, (donorLeft + QLatin1Char('\n')).toUtf8()));
        QVERIFY(writeFile(suffixPath, (suffixRight + QLatin1Char('\n')).toUtf8()));

        QProcess proc;
        proc.start(cliExecutablePath(), {
            QStringLiteral("splice-tsume"),
            QStringLiteral("--suffix-file"), suffixPath,
            QStringLiteral("--donor-file"), donorPath,
            QStringLiteral("--min-target-moves"), QStringLiteral("9"),
            QStringLiteral("--max-target-moves"), QStringLiteral("15"),
            QStringLiteral("--max-positions"), QStringLiteral("3"),
            QStringLiteral("--verify"),
            QStringLiteral("--rng-seed"), QStringLiteral("42"),
        });
        QVERIFY(proc.waitForStarted(10000));
        QVERIFY(proc.waitForFinished(30000));
        QCOMPARE(proc.exitCode(), 0);

        bool sawStarted = false;
        bool sawPosition = false;
        bool sawFinished = false;
        for (const QByteArray& raw : proc.readAllStandardOutput().split('\n')) {
            const QByteArray trimmed = raw.trimmed();
            if (trimmed.isEmpty()) continue;
            const QJsonObject obj = QJsonDocument::fromJson(trimmed).object();
            const QString ev = obj.value(QStringLiteral("event")).toString();
            if (ev == QLatin1String("started")) {
                sawStarted = true;
                QVERIFY(obj.contains(QStringLiteral("introns")));
                QCOMPARE(obj.value(QStringLiteral("enable_infix")).toBool(), true);
                QCOMPARE(obj.value(QStringLiteral("enable_fba_multihop")).toBool(), true);
                QCOMPARE(obj.value(QStringLiteral("immune_filter")).toBool(), true);
            } else if (ev == QLatin1String("position")) {
                sawPosition = true;
                const QString mode = obj.value(QStringLiteral("splice_mode")).toString();
                QVERIFY(mode == QLatin1String("prefix") || mode == QLatin1String("infix")
                        || mode == QLatin1String("fba_2hop"));
                QVERIFY(obj.value(QStringLiteral("hops")).toInt() >= 1);
                if (mode == QLatin1String("infix")) {
                    QVERIFY(obj.value(QStringLiteral("infix_cut_ply")).toInt() >= 2);
                }
                QVERIFY(obj.value(QStringLiteral("mdl_bits")).toDouble() > 0.0);
                QVERIFY(obj.value(QStringLiteral("logical_depth")).toDouble() > 0.0);
            } else if (ev == QLatin1String("finished")) {
                sawFinished = true;
                QVERIFY(obj.contains(QStringLiteral("skipped_immune")));
                QVERIFY(obj.contains(QStringLiteral("immune_epitopes")));
            }
        }
        QVERIFY(sawStarted);
        QVERIFY(sawPosition);
        QVERIFY(sawFinished);

        // 無効化フラグも正しく反映されること
        QProcess procOff;
        procOff.start(cliExecutablePath(), {
            QStringLiteral("splice-tsume"),
            QStringLiteral("--suffix-file"), suffixPath,
            QStringLiteral("--donor-file"), donorPath,
            QStringLiteral("--min-target-moves"), QStringLiteral("9"),
            QStringLiteral("--max-target-moves"), QStringLiteral("15"),
            QStringLiteral("--max-positions"), QStringLiteral("1"),
            QStringLiteral("--no-infix"),
            QStringLiteral("--no-fba-multihop"),
            QStringLiteral("--no-immune-filter"),
            QStringLiteral("--rng-seed"), QStringLiteral("42"),
        });
        QVERIFY(procOff.waitForStarted(10000));
        QVERIFY(procOff.waitForFinished(30000));
        QCOMPARE(procOff.exitCode(), 0);
        bool sawOffFlags = false;
        for (const QByteArray& raw : procOff.readAllStandardOutput().split('\n')) {
            const QJsonObject obj = QJsonDocument::fromJson(raw.trimmed()).object();
            if (obj.value(QStringLiteral("event")).toString() == QLatin1String("started")) {
                QCOMPARE(obj.value(QStringLiteral("enable_infix")).toBool(), false);
                QCOMPARE(obj.value(QStringLiteral("enable_fba_multihop")).toBool(), false);
                QCOMPARE(obj.value(QStringLiteral("immune_filter")).toBool(), false);
                sawOffFlags = true;
            }
        }
        QVERIFY(sawOffFlags);
    }

    void localStrictDriveCertifierBoundaries()
    {
        TsumeLocalSolver solver;
        std::atomic_bool stop{false};

        // 1. TooLong は TsumeMateCache を絶対不詰で汚染しないこと（3手詰を1手上限で探索 → TooLong → WrongLength）
        {
            TsumeMateCache sharedCache(1024);
            const auto policy = TsumeCertificationPipeline::Policy::localStrict(1, 0, 0, 1500, false, false);
            TsumeCertificationPipeline cert(kFinalTwo3, policy);
            cert.attachSharedCache(&sharedCache);
            solver.driveCertifier(cert, 1500, stop);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::Rejected);
            QCOMPARE(cert.rejectionReason(), TsumeCertificationPipeline::RejectionReason::WrongLength);
            QCOMPARE(sharedCache.size(), std::size_t{0});
        }

        // 2. 範囲ターゲット [3, 7] で 3 手詰が認定され resolvedTargetMoves() == 3 となること
        {
            const auto policy = TsumeCertificationPipeline::Policy::localStrict(0, 3, 7, 1500, true, false);
            TsumeCertificationPipeline cert(kFinalTwo3, policy);
            solver.driveCertifier(cert, 1500, stop);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::Certified);
            QCOMPARE(cert.resolvedTargetMoves(), 3);
            QVERIFY(cert.outcome().has_value());
            QCOMPARE(cert.outcome()->pv.size(), 3);
            QVERIFY(TsumeCollection::validMateLine(cert.outcome()->sfen, cert.outcome()->pv));
        }

        // 3. 1手詰の根局面で2通りの即詰（2c1b / 1c1b）がある場合、allowFinalMoveAlternatives=true でも Multiple 棄却すること
        {
            const QString rootTwoMates1 = QStringLiteral("7nk/9/7GG/9/9/9/9/9/9 b 2r2b2g4s3n4l18p 1");
            const auto policy = TsumeCertificationPipeline::Policy::localStrict(1, 0, 0, 1500, true, false);
            TsumeCertificationPipeline cert(rootTwoMates1, policy);
            solver.driveCertifier(cert, 1500, stop);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::Rejected);
            QCOMPARE(cert.rejectionReason(), TsumeCertificationPipeline::RejectionReason::Multiple);
            QVERIFY(cert.cookInfo().has_value());
            QCOMPARE(cert.cookInfo()->ply, 0);
        }

        // 4. TrimProbe で TooLong を受けた除去候補は必要駒としてスキップされ、キャッシュを汚染しないこと
        {
            TsumeMateCache sharedCache(1024);
            const auto policy = TsumeCertificationPipeline::Policy::localStrict(1, 0, 0, 1500, false, false);
            TsumeCertificationPipeline cert(kUnique1Decorated, policy);
            cert.attachSharedCache(&sharedCache);
            // CheckBase
            auto q = cert.nextQuery();
            QVERIFY(q.has_value());
            QCOMPARE(q->maxPlies, 1);
            cert.submit({MateAnswer::Kind::Mate, {QStringLiteral("N*2c")}}, 1);
            // VerifyBase を内蔵ドライバの手動回答で完走（全王手後の応答は即詰または不詰）
            while (!cert.isDone() && cert.stage() == TsumeCertificationPipeline::Stage::VerifyBase) {
                auto vq = cert.nextQuery();
                if (!vq) continue;
                cert.submit(solveWithShidare(vq->sfen, 5), 1);
            }
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::TrimProbe);
            const auto tq = cert.nextQuery();
            QVERIFY(tq.has_value());
            QCOMPARE(tq->maxPlies, 1);
            const QString trimSfen = tq->sfen;
            const std::size_t cacheBefore = sharedCache.size();
            cert.submit({MateAnswer::Kind::TooLong, {}}, 1);
            QCOMPARE(cert.stage(), TsumeCertificationPipeline::Stage::TrimProbe);
            QCOMPARE(sharedCache.size(), cacheBefore);
            QVERIFY(sharedCache.find(trimSfen.toStdString()) == nullptr);
        }
    }

    void spliceRunnerDirectUnverifiedAndVerified()
    {
        const QString donorLeft = QStringLiteral(
            "9/9/9/9/9/S1g6/S8/k1+L6/1gB6 b L2rb2g2s4n2l18p 1 moves L*9i 9h9i 9g8h 9i9h 9f8g 7f8g 8h8g 9h9i G*9h");
        const QString suffixRight = QStringLiteral(
            "9/9/9/9/9/9/5+SS2/9/6Ggk b S2r2b2gs4n4l18p 1 moves S*2h 1i1h 3i2i 1h2i G*1i 2i3h 4g4h");
        std::atomic_bool stop{false};

        // 1. 未検証モードの直接呼び出し
        {
            TsumeSpliceRunner::Config cfg;
            cfg.minTargetMoves = 9;
            cfg.maxTargetMoves = 15;
            cfg.maxPositions = 2;
            cfg.verify = false;
            cfg.rngSeed = 42;
            cfg.suffixLines = {suffixRight};
            cfg.donorLines = {donorLeft};

            TsumeSpliceRunner runner(cfg);
            bool startedCalled = false;
            QList<TsumeSpliceRunner::FoundRecord> found;
            TsumeSpliceRunner::Callbacks cb;
            cb.onStarted = [&](const TsumeSpliceRunner::IndexSummary& s) {
                startedCalled = true;
                QCOMPARE(s.suffixes, 1);
                QVERIFY(s.exons > 0);
            };
            cb.onPositionFound = [&](const TsumeSpliceRunner::FoundRecord& rec) {
                found.append(rec);
                return true;
            };
            const TsumeSpliceRunner::Stats st = runner.run(stop, cb);
            QVERIFY(startedCalled);
            QVERIFY(!st.abortedByCallback);
            QVERIFY(!found.isEmpty());
            QCOMPARE(st.found, found.size());
            QVERIFY(!found.first().verified);
        }

        // 2. 厳密検証モードの直接呼び出し（TsumeCertificationPipeline + TsumeLocalSolver::driveCertifier 経由）
        {
            TsumeSpliceRunner::Config cfg;
            cfg.minTargetMoves = 9;
            cfg.maxTargetMoves = 15;
            cfg.maxPositions = 2;
            cfg.verify = true;
            cfg.verifyTimeoutMs = 1500;
            cfg.allowFinalMoveAlternatives = false;
            cfg.requireNoSurplus = true;
            cfg.rngSeed = 42;
            cfg.suffixLines = {suffixRight};
            cfg.donorLines = {donorLeft};

            TsumeSpliceRunner runner(cfg);
            QList<TsumeSpliceRunner::FoundRecord> found;
            TsumeSpliceRunner::Callbacks cb;
            cb.onPositionFound = [&](const TsumeSpliceRunner::FoundRecord& rec) {
                found.append(rec);
                return true;
            };
            const TsumeSpliceRunner::Stats st = runner.run(stop, cb);
            QVERIFY(!st.abortedByCallback);
            QVERIFY(!found.isEmpty());
            QCOMPARE(st.found, found.size());
            for (const auto& rec : found) {
                QVERIFY(rec.verified);
                QVERIFY(rec.plies >= 9 && rec.plies <= 15);
                QVERIFY(rec.pv.size() == rec.plies);
                QVERIFY(TsumeCollection::validMateLine(rec.sfen, rec.pv));
            }
        }
    }

    void builtinRetrogradeGeneratorCertifiesWithoutExternalEngine()
    {
        TsumeRetrogradeGenerator::Settings s;
        s.enginePath.clear();
        s.engineName = QStringLiteral("内蔵詰み探索（df-pn）");
        s.targetMoves = 5;
        s.maxPositionsToFind = 1;
        s.beamWidth = 8;
        s.branchFactor = 16;
        s.maxAttackPieces = 8;
        s.maxDefendPieces = 5;
        s.stepTimeoutMs = 3000;
        s.verifyQueryTimeoutMs = 5000;
        s.verifyBudgetMs = 60000;
        s.allowFinalMoveAlternatives = false;
        s.requireNoSurplus = true;
        s.strictMinLength = true;
        s.rngSeed = 42;
        s.seedSfens = {
            QStringLiteral("5R3/3sk4/3p5/6L2/9/2+B6/9/9/9 b rb4g3s4n3l17p 1"),
            QStringLiteral("9/9/9/9/9/9/3r5/4+B3+R/1Sk1+l4 b b4g3s4n3l18p 1"),
        };

        TsumeRetrogradeGenerator gen;
        QSignalSpy foundSpy(&gen, &TsumeRetrogradeGenerator::positionFound);
        QSignalSpy finishedSpy(&gen, &TsumeRetrogradeGenerator::finished);
        QSignalSpy errorSpy(&gen, &TsumeRetrogradeGenerator::errorOccurred);
        QVERIFY(gen.start(s));
        if (gaveUpInSanitizerBuild(gen, finishedSpy, 30000)) {
            QCOMPARE(errorSpy.size(), 0);
            QSKIP(kSlowGrowthSkip);
        }
        QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.size() == 1, 30000);
        QCOMPARE(errorSpy.size(), 0);
        QCOMPARE(foundSpy.size(), 1);
        const QString foundSfen = foundSpy.at(0).at(0).toString();
        const QStringList foundPv = foundSpy.at(0).at(1).toStringList();
        QCOMPARE(foundPv.size(), 5);
        QVERIFY(TsumeCollection::validMateLine(foundSfen, foundPv));
    }

    void generatorRunnerSplicePrepareAndAsyncRun()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString seedPath = temp.filePath(QStringLiteral("seed.txt"));
        const QString donorPath = temp.filePath(QStringLiteral("donor.txt"));
        const QString noMovesPath = temp.filePath(QStringLiteral("nomoves.txt"));
        {
            QFile f(seedPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("9/9/9/9/9/9/5+SS2/9/6Ggk b S2r2b2gs4n4l18p 1 moves S*2h 1i1h 3i2i 1h2i G*1i 2i3h 4g4h\n");
        }
        {
            QFile f(donorPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("9/9/9/9/9/S1g6/S8/k1+L6/1gB6 b L2rb2g2s4n2l18p 1 moves L*9i 9h9i 9g8h 9i9h 9f8g 7f8g 8h8g 9h9i G*9h\n");
        }
        {
            QFile f(noMovesPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("7nk/7nn/9/9/9/9/9/9/9 b N 1\n");
        }

        // 必須ファイル未指定と手順なしファイルはエラーになる
        QString err;
        TsumeGeneratorRunner::SpliceInput invalid;
        QVERIFY(!TsumeGeneratorRunner::prepareSplice(invalid, &err).has_value());
        QVERIFY(!err.isEmpty());
        invalid.files.seed = noMovesPath;
        err.clear();
        QVERIFY(!TsumeGeneratorRunner::prepareSplice(invalid, &err).has_value());
        QVERIFY(!err.isEmpty());

        // 正常入力で非同期実行し、厳密証明済みの新作が得られること
        TsumeGeneratorRunner::SpliceInput input;
        input.files.seed = seedPath;
        input.files.donor = donorPath;
        input.config.targetMoves = 9;
        input.config.maxPositions = 1;
        input.config.iterations = 1;
        input.config.verifyTimeoutMs = 3000;
        input.config.allowFinalMoveAlternatives = false;
        input.config.requireNoSurplus = true;
        input.config.rngSeed = 42;
        const auto prepared = TsumeGeneratorRunner::prepareSplice(input, &err);
        QVERIFY2(prepared.has_value(), qPrintable(err));
        QCOMPARE(prepared->targetMoves, 9);
        QVERIFY(prepared->verify);

        TsumeGeneratorRunner runner;
        QSignalSpy foundSpy(&runner, &TsumeGeneratorRunner::positionFound);
        QSignalSpy finishedSpy(&runner, &TsumeGeneratorRunner::finished);
        QVERIFY(runner.startSplice(*prepared));
        QVERIFY(runner.isRunning());
        QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.size() == 1, 30000);
        QVERIFY(!runner.isRunning());
        QVERIFY(!foundSpy.isEmpty());
        const auto found = foundSpy.at(0).at(0).value<TsumeGenerationFound>();
        QCOMPARE(found.pv.size(), 9);
        QVERIFY(TsumeCollection::validMateLine(found.sfen, found.pv));
    }

    void generationInputRulesAreSharedByCli()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString noMovesPath = temp.filePath(QStringLiteral("nomoves.txt"));
        {
            QFile f(noMovesPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            // 局面だけの行と、手の数が偶数の行（詰将棋は攻方の手で終わる）
            f.write("7nk/7nn/9/9/9/9/9/9/9 b N 1\n7nk/7nn/9/9/9/9/9/9/9 b 2N 1 moves N*2c 1a2c\n");
        }
        const auto runCli = [](const QStringList& arguments) {
            QProcess proc;
            proc.start(cliExecutablePath(), arguments);
            if (!proc.waitForFinished(30000)) return QJsonObject{};
            return QJsonDocument::fromJson(proc.readAllStandardOutput().split('\n').value(0)).object();
        };
        // 画面（prepareRetrograde・prepareSplice）が断るファイルは、CLI も生成を始めずに断る
        for (const QStringList& arguments :
             {QStringList{QStringLiteral("grow-tsume"), QStringLiteral("--target-moves"), QStringLiteral("5"),
                          QStringLiteral("--donor-file"), noMovesPath},
              QStringList{QStringLiteral("splice-tsume"), QStringLiteral("--suffix-file"), noMovesPath}}) {
            const QJsonObject first = runCli(arguments);
            QCOMPARE(first.value(QStringLiteral("event")).toString(), QStringLiteral("error"));
            QCOMPARE(first.value(QStringLiteral("code")).toString(), QStringLiteral("parse_error"));
            QVERIFY(first.value(QStringLiteral("message")).toString().startsWith(arguments.at(arguments.size() - 2).mid(2).replace(QLatin1Char('-'), QLatin1Char('_'))));
        }

        // 読めない種は、再開でも黙って無視しない
        TsumeGeneratorRunner::RetrogradeInput missing;
        missing.settings.checkpointPath = temp.filePath(QStringLiteral("cp.json"));
        missing.settings.resumeFromCheckpoint = true;
        missing.files.seed = temp.filePath(QStringLiteral("missing.txt"));
        QString err;
        QVERIFY(!TsumeGeneratorRunner::prepareRetrograde(missing, &err).has_value());
        QVERIFY(!err.isEmpty());
    }

    void spliceConfigIsClampedToLimits()
    {
        using Limits = TsumeGeneratorLimits;
        TsumeSpliceRunner::Config config;
        config.targetMoves = 0;
        config.maxPositions = 0;
        config.verify = false;
        config.iterations = 5;
        TsumeSpliceRunner::Config out = config.normalized();
        QCOMPARE(out.targetMoves, 0);    // 範囲の手数ならどれでも
        QCOMPARE(out.maxPositions, 0);   // 無制限
        QCOMPARE(out.iterations, 1);     // 検証しないときは1段だけ

        config.targetMoves = 52;
        config.maxPositions = Limits::kMaxPositions + 1;
        config.verify = true;
        config.iterations = Limits::kMaxSpliceIterations + 1;
        config.verifyTimeoutMs = 0;
        config.maxPerSuffix = 0;
        config.limits.maxAttackPieces = 0;
        config.limits.maxDefendPieces = 99;
        out = config.normalized();
        QCOMPARE(out.targetMoves, 51);
        QCOMPARE(out.maxPositions, Limits::kMaxPositions);
        QCOMPARE(out.iterations, Limits::kMaxSpliceIterations);
        QCOMPARE(out.verifyTimeoutMs, Limits::kMinSpliceVerifyTimeoutMs);
        QCOMPARE(out.maxPerSuffix, Limits::kMinSpliceMaxPerSuffix);
        QCOMPARE(out.limits.maxAttackPieces, Limits::kMinAttackPieces);
        QCOMPARE(out.limits.maxDefendPieces, Limits::kMaxRetroDefendPieces);
    }

    void prepareRetrogradeLoadsDonorFileAndRejectsNoMovesDonor()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString donorPath = temp.filePath(QStringLiteral("donor.txt"));
        const QString noMovesPath = temp.filePath(QStringLiteral("nomoves.txt"));
        const QString cpPath = temp.filePath(QStringLiteral("cp.json"));
        {
            QFile f(donorPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("9/9/9/9/9/S1g6/S8/k1+L6/1gB6 b L2rb2g2s4n2l18p 1 moves L*9i 9h9i 9g8h 9i9h 9f8g 7f8g 8h8g 9h9i G*9h\n");
        }
        {
            QFile f(noMovesPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("7nk/7nn/9/9/9/9/9/9/9 b N 1\n");
        }

        // 手順なしドナーファイルは拒否される
        TsumeGeneratorRunner::RetrogradeInput bad;
        bad.settings.targetMoves = 15;
        bad.files.donor = noMovesPath;
        QString err;
        QVERIFY(!TsumeGeneratorRunner::prepareRetrograde(bad, &err).has_value());
        QVERIFY(!err.isEmpty());

        // 手順付きドナーファイルと preferZeroLoss が新規・再開ともに引き継がれる
        TsumeGeneratorRunner::RetrogradeInput ok;
        ok.settings.targetMoves = 15;
        ok.settings.preferZeroLoss = true;
        ok.settings.checkpointPath = cpPath;
        ok.settings.resumeFromCheckpoint = true;
        ok.files.donor = donorPath;
        err.clear();
        const auto prepared = TsumeGeneratorRunner::prepareRetrograde(ok, &err);
        QVERIFY2(prepared.has_value(), qPrintable(err));
        QCOMPARE(prepared->donorLines.size(), 1);
        QVERIFY(prepared->preferZeroLoss);
    }

    void retrogradeFrontierMaintainsDescendingSortAfterExpansion()
    {
        RetrogradeFrontier frontier;
        constexpr int kBeamWidth = 2;

        RetrogradeFrontier::Node nodeA;
        nodeA.sfen = QStringLiteral("A");
        nodeA.plies = 3;
        nodeA.baseScore = 100.0;
        nodeA.score = 100.0;
        nodeA.signature = QStringLiteral("SA");
        nodeA.lineage = QStringLiteral("LA");

        RetrogradeFrontier::Node nodeB;
        nodeB.sfen = QStringLiteral("B");
        nodeB.plies = 3;
        nodeB.baseScore = 80.0;
        nodeB.score = 80.0;
        nodeB.signature = QStringLiteral("SB");
        nodeB.lineage = QStringLiteral("LB");

        QVERIFY(frontier.insert(nodeA, kBeamWidth));
        QVERIFY(frontier.insert(nodeB, kBeamWidth));
        QCOMPARE(frontier.layers().at(3).at(0).sfen, QStringLiteral("A"));
        QCOMPARE(frontier.layers().at(3).at(1).sfen, QStringLiteral("B"));
        QVERIFY(!frontier.layerAccepts(3, 75.0, kBeamWidth));

        // 上位ノード A を展開してスコアが 70.0 に下がったら、即座に降順ソート不変条件が回復する
        const RetrogradeFrontier::Node updated = frontier.recordExpansion(
            RetrogradeFrontier::Selection{3, 0},
            [](int expansions) { return 30.0 * static_cast<double>(expansions); });
        QCOMPARE(updated.sfen, QStringLiteral("A"));
        QCOMPARE(updated.expansions, 1);
        QCOMPARE(updated.score, 70.0);

        const auto& layer = frontier.layers().at(3);
        QCOMPARE(layer.size(), 2);
        QCOMPARE(layer.at(0).sfen, QStringLiteral("B"));
        QCOMPARE(layer.at(0).score, 80.0);
        QCOMPARE(layer.at(1).sfen, QStringLiteral("A"));
        QCOMPARE(layer.at(1).score, 70.0);

        // 末尾が 70.0 になったため 75.0 の新候補は受け入れ可能で、A（70.0）と入れ替わる
        QVERIFY(frontier.layerAccepts(3, 75.0, kBeamWidth));
        RetrogradeFrontier::Node nodeC;
        nodeC.sfen = QStringLiteral("C");
        nodeC.plies = 3;
        nodeC.baseScore = 75.0;
        nodeC.score = 75.0;
        nodeC.signature = QStringLiteral("SC");
        nodeC.lineage = QStringLiteral("LC");
        QVERIFY(frontier.insert(nodeC, kBeamWidth));
        QCOMPARE(frontier.layers().at(3).at(0).sfen, QStringLiteral("B"));
        QCOMPARE(frontier.layers().at(3).at(1).sfen, QStringLiteral("C"));
    }

    void tsumeProblemLineAndGenerateEndingSeedsWorkWithoutReparse()
    {
        const QString raw = QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b N 1 moves N*2c");
        const std::optional<TsumeProblemLine> parsed = TsumeProblemLine::parse(raw, true);
        QVERIFY(parsed.has_value());
        QCOMPARE(parsed->plies(), 1);
        QVERIFY(parsed->hasOddMoves());
        QCOMPARE(parsed->attackPieces, TsumePositionOps::countAttackPieces(parsed->startPosition));
        QCOMPARE(parsed->toSfenMovesString(), raw);
        QVERIFY(!TsumeProblemLine::parse(QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b N 1"), true).has_value());
        QVERIFY(!TsumeProblemLine::parse(QStringLiteral("invalid sfen moves N*2c"), true).has_value());

        TsumeRetrogradeOps::Limits limits;
        limits.maxAttackPieces = 12;
        limits.maxDefendPieces = 8;
        std::mt19937_64 rng(999);
        const QList<TsumeRetrogradeOps::EndingSeed> seeds =
            TsumeRetrogradeOps::generateEndingSeeds(limits, 6, rng);
        QVERIFY2(seeds.size() >= 4, qPrintable(QStringLiteral("Only generated %1 ending seeds").arg(seeds.size())));
        for (const auto& seed : seeds) {
            QVERIFY(!seed.endingSfen.isEmpty());
            QVERIFY(!seed.onePlyCandidates.isEmpty());
            for (const auto& entry : seed.onePlyCandidates) {
                QVERIFY(TsumeCollection::validMateLine(entry.candidate.sfen, {entry.candidate.intendedFirstMove}));
                shogi::Position pos;
                QVERIFY(pos.set_sfen(entry.candidate.sfen.toStdString(), true));
                const bool actualUnique = TsumePositionOps::findImmediateMates(pos, 2).size() == 1;
                QCOMPARE(entry.uniqueImmediateMate, actualUnique);
            }
        }
    }

    void komoringRetrogradeIntegration()
    {
        const QString enginePath = qEnvironmentVariable("SHOGIBOARDQ_TEST_KOMORING");
        if (enginePath.isEmpty()) QSKIP("Set SHOGIBOARDQ_TEST_KOMORING for the optional real-engine test");

        TsumeRetrogradeGenerator::Settings s;
        s.enginePath = enginePath;
        s.engineName = QStringLiteral("KomoringHeights");
        s.targetMoves = 7;
        s.maxPositionsToFind = 1;
        s.beamWidth = 10;
        s.branchFactor = 20;
        s.maxAttackPieces = 10;
        s.maxDefendPieces = 6;
        s.stepTimeoutMs = 3000;
        s.verifyQueryTimeoutMs = 10000;
        s.verifyBudgetMs = 120000;
        s.allowFinalMoveAlternatives = false;
        s.requireNoSurplus = true;
        s.strictMinLength = true;
        s.rngSeed = 2026;

        TsumeRetrogradeGenerator gen;
        QSignalSpy foundSpy(&gen, &TsumeRetrogradeGenerator::positionFound);
        QSignalSpy finishedSpy(&gen, &TsumeRetrogradeGenerator::finished);
        QSignalSpy errorSpy(&gen, &TsumeRetrogradeGenerator::errorOccurred);
        QVERIFY(gen.start(s));
        QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.size() == 1, 180000);
        QCOMPARE(errorSpy.size(), 0);
        QCOMPARE(foundSpy.size(), 1);
        const QString foundSfen = foundSpy.at(0).at(0).toString();
        const QStringList foundPv = foundSpy.at(0).at(1).toStringList();
        QCOMPARE(foundPv.size(), 7);
        QVERIFY(TsumeCollection::validMateLine(foundSfen, foundPv));
        qInfo() << "KomoringHeights retrograde 7-ply:" << foundSfen << "moves" << foundPv.join(QLatin1Char(' '));
    }
};

QTEST_GUILESS_MAIN(TestTsumeshogiRetrograde)
#include "tst_tsumeshogi_retrograde.moc"
