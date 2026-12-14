/// @file playercardlayout.cpp
/// @brief 対局者カード（手番の札・名前・時計）のメトリクス・文字整形・フォント合わせ共通実装

#include "playercardlayout.h"

#include "boardgeometry.h"

#include <QFontMetrics>
#include <QtGlobal>

namespace PlayerCardLayout {

int Metrics::cardHeight() const
{
    return padding * 2 + badgeHeight + gap + nameHeight + (clockVisible ? gap + clockHeight : 0);
}

QFont makeNameFont(const QFont& baseFont, QSize fieldSize)
{
    QFont f = baseFont;
    f.setPixelSize(qMax(8, qRound(fieldSize.height() * BoardGeometry::kNameFontScale * 0.8)));
    return f;
}

QFont makeBadgeFont(const QFont& baseFont, QSize fieldSize)
{
    QFont f = baseFont;
    f.setPixelSize(qMax(8, qRound(fieldSize.height() * 0.16)));
    f.setBold(true);
    return f;
}

QFont makeClockFont(const QFont& baseFont)
{
    QFont f = baseFont;
    f.setStyleName(QString());
    f.setItalic(false);
    f.setWeight(QFont::DemiBold);
    return f;
}

Metrics computeMetrics(QSize fieldSize, const QFont& baseFont, bool clockVisible, int overrideNameLineHeight)
{
    Metrics m;
    m.padding = qMax(3, qRound(fieldSize.width() * 0.10));
    m.gap = qMax(2, qRound(fieldSize.height() * 0.04));
    m.clockVisible = clockVisible;
    m.nameFont = makeNameFont(baseFont, fieldSize);
    m.badgeFont = makeBadgeFont(baseFont, fieldSize);

    const int nameLineHeight = overrideNameLineHeight > 0
        ? overrideNameLineHeight
        : QFontMetrics(m.nameFont).height();
    m.nameHeight = nameLineHeight * 2 + 2;
    m.badgeHeight = QFontMetrics(m.badgeFont).height() + 4;
    m.clockHeight = qMax(nameLineHeight + 4, qRound(fieldSize.height() * 0.42));
    return m;
}

int badgeWidth(const QFont& badgeFont, const QString& badgeText, int padding, int contentWidth)
{
    return qMin(contentWidth, QFontMetrics(badgeFont).horizontalAdvance(badgeText) + padding * 2);
}

QString stripPlayerMarks(const QString& text)
{
    QString t = text;
    for (const QChar m : {QChar(0x25B2), QChar(0x25BC), QChar(0x25BD), QChar(0x25B3)}) {
        t.remove(m);
    }
    return t.trimmed();
}

QString turnMark(Turn side, bool flipped)
{
    if (side == Turn::Black) {
        return flipped ? QStringLiteral("▼") : QStringLiteral("▲");
    }
    return flipped ? QStringLiteral("△") : QStringLiteral("▽");
}

double fitFontPointSize(QFont font, const QString& text, QSize innerSize, int iterations)
{
    if (innerSize.width() <= 0 || innerSize.height() <= 0 || text.isEmpty()) {
        return font.pointSizeF() > 0.0 ? font.pointSizeF() : 1.0;
    }
    double lo = 1.0;
    double hi = 200.0;
    for (int i = 0; i < iterations; ++i) {
        const double mid = (lo + hi) * 0.5;
        font.setPointSizeF(mid);
        const QFontMetrics fm(font);
        if (fm.horizontalAdvance(text) <= innerSize.width() && fm.height() <= innerSize.height()) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

QFont fitFontToRect(QFont font, const QString& text, const QRect& rect, int paddingPx)
{
    const QRect inner = rect.adjusted(paddingPx, paddingPx, -paddingPx, -paddingPx);
    if (inner.width() <= 0 || inner.height() <= 0 || text.isEmpty()) return font;
    font.setPointSizeF(fitFontPointSize(font, text, inner.size(), 16));
    return font;
}

} // namespace PlayerCardLayout
