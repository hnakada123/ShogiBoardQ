/// @file tsumeproblemline.cpp
/// @brief パース済み詰将棋局面＋PV の値型の実装

#include "tsumeproblemline.h"

#include "tsumelineio.h"
#include "tsumepositionops.h"

QString TsumeProblemLine::toSfenMovesString() const
{
    if (pv.isEmpty()) return sfen;
    return sfen + QStringLiteral(" moves ") + pv.join(QLatin1Char(' '));
}

std::optional<TsumeProblemLine> TsumeProblemLine::parse(const QString& rawLine, bool requireMoves)
{
    const auto parsed = TsumeLineIo::parseSfenMovesLine(rawLine);
    if (!parsed) return std::nullopt;
    if (requireMoves && (!parsed->hasMoves || parsed->pv.isEmpty())) return std::nullopt;
    return fromSfenAndPv(parsed->sfen, parsed->pv);
}

std::optional<TsumeProblemLine> TsumeProblemLine::fromSfenAndPv(const QString& sfen, const QStringList& pv)
{
    shogi::Position pos;
    if (!TsumePositionOps::loadSingleKingProblem(sfen, pos)) return std::nullopt;
    if (pos.side_to_move() != shogi::Color::Black || pos.is_in_check(shogi::Color::White)) return std::nullopt;
    return fromPositionAndPv(sfen, pos, pv);
}

TsumeProblemLine TsumeProblemLine::fromPositionAndPv(const QString& sfen, const shogi::Position& pos,
                                                     const QStringList& pv)
{
    TsumeProblemLine line;
    line.sfen = sfen;
    line.startPosition = pos;
    line.pv = pv;
    line.attackPieces = TsumePositionOps::countAttackPieces(pos);
    return line;
}
