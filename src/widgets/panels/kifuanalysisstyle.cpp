/// @file kifuanalysisstyle.cpp
/// @brief 棋譜解析の結果の配色と判定の札の実装

#include "kifuanalysisstyle.h"
#include "themecolors.h"

#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include "kifuanalysislistmodel.h"

namespace KifuAnalysisStyle {

namespace {
/// 最善手の札の印（チェック）の幅を、札の高さに対して
constexpr qreal kCheckRatio = 0.5;
constexpr int kBadgePaddingX = 8;

bool hasCheck(KifuAnalysisRow::Verdict verdict)
{
    return verdict == KifuAnalysisRow::Verdict::Best;
}
} // namespace

BadgeColors badgeColors(KifuAnalysisRow::Verdict verdict)
{
    switch (verdict) {
    case KifuAnalysisRow::Verdict::Blunder:
        return {AppTheme::shade(QColor(0xB4, 0x23, 0x18)), AppTheme::shade(QColor(0xB4, 0x23, 0x18)), AppTheme::shade(QColor(0xFF, 0xFF, 0xFF))};
    case KifuAnalysisRow::Verdict::Mistake:
        return {AppTheme::shade(QColor(0xFD, 0xE3, 0xE0)), AppTheme::shade(QColor(0xF6, 0xC5, 0xBF)), AppTheme::shade(QColor(0x9A, 0x1C, 0x12))};
    case KifuAnalysisRow::Verdict::Inaccuracy:
        return {AppTheme::shade(QColor(0xFF, 0xFF, 0xFF)), AppTheme::shade(QColor(0xE2, 0xA4, 0x9D)), AppTheme::shade(QColor(0x8A, 0x2D, 0x25))};
    case KifuAnalysisRow::Verdict::Best:
        return {AppTheme::shade(QColor(0xE3, 0xF1, 0xEE)), AppTheme::shade(QColor(0xC9, 0xE3, 0xDD)), AppTheme::shade(QColor(0x0B, 0x5E, 0x55))};
    case KifuAnalysisRow::Verdict::Book:
        return {AppTheme::shade(QColor(0xF1, 0xF3, 0xF5)), AppTheme::shade(QColor(0xDD, 0xE1, 0xE6)), AppTheme::shade(QColor(0x57, 0x60, 0x6A))};
    case KifuAnalysisRow::Verdict::None:
        break;
    }
    return {};
}

QColor lossBarColor(KifuAnalysisRow::Verdict verdict)
{
    switch (verdict) {
    case KifuAnalysisRow::Verdict::Blunder: return AppTheme::shade(QColor(0xB4, 0x23, 0x18));
    case KifuAnalysisRow::Verdict::Mistake: return AppTheme::shade(QColor(0xD9, 0x48, 0x3B));
    case KifuAnalysisRow::Verdict::Inaccuracy: return AppTheme::shade(QColor(0xE2, 0xA4, 0x9D));
    default: return AppTheme::shade(QColor(0xA8, 0xB1, 0xBD));
    }
}

QColor lossTextColor(KifuAnalysisRow::Verdict verdict, bool lost)
{
    switch (verdict) {
    case KifuAnalysisRow::Verdict::Blunder:
    case KifuAnalysisRow::Verdict::Mistake: return AppTheme::shade(QColor(0x9A, 0x1C, 0x12));
    case KifuAnalysisRow::Verdict::Inaccuracy: return AppTheme::shade(QColor(0x8A, 0x2D, 0x25));
    default: return !lost ? mutedText() : AppTheme::shade(QColor(0x1F, 0x23, 0x28));
    }
}

QColor sideColor(Turn side)
{
    return side == Turn::Black ? AppTheme::shade(QColor(0x25, 0x63, 0xEB)) : AppTheme::shade(QColor(0xC2, 0x67, 0x19));
}

QColor judgementColor(const UsiScore& score)
{
    return judgementColor(KifuAnalysisListModel::balance(score));
}

QColor judgementColor(std::optional<double> value)
{
    // 互角（±100 以内）より先手・後手に寄っていれば、その側の色
    const double edge = 100.0 / KifuAnalysisListModel::kBalanceFullScale;
    if (value && *value > edge) return AppTheme::shade(QColor(0x1D, 0x4E, 0xD8));
    if (value && *value < -edge) return AppTheme::shade(QColor(0x9A, 0x4F, 0x10));
    return AppTheme::shade(QColor(0x37, 0x41, 0x51));
}

QColor balanceTrack()
{
    return AppTheme::shade(QColor(0xE6, 0xE9, 0xED));
}

QColor balanceCenter()
{
    return AppTheme::shade(QColor(0x8C, 0x95, 0x9F));
}

QColor mutedText()
{
    return AppTheme::shade(QColor(0x57, 0x60, 0x6A));
}

QFont badgeFont(const QFont& font)
{
    QFont result = font;
    result.setBold(true);
    if (result.pointSizeF() > 0) result.setPointSizeF(result.pointSizeF() * 0.9);
    else if (result.pixelSize() > 0) result.setPixelSize(qMax(8, result.pixelSize() * 9 / 10));
    return result;
}

QSize badgeSize(const QFont& font, KifuAnalysisRow::Verdict verdict, const QString& text)
{
    if (text.isEmpty()) return {};
    const QFontMetrics fm(badgeFont(font));
    const int height = fm.height() + 4;
    int width = fm.horizontalAdvance(text) + 2 * kBadgePaddingX;
    if (hasCheck(verdict)) width += qRound(height * kCheckRatio) + 3;
    return QSize(width, height);
}

void paintBadge(QPainter* painter, const QRect& rect, const QFont& font, KifuAnalysisRow::Verdict verdict,
                const QString& text)
{
    if (text.isEmpty() || verdict == KifuAnalysisRow::Verdict::None) return;
    const BadgeColors colors = badgeColors(verdict);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF shape = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = shape.height() / 2;
    painter->setPen(QPen(colors.border, 1));
    painter->setBrush(colors.background);
    painter->drawRoundedRect(shape, radius, radius);

    QRect textRect = rect.adjusted(kBadgePaddingX, 0, -kBadgePaddingX, 0);
    if (hasCheck(verdict)) {
        // チェックの印（文字の左）
        const qreal size = rect.height() * kCheckRatio;
        const QRectF box(textRect.left(), rect.center().y() - size / 2 + 0.5, size, size);
        QPainterPath check;
        check.moveTo(box.left() + size * 0.08, box.top() + size * 0.55);
        check.lineTo(box.left() + size * 0.40, box.top() + size * 0.85);
        check.lineTo(box.right() - size * 0.05, box.top() + size * 0.18);
        painter->setPen(QPen(colors.text, qMax<qreal>(1.4, size / 6), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(check);
        textRect.setLeft(textRect.left() + qRound(size) + 3);
    }
    painter->setFont(badgeFont(font));
    painter->setPen(colors.text);
    painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, text);
    painter->restore();
}

} // namespace KifuAnalysisStyle

KifuAnalysisBadge::KifuAnalysisBadge(QWidget* parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void KifuAnalysisBadge::setVerdict(KifuAnalysisRow::Verdict verdict)
{
    if (m_verdict == verdict) return;
    m_verdict = verdict;
    setAccessibleName(KifuAnalysisListModel::verdictName(verdict));
    updateGeometry();
    update();
}

QSize KifuAnalysisBadge::sizeHint() const
{
    const QSize size = KifuAnalysisStyle::badgeSize(font(), m_verdict, KifuAnalysisListModel::verdictName(m_verdict));
    return size.isEmpty() ? QSize(0, 0) : size;
}

void KifuAnalysisBadge::paintEvent(QPaintEvent*)
{
    const QString text = KifuAnalysisListModel::verdictName(m_verdict);
    const QSize size = KifuAnalysisStyle::badgeSize(font(), m_verdict, text);
    if (size.isEmpty()) return;
    QPainter painter(this);
    const QRect rect(QPoint(0, (height() - size.height()) / 2), size);
    KifuAnalysisStyle::paintBadge(&painter, rect, font(), m_verdict, text);
}

void KifuAnalysisBadge::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::FontChange || event->type() == QEvent::LanguageChange) {
        setAccessibleName(KifuAnalysisListModel::verdictName(m_verdict));
        updateGeometry();
    }
    QWidget::changeEvent(event);
}
