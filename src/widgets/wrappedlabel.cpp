/// @file wrappedlabel.cpp
/// @brief 幅に応じた折り返し高さを正しく通知するラベルの実装

#include "wrappedlabel.h"

#include <QEvent>
#include <QFontMetrics>
#include <QResizeEvent>
#include <QTextDocument>
#include <QTextOption>
#include <cmath>

WrappedLabel::WrappedLabel(QWidget* parent)
    : QLabel(parent)
{
    init();
}

WrappedLabel::WrappedLabel(const QString& text, QWidget* parent)
    : QLabel(text, parent)
{
    init();
}

void WrappedLabel::init()
{
    setTextFormat(Qt::PlainText);
    setWordWrap(true);
    QSizePolicy policy = sizePolicy();
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
}

int WrappedLabel::heightForWidth(int width) const
{
    if (width <= 0) return QLabel::minimumSizeHint().height();
    const QString currentText = text();
    const QFont currentFont = font();
    if (m_cachedWidth == width && m_cachedHeight >= 0
        && m_cachedText == currentText && m_cachedFont == currentFont) {
        return m_cachedHeight;
    }
    int h = 0;
    if (textInteractionFlags() != Qt::NoTextInteraction) {
        // TextSelectableByMouse 付きの QLabel は QLabel::heightForWidth() 内部で
        // QWidgetTextControl::document()->setTextWidth() を書き換えて不要な再描画を誘発する。
        // ローカル QTextDocument で副作用なしに同じ折り返し高さを計測する。
        const QMargins cm = contentsMargins();
        const int m = margin();
        const int innerW = qMax(1, width - cm.left() - cm.right() - 2 * m);
        QTextDocument doc;
        doc.setDocumentMargin(0);
        doc.setDefaultFont(currentFont);
        QTextOption opt = doc.defaultTextOption();
        opt.setAlignment(alignment());
        opt.setWrapMode(wordWrap() ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::ManualWrap);
        doc.setDefaultTextOption(opt);
        doc.setPlainText(currentText);
        doc.setTextWidth(innerW);
        h = static_cast<int>(std::ceil(doc.size().height())) + cm.top() + cm.bottom() + 2 * m;
    } else {
        h = qMax(0, QLabel::heightForWidth(width));
    }
    m_cachedText = currentText;
    m_cachedFont = currentFont;
    m_cachedWidth = width;
    m_cachedHeight = h;
    return h;
}

QSize WrappedLabel::sizeHint() const
{
    if (m_lastWidth > 0 && textInteractionFlags() != Qt::NoTextInteraction) {
        return QSize(m_lastWidth, heightForWidth(m_lastWidth));
    }
    QSize hint = QLabel::sizeHint();
    if (m_lastWidth > 0) hint.setHeight(heightForWidth(m_lastWidth));
    return hint;
}

QSize WrappedLabel::minimumSizeHint() const
{
    if (m_lastWidth > 0 && textInteractionFlags() != Qt::NoTextInteraction) {
        const QMargins cm = contentsMargins();
        const int m = margin();
        const int minW = QFontMetrics(font()).boundingRect(QRect(0, 0, 0, 0), Qt::TextWordWrap, text()).width()
                         + cm.left() + cm.right() + 2 * m;
        return QSize(minW, heightForWidth(m_lastWidth));
    }
    const QSize base = QLabel::minimumSizeHint();
    const int h = m_lastWidth > 0 ? heightForWidth(m_lastWidth) : base.height();
    return QSize(base.width(), h);
}

void WrappedLabel::resizeEvent(QResizeEvent* event)
{
    QLabel::resizeEvent(event);
    const int w = event->size().width();
    if (w > 0 && w != m_lastWidth) {
        m_lastWidth = w;
        const int h = heightForWidth(w);
        if (h != m_lastHeight) {
            m_lastHeight = h;
            updateGeometry();
        }
    }
}

void WrappedLabel::changeEvent(QEvent* event)
{
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        m_lastHeight = -1;
        m_cachedWidth = -1;
        m_cachedHeight = -1;
        updateGeometry();
    }
}
