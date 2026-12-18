/// @file colorswatchbutton.cpp
/// @brief 市松背景付きの色見本アイコンと 16 進カラーコードを表示するボタンの実装

#include "colorswatchbutton.h"

#include <QEvent>
#include <QPainter>
#include <QPalette>
#include <QPixmap>

ColorSwatchButton::ColorSwatchButton(QWidget* parent)
    : QPushButton(parent)
{
    setMinimumHeight(36);
    setIconSize(m_swatchSize);
    setAutoDefault(false);
}

void ColorSwatchButton::setColor(const QColor& color)
{
    m_color = color;
    updateVisuals();
}

void ColorSwatchButton::setSwatchSize(const QSize& size)
{
    if (m_swatchSize == size || !size.isValid()) return;
    m_swatchSize = size;
    setIconSize(m_swatchSize);
    updateVisuals();
}

QIcon ColorSwatchButton::renderSwatch(const QColor& color, const QColor& frame, const QSize& size)
{
    QPixmap swatch(size);
    swatch.fill(Qt::white);
    QPainter painter(&swatch);
    for (int y = 0; y < swatch.height(); y += 6) {
        for (int x = 0; x < swatch.width(); x += 6) {
            if ((x / 6 + y / 6) % 2 == 0) painter.fillRect(x, y, 6, 6, QColor(210, 210, 210));
        }
    }
    painter.fillRect(swatch.rect(), color);
    painter.setPen(frame);
    painter.drawRect(swatch.rect().adjusted(0, 0, -1, -1));
    painter.end();
    return QIcon(swatch);
}

void ColorSwatchButton::changeEvent(QEvent* event)
{
    QPushButton::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
        updateVisuals();
    }
}

void ColorSwatchButton::updateVisuals()
{
    if (!m_color.isValid()) {
        setIcon(QIcon());
        setText(QString());
        return;
    }
    setIcon(renderSwatch(m_color, palette().color(QPalette::Mid), m_swatchSize));
    setText(m_color.name(m_color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb).toUpper());
}
