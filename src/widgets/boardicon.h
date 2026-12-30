/// @file boardicon.h
/// @brief 盤の印（9マスの格子）。読み筋や変化を盤で見るボタンの共通の目印

#ifndef BOARDICON_H
#define BOARDICON_H

#include "themecolors.h"
#include "apptheme.h"

#include <QColor>
#include <QIcon>
#include <QIconEngine>
#include <QPainter>
#include <QPixmap>
#include <cmath>

/**
 * @brief 盤の印（外枠と縦横2本ずつの線）
 *
 * 読み筋や変化を盤で見る操作は、どの画面でも同じ印で示す。表のセルは印だけのボタン（TableButtonDelegate の
 * Face::BoardIcon。言葉は列の見出し「盤面」とツールチップが受け持つ）、表の外のボタンは文の前に印を付ける
 * （「盤面で見る」「詰み手順を見る」。`forPanelButton`・`forDialogButton`）。
 */
namespace BoardIcon {

/// 盤の印を board いっぱいに、painter の今のペンの色で描く
inline void paint(QPainter* painter, const QRectF& board, qreal penWidth)
{
    QPen pen = painter->pen();
    pen.setWidthF(penWidth);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    const qreal radius = penWidth * 1.25;
    painter->drawRoundedRect(board, radius, radius);
    for (int i = 1; i < 3; ++i) {
        const qreal x = board.left() + board.width() * i / 3;
        const qreal y = board.top() + board.height() * i / 3;
        painter->drawLine(QPointF(x, board.top()), QPointF(x, board.bottom()));
        painter->drawLine(QPointF(board.left(), y), QPointF(board.right(), y));
    }
}

/// area の中央に、一辺がおよそ side の盤の印を描く。線がにじまないよう、マスの幅を整数にして線を画素の中心に置く
inline void paintCentered(QPainter* painter, const QRectF& area, qreal side, qreal penWidth)
{
    const qreal fitted = qMax(2, qRound(side / 3)) * 3.0;
    const qreal left = std::floor(area.left() + (area.width() - fitted) / 2) + 0.5;
    const qreal top = std::floor(area.top() + (area.height() - fitted) / 2) + 0.5;
    paint(painter, QRectF(left, top, fitted, fitted), penWidth);
}

namespace Detail {

/// ボタンのアイコンとして盤の印を描く（大きさと画面の倍率に合わせて、その場で描く）
class Engine final : public QIconEngine
{
public:
    Engine(const QColor& color, const QColor& disabledColor)
        : m_color(color)
        , m_disabledColor(disabledColor)
    {
    }

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State /*state*/) override
    {
        // 18 ピクセルのアイコンで一辺 15 ピクセル・線 1.2 ピクセル（表のセルの印と同じ）。大きさに比例させる
        const qreal unit = qMin(rect.width(), rect.height()) / 18.0;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(mode == QIcon::Disabled ? m_disabledColor : m_color);
        BoardIcon::paintCentered(painter, QRectF(rect), 15.0 * unit, 1.2 * unit);
        painter->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pixmap(size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paint(&painter, QRect(QPoint(0, 0), size), mode, state);
        return pixmap;
    }

    // QIcon が複製を所有する（QIconEngine の決まり）
    QIconEngine* clone() const override { return new Engine(*this); }

private:
    QColor m_color;
    QColor m_disabledColor;
};

} // namespace Detail

/// 文の前に盤の印を付けるボタンのアイコン（色はボタンの文字の色と、無効のときの文字の色）
inline QIcon icon(const QColor& color, const QColor& disabledColor)
{
    // QIcon がエンジンを所有する（QIconEngine の決まり）
    return QIcon(new Detail::Engine(color, disabledColor));
}

/// ドックのパネルの小さなボタン（PanelButton）に付ける盤の印
inline QIcon forPanelButton()
{
    return icon(AppTheme::shade(QColor(AppTheme::Colors::kToolText)), AppTheme::shade(QColor(AppTheme::Colors::kToolDisabledText)));
}

/// ダイアログのボタンに付ける盤の印
inline QIcon forDialogButton()
{
    return icon(AppTheme::shade(QColor(AppTheme::Colors::kSecondaryText)), AppTheme::shade(QColor(AppTheme::Colors::kSecondaryDisabledText)));
}

} // namespace BoardIcon

#endif // BOARDICON_H
