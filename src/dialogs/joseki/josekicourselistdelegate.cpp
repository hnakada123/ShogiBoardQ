/// @file josekicourselistdelegate.cpp
/// @brief 定跡学習のコース一覧の行の描画の実装

#include "josekicourselistdelegate.h"
#include "themecolors.h"

#include "apptheme.h"
#include "tablestyles.h"

#include <QApplication>
#include <QPainter>

namespace {

constexpr int kMarginX = 8;
constexpr int kMarginY = 5;
constexpr int kLineGap = 2;
constexpr int kPillPadding = 6;

} // namespace

void JosekiCourseListDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                     const QModelIndex& index) const
{
    namespace Colors = AppTheme::Colors;
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    const QString title = opt.text;
    painter->save();

    if (index.data(IsHeaderRole).toBool()) {
        QFont font = opt.font;
        font.setBold(true);
        painter->setFont(font);
        painter->setPen(AppTheme::shade(QColor(Colors::kMutedText)));
        const QRect area = opt.rect.adjusted(kMarginX, kMarginY, -kMarginX, -kMarginY / 2);
        painter->drawText(area, Qt::AlignLeft | Qt::AlignBottom,
                          QFontMetrics(font).elidedText(title, Qt::ElideRight, area.width()));
        painter->restore();
        return;
    }

    // 選択の色はスタイルによって濃さが違い、文字色と合わないことがあるので、表と同じ色で自分で塗る
    const bool selected = opt.state.testFlag(QStyle::State_Selected);
    if (selected) {
        painter->fillRect(opt.rect, TableStyles::selectionBackground());
        painter->fillRect(QRect(opt.rect.topLeft(), QSize(3, opt.rect.height())), TableStyles::selectionAccent());
    } else {
        opt.text.clear();
        const QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);
    }

    const QColor text = selected ? TableStyles::selectionText() : opt.palette.color(QPalette::Text);
    const QColor sub = selected ? text : AppTheme::shade(QColor(Colors::kMutedText));
    const QFontMetrics fm(opt.font);
    const QRect area = opt.rect.adjusted(kMarginX, kMarginY, -kMarginX, -kMarginY);
    painter->setFont(opt.font);
    painter->setPen(text);
    painter->drawText(QRect(area.left(), area.top(), area.width(), fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                      fm.elidedText(title, Qt::ElideRight, area.width()));

    const QRect second(area.left(), area.top() + fm.height() + kLineGap, area.width(), fm.height());
    const QString progress = index.data(ProgressRole).toString();
    painter->setPen(sub);
    painter->drawText(second, Qt::AlignRight | Qt::AlignVCenter, progress);
    painter->drawText(second, Qt::AlignLeft | Qt::AlignVCenter, index.data(DifficultyRole).toString());

    const QString due = index.data(DueRole).toString();
    if (!due.isEmpty()) {
        const int width = fm.horizontalAdvance(due) + 2 * kPillPadding;
        const QRect pill(second.right() + 1 - fm.horizontalAdvance(progress) - kMarginX - width, second.top(), width,
                         second.height());
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(AppTheme::shade(QColor(Colors::kWarningBannerBorder)));
        painter->setBrush(AppTheme::shade(QColor(Colors::kWarningBannerBg)));
        painter->drawRoundedRect(QRectF(pill).adjusted(0.5, 0.5, -0.5, -0.5), pill.height() / 2.0, pill.height() / 2.0);
        painter->setPen(AppTheme::shade(QColor(Colors::kWarningBannerText)));
        painter->drawText(pill, Qt::AlignCenter, due);
    }
    painter->restore();
}

QSize JosekiCourseListDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    const int line = QFontMetrics(opt.font).height();
    // 幅は一覧に合わせる（収まらない名前は省略する）ので、中身からは決めない
    if (index.data(IsHeaderRole).toBool()) return {0, line + 2 * kMarginY + kMarginY / 2};
    return {0, 2 * line + kLineGap + 2 * kMarginY};
}
