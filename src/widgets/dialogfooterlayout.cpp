/// @file dialogfooterlayout.cpp
/// @brief ダイアログ下段の操作列（補助部品＋決定ボタン列）の二段折り返しフッターレイアウト実装

#include "dialogfooterlayout.h"

#include <QBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLayout>
#include <QScreen>
#include <QStyle>
#include <QWidget>

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace DialogUtils {

namespace {

/// 幅が足りないと左の操作（A-/A+）と右の決定ボタンを二段にするフッターレイアウト。
/// 横並びの最小幅をウィンドウに強制しないため、縮小後も折り返せる。
class DialogFooterLayout final : public QLayout
{
public:
    DialogFooterLayout()
    {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(10);
    }

    void setPreferSingleRow(bool prefer) { m_preferSingleRow = prefer; }
    void addItem(QLayoutItem* item) override { m_items.emplace_back(item); }
    int count() const override { return static_cast<int>(m_items.size()); }

    QLayoutItem* itemAt(int index) const override
    {
        return index >= 0 && index < count() ? m_items[static_cast<std::size_t>(index)].get() : nullptr;
    }

    QLayoutItem* takeAt(int index) override
    {
        if (index < 0 || index >= count()) return nullptr;
        auto item = std::move(m_items[static_cast<std::size_t>(index)]);
        m_items.erase(m_items.begin() + index);
        return item.release();
    }

    QSize minimumSize() const override
    {
        QSize size;
        for (const auto& item : m_items) size = size.expandedTo(item->minimumSize());
        // QMessageBox は最小の幅で大きさを決めるため、短い文でも一段に並ぶよう一段分の幅を最小にする。
        // 画面の半分を超える大きな文字では二段に折り返す
        if (m_preferSingleRow && count() == 2) {
            const QWidget* widget = parentWidget();
            const QScreen* screen = widget ? widget->screen() : nullptr;
            const int singleRow = sizeHint().width();
            if (screen && singleRow <= screen->availableGeometry().width() / 2)
                size.setWidth(qMax(size.width(), singleRow));
        }
        return size;
    }

    QSize sizeHint() const override
    {
        if (count() != 2) return minimumSize();
        const auto first = itemAt(0)->sizeHint();
        const auto last = itemAt(1)->sizeHint();
        return {first.width() + spacing() + last.width(), qMax(first.height(), last.height())};
    }

    /// 縦には伸びない（余白はこの段ではなく本文側へ配分する）
    Qt::Orientations expandingDirections() const override { return Qt::Horizontal; }
    bool hasHeightForWidth() const override { return true; }

    int heightForWidth(int width) const override
    {
        if (count() != 2) return minimumSize().height();
        const int first = itemAt(0)->sizeHint().height();
        const int last = itemAt(1)->sizeHint().height();
        return width >= sizeHint().width() ? qMax(first, last) : first + spacing() + last;
    }

    void setGeometry(const QRect& rect) override
    {
        QLayout::setGeometry(rect);
        if (count() != 2) return;
        const auto first = itemAt(0)->sizeHint();
        const auto last = itemAt(1)->sizeHint();
        const bool fits = rect.width() >= sizeHint().width();
        const QRect fontRect(rect.x(), rect.y() + (fits ? (rect.height() - first.height()) / 2 : 0),
                             fits ? first.width() : rect.width(), first.height());
        const QRect actionsRect(fits ? rect.x() + first.width() + spacing() : rect.x(),
                                fits ? rect.y() + (rect.height() - last.height()) / 2 : rect.y() + first.height() + spacing(),
                                fits ? rect.width() - first.width() - spacing() : rect.width(), last.height());
        const auto direction = parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight;
        itemAt(0)->setGeometry(QStyle::visualRect(direction, rect, fontRect));
        itemAt(1)->setGeometry(QStyle::visualRect(direction, rect, actionsRect));
    }

private:
    std::vector<std::unique_ptr<QLayoutItem>> m_items;
    bool m_preferSingleRow = false;
};

} // namespace

DialogFooterAttachment attachDialogFooter(QDialog* dialog, QWidget* leftWidget, bool preferSingleRow)
{
    if (!dialog || !leftWidget) return {};
    if (auto* box = qobject_cast<QBoxLayout*>(dialog->layout())) {
        auto* last = box->count() ? box->itemAt(box->count() - 1) : nullptr;
        auto* actions = last ? qobject_cast<QDialogButtonBox*>(last->widget()) : nullptr;
        if (actions) {
            box->removeWidget(actions);
            auto* footer = new DialogFooterLayout;
            footer->setPreferSingleRow(preferSingleRow);
            footer->addWidget(leftWidget);
            footer->addWidget(actions);
            box->addLayout(footer);
            return {true, footer};
        }
        if (last && qobject_cast<QHBoxLayout*>(last->layout())) {
            static_cast<QHBoxLayout*>(last->layout())->insertWidget(0, leftWidget);
        } else {
            box->insertWidget(qMax(0, box->count() - 1), leftWidget);
        }
        return {true, nullptr};
    }
    if (auto* grid = qobject_cast<QGridLayout*>(dialog->layout())) {
        // QMessageBox は決定ボタンを最下段に置くので、その位置で補助操作と並べる
        auto* actions = dialog->findChild<QDialogButtonBox*>(QString(), Qt::FindDirectChildrenOnly);
        const int index = actions ? grid->indexOf(actions) : -1;
        if (index >= 0) {
            int row = 0, column = 0, rowSpan = 0, columnSpan = 0;
            grid->getItemPosition(index, &row, &column, &rowSpan, &columnSpan);
            grid->removeWidget(actions);
            auto* footer = new DialogFooterLayout;
            footer->setPreferSingleRow(preferSingleRow);
            footer->addWidget(leftWidget);
            footer->addWidget(actions);
            grid->addLayout(footer, row, column, rowSpan, columnSpan);
            return {true, footer};
        }
        grid->addWidget(leftWidget, grid->rowCount(), 0, 1, grid->columnCount());
        return {true, nullptr};
    }
    return {};
}

} // namespace DialogUtils
