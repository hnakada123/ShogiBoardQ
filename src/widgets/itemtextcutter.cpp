/// @file itemtextcutter.cpp
/// @brief 表の項目の長い文字列を短く切る処理の実装

#include "itemtextcutter.h"

#include <QFontMetrics>
#include <QStyleOptionViewItem>
#include <QTextLayout>

namespace {
// これより短い文字列は切らない（切る位置を覚える手間の方が大きい）
constexpr int kMinimumLength = 32;
// 覚えておく文字列の数の上限（思考表・棋譜欄の行数より十分多い）
constexpr int kMaxCachedTexts = 1024;
// QTextLayout / Qt 描画へ渡す 1 セルの上限文字数（制御文字を含む超長文による DoS を防ぐ。M-8）
constexpr qsizetype kMaxLayoutChars = 2048;

QString clipForLayout(const QString& text)
{
    if (text.size() <= kMaxLayoutChars) return text;
    qsizetype end = kMaxLayoutChars;
    if (end > 0 && text.at(end - 1).isHighSurrogate()) --end;
    return text.left(end);
}

// Qt の項目の描画と同じく、折り返さずに1行に並べる
QTextLine layoutSingleLine(QTextLayout& layout, int width)
{
    QTextOption option;
    option.setWrapMode(QTextOption::ManualWrap);
    layout.setTextOption(option);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    line.setLineWidth(width);
    layout.endLayout();
    return line;
}

// 表示幅 width のセルで、省略の結果を変えずに切れる位置（切れなければ -1）
int cutPosition(const QString& text, const QFont& font, int width)
{
    // 省略の位置は表示幅の内側で決まる。切った所の字形の幅の違い（隣の文字との詰め）が
    // 届かないよう、表示幅より最大の文字幅の数個分先で切る。
    const int limit = width + 4 * QFontMetrics(font).maxWidth();
    QTextLayout full(text, font);
    const QTextLine fullLine = layoutSingleLine(full, width);
    if (fullLine.naturalTextWidth() <= limit) return -1;
    const int length = fullLine.xToCursor(limit);
    if (length <= 0 || length >= text.size()) return -1;

    // 切った後ろにだけ別のフォントの文字があると行の高さが変わり、縦の位置がずれる。
    // 切った文字列が表示幅に収まると省略されなくなる。どちらの場合も切らない。
    QTextLayout head(text.left(length), font);
    const QTextLine headLine = layoutSingleLine(head, width);
    if (headLine.height() != fullLine.height() || headLine.naturalTextWidth() <= width) return -1;
    return length;
}
} // namespace

void ItemTextCutter::apply(QStyleOptionViewItem& option) const
{
    if ((option.features & QStyleOptionViewItem::HasDisplay)
        && !(option.features & QStyleOptionViewItem::WrapText)
        && option.textElideMode == Qt::ElideRight && option.direction == Qt::LeftToRight) {
        option.text = textForWidth(option.text, option.font, option.rect.width());
    }
}

// 改行や書字方向の制御文字があると、Qt は行の分け方や省略の仕方を変えるので切らない
bool ItemTextCutter::hasLayoutControl(const QString& text)
{
    for (const QChar c : text) {
        const char16_t u = c.unicode();
        if (u == u'\n' || u == u'\r' || u == QChar::LineSeparator || u == QChar::ParagraphSeparator
            || u == 0x200e || u == 0x200f || (u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069))
            return true;
    }
    return false;
}

QString ItemTextCutter::textForWidth(const QString& text, const QFont& font, int width) const
{
    const bool overLimit = text.size() > kMaxLayoutChars;
    const QString working = overLimit ? clipForLayout(text) : text;
    if (working.size() < kMinimumLength || width <= 0 || hasLayoutControl(working)) {
        return overLimit ? (working + QChar(u'…')) : working;
    }

    // 書体は文字列の形（QFont::key）にせず、そのまま比べる（描くたびに呼ばれるので）
    const auto it = m_cuts.constFind(working);
    int length = 0;
    if (it != m_cuts.cend() && it->font == font && it->width == width) {
        length = it->length;
    } else {
        if (m_cuts.size() >= kMaxCachedTexts) m_cuts.clear();
        length = cutPosition(working, font, width);
        m_cuts.insert(working, Cut{font, width, length});
    }
    if (length >= 0) return working.left(length);
    return overLimit ? (working + QChar(u'…')) : working;
}
