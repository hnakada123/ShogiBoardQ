#ifndef SHOGIVIEW_H
#define SHOGIVIEW_H

/// @file shogiview.h
/// @brief 将棋盤面描画ビュークラスの定義

#include "boardchromewidget.h"
#include "boardcolors.h"
#include "boardgeometry.h"
#include "boardlocation.h"
#include "boardrenderer.h"
#include "boardstaticlayer.h"
#include "boardvisuals.h"
#include "shogiposition.h"

#include <QIcon>
#include <QImage>
#include <QPointer>
#include <QWidget>

#include <optional>

class ShogiBoard;
class ShogiViewHighlighting;
class QEvent;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;
class QPoint;
class QRect;
class QSize;

/**
 * @brief 将棋盤（9x9）・駒台・駒箱を描画し、型安全な BoardLocation 入力を提供する Qt ウィジェット
 *
 * 描画実体はステートレスな BoardRenderer に委譲し、駒画像は PieceImageProvider を直接参照する。
 * 対局者カード・時計・手番表示・編集用ボタンは子ウィジェットの BoardChromeWidget が担う。
 */
class ShogiView : public QWidget
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    /// テスト専用: tst_board_drag_repaint.cpp が盤面の変わらない部分の画像の使い回しを検証する
    friend class TestBoardDragRepaint;
#endif

    Q_PROPERTY(QSize fieldSize READ fieldSize NOTIFY fieldSizeChanged)

public:
    explicit ShogiView(QWidget *parent = nullptr);

    const BoardColors& boardColors() const { return m_boardColors; }
    const BoardVisuals& boardVisuals() const { return m_boardVisuals; }

    // ───────────────────────────── ボード接続 ────────────────────────────────
    void setBoard(ShogiBoard* board);
    ShogiBoard* board() const;

    // ───────────────────────────── 盤サイズ・幾何 ────────────────────────────
    QSize fieldSize() const { return m_geometry.fieldSize(); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    /// マスの幅を squareSize にしたときの盤全体（駒台・対局者カードを含む）の大きさ
    QSize sizeForSquareSize(int squareSize) const;
    const BoardGeometry& boardGeometry() const { return m_geometry; }

    QRect standPieceRect(Piece piece) const { return m_geometry.standCell(piece); }
    /// 盤・駒台・駒箱の型安全位置（BoardLocation）のウィジェット座標。該当しなければ空
    QRect locationRect(const BoardLocation& loc) const;

    // ───────────────────────────── 駒画像管理 ────────────────────────────────
    QIcon piece(Piece piece) const;

    // ───────────────────────────── 入力座標変換 ──────────────────────────────
    /// ウィジェット座標の点がある盤・駒台・駒箱の型安全位置。どこでもなければ BoardLocation::none()
    BoardLocation locationAt(const QPoint& clickPosition) const;

    // ───────────────────────────── 操作/状態切替 ────────────────────────────
    int squareSize() const { return m_geometry.squareSize(); }
    void setSquareSize(int size);
    /// 利用者の操作でマスの幅を変える（つまんでいる駒を放し、変わったら fieldSizeChanged で知らせる。範囲の外の幅にはしない）
    void zoomTo(int squareSize);
    void setPositionEditMode(bool positionEditMode);
    bool positionEditMode() const { return m_positionEditMode; }

    QRect pieceBoxRect() const;
    QRect pieceBoxCellRect(int rank) const;
    Turn pieceBoxSide() const { return m_pieceBoxSide; }
    void setPieceBoxSide(Turn side);

    bool flipMode() const { return m_geometry.flipped(); }
    void setFlipMode(bool newFlipMode);

    // ドラッグ表示（状態管理の正本は BoardInteractionController）
    void startDrag(const BoardLocation& from);
    void endDrag();

    // ───────────────────────────── 確認待ちの手の表示 ────────────────────────
    void showPendingPosition(const Position& position);
    bool hasPendingPosition() const { return m_pendingPosition.has_value(); }

    BoardChromeWidget* chrome() const { return m_chrome; }
    ShogiViewHighlighting* highlighting() const { return m_highlighting; }
    void setEditExitButtonVisible(bool visible);

    /// 盤面をオフスクリーン画像として取得する（BoardRenderer 経由）
    QImage toImage(qreal scale = 1.0);

    using Urgency = BoardChromeWidget::Urgency;

public slots:
    void enlargeBoard();
    void reduceBoard();
    void clearPendingPosition();

signals:
    void positionChanged();
    void fieldSizeChanged(QSize fieldSize);
    void clicked(const BoardLocation& loc);
    void rightClicked(const BoardLocation& loc);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void changeEvent(QEvent* event) override;

private:
    BoardRenderState buildRenderState(bool includeCards) const;
    QRect locationPaintRect(const BoardLocation& loc) const;
    void relayoutChrome();
    void relayoutPieceBoxSideSelector();
    void rebuildGeometry(int squareSize, bool flipped);
    void applyBoardScaleChange(int squareSize);
    void refreshPieceImages();
    void refreshBoardColors();
    void refreshBoardVisuals();

    void onBoardSquareChanged(int file, int rank);
    void onBoardStandChanged(Piece piece);
    void onBoardReset();
    void diffAndUpdatePosition();
    const Position& shownPosition() const;

    BoardColors m_boardColors;
    BoardVisuals m_boardVisuals;
    QString m_pieceStyle;

    QPointer<ShogiBoard> m_board;
    BoardGeometry m_geometry;
    BoardStaticLayer m_staticLayer;

    std::optional<Position> m_pendingPosition;
    std::optional<Position> m_displayedPosition;
    std::optional<BoardDragOverlay> m_drag;

    bool m_positionEditMode = false;
    Turn m_pieceBoxSide = Turn::Black;

    ShogiViewHighlighting* m_highlighting = nullptr;
    BoardChromeWidget* m_chrome = nullptr;
};

#endif // SHOGIVIEW_H
