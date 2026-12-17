/// @file elidelabel.cpp
/// @brief テキスト省略表示ラベルクラスの実装

#include "elidelabel.h"
#include "automationmeta.h"
#include "plaintooltip.h"
#include <QPainter>
#include <QTextLayout>

ElideLabel::ElideLabel(QWidget* parent)
    : QLabel(parent)
{
    setTextFormat(Qt::PlainText);
    // 横方向はレイアウトに合わせて広がり、縦方向はフォントに依存する固定高さにする。
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

namespace {
// 表示に使う長さの上限。描くたびに文字列全体の配置を測るので、外から来た数 MB の名前で GUI を止めない（セキュリティ監査 V21）
constexpr qsizetype kMaxShownChars = 2000;
} // namespace

void ElideLabel::setFullText(const QString& t)
{
    if (m_fullText == t) return;
    m_fullText = t;
    AutomationMeta::setFullText(this, m_fullText); // 汎用のUI検査でも省略前の文字列を取得できるようにする
    m_shownText = m_fullText.size() > kMaxShownChars ? m_fullText.left(kMaxShownChars) : m_fullText;
    m_layoutCacheValid = false;
    setToolTip(plainToolTip(m_shownText));   // 対局者名・エンジン名など外から来た文字も文字のまま出す
    update();
}

QString ElideLabel::fullText() const { return m_fullText; }

void ElideLabel::setElideMode(Qt::TextElideMode m)
{
    if (m_mode == m) return;
    m_mode = m;
    m_layoutCacheValid = false;
    update();
}

QStringList ElideLabel::displayLines(int width) const
{
    if (!wordWrap() || m_shownText.isEmpty()) return {m_shownText};
    QTextLayout layout(m_shownText, font());
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    if (!line.isValid()) {
        layout.endLayout();
        return {m_shownText};
    }
    line.setLineWidth(qMax(1, width));
    const int split = line.textLength();
    layout.endLayout();
    if (split >= m_shownText.size()) return {m_shownText};
    return {m_shownText.left(split).trimmed(), m_shownText.mid(split).trimmed()};
}

void ElideLabel::ensureDisplayCache(int width, const QFontMetrics& fm) const
{
    const bool wrap = wordWrap();
    const QFont curFont = font();
    if (m_layoutCacheValid && m_cachedWidth == width && m_cachedWordWrap == wrap && m_cachedFont == curFont) {
        return;
    }
    const QStringList lines = displayLines(width);
    m_cachedTwoLines = lines.size() > 1;
    m_cachedFirstLine = m_cachedTwoLines ? lines.first() : QString();
    const QString& rawLast = lines.last();
    const bool overflow = fm.horizontalAdvance(rawLast) > width;
    m_cachedLastLine = overflow ? fm.elidedText(rawLast, m_mode, width) : rawLast;
    m_cachedWidth = width;
    m_cachedWordWrap = wrap;
    m_cachedFont = curFont;
    m_layoutCacheValid = true;
}

void ElideLabel::paintEvent(QPaintEvent* event)
{
    // ラベルの背景・枠線は QLabel に描画させ、文字だけを省略して描く。
    QLabel::paintEvent(event);
    QPainter p(this);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const QRect cr = contentsRect();
    p.setClipRect(cr);
    const QFontMetrics fm(font());
    ensureDisplayCache(cr.width(), fm);
    QRect lastRect = cr;
    if (m_cachedTwoLines) {
        const int top = cr.top() + qMax(0, (cr.height() - 2 * fm.height()) / 2);
        p.drawText(QRect(cr.left(), top, cr.width(), fm.height()),
                   static_cast<int>(alignment()) | Qt::AlignVCenter, m_cachedFirstLine);
        lastRect = QRect(cr.left(), top + fm.height(), cr.width(), fm.height());
    }
    // 最終行だけを必要に応じて省略（alignment は QLabel 設定を流用）
    p.drawText(lastRect, static_cast<int>(alignment()) | Qt::AlignVCenter, m_cachedLastLine);
}
