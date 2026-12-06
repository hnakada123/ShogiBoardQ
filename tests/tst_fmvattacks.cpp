#include <QtTest>

#include <cstdlib>
#include <random>

#include "fmvattacks.h"

namespace {

using namespace fmv;

Piece pieceChar(int piece, Turn side)
{
    return makePiece(side, static_cast<PieceKind>(piece));
}

// 表・占有ビットボードを参照せず、座標と盤面走査だけで判定する。
bool referenceAttack(const EnginePosition& pos, Turn side, PieceKind piece, int from, int to)
{
    if (from == to) {
        return false;
    }
    const int df = to % 9 - from % 9;
    const int dr = to / 9 - from / 9;
    const int forward = side == Turn::Black ? -1 : 1;
    const bool diagonal = std::abs(df) == std::abs(dr);
    const bool orthogonal = df == 0 || dr == 0;
    bool sliding = false;
    switch (piece) {
    case PieceKind::Pawn:
        return df == 0 && dr == forward;
    case PieceKind::Knight:
        return std::abs(df) == 1 && dr == 2 * forward;
    case PieceKind::Silver:
        return (dr == forward && std::abs(df) <= 1)
               || (dr == -forward && std::abs(df) == 1);
    case PieceKind::Gold:
    case PieceKind::ProPawn:
    case PieceKind::ProLance:
    case PieceKind::ProKnight:
    case PieceKind::ProSilver:
        return (dr == forward && std::abs(df) <= 1)
               || (dr == 0 && std::abs(df) == 1)
               || (dr == -forward && df == 0);
    case PieceKind::King:
        return std::abs(df) <= 1 && std::abs(dr) <= 1;
    case PieceKind::Lance:
        sliding = df == 0 && dr * forward > 0;
        break;
    case PieceKind::Bishop:
        sliding = diagonal;
        break;
    case PieceKind::Rook:
        sliding = orthogonal;
        break;
    case PieceKind::Horse:
        if (std::abs(df) + std::abs(dr) == 1) {
            return true;
        }
        sliding = diagonal;
        break;
    case PieceKind::Dragon:
        if (std::abs(df) == 1 && std::abs(dr) == 1) {
            return true;
        }
        sliding = orthogonal;
        break;
    default:
        return false;
    }
    if (!sliding) {
        return false;
    }
    const int stepF = (df > 0) - (df < 0);
    const int stepR = (dr > 0) - (dr < 0);
    for (int f = from % 9 + stepF, r = from / 9 + stepR;
         f != to % 9 || r != to / 9; f += stepF, r += stepR) {
        if (pos.board[static_cast<std::size_t>(r * 9 + f)] != Piece::None) {
            return false;
        }
    }
    return true;
}

Bitboard81 referenceAttackers(const EnginePosition& pos, int to, Turn side)
{
    Bitboard81 result;
    for (int from = 0; from < kSquareNb; ++from) {
        const Piece c = pos.board[static_cast<std::size_t>(from)];
        for (int pi = 0; pi < kPieceKindCount; ++pi) {
            if (c == pieceChar(pi, side)) {
                if (referenceAttack(pos, side, static_cast<PieceKind>(pi), from, to)) {
                    result.set(static_cast<Square>(from));
                }
                break;
            }
        }
    }
    return result;
}

void addPieceRows(bool slidersOnly)
{
    QTest::addColumn<int>("piece");
    QTest::addColumn<int>("color");
    for (int ci = 0; ci < 2; ++ci) {
        for (int pi = 0; pi < kPieceKindCount; ++pi) {
            const auto pt = static_cast<PieceKind>(pi);
            if (slidersOnly && pt != PieceKind::Lance && pt != PieceKind::Bishop
                && pt != PieceKind::Rook && pt != PieceKind::Horse && pt != PieceKind::Dragon) {
                continue;
            }
            const QByteArray name = QByteArray::number(ci) + '-' + pieceSfen(makePiece(Turn::Black, pt)).toLatin1();
            QTest::newRow(name.constData()) << pi << ci;
        }
    }
}

} // namespace

class TestFmvAttacks : public QObject
{
    Q_OBJECT

private slots:
    void allSquarePairs_data() { addPieceRows(false); }
    void allSquarePairs()
    {
        QFETCH(int, piece);
        QFETCH(int, color);
        const auto side = static_cast<Turn>(color);
        const auto pt = static_cast<PieceKind>(piece);
        EnginePosition pos;
        for (int from = 0; from < kSquareNb; ++from) {
            pos.clear();
            pos.board[static_cast<std::size_t>(from)] = pieceChar(piece, side);
            pos.rebuildBitboards();
            for (int to = 0; to < kSquareNb; ++to) {
                const auto fromSq = static_cast<Square>(from);
                const auto toSq = static_cast<Square>(to);
                const bool expected = referenceAttack(pos, side, pt, from, to);
                const Bitboard81 expectedSources = expected ? Bitboard81::squareBit(fromSq) : Bitboard81{};
                QVERIFY2(pieceAttacksSquare(pos, side, pt, fromSq, toSq) == expected
                             && attackersTo(pos, toSq, side) == expectedSources
                             && isSquareAttacked(pos, toSq, side) == expected,
                         qPrintable(QStringLiteral("from=%1 to=%2").arg(from).arg(to)));
            }
        }
    }

    void singleBlocker_data() { addPieceRows(true); }
    void singleBlocker()
    {
        QFETCH(int, piece);
        QFETCH(int, color);
        const auto side = static_cast<Turn>(color);
        const auto pt = static_cast<PieceKind>(piece);
        EnginePosition pos;
        for (int from = 0; from < kSquareNb; ++from) {
            pos.clear();
            pos.board[static_cast<std::size_t>(from)] = pieceChar(piece, side);
            for (int to = 0; to < kSquareNb; ++to) {
                if (!referenceAttack(pos, side, pt, from, to)) {
                    continue;
                }
                for (int blocker = 0; blocker < kSquareNb; ++blocker) {
                    if (blocker == from) {
                        continue;
                    }
                    // 両端・経路外・lo/hi境界を含めて遮蔽を確認する。
                    pos.board[static_cast<std::size_t>(blocker)] = pieceChar(0, opponent(side));
                    pos.rebuildBitboards();
                    const auto fromSq = static_cast<Square>(from);
                    const auto toSq = static_cast<Square>(to);
                    const bool expected = referenceAttack(pos, side, pt, from, to);
                    const Bitboard81 expectedSources = expected ? Bitboard81::squareBit(fromSq) : Bitboard81{};
                    QVERIFY2(pieceAttacksSquare(pos, side, pt, fromSq, toSq) == expected
                                 && attackersTo(pos, toSq, side) == expectedSources
                                 && isSquareAttacked(pos, toSq, side) == expected,
                             qPrintable(QStringLiteral("from=%1 to=%2 blocker=%3")
                                            .arg(from).arg(to).arg(blocker)));
                    pos.board[static_cast<std::size_t>(blocker)] = Piece::None;
                }
            }
        }
    }

    void mixedPositions()
    {
        std::mt19937 random(20260915U);
        for (int sample = 0; sample < 128; ++sample) {
            EnginePosition pos;
            pos.clear();
            const unsigned density = 10U + static_cast<unsigned>(sample % 4) * 20U;
            for (Piece& c : pos.board) {
                if (random() % 100U < density) {
                    const auto side = static_cast<Turn>(random() % 2U);
                    c = pieceChar(static_cast<int>(random() % 14U), side);
                }
            }
            pos.rebuildBitboards();
            for (int ci = 0; ci < 2; ++ci) {
                const auto side = static_cast<Turn>(ci);
                for (int to = 0; to < kSquareNb; ++to) {
                    const auto sq = static_cast<Square>(to);
                    const Bitboard81 expected = referenceAttackers(pos, to, side);
                    QVERIFY2(attackersTo(pos, sq, side) == expected
                                 && isSquareAttacked(pos, sq, side) == expected.any(),
                             qPrintable(QStringLiteral("sample=%1 color=%2 to=%3")
                                            .arg(sample).arg(ci).arg(to)));
                }
            }
        }
    }

    void invalidInputs()
    {
        EnginePosition pos;
        pos.clear();
        for (const Square sq : {static_cast<Square>(kSquareNb), kInvalidSquare}) {
            QVERIFY(attackersTo(pos, sq, Turn::Black).none());
            QVERIFY(!isSquareAttacked(pos, sq, Turn::Black));
            QVERIFY(!pieceAttacksSquare(pos, Turn::Black, PieceKind::Rook, sq, 0));
            QVERIFY(!pieceAttacksSquare(pos, Turn::Black, PieceKind::Rook, 0, sq));
        }
        const auto invalidTurn = static_cast<Turn>(2);
        const auto invalidKind = static_cast<PieceKind>(kPieceKindCount);
        QVERIFY(attackersTo(pos, 0, invalidTurn).none());
        QVERIFY(!isSquareAttacked(pos, 0, invalidTurn));
        QVERIFY(!pieceAttacksSquare(pos, invalidTurn, PieceKind::Rook, 0, 1));
        QVERIFY(!pieceAttacksSquare(pos, Turn::Black, invalidKind, 0, 1));
    }
};

QTEST_GUILESS_MAIN(TestFmvAttacks)
#include "tst_fmvattacks.moc"
