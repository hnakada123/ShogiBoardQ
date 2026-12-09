/// @file josekibooksource.cpp
/// @brief 定跡の読み取り専用／オンザフライ参照インターフェースの実装

#include "josekibooksource.h"

JosekiPositionLookup JosekiBookSource::lookupPosition(const QString &sfen) const
{
    JosekiPositionLookup result;
    result.moves = movesAt(sfen);
    if (result.moves.isEmpty() && !contains(sfen)) return result;
    result.found = true;
    result.registeredSfen = registeredSfen(sfen);
    result.registeredPlies = registeredPlies(sfen);
    return result;
}

bool JosekiBookSource::hasMove(const QString &sfen, const QString &usiMove) const
{
    if (usiMove.isEmpty()) return false;
    return hasMoveIn(movesAt(sfen), usiMove);
}

QString JosekiBookSource::leadingMove(const QString &sfen) const
{
    return leadingMoveFrom(movesAt(sfen));
}

QString JosekiBookSource::leadingMoveFrom(const QList<JosekiMove> &moves)
{
    const JosekiMove *best = nullptr;
    for (const JosekiMove &move : moves) {
        if (!best || move.frequency > best->frequency
            || (move.frequency == best->frequency && move.value > best->value)) {
            best = &move;
        }
    }
    return best ? best->move : QString();
}

bool JosekiBookSource::hasMoveIn(const QList<JosekiMove> &moves, const QString &usiMove)
{
    for (const JosekiMove &move : moves) {
        if (move.move == usiMove) return true;
    }
    return false;
}
