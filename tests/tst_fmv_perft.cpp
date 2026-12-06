#include <QtTest>

#include "fmvconverter.h"
#include "fmvlegalcore.h"
#include "fmvposition.h"
#include "shogiboard.h"

static const QString kHirateSfen =
    QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");

class TestFmvPerft : public QObject
{
    Q_OBJECT

    std::int64_t perft(fmv::EnginePosition& pos, Turn side, int depth)
    {
        if (depth == 0) {
            return 1;
        }

        fmv::MoveList moves;
        moves.clear();
        fmv::LegalCore::generateLegalMoves(pos, side, moves);

        if (depth == 1) {
            return moves.size;
        }

        std::int64_t nodes = 0;
        const Turn next = opponent(side);
        for (int i = 0; i < moves.size; ++i) {
            fmv::UndoState undo;
            if (pos.doMove(moves.moves[static_cast<std::size_t>(i)], side, undo)) {
                nodes += perft(pos, next, depth - 1);
                pos.undoMove(undo, side);
            }
        }
        return nodes;
    }

private slots:
    void perft_hirate_depth1()
    {
        ShogiBoard board;
        board.setSfen(kHirateSfen);

        fmv::EnginePosition pos;
        fmv::Converter::toEnginePosition(pos, board.position());

        std::int64_t nodes = perft(pos, Turn::Black, 1);
        QCOMPARE(nodes, 30);
    }

    void perft_hirate_depth2()
    {
        ShogiBoard board;
        board.setSfen(kHirateSfen);

        fmv::EnginePosition pos;
        fmv::Converter::toEnginePosition(pos, board.position());

        std::int64_t nodes = perft(pos, Turn::Black, 2);
        QCOMPARE(nodes, 900);
    }

    void perft_hirate_depth3()
    {
        ShogiBoard board;
        board.setSfen(kHirateSfen);

        fmv::EnginePosition pos;
        fmv::Converter::toEnginePosition(pos, board.position());

        std::int64_t nodes = perft(pos, Turn::Black, 3);
        // Known value: 25470
        QCOMPARE(nodes, 25470);
    }
};

QTEST_MAIN(TestFmvPerft)
#include "tst_fmv_perft.moc"
