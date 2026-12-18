/// @file tst_tsume_solution_search.cpp
/// @brief 詰将棋の開始局面の内蔵の判定: 証明数探索の最短の手数と手順（shogi::TsumeDfpnSearch）、
///        反復深化の探索との組み合わせ（TsumeSolutionSearch）、判定器・対局・正解手順の再生での長手数の問題

#include <QtTest>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <atomic>
#include <thread>

#include "tsume.h"
#include "tsumeanalysisservice.h"
#include "tsumecollection.h"
#include "tsumeevaluation.h"
#include "tsumeevaluationcache.h"
#include "tsumegamesession.h"
#include <tsume_dfpn.h>
#include <tsume_parallel_dfpn.h>
#include "tsumelinereplay.h"
#include "tsumesolutionsearch.h"

Q_DECLARE_METATYPE(TsumeEvaluation::Status)
Q_DECLARE_METATYPE(shogi::TsumeDfpnSearch::Status)
Q_DECLARE_METATYPE(TsumeProblem)

namespace {

using Proof = shogi::TsumeDfpnSearch;
using Status = TsumeEvaluation::Status;

/// 探索が終わるはずの局面に使う判定時間（負荷のかかった環境でも足りる長さ。普通は数十ミリ秒で終わる）
constexpr int kAmpleMs = 60000;
/// 長手数の問題の判定時間。結論はこれを使い切る前に出る
constexpr int kLongProblemMs = 20000;

/// １二歩は打ち歩詰めで指せない（詰まない）。香なら１二香で詰み
QString pawnDropSfen() { return QStringLiteral("7nk/7p1/7G1/9/9/9/9/9/9 b P 1"); }
QString lanceDropSfen() { return QStringLiteral("7nk/7p1/7G1/9/9/9/9/9/9 b L 1"); }

shogi::Position positionOf(const QString& sfen)
{
    shogi::Position position;
    if (!position.set_sfen(sfen.toStdString(), true)) qFatal("bad sfen: %s", qPrintable(sfen));
    return position;
}

/// 探索の手順を USI の指し手の列にする
QStringList usiLine(shogi::Position position, const std::vector<shogi::Move>& line)
{
    QStringList moves;
    for (const shogi::Move& move : line) {
        moves.append(QString::fromStdString(position.move_to_usi(move)));
        position.do_move(move);
    }
    return moves;
}

TsumeCollection::Result readCollection(const char* path)
{
    QFile file(QFINDTESTDATA(path));
    if (!file.open(QIODevice::ReadOnly)) qFatal("cannot read %s", path);
    return TsumeCollection::parse(QString::fromUtf8(file.readAll()));
}

} // namespace

class TestTsumeSolutionSearch : public QObject
{
    Q_OBJECT
    QList<TsumeProblem> m_short;      ///< 5手詰の5問（試験用。盤が空いていて、証明数探索には時間がかかる）
    QList<TsumeProblem> m_seven;      ///< 同梱の7手詰の問題集
    QList<TsumeProblem> m_long;       ///< 同梱の31手詰の問題集
    QList<TsumeProblem> m_over31;     ///< 33・41・51・59手詰（試験用。KomoringHeights で最短の手数を確かめた問題）

    /// 31手詰の第35問（初手 ３五と = 2f3e）
    const TsumeProblem& problem35() const { return m_long[34]; }

    TsumeEvaluation search(const QString& sfen, int timeLimitMs, bool requireLine, qint64* elapsed = nullptr)
    {
        TsumeSolutionSearch solution;
        QSignalSpy finished(&solution, &TsumeSolutionSearch::finished);
        QElapsedTimer timer;
        timer.start();
        solution.start(positionOf(sfen), timeLimitMs, requireLine);
        if (!solution.isRunning()) qFatal("the search did not start");
        if (!finished.wait(kAmpleMs)) qFatal("no result");
        if (elapsed) *elapsed = timer.elapsed();
        if (solution.isRunning() || finished.size() != 1) qFatal("the search did not stop");
        return qvariant_cast<TsumeEvaluation>(finished.first()[0]);
    }

    /// 検証済みの記録の無い長手数の問題（31手詰と、それより長い問題）
    void addLongProblemRows() const
    {
        QTest::addColumn<TsumeProblem>("problem");
        QTest::newRow("31 plies") << problem35();
        QTest::newRow("41 plies") << m_over31[1];
        QTest::newRow("59 plies") << m_over31[3];
    }

private slots:
    void initTestCase()
    {
        qRegisterMetaType<TsumeEvaluation>();
        m_short = readCollection("fixtures/tsume_positions_with_moves.sfen").problems;
        QCOMPARE(m_short.size(), 5);
        m_seven = readCollection("../data/tsumeshogi/tsume_7ply_1000_20261001.txt").problems;
        QCOMPARE(m_seven.size(), 1000);
        m_long = readCollection("../data/tsumeshogi/tsume_31ply_1000_20261127.txt").problems;
        QCOMPARE(m_long.size(), 1000);
        QCOMPARE(problem35().referenceMoves.value(0), QStringLiteral("2f3e"));
        m_over31 = readCollection("fixtures/tsume_long_positions.sfen").problems;
        QCOMPARE(m_over31.size(), 4);
        const QList<qsizetype> lengths{33, 41, 51, 59};
        for (qsizetype i = 0; i < lengths.size(); ++i) QCOMPARE(m_over31[i].referenceMoves.size(), lengths[i]);
    }

    // ---- 証明数探索 ----

    /// 長手数の問題の開始局面: 最短の手数（31手）と初手を確かめ、詰みまでの手順を返す。
    /// どの問題も、手数を限らない探索が最初に見つける詰みは31手より長い（第197問は45手）。
    /// 反復深化の探索は、こうした問題の多くを判定時間（5秒）に判定できない。
    void provesShortestMateOfLongProblems()
    {
        std::atomic_bool stop{false};
        for (int index : {34, 0, 13, 100, 196}) {
            const auto& problem = m_long[index];
            const shogi::Position root = positionOf(problem.sfen);
            const shogi::Color attacker = root.side_to_move();
            const QByteArray where = QStringLiteral("problem %1").arg(index + 1).toUtf8();
            Proof search;
            const auto result = search.solve_line(root, attacker, 31, kAmpleMs, stop);
            QVERIFY2(result.status == Proof::Status::Mate && result.exact, where.constData());
            QVERIFY2(result.plies == 31, where.constData());
            // 検証済みの問題集は、初手が1つだけ
            const QStringList line = usiLine(root, result.line);
            QVERIFY2(line.size() == 31 && line.first() == problem.referenceMoves.first(), where.constData());
            QVERIFY2(QString::fromStdString(root.move_to_usi(result.move)) == line.first(), where.constData());
            QVERIFY2(TsumeCollection::validMateLine(problem.sfen, line), where.constData());

            // 手順を求めなくても、手数を限らなくても、同じ手数
            const auto lengthOnly = search.solve(root, attacker, 31, kAmpleMs, stop);
            QVERIFY2(lengthOnly.status == Proof::Status::Mate && lengthOnly.exact && lengthOnly.plies == 31
                     && lengthOnly.line.empty(), where.constData());
            const auto unlimited = search.solve(root, attacker, Proof::kNoPlyLimit, kAmpleMs, stop);
            QVERIFY2(unlimited.status == Proof::Status::Mate && unlimited.exact && unlimited.plies == 31,
                     where.constData());
            // 2手短い手数では詰まない
            QVERIFY2(search.solve(root, attacker, 29, kAmpleMs, stop).status == Proof::Status::TooLong,
                     where.constData());
        }
    }

    /// 31手より長い問題（33・41・51・59手詰）も、手数を限らずに調べて、最短の手数・初手・詰みまでの手順を求める。
    /// 手数は KomoringHeights が確かめた手数と同じで、2手短い手数では詰まない
    void provesShortestMateBeyond31Plies()
    {
        std::atomic_bool stop{false};
        for (const auto& problem : std::as_const(m_over31)) {
            const int plies = static_cast<int>(problem.referenceMoves.size());
            const shogi::Position root = positionOf(problem.sfen);
            const shogi::Color attacker = root.side_to_move();
            const QByteArray where = QStringLiteral("%1 plies").arg(plies).toUtf8();
            Proof search;
            const auto result = search.solve_line(root, attacker, Proof::kNoPlyLimit, kAmpleMs, stop);
            QVERIFY2(result.status == Proof::Status::Mate && result.exact, where.constData());
            QVERIFY2(result.plies == plies, where.constData());
            const QStringList line = usiLine(root, result.line);
            QVERIFY2(line.size() == plies && line.first() == problem.referenceMoves.first(), where.constData());
            QVERIFY2(TsumeCollection::validMateLine(problem.sfen, line), where.constData());
            QVERIFY2(search.solve(root, attacker, plies - 2, kAmpleMs, stop).status == Proof::Status::TooLong,
                     where.constData());
        }
    }

    /// 局面ごとの結論（不詰）の表が一杯になっても打ち切らず、調べた局面の数の少ない結論から捨てて続ける。
    /// 表を最小（64番地。約44件で一杯）にしても、詰み（最短の手数と手順）・手数内に詰まない・何手かけても詰まないの
    /// 結論は、既定の大きさの表と同じになる（捨てた分を調べ直すので、調べる局面は増える）
    void continuesAfterVerdictTableIsFull_data()
    {
        QTest::addColumn<QString>("sfen");
        QTest::addColumn<int>("maxPlies");
        QTest::addColumn<Proof::Status>("status");
        QTest::addColumn<int>("plies");
        QTest::newRow("31 plies") << m_long[803].sfen << Proof::kNoPlyLimit << Proof::Status::Mate << 31;
        // 31手詰の第35問は、29手以内には詰まない
        QTest::newRow("not within 29") << problem35().sfen << 29 << Proof::Status::TooLong << 0;
        // 王手は続けられるが、同じ局面に戻るだけで詰まない
        QTest::newRow("perpetual check") << QStringLiteral("4k4/9/9/9/9/9/9/9/4R4 b - 1") << Proof::kNoPlyLimit
                                         << Proof::Status::NoMate << 0;
    }
    void continuesAfterVerdictTableIsFull()
    {
        QFETCH(QString, sfen);
        QFETCH(int, maxPlies);
        QFETCH(Proof::Status, status);
        QFETCH(int, plies);
        std::atomic_bool stop{false};
        const shogi::Position position = positionOf(sfen);
        const shogi::Color attacker = position.side_to_move();

        Proof ample;
        const auto expected = ample.solve_line(position, attacker, maxPlies, kAmpleMs, stop);
        QCOMPARE(expected.status, status);
        QCOMPARE(expected.discarded_verdicts, std::uint64_t{0});

        Proof::TableLimits limits;
        limits.verdict_slots = 64;
        Proof tight(limits);
        const auto result = tight.solve_line(position, attacker, maxPlies, kAmpleMs, stop);
        QVERIFY2(result.discarded_verdicts > 0, "the verdict table never became full");
        QCOMPARE(result.status, status);
        QCOMPARE(result.plies, plies);
        QCOMPARE(result.exact, expected.exact);
        if (status == Proof::Status::Mate) {
            QVERIFY(result.exact);
            QVERIFY(TsumeCollection::validMateLine(sfen, usiLine(position, result.line)));
        }
    }

    /// 玉方の合駒が多い問題。合駒は駒の種類だけ局面が増えるが、合駒を取った後の詰みの結論を、取った駒を使わない証明なら
    /// ほかの種類の合駒にも使う（証明駒）ので、調べる局面は少ない。31手詰の第804問は、使い回さないと約1300万局面
    /// （20秒）かかり、使い回すと約20万局面で済む。調べる局面の数は、時間に関係なく決まる
    void sharesProofsAcrossInterposedPieces()
    {
        std::atomic_bool stop{false};
        const auto& problem = m_long[803];
        const shogi::Position root = positionOf(problem.sfen);
        Proof search;
        const auto result = search.solve_line(root, root.side_to_move(), Proof::kNoPlyLimit, kAmpleMs, stop);
        QCOMPARE(result.status, Proof::Status::Mate);
        QVERIFY(result.exact);
        QCOMPARE(result.plies, 31);
        QVERIFY(TsumeCollection::validMateLine(problem.sfen, usiLine(root, result.line)));
        QVERIFY2(result.nodes < 1000000, qPrintable(QString::number(result.nodes)));
    }

    /// 実戦の局面（駒が多く、王手も応手も多い）の11手詰。「9手では詰まない」ことの確かめは、攻め方の最後の王手の後の
    /// 局面（詰んでいるかどうかだけで決まる）がほとんどを占める。その局面を1つずつ訪ねて結論を表に覚えていた間は、
    /// 結論の表が一杯になり、時間があっても判定できなかった（約147万局面で打ち切り）。その場で確かめれば約45万局面で済む
    void decidesRealGamePositionWithinTheTables()
    {
        std::atomic_bool stop{false};
        const QString sfen =
            QStringLiteral("l2K3+R1/6g1p/4G2p1/pN1+B4L/2P2+r1L1/1p2p4/PP2P1+pk1/8L/7S1 b B2G2S3N4Ps4p 175");
        const shogi::Position root = positionOf(sfen);
        Proof search;
        const auto result = search.solve_line(root, root.side_to_move(), Proof::kNoPlyLimit, kAmpleMs, stop);
        QCOMPARE(result.status, Proof::Status::Mate);
        QVERIFY(result.exact);
        QCOMPARE(result.plies, 11);
        QVERIFY(TsumeCollection::validMateLine(sfen, usiLine(root, result.line)));
        QVERIFY2(result.nodes < 1000000, qPrintable(QString::number(result.nodes)));
    }

    /// 反復深化の探索が判定できる問題では、手数が同じになる。同梱の7手詰の第161〜200問
    /// （第163問・第196問は、手数を限らない探索が最初に見つける詰みが17手・19手）
    void agreesWithIterativeSearch()
    {
        std::atomic_bool stop{false};
        for (int index = 160; index < 200; ++index) {
            const auto& problem = m_seven[index];
            const shogi::Position root = positionOf(problem.sfen);
            const shogi::Color attacker = root.side_to_move();
            const QByteArray where = QStringLiteral("problem %1").arg(index + 1).toUtf8();
            shogi::TsumeSearch iterativeSearch;
            const auto iterative = iterativeSearch.solve(root, attacker, 31, kAmpleMs, stop);
            QVERIFY2(iterative.status == shogi::TsumeStatus::Mate && iterative.plies == 7, where.constData());
            Proof search;
            const auto result = search.solve_line(root, attacker, 31, kAmpleMs, stop);
            QVERIFY2(result.status == Proof::Status::Mate && result.exact, where.constData());
            QVERIFY2(result.plies == iterative.plies, where.constData());
            QVERIFY2(TsumeCollection::validMateLine(problem.sfen, usiLine(root, result.line)), where.constData());
        }
    }

    void lineOfSmallPositions()
    {
        std::atomic_bool stop{false};
        Proof search;
        // 詰まない: 手順は無い
        const shogi::Position noMate = positionOf(pawnDropSfen());
        auto result = search.solve_line(noMate, noMate.side_to_move(), 31, kAmpleMs, stop);
        QCOMPARE(result.status, Proof::Status::NoMate);
        QVERIFY(result.line.empty() && !result.move.is_valid());
        // 1手詰
        const shogi::Position mateInOne = positionOf(lanceDropSfen());
        result = search.solve_line(mateInOne, mateInOne.side_to_move(), 31, kAmpleMs, stop);
        QCOMPARE(result.status, Proof::Status::Mate);
        QVERIFY(result.exact);
        QCOMPARE(usiLine(mateInOne, result.line), QStringList{QStringLiteral("L*1b")});
        // 手数の上限では詰まない: 手順は無い
        const shogi::Position root = positionOf(problem35().sfen);
        result = search.solve_line(root, root.side_to_move(), 29, kAmpleMs, stop);
        QCOMPARE(result.status, Proof::Status::TooLong);
        QVERIFY(result.line.empty());
        // 玉方の手番の局面（初手の後）: 応手から始まる30手の手順
        shogi::Position afterMove = root;
        QVERIFY(afterMove.apply_usi_move("2f3e"));
        result = search.solve_line(afterMove, root.side_to_move(), 30, kAmpleMs, stop);
        QCOMPARE(result.status, Proof::Status::Mate);
        QVERIFY(result.exact);
        const QStringList replies = usiLine(afterMove, result.line);
        QCOMPARE(replies.size(), 30);
        QCOMPARE(replies.first(), QStringLiteral("3d2c"));
        QVERIFY(TsumeCollection::validMateLine(problem35().sfen, QStringList{QStringLiteral("2f3e")} + replies));
    }

    /// 反証駒優越表（ProofTable::storeRefutation / findRefutation）の包含関係・手数上限・打ち歩詰め整合性
    void disproofDominanceRespectsHandAndUchifuzume()
    {
        // 1) 反証駒表の優越判定: hand <= disproofHand かつ remaining <= valid_up_to のみヒットする
        shogi::tsume_proof::ProofTable table;
        table.begin_search();
        shogi::tsume_proof::Hand dh;
        dh.set(0, 1); // 歩1
        dh.set(4, 2); // 金2
        const shogi::tsume_proof::Site baseSite{0x123456789ABCDEFULL, dh};
        QVERIFY(table.store_refutation(baseSite, dh, true, 7, 10));

        shogi::tsume_proof::Hand smaller = dh;
        smaller.set(4, 1);
        QVERIFY(table.find_refutation({baseSite.board, smaller}, 7) != nullptr);
        QVERIFY(table.find_refutation({baseSite.board, smaller}, 5) != nullptr);
        QVERIFY(table.find_refutation({baseSite.board, smaller}, 9) == nullptr);
        QVERIFY(table.find_refutation({baseSite.board, smaller}, shogi::tsume_proof::kUnlimited) == nullptr);

        shogi::tsume_proof::Hand larger = dh;
        larger.set(4, 3);
        QVERIFY(table.find_refutation({baseSite.board, larger}, 5) == nullptr);

        // 無条件不詰（limited == false）で上書きされると kUnlimited でもヒットする
        QVERIFY(table.store_refutation(baseSite, dh, false, shogi::tsume_proof::kUnlimited, 20));
        const shogi::tsume_proof::Refutation* always =
            table.find_refutation({baseSite.board, smaller}, shogi::tsume_proof::kUnlimited);
        QVERIFY(always != nullptr);
        QCOMPARE(always->valid_up_to, shogi::tsume_proof::kRefutedAlways);

        // 2) 打ち歩詰め局面で攻め方・玉方の持ち駒が変わっても不詰/詰みの結論が崩れない
        std::atomic_bool stop{false};
        Proof search;
        const shogi::Position uchifuzumeWithDefHand = positionOf(QStringLiteral("7nk/7p1/7G1/9/9/9/9/9/9 b P2s 1"));
        QCOMPARE(search.solve(uchifuzumeWithDefHand, shogi::Color::Black, Proof::kNoPlyLimit, kAmpleMs, stop).status,
                 Proof::Status::NoMate);
        const shogi::Position mateWithLance = positionOf(QStringLiteral("7nk/7p1/7G1/9/9/9/9/9/9 b PL2s 1"));
        const auto mateRes = search.solve_line(mateWithLance, shogi::Color::Black, Proof::kNoPlyLimit, kAmpleMs, stop);
        QCOMPARE(mateRes.status, Proof::Status::Mate);
        QVERIFY(mateRes.exact);
        QCOMPARE(mateRes.plies, 1);

        // 3) 7手詰の攻め方持ち駒を1枚減らした局面群（不詰・長手数化が混在）で反復深化探索と完全一致する
        shogi::TsumeSearch iterativeSearch;
        for (int index = 0; index < 30; ++index) {
            shogi::Position pos = positionOf(m_seven[index].sfen);
            const shogi::Color attacker = pos.side_to_move();
            bool removed = false;
            for (const shogi::PieceType pt : {shogi::PieceType::Rook, shogi::PieceType::Bishop, shogi::PieceType::Gold,
                                              shogi::PieceType::Silver, shogi::PieceType::Knight,
                                              shogi::PieceType::Lance, shogi::PieceType::Pawn}) {
                const int cnt = pos.hand_count(attacker, pt);
                if (cnt > 0) {
                    pos.set_hand_count(attacker, pt, cnt - 1);
                    removed = true;
                    break;
                }
            }
            if (!removed) continue;
            const auto iter = iterativeSearch.solve(pos, attacker, 11, kAmpleMs, stop);
            const auto dfpn = search.solve(pos, attacker, 11, kAmpleMs, stop);
            const QByteArray where = QStringLiteral("reduced 7-ply #%1").arg(index + 1).toUtf8();
            if (iter.status == shogi::TsumeStatus::Mate) {
                QVERIFY2(dfpn.status == Proof::Status::Mate && dfpn.exact && dfpn.plies == iter.plies,
                         where.constData());
            } else if (iter.status == shogi::TsumeStatus::NoMate) {
                QVERIFY2(dfpn.status == Proof::Status::NoMate || dfpn.status == Proof::Status::TooLong,
                         where.constData());
            }
        }
    }

    void stopAndTimeLimit()
    {
        // 31手詰の第276問: 最短の手数を確かめるのに数秒かかる（正解以外の初手 ３二-２二 が、30手近く王手が続いて詰まない）
        const shogi::Position hard = positionOf(m_long[275].sfen);
        const shogi::Color attacker = hard.side_to_move();
        std::atomic_bool running{false};
        Proof search;
        QElapsedTimer timer;
        timer.start();
        const auto result = search.solve_line(hard, attacker, 31, 100, running);
        // 詰みを見つけても、最短の手数を確かめられなければ exact にしない（手順も返さない）
        QVERIFY(result.status == Proof::Status::Unknown || (result.status == Proof::Status::Mate && !result.exact));
        QVERIFY(result.line.empty());
        QVERIFY(timer.elapsed() < 5000);
        std::atomic_bool stop{true};
        QCOMPARE(search.solve_line(hard, attacker, 31, kAmpleMs, stop).status, Proof::Status::Cancelled);
    }

    // ---- 反復深化の探索との組み合わせ ----

    void solutionSearch_data()
    {
        QTest::addColumn<QString>("sfen");
        QTest::addColumn<bool>("requireLine");
        QTest::addColumn<TsumeEvaluation::Status>("status");
        QTest::addColumn<int>("plies");
        // 短い問題は、反復深化の探索がすぐ結論を出す
        QTest::newRow("short problem") << m_short[0].sfen << false << Status::Mate << 5;
        QTest::newRow("short problem with line") << m_short[0].sfen << true << Status::Mate << 5;
        // 長手数の問題は、証明数探索の結論を使う
        QTest::newRow("long problem") << problem35().sfen << false << Status::Mate << 31;
        QTest::newRow("long problem with line") << problem35().sfen << true << Status::Mate << 31;
        // 手数の上限は無い（31手より長い問題も判定する）
        QTest::newRow("33 plies") << m_over31[0].sfen << false << Status::Mate << 33;
        QTest::newRow("51 plies with line") << m_over31[2].sfen << true << Status::Mate << 51;
        QTest::newRow("no mate") << pawnDropSfen() << false << Status::NoMate << 0;
        QTest::newRow("no mate with line") << pawnDropSfen() << true << Status::NoMate << 0;
        // 飛車1枚では詰まないが、王手は続く。反復深化の探索は、調べた手数（63手）までに詰まないことしか分からない
        // （結論にしない）。証明数探索が不詰と判定する
        QTest::newRow("perpetual check") << QStringLiteral("4k4/9/9/9/9/9/9/9/R8 b - 1") << false << Status::NoMate << 0;
    }
    void solutionSearch()
    {
        QFETCH(QString, sfen);
        QFETCH(bool, requireLine);
        QFETCH(TsumeEvaluation::Status, status);
        QFETCH(int, plies);
        qint64 elapsed = 0;
        const TsumeEvaluation result = search(sfen, kLongProblemMs, requireLine, &elapsed);
        QCOMPARE(result.status, status);
        QCOMPARE(result.plies, plies);
        if (requireLine && status == Status::Mate) {
            QCOMPARE(result.pv.size(), plies);
            QVERIFY(TsumeCollection::validMateLine(sfen, result.pv));
        } else {
            QVERIFY(result.pv.isEmpty());
        }
        QVERIFY2(elapsed < kLongProblemMs - 500, "the verdict should not wait for the time limit");
    }

    /// timeLimitMs == 0（時間無制限）で手順つき検索が失敗しないこと
    void solutionSearchUnlimitedTimeWithLine()
    {
        const QString sfen = m_short[0].sfen;
        const TsumeEvaluation result = search(sfen, 0, true);
        QCOMPARE(result.status, Status::Mate);
        QCOMPARE(result.plies, 5);
        QCOMPARE(result.pv.size(), 5);
        QVERIFY(TsumeCollection::validMateLine(sfen, result.pv));
    }

    /// どちらの探索も判定時間内に結論を出せなければ、判定できなかったと知らせる
    void hardProblemTimesOut()
    {
        // 31手詰の第276問は、最短の手数を確かめるのに数秒かかる
        QCOMPARE(search(m_long[275].sfen, 200, false).status, Status::Unknown);
        QCOMPARE(search(m_long[275].sfen, 200, true).status, Status::Unknown);
    }

    void cancelAndRestart()
    {
        const shogi::Position position = positionOf(problem35().sfen);
        TsumeSolutionSearch solution;
        QSignalSpy finished(&solution, &TsumeSolutionSearch::finished);
        solution.start(position, kLongProblemMs, true);
        solution.cancel();
        QVERIFY(!solution.isRunning());
        // 止めた探索は何も知らせない（証明数探索の結論が出た後の待ち時間を過ぎても）
        QTest::qWait(TsumeSolutionSearch::kExactSearchGraceMs + 300);
        QVERIFY(finished.isEmpty());
        // 始め直すと、前の探索を捨てて新しい結果だけを知らせる
        solution.start(position, kLongProblemMs, true);
        solution.start(position, kLongProblemMs, false);
        QVERIFY(finished.wait(kAmpleMs));
        QTest::qWait(TsumeSolutionSearch::kExactSearchGraceMs + 300);
        QCOMPARE(finished.size(), 1);
        const auto result = qvariant_cast<TsumeEvaluation>(finished.first()[0]);
        QCOMPARE(result.status, Status::Mate);
        QCOMPARE(result.plies, 31);
        QVERIFY(result.pv.isEmpty());
    }

    // ---- 判定器・対局・正解手順の再生 ----

    /// 検証済みの記録もキャッシュも無い長手数の問題を、内蔵の判定で判定できる（31手より長い問題も）。
    /// 以前は反復深化の探索だけで、多くの問題が判定時間に収まらず、31手より長い問題は判定しなかった
    void analyzerEvaluatesLongProblem_data() { addLongProblemRows(); }
    void analyzerEvaluatesLongProblem()
    {
        QFETCH(TsumeProblem, problem);
        const int plies = static_cast<int>(problem.referenceMoves.size());
        QTemporaryDir data;
        TsumeEvaluationCache cache(data.path());
        QVERIFY(cache.open());
        TsumeAnalysisService service;
        service.configure({}, &cache);
        QList<TsumeEvaluation> finished;
        const auto onFinished = [&finished](const TsumeEvaluation& r) { finished.append(r); };
        const QString sfen = problem.sfen;
        QElapsedTimer timer;
        timer.start();
        auto handle = service.submitHandled(sfen, kLongProblemMs, TsumeEvaluation::DetailLevel::LengthOnly,
                                            TsumeAnalysisService::Priority::Interactive, onFinished);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, kAmpleMs);
        auto result = finished.takeFirst();
        QCOMPARE(result.status, Status::Mate);
        QCOMPARE(result.plies, plies);
        QVERIFY(timer.elapsed() < kLongProblemMs - 500);
        // 手数はキャッシュに残る。手順を頼むと、手順つきで判定し直す
        const auto cached = cache.validatedCached(TsumeCollection::positionId(sfen), service.engineKey(), false);
        QVERIFY(cached && cached->status == Status::Mate && cached->plies == plies);
        handle = service.submitHandled(sfen, kLongProblemMs, TsumeEvaluation::DetailLevel::FullLine,
                                       TsumeAnalysisService::Priority::Interactive, onFinished);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, kAmpleMs);
        result = finished.takeFirst();
        QCOMPARE(result.status, Status::Mate);
        QCOMPARE(result.pv.size(), plies);
        QVERIFY(TsumeCollection::validMateLine(sfen, result.pv));
    }

    /// 検証済みの記録の無い長手数の問題で対局を始め、指し進められる
    void sessionStartsLongProblemWithoutRecord_data() { addLongProblemRows(); }
    void sessionStartsLongProblemWithoutRecord()
    {
        QFETCH(TsumeProblem, problem);
        const int plies = static_cast<int>(problem.referenceMoves.size());
        QTemporaryDir data;
        TsumeEvaluationCache cache(data.path());
        QVERIFY(cache.open());

        using State = TsumeGameSession::State;
        TsumeGameSession session;
        session.configureEngine({}, &cache);
        session.setTimeLimit(kLongProblemMs);
        QSignalSpy positions(&session, &TsumeGameSession::positionChanged);
        QVERIFY(session.start(problem.sfen));
        QTRY_VERIFY_WITH_TIMEOUT(session.state() != State::Thinking, kAmpleMs);
        QCOMPARE(session.state(), State::Ready);
        QCOMPARE(session.remainingPlies(), plies);
        // 手順は分かっていないので、応手は1手ごとの判定で決まる
        QVERIFY(session.play(problem.referenceMoves[0]));
        QTRY_VERIFY_WITH_TIMEOUT(session.state() != State::Thinking, kAmpleMs);
        QCOMPARE(session.state(), State::Ready);
        QCOMPARE(positions.last()[1].toString(), problem.referenceMoves[1]);
        QCOMPARE(session.remainingPlies(), plies - 2);
    }

    /// 検証済みの記録の無い長手数の問題の正解手順を、内蔵の判定で再生できる
    void replayShowsSolutionOfLongProblem_data() { addLongProblemRows(); }
    void replayShowsSolutionOfLongProblem()
    {
        QFETCH(TsumeProblem, problem);
        const int plies = static_cast<int>(problem.referenceMoves.size());
        const QString sfen = problem.sfen;
        TsumeLineReplay replay;
        replay.configure(sfen, {}, nullptr);
        replay.showSolution(plies, kLongProblemMs);
        QVERIFY(replay.loading());
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY2(replay.available(), qPrintable(replay.detail()));
        QCOMPARE(replay.totalPlies(), plies);
        QCOMPARE(replay.currentPly(), plies);
        QVERIFY(TsumeCollection::validMateLine(sfen, replay.moves()));
    }

    // ---- 優先度 1〜3: 単スレッド改善・主手順事前注入＆結論継承・常駐並列 df-pn ----

    /// 優先度 1: 無防備合駒ペナルティ＋Settle 前世代単調 pn プライアが、旧既定と全問完全一致すること
    void singleThreadEnhancementsMatchLegacyDefaults()
    {
        Proof modern;
        Proof legacy;
        Proof::SearchOptions legacyOpts;
        legacyOpts.use_settle_prev_pn_prior = false;
        legacyOpts.unguarded_drop_penalty = 0;
        legacy.set_search_options(legacyOpts);

        const QStringList sfens = {
            m_long[803].sfen,
            m_over31[0].sfen,
            m_over31[3].sfen,
            pawnDropSfen(),
            QStringLiteral("4k4/9/9/9/9/9/9/9/R8 b - 1"),
        };
        std::atomic_bool stop{false};
        for (const QString& sfen : sfens) {
            const shogi::Position pos = positionOf(sfen);
            const auto a = modern.solve(pos, pos.side_to_move(), Proof::kNoPlyLimit, kLongProblemMs, stop);
            const auto b = legacy.solve(pos, pos.side_to_move(), Proof::kNoPlyLimit, kLongProblemMs, stop);
            QCOMPARE(a.status, b.status);
            QCOMPARE(a.plies, b.plies);
            QCOMPARE(a.exact, b.exact);
        }
    }

    /// 優先度 2: 主手順 ProofTable 事前注入＋検査間結論継承が独立探索と余詰判定完全一致しノードを減らすこと
    void mainLineSeedingAndConclusionReuseExactness()
    {
        std::atomic_bool stop{false};
        const auto runCookScan = [&stop](const shogi::Position& startPos, const std::vector<shogi::Move>& pv,
                                         bool useSeedAndReuse, std::uint64_t& totalNodes) -> bool {
            totalNodes = 0;
            const shogi::Color atk = startPos.side_to_move();
            Proof solver;
            if (useSeedAndReuse) {
                Proof::SearchOptions opts = solver.search_options();
                opts.keep_conclusions_across_solves = true;
                solver.set_search_options(opts);
                solver.reset_conclusions();
                solver.seed_main_line_proofs(startPos, atk, pv);
            }
            shogi::Position cur = startPos;
            const int n = static_cast<int>(pv.size());
            for (int i = 0; i < n - 1; ++i) {
                if (i % 2 == 0) {
                    const auto checks = cur.generate_checking_moves();
                    for (const shogi::Move& mv : checks) {
                        const auto& mainMv = pv[static_cast<std::size_t>(i)];
                        if (mv.from == mainMv.from && mv.to == mainMv.to && mv.piece == mainMv.piece
                            && mv.promote == mainMv.promote && mv.drop == mainMv.drop) {
                            continue;
                        }
                        shogi::Position child = cur;
                        child.do_move(mv);
                        const auto res = solver.solve(child, atk, n - i - 1, 500, stop);
                        totalNodes += res.nodes;
                        if (res.status == Proof::Status::Mate) return true;
                    }
                }
                cur.do_move(pv[static_cast<std::size_t>(i)]);
            }
            return false;
        };

        // 1) 厳密 33 手詰（余詰なし）で全別王手判定一致 & ノード削減
        const shogi::Position strictPos = positionOf(m_over31[0].sfen);
        Proof lineFinder;
        const auto strictRes = lineFinder.solve_line(strictPos, strictPos.side_to_move(),
                                                    Proof::kNoPlyLimit, kLongProblemMs, stop);
        QCOMPARE(strictRes.status, Proof::Status::Mate);
        QVERIFY(strictRes.exact);
        QCOMPARE(static_cast<int>(strictRes.line.size()), 33);

        std::uint64_t baseNodes = 0;
        std::uint64_t reusedNodes = 0;
        QCOMPARE(runCookScan(strictPos, strictRes.line, false, baseNodes), false);
        QCOMPARE(runCookScan(strictPos, strictRes.line, true, reusedNodes), false);
        QVERIFY2(reusedNodes <= baseNodes,
                 qPrintable(QStringLiteral("expected reusedNodes (%1) <= baseNodes (%2)")
                                .arg(reusedNodes).arg(baseNodes)));

        // 2) 攻方持駒に金を加えた余詰あり局面でも独立探索と判定完全一致
        shogi::Position cookedPos = strictPos;
        const shogi::Color atk = cookedPos.side_to_move();
        const shogi::Color def = shogi::opposite(atk);
        if (cookedPos.hand_count(def, shogi::PieceType::Gold) > 0) {
            cookedPos.set_hand_count(atk, shogi::PieceType::Gold,
                                     cookedPos.hand_count(atk, shogi::PieceType::Gold) + 1);
            cookedPos.set_hand_count(def, shogi::PieceType::Gold,
                                     cookedPos.hand_count(def, shogi::PieceType::Gold) - 1);
            const auto cookedRes = lineFinder.solve_line(cookedPos, atk, Proof::kNoPlyLimit, kLongProblemMs, stop);
            QCOMPARE(cookedRes.status, Proof::Status::Mate);
            QVERIFY(cookedRes.exact);
            std::uint64_t cBase = 0;
            std::uint64_t cReused = 0;
            QCOMPARE(runCookScan(cookedPos, cookedRes.line, true, cReused),
                     runCookScan(cookedPos, cookedRes.line, false, cBase));
        }
    }

    /// 優先度 3: 常駐並列 df-pn（空間ピグー混雑課金＋獲得免疫結論共有＋ポートフォリオ）の正確性
    void parallelProofSearchMatchesSingleThread()
    {
        shogi::TsumeParallelDfpnSearch parallel(4);
        QVERIFY(parallel.thread_count() >= 2);
        std::atomic_bool stop{false};

        const struct Case {
            QString sfen;
            Proof::Status status;
            int plies;
            bool wantLine;
        } cases[] = {
            {m_long[803].sfen, Proof::Status::Mate, 31, true},
            {m_over31[3].sfen, Proof::Status::Mate, 59, true},
            {pawnDropSfen(), Proof::Status::NoMate, 0, false},
            {QStringLiteral("4k4/9/9/9/9/9/9/9/R8 b - 1"), Proof::Status::NoMate, 0, false},
        };

        for (const Case& c : cases) {
            const shogi::Position pos = positionOf(c.sfen);
            const auto res = c.wantLine
                ? parallel.solve_line(pos, pos.side_to_move(), Proof::kNoPlyLimit, kLongProblemMs, stop)
                : parallel.solve(pos, pos.side_to_move(), Proof::kNoPlyLimit, kLongProblemMs, stop);
            QCOMPARE(res.status, c.status);
            if (c.status == Proof::Status::Mate) {
                QVERIFY(res.exact);
                QCOMPARE(res.plies, c.plies);
                if (c.wantLine) {
                    QCOMPARE(static_cast<int>(res.line.size()), c.plies);
                    QVERIFY(TsumeCollection::validMateLine(c.sfen, usiLine(pos, res.line)));
                }
            }
        }
    }

    /// 優先度 3: 並列 df-pn の即時キャンセル応答と、同時競合時の単スレッドフォールバック安全性
    void parallelProofSearchCancelAndContention()
    {
        shogi::TsumeParallelDfpnSearch parallel(4);

        // 1) 難問実行中の stop へ即座に応答して Cancelled を返すこと
        const shogi::Position hardPos = positionOf(m_long[275].sfen);
        std::atomic_bool stop{false};
        QElapsedTimer timer;
        timer.start();
        std::thread canceller([&stop]() {
            QThread::msleep(60);
            stop.store(true, std::memory_order_relaxed);
        });
        const auto cancelled = parallel.solve(hardPos, hardPos.side_to_move(),
                                              Proof::kNoPlyLimit, kLongProblemMs, stop);
        canceller.join();
        QCOMPARE(cancelled.status, Proof::Status::Cancelled);
        QVERIFY2(timer.elapsed() < 1500, "parallel cancel took too long");

        // 2) 2スレッドから同時呼び出ししてもデッドロックせず両方正答を返すこと
        const shogi::Position posA = positionOf(m_long[803].sfen);
        const shogi::Position posB = positionOf(m_over31[0].sfen);
        std::atomic_bool noStop{false};
        Proof::Result resA;
        Proof::Result resB;
        std::thread tA([&]() {
            resA = parallel.solve(posA, posA.side_to_move(), Proof::kNoPlyLimit, kLongProblemMs, noStop);
        });
        std::thread tB([&]() {
            resB = parallel.solve(posB, posB.side_to_move(), Proof::kNoPlyLimit, kLongProblemMs, noStop);
        });
        tA.join();
        tB.join();
        QCOMPARE(resA.status, Proof::Status::Mate);
        QVERIFY(resA.exact);
        QCOMPARE(resA.plies, 31);
        QCOMPARE(resB.status, Proof::Status::Mate);
        QVERIFY(resB.exact);
        QCOMPARE(resB.plies, 33);
    }
};

QTEST_GUILESS_MAIN(TestTsumeSolutionSearch)
#include "tst_tsume_solution_search.moc"
