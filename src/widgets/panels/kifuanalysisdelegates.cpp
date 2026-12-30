/// @file kifuanalysisdelegates.cpp
/// @brief 棋譜解析の結果の表の判定・損失・形勢の列の描き方の実装

#include "kifuanalysisdelegates.h"
#include "themecolors.h"

#include <QApplication>
#include <QHash>
#include <QPainter>
#include <QPixmap>
#include <QStyleOptionFocusRect>
#include <cmath>

#include "itemtextpainter.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisstyle.h"
#include "tablestyles.h"

namespace {
constexpr int kPadding = 6;
constexpr int kGap = 8;

struct BadgeCacheKey {
    int verdict = 0;
    QString text;
    QString fontKey;
    int width = 0;
    int height = 0;
    int dprMilli = 1000;

    bool operator==(const BadgeCacheKey& other) const
    {
        return verdict == other.verdict && width == other.width && height == other.height
            && dprMilli == other.dprMilli && text == other.text && fontKey == other.fontKey;
    }
};

size_t qHash(const BadgeCacheKey& k, size_t seed = 0)
{
    return qHashMulti(seed, k.verdict, k.text, k.fontKey, k.width, k.height, k.dprMilli);
}

const QPixmap& cachedBadgePixmap(const QFont& font, KifuAnalysisRow::Verdict verdict, const QString& text,
                                 const QSize& logicalSize, qreal dpr)
{
    static QHash<BadgeCacheKey, QPixmap> cache;
    const BadgeCacheKey key{static_cast<int>(verdict), text, font.key(),
                            logicalSize.width(), logicalSize.height(), qRound(dpr * 1000.0)};
    auto it = cache.constFind(key);
    if (it != cache.cend()) return it.value();
    if (cache.size() >= 64) cache.clear();

    const QSize physSize(qMax(1, qRound(logicalSize.width() * dpr)),
                         qMax(1, qRound(logicalSize.height() * dpr)));
    QPixmap pixmap(physSize);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    KifuAnalysisStyle::paintBadge(&p, QRect(QPoint(0, 0), logicalSize), font, verdict, text);
    p.end();
    return cache.insert(key, std::move(pixmap)).value();
}

/// 評価値の文字の色
QColor valueColor(const QStyleOptionViewItem& cell)
{
    return (cell.state & QStyle::State_Selected) ? TableStyles::selectionText() : AppTheme::shade(QColor(0x1F, 0x23, 0x28));
}

KifuAnalysisRow::Verdict verdictOf(const QModelIndex& index)
{
    return static_cast<KifuAnalysisRow::Verdict>(index.data(KifuAnalysisListModel::VerdictRole).toInt());
}

/// 形勢の棒の幅（文字の高さの4倍ほど）
int balanceBarWidth(const QFontMetrics& fm)
{
    return fm.height() * 4;
}

/// 評価値の欄の幅（「-12,345」が入る幅）
int evaluationWidth(const QFontMetrics& fm)
{
    return fm.horizontalAdvance(QStringLiteral("-12,345"));
}
} // namespace

QStyleOptionViewItem KifuAnalysisCellDelegate::paintBackground(QPainter* painter, const QStyleOptionViewItem& option,
                                                               const QModelIndex& index) const
{
    QStyleOptionViewItem cell(option);
    initStyleOption(&cell, index);
    cell.text.clear();
    cell.features &= ~QStyleOptionViewItem::HasDisplay;
    ItemTextPainter::paintFlatCellBackground(painter, cell);
    if (cell.state & QStyle::State_HasFocus) {
        const QStyle* style = cell.widget ? cell.widget->style() : QApplication::style();
        QStyleOptionFocusRect focusOpt;
        focusOpt.QStyleOption::operator=(cell);
        focusOpt.rect = cell.rect.adjusted(0, 0, 0, -1);
        focusOpt.state |= QStyle::State_KeyboardFocusChange | QStyle::State_Item;
        const QPalette::ColorGroup cg = (cell.state & QStyle::State_Enabled) ? QPalette::Normal : QPalette::Disabled;
        focusOpt.backgroundColor = cell.palette.color(cg, (cell.state & QStyle::State_Selected)
                                                          ? QPalette::Highlight : QPalette::Base);
        style->drawPrimitive(QStyle::PE_FrameFocusRect, &focusOpt, painter, cell.widget);
    }
    return cell;
}

// ---- 判定 ----

void KifuAnalysisVerdictDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                        const QModelIndex& index) const
{
    const QStyleOptionViewItem cell = paintBackground(painter, option, index);
    const QString text = index.data(Qt::DisplayRole).toString();
    const KifuAnalysisRow::Verdict verdict = verdictOf(index);
    const QSize size = KifuAnalysisStyle::badgeSize(cell.font, verdict, text);
    if (size.isEmpty()) return;
    const QRect area = cell.rect.adjusted(kPadding, 0, -kPadding, 0);
    const QSize badgeSize(qMin(size.width(), area.width()), size.height());
    const QPoint topLeft(area.left(), area.center().y() - size.height() / 2 + 1);
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QPixmap& badgePixmap = cachedBadgePixmap(cell.font, verdict, text, badgeSize, dpr);
    painter->save();
    painter->setClipRect(cell.rect);
    painter->drawPixmap(topLeft, badgePixmap);
    painter->restore();
}

QSize KifuAnalysisVerdictDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const QString text = index.data(Qt::DisplayRole).toString();
    const QSize badge = KifuAnalysisStyle::badgeSize(option.font, verdictOf(index), text);
    return QSize(badge.width() + 2 * kPadding, qMax(badge.height(), option.fontMetrics.height()));
}

// ---- 損失 ----

void KifuAnalysisLossDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                     const QModelIndex& index) const
{
    const QStyleOptionViewItem cell = paintBackground(painter, option, index);
    const QString text = index.data(Qt::DisplayRole).toString();
    if (text.isEmpty()) return;
    const KifuAnalysisRow::Verdict verdict = verdictOf(index);
    const bool flagged = verdict == KifuAnalysisRow::Verdict::Inaccuracy || verdict == KifuAnalysisRow::Verdict::Mistake
        || verdict == KifuAnalysisRow::Verdict::Blunder;
    const QVariant lossValue = index.data(KifuAnalysisListModel::LossRole);

    QFont font = cell.font;
    font.setBold(flagged);
    const QFontMetrics fm(font);
    const QRect area = cell.rect.adjusted(kPadding, 0, -kPadding, 0);
    const int numberWidth = qMax(fm.horizontalAdvance(text), fm.horizontalAdvance(QStringLiteral("00.0%")));

    painter->save();
    painter->setClipRect(cell.rect);
    if (lossValue.isValid()) {
        // 棒（数値の左）
        const QRect track(area.left(), area.center().y() - 2, qMax(0, area.width() - numberWidth - kGap), 5);
        if (track.width() > 8) {
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(KifuAnalysisStyle::balanceTrack());
            painter->drawRoundedRect(QRectF(track), 2.5, 2.5);
            const double loss = qBound(0.0, lossValue.toDouble(), kFullScale);
            const int filled = qRound(track.width() * loss / kFullScale);
            if (filled > 0) {
                painter->setBrush(KifuAnalysisStyle::lossBarColor(verdict));
                painter->drawRoundedRect(QRectF(track.left(), track.top(), filled, track.height()), 2.5, 2.5);
            }
        }
    }
    painter->setFont(font);
    painter->setPen(KifuAnalysisStyle::lossTextColor(verdict, lossValue.isValid() && lossValue.toDouble() > 0.0));
    painter->drawText(area, Qt::AlignRight | Qt::AlignVCenter, text);
    painter->restore();
}

QSize KifuAnalysisLossDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QFont font = option.font;
    font.setBold(true);
    const QFontMetrics fm(font);
    const QString text = index.data(Qt::DisplayRole).toString();
    const int numberWidth = qMax(fm.horizontalAdvance(text), fm.horizontalAdvance(QStringLiteral("00.0%")));
    // 棒は文字の高さの3倍ほどあれば読める
    return QSize(2 * kPadding + fm.height() * 3 + kGap + numberWidth, fm.height());
}

// ---- 形勢 ----

void KifuAnalysisBalanceDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                        const QModelIndex& index) const
{
    const QStyleOptionViewItem cell = paintBackground(painter, option, index);
    const QString value = index.data(Qt::DisplayRole).toString();
    const QVariant balance = index.data(KifuAnalysisListModel::BalanceRole);
    if (value.isEmpty() && !balance.isValid()) return;
    const QFontMetrics& fm = cell.fontMetrics;
    const QRect area = cell.rect.adjusted(kPadding, 0, -kPadding, 0);
    const int barWidth = balanceBarWidth(fm);

    painter->save();
    painter->setClipRect(cell.rect);
    int textLeft = area.left();
    if (balance.isValid()) {
        painter->setRenderHint(QPainter::Antialiasing);
        const QRectF track(area.left(), area.center().y() - 3, barWidth, 7);
        painter->setPen(Qt::NoPen);
        painter->setBrush(KifuAnalysisStyle::balanceTrack());
        painter->drawRoundedRect(track, 3.5, 3.5);
        const double fraction = qBound(-1.0, balance.toDouble(), 1.0);
        const qreal center = track.center().x();
        const qreal length = track.width() / 2 * std::abs(fraction);
        if (length > 0.5) {
            const QRectF fill = fraction > 0 ? QRectF(center, track.top(), length, track.height())
                                             : QRectF(center - length, track.top(), length, track.height());
            painter->setBrush(KifuAnalysisStyle::sideColor(fraction > 0 ? Turn::Black : Turn::White));
            painter->drawRoundedRect(fill, 3.5, 3.5);
        }
        painter->setPen(QPen(KifuAnalysisStyle::balanceCenter(), 1));
        painter->drawLine(QPointF(center, track.top() - 3), QPointF(center, track.bottom() + 3));
        textLeft += barWidth + kGap;
    }
    // 形勢の言葉（有利な側の色）と評価値（右寄せ）
    const QString judgement = index.data(KifuAnalysisListModel::JudgementRole).toString();
    const int numberWidth = qMax(evaluationWidth(fm), fm.horizontalAdvance(value));
    const QRect numberRect(area.right() - numberWidth + 1, area.top(), numberWidth, area.height());
    const QRect judgementRect(textLeft, area.top(), qMax(0, numberRect.left() - kGap - textLeft), area.height());
    painter->setFont(cell.font);
    if (!judgement.isEmpty()) {
        painter->setPen(KifuAnalysisStyle::judgementColor(
            balance.isValid() ? std::optional<double>(balance.toDouble()) : std::nullopt));
        // 入る幅なら省略しない（elidedText は端数の丸めで、ちょうど入る幅でも省略することがある）
        const QString shown = fm.horizontalAdvance(judgement) <= judgementRect.width()
            ? judgement : fm.elidedText(judgement, Qt::ElideRight, judgementRect.width());
        painter->drawText(judgementRect, Qt::AlignLeft | Qt::AlignVCenter, shown);
    }
    painter->setPen(valueColor(cell));
    painter->drawText(numberRect, Qt::AlignRight | Qt::AlignVCenter, value);
    painter->restore();
}

QSize KifuAnalysisBalanceDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const QFontMetrics& fm = option.fontMetrics;
    const QString judgement = index.data(KifuAnalysisListModel::JudgementRole).toString();
    const QString value = index.data(Qt::DisplayRole).toString();
    // 文字の幅の端数で欠けないよう、少し余裕を持たせる
    const int width = 2 * kPadding + balanceBarWidth(fm) + kGap + fm.horizontalAdvance(judgement) + kGap
        + qMax(evaluationWidth(fm), fm.horizontalAdvance(value)) + 2;
    return QSize(width, fm.height());
}
