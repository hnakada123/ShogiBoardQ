#ifndef BOARDOVERLAYS_H
#define BOARDOVERLAYS_H

/// @file boardoverlays.h
/// @brief 盤面のハイライト層・候補手矢印の純粋値型（描画コアと GUI ビューが共有）

#include <QColor>
#include <Qt>

#include "shogitypes.h"

/// 盤のハイライトの層。色と描く順は層で決まる（呼び出し側は色を渡さない）
enum class BoardHighlightLayer {
    LastMoveFrom,       ///< 直前の手の移動元
    LastMoveTo,         ///< 直前の手の移動先
    Selection,          ///< つまんでいる駒
    LegalDestinations,  ///< つまんでいる駒の合法な移動先
    Hint,               ///< ヒントの駒（詰将棋対局の「ヒント」。明るさを往復させて光らせる）
};

inline constexpr int kBoardHighlightLayerCount = 5;

/// 盤上に描く矢印（検討・対局の読み・定跡手）
struct BoardArrow {
    int fromFile = 0;                       ///< 移動元の筋（1-9）、駒打ちの場合は0
    int fromRank = 0;                       ///< 移動元の段（1-9）、駒打ちの場合は0
    int toFile = 0;                         ///< 移動先の筋（1-9）
    int toRank = 0;                         ///< 移動先の段（1-9）
    int priority = 0;                       ///< 優先順位（1が最善手、2以上で数字を表示）
    Piece dropPiece = Piece::None;          ///< 駒打ちの場合の打つ側の駒、通常の移動は None
    QColor color = QColor(255, 0, 0, 200);  ///< 半透明の赤
    Qt::PenStyle penStyle = Qt::SolidLine;

    bool operator==(const BoardArrow& other) const
    {
        return fromFile == other.fromFile && fromRank == other.fromRank
            && toFile == other.toFile && toRank == other.toRank && priority == other.priority
            && dropPiece == other.dropPiece && color == other.color && penStyle == other.penStyle;
    }
    bool operator!=(const BoardArrow& other) const { return !(*this == other); }
};

#endif // BOARDOVERLAYS_H
