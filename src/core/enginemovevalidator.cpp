/// @file enginemovevalidator.cpp
/// @brief 合法手の判定の実装

#include "enginemovevalidator.h"

#include "fmvconverter.h"
#include "fmvlegalcore.h"
#include "shogiposition.h"

// ---- 局面の読み込み ----

EngineMoveValidator::Context EngineMoveValidator::load(const Position& position, Turn turn)
{
    Context ctx;
    ctx.turn = turn;
    ctx.synced = fmv::Converter::toEnginePosition(ctx.pos, position);
    return ctx;
}

EngineMoveValidator::Context EngineMoveValidator::load(const Position& position)
{
    return load(position, position.sideToMove());
}

// ---- 読み込んだ局面への問い合わせ ----

LegalMoveStatus EngineMoveValidator::legalStatus(Context& ctx, const UsiMove& move)
{
    if (!ctx.synced) {
        return LegalMoveStatus(false, false);
    }
    fmv::ConvertedMove cm;
    if (!fmv::Converter::toEngineMove(cm, ctx.turn, ctx.pos, move)) {
        return LegalMoveStatus(false, false);
    }
    if (cm.hasPromoteVariant) {
        return fmv::LegalCore::checkMoveVariants(ctx.pos, ctx.turn, cm.nonPromote);
    }
    return fmv::LegalCore::checkMove(ctx.pos, ctx.turn, cm.nonPromote);
}

LegalMoveStatus EngineMoveValidator::legalStatus(const Context& ctx, const UsiMove& move)
{
    if (!ctx.synced) {
        return LegalMoveStatus(false, false);
    }
    Context work = ctx;
    return legalStatus(work, move);
}

bool EngineMoveValidator::isLegal(Context& ctx, const UsiMove& move)
{
    const LegalMoveStatus status = legalStatus(ctx, move);
    return move.promote ? status.promotingMoveExists : status.nonPromotingMoveExists;
}

bool EngineMoveValidator::isLegal(const Context& ctx, const UsiMove& move)
{
    const LegalMoveStatus status = legalStatus(ctx, move);
    return move.promote ? status.promotingMoveExists : status.nonPromotingMoveExists;
}

int EngineMoveValidator::legalMoveCount(Context& ctx)
{
    if (!ctx.synced) {
        return 0;
    }
    return fmv::LegalCore::countLegalMoves(ctx.pos, ctx.turn);
}

int EngineMoveValidator::legalMoveCount(const Context& ctx)
{
    if (!ctx.synced) {
        return 0;
    }
    Context work = ctx;
    return legalMoveCount(work);
}

QList<UsiMove> EngineMoveValidator::legalMoves(Context& ctx)
{
    QList<UsiMove> out;
    if (!ctx.synced) {
        return out;
    }
    fmv::MoveList list;
    fmv::LegalCore::generateLegalMoves(ctx.pos, ctx.turn, list);
    out.reserve(list.size);
    for (int i = 0; i < list.size; ++i) {
        out.append(fmv::Converter::toUsiMove(list.moves[static_cast<std::size_t>(i)]));
    }
    return out;
}

QList<UsiMove> EngineMoveValidator::legalMoves(const Context& ctx)
{
    if (!ctx.synced) {
        return {};
    }
    Context work = ctx;
    return legalMoves(work);
}

QList<UsiMove> EngineMoveValidator::pseudoLegalMoves(const Context& ctx)
{
    QList<UsiMove> out;
    if (!ctx.synced) {
        return out;
    }
    const fmv::EnginePosition& pos = ctx.pos;
    const std::size_t ci = turnIndex(ctx.turn);

    fmv::MoveList pieceMoves;
    fmv::Bitboard81 myPieces = pos.colorOcc[ci];
    while (myPieces.any()) {
        const fmv::Square fromSq = myPieces.popFirst();
        const Piece piece = pos.board[fromSq];
        if (piece == Piece::None) {
            continue;
        }
        pieceMoves.clear();
        fmv::LegalCore::generatePiecePseudoMoves(pos, ctx.turn, fromSq, pieceKind(piece), pieceMoves);
        for (int i = 0; i < pieceMoves.size; ++i) {
            out.append(fmv::Converter::toUsiMove(pieceMoves.moves[static_cast<std::size_t>(i)]));
        }
    }

    for (int hand = 0; hand < kDropKindCount; ++hand) {
        if (pos.hand[ci][static_cast<std::size_t>(hand)] <= 0) {
            continue;
        }
        fmv::Move m;
        m.kind = fmv::MoveKind::Drop;
        m.piece = static_cast<PieceKind>(hand);
        for (int to = 0; to < fmv::kSquareNb; ++to) {
            m.to = static_cast<fmv::Square>(to);
            if (!pos.occupied.test(m.to)) {
                out.append(fmv::Converter::toUsiMove(m));
            }
        }
    }
    return out;
}

int EngineMoveValidator::checkCount(const Context& ctx)
{
    return checkCount(ctx, ctx.turn);
}

int EngineMoveValidator::checkCount(const Context& ctx, Turn side)
{
    if (!ctx.synced) {
        return 0;
    }
    return fmv::LegalCore::countChecksToKing(ctx.pos, side);
}

bool EngineMoveValidator::applyIfLegal(Context& ctx, Position& position, const UsiMove& move)
{
    if (!ctx.synced || ctx.turn != position.sideToMove()) {
        return false;
    }
    fmv::ConvertedMove cm;
    if (!fmv::Converter::toEngineMove(cm, ctx.turn, ctx.pos, move)) {
        return false;
    }
    if (move.promote && !cm.hasPromoteVariant) {
        return false;
    }
    const fmv::Move selected = move.promote ? cm.promote : cm.nonPromote;
    fmv::UndoState undo;
    if (!fmv::LegalCore::tryApplyLegalMove(ctx.pos, ctx.turn, selected, undo)) {
        return false;
    }
    if (!position.apply(move)) {
        fmv::LegalCore::undoAppliedMove(ctx.pos, ctx.turn, undo);
        return false;
    }
    ctx.turn = opponent(ctx.turn);
    return true;
}

// ---- 1回だけ問い合わせるときの省略形 ----

LegalMoveStatus EngineMoveValidator::legalStatus(const Position& position, Turn turn, const UsiMove& move)
{
    Context ctx = load(position, turn);
    return legalStatus(ctx, move);
}

QList<UsiMove> EngineMoveValidator::legalMoves(const Position& position, Turn turn)
{
    Context ctx = load(position, turn);
    return legalMoves(ctx);
}

QList<UsiMove> EngineMoveValidator::pseudoLegalMoves(const Position& position, Turn turn)
{
    return pseudoLegalMoves(load(position, turn));
}

bool EngineMoveValidator::isInCheck(const Position& position, Turn turn)
{
    return checkCount(load(position, turn)) > 0;
}

bool EngineMoveValidator::applyIfLegal(Position& position, const UsiMove& move)
{
    Context ctx = load(position);
    return applyIfLegal(ctx, position, move);
}

#ifdef SHOGIBOARDQ_TESTING
bool EngineMoveValidator::syncContext(SimulationContext& simulation, const Position& position, Turn turn)
{
    simulation.undoSize = 0;
    simulation.context = load(position, turn);
    return simulation.context.synced;
}

bool EngineMoveValidator::tryApplyMove(SimulationContext& simulation, const UsiMove& move)
{
    Context& ctx = simulation.context;
    if (!ctx.synced || simulation.undoSize >= SimulationContext::kUndoMax) {
        return false;
    }

    fmv::ConvertedMove cm;
    if (!fmv::Converter::toEngineMove(cm, ctx.turn, ctx.pos, move)) {
        return false;
    }
    if (move.promote && !cm.hasPromoteVariant) {
        return false;
    }

    fmv::UndoState undo;
    const fmv::Move selected = move.promote ? cm.promote : cm.nonPromote;
    if (!fmv::LegalCore::tryApplyLegalMove(ctx.pos, ctx.turn, selected, undo)) {
        return false;
    }

    simulation.undoStack[static_cast<std::size_t>(simulation.undoSize++)] = undo;
    ctx.turn = opponent(ctx.turn);
    return true;
}

bool EngineMoveValidator::undoLastMove(SimulationContext& simulation)
{
    Context& ctx = simulation.context;
    if (!ctx.synced || simulation.undoSize <= 0) {
        return false;
    }

    ctx.turn = opponent(ctx.turn);
    const fmv::UndoState undo = simulation.undoStack[static_cast<std::size_t>(--simulation.undoSize)];
    fmv::LegalCore::undoAppliedMove(ctx.pos, ctx.turn, undo);
    return true;
}
#endif
