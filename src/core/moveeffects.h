#ifndef MOVEEFFECTS_H
#define MOVEEFFECTS_H

/// @file moveeffects.h
/// @brief 指す前後で確かめられる変化。利きと合法な応手を区別する。

#include <QList>
#include <QStringList>
#include <optional>

#include "shogiposition.h"

struct MoveEffects {
    struct Target {
        BoardSquare square;
        Piece piece = Piece::None;
        bool defended = false;   ///< その側の別の駒の利きがある（ピンも含む）
    };

    UsiMove move;
    Piece moved = Piece::None;  ///< 成った場合は成った後
    Piece captured = Piece::None;
    bool check = false;
    bool mate = false;
    bool evasion = false;
    bool canTakeMovedPiece = false;
    QList<BoardSquare> gained;   ///< 味方の利きが増えたマス
    QList<BoardSquare> lost;
    QList<Target> attacks;       ///< 移動した駒が新たに狙う相手駒
    QList<Target> guards;        ///< 味方の利きが増えた味方駒
    QList<Target> exposed;       ///< 味方の利きを失い、相手から取れる駒
    QList<BoardSquare> fork;     ///< 同じ駒で二つ以上の目標を狙う形。駒得は保証しない
    bool kingRookFork = false;
    BoardSquare openedBishop; ///< 移動で斜めの道が開いた味方の角・馬
    QStringList rookDefense;     ///< 歩の交換から飛車を取れる具体例（着手後から）

    static std::optional<MoveEffects> analyze(const Position& before, const UsiMove& move);
};

#endif // MOVEEFFECTS_H
