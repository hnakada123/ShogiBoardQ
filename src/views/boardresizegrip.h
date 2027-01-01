#ifndef BOARDRESIZEGRIP_H
#define BOARDRESIZEGRIP_H

/// @file boardresizegrip.h
/// @brief 盤の右下の角に置く、ドラッグで盤を拡大・縮小するつまみの定義

#include <QPoint>
#include <QWidget>

#include <optional>

class ShogiView;

/**
 * @brief 盤（ShogiView）の右下の角に重ねる、盤の大きさを変えるつまみ
 *
 * ドラッグの間、盤の右下の角を持っていきたい位置を知らせるだけで、盤の大きさは変えない
 * （盤の置き方と、どこまで大きくできるかは受け手が知っている）。盤の大きさが変われば角に付いていく。
 */
class BoardResizeGrip : public QWidget
{
    Q_OBJECT

public:
    explicit BoardResizeGrip(ShogiView* view);

signals:
    /// ドラッグで、盤の右下の角を corner（画面の座標）へ動かそうとしている
    void cornerDragged(const QPoint& corner);
    /// ドラッグを終えた
    void dragFinished();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    /// 盤の右下の角の、駒台の下の空いた所に収める
    void moveToCorner();

    ShogiView* const m_view;
    std::optional<QPoint> m_grabOffset; ///< つかんだ点から盤の右下の角まで（ドラッグの間だけ）
};

#endif // BOARDRESIZEGRIP_H
