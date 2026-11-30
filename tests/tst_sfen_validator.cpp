/// @file tst_sfen_validator.cpp
/// @brief SfenValidator のユニットテスト

#include <QtTest>

#include "positionvalidator.h"
#include "shogiposition.h"

#include <limits>
#include "sfenutils.h"
#include "sfenvalidator.h"

class TestSfenValidator : public QObject
{
    Q_OBJECT

private slots:
    void acceptsStartposAndHirate()
    {
        const SfenValidation v = SfenValidator::validate(QStringLiteral("startpos"));
        QVERIFY2(v.valid, qPrintable(v.errors.join(QStringLiteral("; "))));
        QCOMPARE(v.normalizedSfen, SfenUtils::hirateSfen());
        QVERIFY(v.position && *v.position == Position::hirate());
        QCOMPARE(v.turn, QStringLiteral("b"));
        QCOMPARE(v.moveNumber, 1);
        QVERIFY(v.blackKing && v.whiteKing);
        QVERIFY(!v.inCheck);
        QCOMPARE(v.legalMoveCount, 30);
        QVERIFY(v.blackHand.isEmpty() && v.whiteHand.isEmpty());

        const SfenValidation p = SfenValidator::validate(QStringLiteral("position sfen ") + SfenUtils::hirateSfen());
        QVERIFY(p.valid);
    }

    void reportsHandsAndMissingMoveNumber()
    {
        // 飛角と歩を盤から外して持駒にした局面（手数フィールド省略）
        const SfenValidation v = SfenValidator::validate(
            QStringLiteral("lnsgkgsnl/9/9/9/9/9/9/9/LNSGKGSNL w RB9Prb9p"));
        QVERIFY2(v.valid, qPrintable(v.errors.join(QStringLiteral("; "))));
        QCOMPARE(v.turn, QStringLiteral("w"));
        QCOMPARE(v.blackHand.value(QStringLiteral("R")), 1);
        QCOMPARE(v.blackHand.value(QStringLiteral("B")), 1);
        QCOMPARE(v.blackHand.value(QStringLiteral("P")), 9);
        QCOMPARE(v.whiteHand.value(QStringLiteral("R")), 1);
        QCOMPARE(v.whiteHand.value(QStringLiteral("P")), 9);
        QVERIFY(v.normalizedSfen.endsWith(QStringLiteral(" 1")));
    }

    void acceptsKinglessAttackerTsumePosition()
    {
        // 玉方の玉だけの詰将棋局面（攻方玉なし）は有効
        const SfenValidation v = SfenValidator::validate(QStringLiteral("7nk/7nn/9/9/9/9/9/9/9 b N 1"));
        QVERIFY2(v.valid, qPrintable(v.errors.join(QStringLiteral("; "))));
        QVERIFY(!v.blackKing);
        QVERIFY(v.whiteKing);
        QVERIFY(v.legalMoveCount > 0);
    }

    void detectsCheck()
    {
        // 後手手番で 5一の玉に 5二金の王手
        const SfenValidation v = SfenValidator::validate(QStringLiteral("4k4/4G4/9/9/9/9/9/9/4K4 w - 1"));
        QVERIFY(v.valid);
        QVERIFY(v.inCheck);
        // 先手手番だと手番でない後手玉に王手が残る不正局面
        const SfenValidation bad = SfenValidator::validate(QStringLiteral("4k4/4G4/9/9/9/9/9/9/4K4 b - 1"));
        QVERIFY(!bad.valid);
        QVERIFY(bad.opponentInCheck);
        QVERIFY(!bad.normalizedSfen.isEmpty());
    }

    void rejectsMalformedInput()
    {
        QVERIFY(!SfenValidator::validate(QString()).valid);
        QVERIFY(!SfenValidator::validate(QStringLiteral("hello")).valid);
        QVERIFY(!SfenValidator::validate(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL x - 1")).valid);
        QVERIFY(!SfenValidator::validate(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 0")).valid);
        // 段の長さが 8 マスしかない
        QVERIFY(!SfenValidator::validate(QStringLiteral("lnsgkgsn/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1")).valid);
        // 玉が両方無い
        QVERIFY(!SfenValidator::validate(QStringLiteral("9/9/9/9/9/9/9/9/9 b - 1")).valid);
        // 歩が 19 枚
        QVERIFY(!SfenValidator::validate(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b P 1")).valid);
        // 行き所のない駒（1段目の先手の歩）
        QVERIFY(!SfenValidator::validate(QStringLiteral("P3k4/9/9/9/9/9/9/9/4K4 w - 1")).valid);
    }

    /// 局面の検査は core の PositionValidator が行う（盤と持ち駒・玉・手番でない側への王手。盤と持ち駒の問題を先に見る）
    void validatorReportsEachProblem()
    {
        using Problem = PositionValidator::Problem;
        const auto problemOf = [](const char* sfen) {
            return PositionValidator::check(*Position::fromSfen(QString::fromUtf8(sfen))).problem;
        };
        QCOMPARE(problemOf("4k4/9/9/9/9/9/9/9/4K4 b - 1"), Problem::None);
        QCOMPARE(problemOf("4k4/9/9/9/9/9/9/9/4K4 b 19P 1"), Problem::PieceCountOver);
        // 成駒は元の駒に数える（角3枚）
        QCOMPARE(problemOf("4k4/9/9/9/4+B4/9/9/9/4K4 b 2B 1"), Problem::PieceCountOver);
        // 持駒の玉は局面として読まない（監査 2026-11-07 F4）
        QVERIFY(!Position::fromSfen(u"4k4/9/9/9/9/9/9/9/4K4 b K 1"));
        QVERIFY(!Position::fromSfen(u"4k4/9/9/9/9/9/9/9/4K4 b k 1"));
        QVERIFY(!SfenValidator::validate(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b K 1")).valid);
        QCOMPARE(problemOf("4K4/9/9/9/9/9/9/9/4K4 b - 1"), Problem::DuplicatedKing);
        QCOMPARE(problemOf("9/9/9/9/9/9/9/9/9 b P 1"), Problem::NoKing);
        QCOMPARE(problemOf("4k4/4G4/9/9/9/9/9/9/4K4 b - 1"), Problem::OpponentInCheck);

        const PositionValidator::Report check = PositionValidator::check(*Position::fromSfen(u"4k4/4G4/9/9/9/9/9/9/4K4 w - 1"));
        QVERIFY(check.isValid());
        QVERIFY(check.inCheck);
        QCOMPARE(check.legalMoveCount, 1);  // 玉で金を取るだけ（5一の玉の逃げ場は金が利いている）
        const PositionValidator::Report broken = PositionValidator::check(*Position::fromSfen(u"4k4/4G4/9/9/9/9/9/9/4K4 b - 1"));
        QVERIFY(!broken.isValid());
        QVERIFY(broken.isWellFormed());
    }

    void appliesUsiMoves()
    {
        QString error;
        const QString after = SfenValidator::applyUsiMoves(QStringLiteral("startpos"),
                                                                    {QStringLiteral("7g7f"), QStringLiteral("3c3d")}, &error);
        QVERIFY2(!after.isEmpty(), qPrintable(error));
        QCOMPARE(after, QStringLiteral("lnsgkgsnl/1r5b1/pppppp1pp/6p2/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL b - 3"));

        const QString illegal = SfenValidator::applyUsiMoves(QStringLiteral("startpos"), {QStringLiteral("7g7e")}, &error);
        QVERIFY(illegal.isEmpty());
        QVERIFY(error.contains(QStringLiteral("7g7e")));
    }

    void boundsMoveNumberAndHands()
    {
        // 手数と持ち駒の枚数に上限を設け、指したり足したりしても桁あふれさせない（セキュリティ監査 S13）
        const QString board = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL");
        QVERIFY(Position::fromSfen(board + QStringLiteral(" b - 10000000")));
        QVERIFY(!Position::fromSfen(board + QStringLiteral(" b - 10000001")));
        QVERIFY(!Position::fromSfen(board + QStringLiteral(" b - 2147483647")));
        QVERIFY(Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b 99P 1")));
        QVERIFY(!Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b 99P1P 1")));
        QVERIFY(!Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b 99P99P 1")));

        Position position = *Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b 98P 1"));
        position.addToHand(Piece::BlackPawn, std::numeric_limits<int>::max());
        QCOMPARE(position.handCount(Piece::BlackPawn), Position::kMaxHandCount);
        QVERIFY(Position::fromSfen(position.toSfen()));   // 書いた SFEN は読み直せる
        position.setMoveNumber(std::numeric_limits<int>::max());
        QCOMPARE(position.moveNumber(), Position::kMaxMoveNumber);
    }

    void handCountsAreAsciiDigitsNotStartingWithZero()
    {
        // 詰将棋の判定器（Hayanagi）と同じ規則。問題一覧が読めて対局が読めない局面を作らない（監査 2026-11-30 T9）
        QVERIFY(Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/9 b 2P 1")));
        QVERIFY(Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/9 b 10P 1")));
        QVERIFY(!Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/9 b 0P 1")));
        QVERIFY(!Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/9 b 01P 1")));
        QVERIFY(!Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/9 b ２P 1")));
        QVERIFY(!Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/9 b ٢P 1")));
    }
};

QTEST_GUILESS_MAIN(TestSfenValidator)
#include "tst_sfen_validator.moc"
