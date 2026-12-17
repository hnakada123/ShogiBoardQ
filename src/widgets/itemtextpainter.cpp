/// @file itemtextpainter.cpp
/// @brief 表の項目の長い文字列を描く処理の実装

#include "itemtextpainter.h"
#include "tablestyles.h"

#include <QApplication>
#include <QFontMetrics>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTextLayout>
#include <QTextOption>

namespace {
// 1世代あたりに覚えておく文字列の数の上限（2世代キャッシュで全消去によるスラッシングを防ぐ）
constexpr std::size_t kMaxPreparedTexts = 512;
// これ以上の長さの非折り返し文字列は、先に省略判定して QTextLayout の多重生成を避ける
constexpr qsizetype kDirectElideMinLength = 32;
// 超長文の DoS 防止用の上限文字数（ItemTextCutter と揃える）
constexpr qsizetype kMaxPreparedChars = 2048;

QString clipPreparedText(const QString& text)
{
    if (text.size() <= kMaxPreparedChars) return text;
    qsizetype end = kMaxPreparedChars;
    if (end > 0 && text.at(end - 1).isHighSurrogate()) --end;
    return text.left(end) + QChar(u'…');
}

// 省略された後半に、前半に現れない別フォントの文字が混ざり得るかを保守的に調べる
unsigned charCategoryMask(QStringView text)
{
    unsigned mask = 0;
    for (const QChar c : text) {
        const char16_t u = c.unicode();
        if (u < 0x80) mask |= 1u;
        else if (u >= 0x3000 && u <= 0x9FFF) mask |= 2u;
        else if (u >= 0xFF00 && u <= 0xFFEF) mask |= 4u;
        else if (u == 0x25B2 || u == 0x25B3 || u == 0x2026) mask |= 8u;
        else mask |= 16u;
    }
    return mask;
}

bool tailMayChangeLineHeight(QStringView full, QStringView elided)
{
    const qsizetype kept = (!elided.isEmpty() && elided.back() == QChar(0x2026))
        ? elided.size() - 1 : elided.size();
    if (kept >= full.size()) return false;
    const unsigned headMask = charCategoryMask(elided);
    const unsigned tailMask = charCategoryMask(full.mid(kept));
    return (tailMask & 16u) != 0 || (tailMask & ~headMask) != 0;
}

// Qt が項目の文字を並べるときの設定（QCommonStylePrivate::viewItemDrawText と同じ）
QTextOption itemTextOption(const QStyleOptionViewItem& option)
{
    QTextOption textOption;
    const bool wrap = option.features.testFlag(QStyleOptionViewItem::WrapText);
    textOption.setWrapMode(wrap ? QTextOption::WordWrap : QTextOption::ManualWrap);
    textOption.setTextDirection(option.direction);
    textOption.setAlignment(QStyle::visualAlignment(option.direction, option.displayAlignment));
    return textOption;
}

// 行の幅を決めて並べる（QCommonStyle の viewItemTextLayout と同じ）
void layoutLines(QTextLayout& layout, int lineWidth)
{
    qreal height = 0;
    layout.beginLayout();
    while (true) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(lineWidth);
        line.setPosition(QPointF(0, height));
        height += line.height();
    }
    layout.endLayout();
}
} // namespace

ItemTextPainter::ItemTextPainter() = default;
ItemTextPainter::~ItemTextPainter() = default;

bool ItemTextPainter::canDrawText(const QStyleOptionViewItem& option)
{
    // 折り返す設定（WrapText）は、1行に収まる文字列だけを自分で描く（prepare で確かめる）
    const QStyleOptionViewItem::ViewItemFeatures unsupported =
        QStyleOptionViewItem::HasDecoration | QStyleOptionViewItem::HasCheckIndicator;
    // 文字の範囲がアイコンの位置に左右されない並べ方だけを扱う（上下に置くと文字の高さで範囲が変わる）
    const bool sideDecoration = option.decorationPosition == QStyleOptionViewItem::Left
        || option.decorationPosition == QStyleOptionViewItem::Right;
    // Qt はフォーカスの枠を文字の範囲に合わせて描くので、フォーカスのある項目は Qt に任せる。
    // U+009C は省略で長さの違う候補を区切る文字（QFontMetrics::elidedText が特別に扱う）
    return (option.features & QStyleOptionViewItem::HasDisplay) && !(option.features & unsupported)
        && !option.text.isEmpty() && option.textElideMode == Qt::ElideRight
        && option.direction == Qt::LeftToRight && sideDecoration
        && !(option.state & QStyle::State_HasFocus)
        && !ItemTextCutter::hasLayoutControl(option.text) && !option.text.contains(QChar(0x9c));
}

void ItemTextPainter::paintFlatCellBackground(QPainter* painter, const QStyleOptionViewItem& option)
{
    QPalette::ColorGroup group = (option.state & QStyle::State_Enabled) ? QPalette::Normal : QPalette::Disabled;
    if (group == QPalette::Normal && !(option.state & QStyle::State_Active)) group = QPalette::Inactive;

    if (option.state & QStyle::State_Selected) {
        painter->fillRect(option.rect, option.palette.brush(group, QPalette::Highlight));
    } else if (option.backgroundBrush.style() != Qt::NoBrush) {
        painter->fillRect(option.rect, option.backgroundBrush);
    } else {
        const QPalette::ColorRole bgRole = (option.features & QStyleOptionViewItem::Alternate)
            ? QPalette::AlternateBase : QPalette::Base;
        painter->fillRect(option.rect, option.palette.brush(group, bgRole));
    }

    if (option.rect.height() > 0) {
        painter->fillRect(QRect(option.rect.left(), option.rect.bottom(), option.rect.width(), 1),
                          TableStyles::rowSeparator());
    }
}

int ItemTextPainter::horizontalTextMargin(const QStyle* style, const QStyleOptionViewItem& option,
                                          const QWidget* widget) const
{
    if (m_cachedMarginStyle != style) {
        m_cachedMarginStyle = style;
        m_cachedHorizontalMargin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &option, widget) + 1;
    }
    return m_cachedHorizontalMargin;
}

void ItemTextPainter::paint(QPainter* painter, const QStyleOptionViewItem& option) const
{
    const QWidget* widget = option.widget;
    const QStyle* style = widget ? widget->style() : QApplication::style();
    const bool flat = (m_cellBackground == CellBackground::FlatRowSeparator);

    const auto drawByQt = [&] {
        QStyleOptionViewItem opt(option);
        if (flat && opt.rect.height() > 1) opt.rect.adjust(0, 0, 0, -1);
        m_cutter.apply(opt);
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);
        if (flat && option.rect.height() > 0) {
            painter->fillRect(QRect(option.rect.left(), option.rect.bottom(), option.rect.width(), 1),
                              TableStyles::rowSeparator());
        }
    };

    if (flat && option.text.isEmpty()
        && !(option.features & (QStyleOptionViewItem::HasDecoration | QStyleOptionViewItem::HasCheckIndicator))
        && !(option.state & QStyle::State_HasFocus)) {
        paintFlatCellBackground(painter, option);
        return;
    }

    if (!canDrawText(option)) {
        drawByQt();
        return;
    }

    QRect lineRect;
    QStyleOptionViewItem frame;
    if (flat) {
        const QRect textRect = option.rect.adjusted(0, 0, 0, -1);
        const int margin = horizontalTextMargin(style, option, widget);
        lineRect = textRect.adjusted(margin, 0, -margin, 0);
    } else {
        // 文字を並べる範囲は Qt と同じく、項目の文字の範囲から左右の余白を除いたもの。
        // アイコン・チェックが無ければ、文字の範囲は文字があるかどうかだけで決まるので、短い文字で求める
        frame = option;
        frame.text = QStringLiteral("M");
        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &frame, widget);
        const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &option, widget) + 1;
        lineRect = textRect.adjusted(margin, 0, -margin, 0);
    }

    const Prepared& prepared = prepare(option, lineRect.width());
    if (!prepared.layout) {
        drawByQt();
        return;
    }

    if (flat) {
        paintFlatCellBackground(painter, option);
    } else {
        // 枠・背景・選択の色は Qt が描く
        frame.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &frame, painter, widget);
    }

    // 文字は Qt と同じ位置・色・切り抜きで描く。縦の位置は、Qt と同じく省略前の（切った）文字列の
    // 配置の大きさで決める
    const QRect layoutRect = QStyle::alignedRect(Qt::LayoutDirectionAuto, option.displayAlignment,
                                                 prepared.textSize, lineRect);
    QPalette::ColorGroup group = (option.state & QStyle::State_Enabled) ? QPalette::Normal : QPalette::Disabled;
    if (group == QPalette::Normal && !(option.state & QStyle::State_Active)) group = QPalette::Inactive;
    const QPalette::ColorRole role =
        (option.state & QStyle::State_Selected) ? QPalette::HighlightedText : QPalette::Text;

    painter->save();
    painter->setClipRect(option.rect, Qt::IntersectClip);
    painter->setPen(option.palette.color(group, role));
    prepared.layout->draw(painter, QPointF(lineRect.x(), layoutRect.top()));
    painter->restore();
}

const ItemTextPainter::Prepared* ItemTextPainter::findPrepared(const QStyleOptionViewItem& option, int lineWidth) const
{
    const int cellWidth = option.rect.width();
    const int alignment = static_cast<int>(option.displayAlignment);
    const bool wrap = option.features.testFlag(QStyleOptionViewItem::WrapText);
    const auto matches = [&](const Prepared& found) {
        return found.lineWidth == lineWidth && found.cellWidth == cellWidth && found.alignment == alignment
            && found.wrap == wrap && found.font == option.font;
    };

    if (const auto it = m_prepared.find(option.text); it != m_prepared.end()) {
        if (matches(it->second)) return &it->second;
        return nullptr;
    }
    if (const auto prevIt = m_previousPrepared.find(option.text); prevIt != m_previousPrepared.end()) {
        if (!matches(prevIt->second)) return nullptr;
        Prepared promoted = std::move(prevIt->second);
        m_previousPrepared.erase(prevIt);
        if (m_prepared.size() >= kMaxPreparedTexts) {
            m_previousPrepared.clear();
            m_previousPrepared.swap(m_prepared);
        }
        return &m_prepared.insert_or_assign(option.text, std::move(promoted)).first->second;
    }
    return nullptr;
}

const ItemTextPainter::Prepared& ItemTextPainter::prepare(const QStyleOptionViewItem& option, int lineWidth) const
{
    if (const Prepared* cached = findPrepared(option, lineWidth)) return *cached;

    if (m_prepared.size() >= kMaxPreparedTexts) {
        m_previousPrepared.clear();
        m_previousPrepared.swap(m_prepared);
    }

    const bool wrap = option.features.testFlag(QStyleOptionViewItem::WrapText);
    Prepared prepared;
    prepared.font = option.font;
    prepared.cellWidth = option.rect.width();
    prepared.lineWidth = lineWidth;
    prepared.alignment = static_cast<int>(option.displayAlignment);
    prepared.wrap = wrap;

    const QTextOption textOption = itemTextOption(option);
    const auto layoutText = [&](const QString& text) {
        auto layout = std::make_unique<QTextLayout>(text, option.font);
        layout->setTextOption(textOption);
        layout->setCacheEnabled(true);  // 描くたびに字形を求め直さない
        layoutLines(*layout, lineWidth);
        return layout;
    };

    // 折り返す設定では全文をそのまま並べて1行に収まるか確かめる
    if (wrap) {
        prepared.layout = layoutText(option.text);
        prepared.textSize = prepared.layout->boundingRect().size().toSize();
        if (prepared.layout->lineCount() != 1 || prepared.layout->lineAt(0).naturalTextWidth() > lineWidth)
            prepared.layout.reset();
        return m_prepared.insert_or_assign(option.text, std::move(prepared)).first->second;
    }

    // 長い1行文字列（読み筋・長いコメント）は、先に QFontMetrics::elidedText で省略することで
    // ItemTextCutter の2重 QTextLayout + 省略前後の2重 QTextLayout を1回にまとめる
    if (option.text.size() >= kDirectElideMinLength && lineWidth > 0) {
        const QString working = clipPreparedText(option.text);
        const QFontMetrics fm(option.font);
        const QString elided = fm.elidedText(working, option.textElideMode, lineWidth);
        if (elided != working) {
            prepared.layout = layoutText(elided);
            prepared.textSize = prepared.layout->boundingRect().size().toSize();
            // 後半に別フォント文字が混ざって行高が変わり得る場合のみ、全文の高さに合わせる
            if (tailMayChangeLineHeight(working, elided)) {
                const auto fullLayout = layoutText(working);
                prepared.textSize = fullLayout->boundingRect().size().toSize();
            }
            return m_prepared.insert_or_assign(option.text, std::move(prepared)).first->second;
        }
        prepared.layout = layoutText(working);
        prepared.textSize = prepared.layout->boundingRect().size().toSize();
        if (prepared.layout->lineCount() > 0 && prepared.layout->lineAt(0).naturalTextWidth() > lineWidth) {
            prepared.layout = layoutText(fm.elidedText(working, option.textElideMode, lineWidth));
        }
        return m_prepared.insert_or_assign(option.text, std::move(prepared)).first->second;
    }

    // 短い文字列（数値列など）はそのまま1回だけ並べて、はみ出したときだけ省略する
    prepared.layout = layoutText(option.text);
    prepared.textSize = prepared.layout->boundingRect().size().toSize();
    const QTextLayout& cutLayout = *prepared.layout;
    const bool elide = cutLayout.lineCount() > 0 && cutLayout.lineAt(0).naturalTextWidth() > lineWidth;
    if (elide)
        prepared.layout = layoutText(QFontMetrics(option.font).elidedText(option.text, option.textElideMode, lineWidth));
    return m_prepared.insert_or_assign(option.text, std::move(prepared)).first->second;
}
