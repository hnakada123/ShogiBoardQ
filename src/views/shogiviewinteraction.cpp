/// @file shogiviewinteraction.cpp
/// @brief 将棋盤面のドラッグ操作の状態と持ち上げた駒の描画を担うクラスの実装

#include "shogiviewinteraction.h"
#include "piecepainter.h"
#include "shogiboard.h"

#include <QPainter>

ShogiViewInteraction::ShogiViewInteraction() {}

// ─────────────────────────── ドラッグ操作 ───────────────────────────

// ドラッグ操作の開始処理。
// 役割：
//  - つまみ上げ元（from）の位置からドラッグ対象の駒を取得し、ドラッグ用の一時状態をセット
//  - 駒台・駒箱からのドラッグでは在庫（枚数）が 1 以上あることを確認してから開始
//  - 駒台表示更新のため、一時カウント（m_tempPieceStandCounts）を作成し、つまみ上げた分を減算
void ShogiViewInteraction::startDrag(const BoardLocation& from, ShogiBoard* board,
                                      const QPoint& cursorWidgetPos, Turn pieceBoxSide)
{
    if (!board || !from.isValid()) return;

    if (from.isOffBoard() && !board->isPieceAvailable(from)) return;

    m_dragging  = true;
    m_dragFrom  = from;
    m_dragPiece = board->pieceAt(from);
    if (from.isPieceBox() && pieceBoxSide == Turn::White)
        m_dragPiece = toWhite(m_dragPiece);
    m_dragPos   = cursorWidgetPos;

    // 画面上はドラッグで 1 枚減った見え方にするため、つまみ上げた分をデクリメント。
    m_tempPieceStandCounts.clear();
    for (const Turn side : {Turn::Black, Turn::White}) {
        for (int kind = 0; kind < kHandKindCount; ++kind) {
            const Piece piece = makePiece(side, static_cast<PieceKind>(kind));
            m_tempPieceStandCounts.insert(piece, board->pieceStandCount(piece));
        }
    }
    if (from.isStand()) {
        m_tempPieceStandCounts[m_dragPiece]--;
    }
}

void ShogiViewInteraction::endDrag()
{
    m_dragging = false;
    m_dragFrom = BoardLocation::none();
    m_tempPieceStandCounts.clear();
}

void ShogiViewInteraction::setBoxDragSide(Turn side)
{
    if (m_dragging && m_dragFrom.isPieceBox())
        m_dragPiece = side == Turn::Black ? toBlack(m_dragPiece) : toWhite(m_dragPiece);
}

void ShogiViewInteraction::drawDraggingPiece(QPainter& painter, QSize field,
                                              const QIcon& icon, const BoardVisuals& visuals) const
{
    if (!m_dragging || m_dragPiece == Piece::None || icon.isNull()) return;
    PiecePainter::draw(painter, icon, draggingCellRect(field), visuals);
}

QRect ShogiViewInteraction::draggingPieceRect(QSize field, const BoardVisuals& visuals) const
{
    if (!m_dragging || m_dragPiece == Piece::None) return {};
    return PiecePainter::paintedRect(draggingCellRect(field), visuals)
        .toAlignedRect().adjusted(-1, -1, 1, 1);
}

QRect ShogiViewInteraction::draggingCellRect(QSize field) const
{
    return {m_dragPos.x() - field.width() / 2, m_dragPos.y() - field.height() / 2,
            field.width(), field.height()};
}

// ─────────────────────────── ドラッグ位置更新 ───────────────────────

void ShogiViewInteraction::updateDragPos(const QPoint& pos)
{
    m_dragPos = pos;
}

// ─────────────────────────── モード設定 ─────────────────────────

void ShogiViewInteraction::setPositionEditMode(bool positionEditMode)
{
    m_positionEditMode = positionEditMode;
}
