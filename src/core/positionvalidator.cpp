/// @file positionvalidator.cpp
/// @brief 局面の検査の実装

#include "positionvalidator.h"

#include "enginemovevalidator.h"
#include "piecerules.h"

#include <array>

namespace PositionValidator {

namespace {

Problem inspectBoard(const Position& position, bool* blackKing, bool* whiteKing)
{
    std::array<int, kHandKindCount> totals{};
    std::array<int, 2> kings{};
    for (const Piece piece : position.squares()) {
        if (piece == Piece::None) continue;
        const PieceKind kind = pieceKind(demote(piece));
        ++totals[static_cast<size_t>(kind)];
        if (kind == PieceKind::King) ++kings[turnIndex(pieceSide(piece))];
    }
    if (blackKing) *blackKing = kings[0] > 0;
    if (whiteKing) *whiteKing = kings[1] > 0;

    for (const Turn side : {Turn::Black, Turn::White}) {
        for (const PieceKind kind : PieceRules::kHandOrder)
            totals[static_cast<size_t>(kind)] += position.handCount(makePiece(side, kind));
    }
    // 駒の種類ごとの枚数は1組の駒の枚数まで（成駒は成る前の駒として数える）
    for (size_t kind = 0; kind < totals.size(); ++kind)
        if (totals[kind] > PieceRules::kSetCounts[kind]) return Problem::PieceCountOver;
    if (kings[0] > 1 || kings[1] > 1) return Problem::DuplicatedKing;
    if (kings[0] == 0 && kings[1] == 0) return Problem::NoKing;
    return Problem::None;
}

} // namespace

Problem boardProblem(const Position& position)
{
    return inspectBoard(position, nullptr, nullptr);
}

Report check(const Position& position)
{
    Report report;
    report.problem = inspectBoard(position, &report.blackKing, &report.whiteKing);
    if (report.problem != Problem::None) return report;

    const Turn mover = position.sideToMove();
    EngineMoveValidator::Context context = EngineMoveValidator::load(position, mover);
    report.inCheck = EngineMoveValidator::checkCount(context, mover) > 0;
    report.opponentInCheck = EngineMoveValidator::checkCount(context, opponent(mover)) > 0;
    report.legalMoveCount = EngineMoveValidator::legalMoveCount(context);
    if (report.opponentInCheck) report.problem = Problem::OpponentInCheck;
    return report;
}

} // namespace PositionValidator
