#ifndef PIECEIMAGEPLACEMENTVIEW_H
#define PIECEIMAGEPLACEMENTVIEW_H

/// @file pieceimageplacementview.h
/// @brief 画像の駒の配置の欄（大きな駒1枚の見本の上で、画像の位置と大きさを決める）

#include "piecesetrecipe.h"

#include <QImage>
#include <QList>
#include <QPainterPath>
#include <QPixmap>
#include <QWidget>

/**
 * @brief 画像の駒1枚を大きく描き、ドラッグ・ホイール・矢印キーを位置と大きさの操作として知らせる
 *
 * 値は持たない。描く駒は `setPiece()` で受け取り、操作は量だけをシグナルで知らせる（値を変えるのは
 * `PieceImagePanel`）。元画像のある画像の駒だけを動かせる。画像の無い駒は木地と案内を描く。
 */
class PieceImagePlacementView : public QWidget
{
    Q_OBJECT
public:
    explicit PieceImagePlacementView(QWidget* parent = nullptr);

    /// 描く駒: レシピ（画像の設定を含む）・駒の番号・重ねる文字の字形（`PieceSetGenerator::labelGlyphs`）
    void setPiece(const PieceSetRecipe& recipe, int pieceIndex, const QList<QPainterPath>& labelGlyphs);

    /// 画像の位置と大きさを動かせるか（元画像のある画像の駒）
    bool isAdjustable() const;
    /// 見本の駒の画像（1辺 pixelSize。画像の駒でなければ空）
    QImage pieceImage(int pixelSize) const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    /// ドラッグを始めた
    void dragStarted();
    /// ドラッグを始めてからの移動量（位置の割合の差。右・下が正）
    void dragMoved(const QPointF& percentDelta);
    /// 矢印キーで動かした（1回が 1 %）
    void nudged(int dxPercent, int dyPercent);
    /// ホイール・＋−キーで変えた大きさ（段数。正が拡大）
    void zoomed(int steps);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    /// 駒を描く正方形（部品の中央）
    QRect pieceRect() const;
    void paintEmptyPiece(QPainter& painter, const QRect& rect) const;

    PieceSetRecipe m_recipe;
    int m_pieceIndex = 0;
    QList<QPainterPath> m_labelGlyphs;
    QPixmap m_cachedPiece;
    int m_cachedPixelSize = 0;
    qreal m_cachedDpr = 0.0;
    bool m_cacheDirty = true;
    QPoint m_pressPos;
    bool m_dragging = false;
    int m_wheelRemainder = 0;
};

#endif // PIECEIMAGEPLACEMENTVIEW_H
