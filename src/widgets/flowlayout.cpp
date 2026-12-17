/// @file flowlayout.cpp
/// @brief フローレイアウトクラスの実装

#include "flowlayout.h"
#include <QWidget>

#include <utility>

FlowLayout::FlowLayout(QWidget *parent, int margin, int hSpacing, int vSpacing)
    : QLayout(parent), m_hSpace(hSpacing), m_vSpace(vSpacing)
{
    setContentsMargins(margin, margin, margin, margin);
}

FlowLayout::FlowLayout(int margin, int hSpacing, int vSpacing)
    : m_hSpace(hSpacing), m_vSpace(vSpacing)
{
    setContentsMargins(margin, margin, margin, margin);
}

FlowLayout::~FlowLayout()
{
    // NOTE: Manual delete required because QLayoutItem is not a QObject
    // and cannot use parent ownership or unique_ptr with QLayout's API contract
    QLayoutItem *item;
    while ((item = takeAt(0)))
        delete item;
}

void FlowLayout::addItem(QLayoutItem *item)
{
    m_itemList.append(item);
}

int FlowLayout::horizontalSpacing() const
{
    if (m_hSpace >= 0) {
        return m_hSpace;
    } else {
        return smartSpacing(QStyle::PM_LayoutHorizontalSpacing);
    }
}

int FlowLayout::verticalSpacing() const
{
    if (m_vSpace >= 0) {
        return m_vSpace;
    } else {
        return smartSpacing(QStyle::PM_LayoutVerticalSpacing);
    }
}

int FlowLayout::count() const
{
    return static_cast<int>(m_itemList.size());
}

QLayoutItem *FlowLayout::itemAt(int index) const
{
    return m_itemList.value(index);
}

QLayoutItem *FlowLayout::takeAt(int index)
{
    if (index >= 0 && index < m_itemList.size())
        return m_itemList.takeAt(index);
    return nullptr;
}

Qt::Orientations FlowLayout::expandingDirections() const
{
    return {};
}

bool FlowLayout::hasHeightForWidth() const
{
    return true;
}

int FlowLayout::heightForWidth(int width) const
{
    int height = doLayout(QRect(0, 0, width, 0), true);
    return height;
}

void FlowLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    doLayout(rect, false);
}

QSize FlowLayout::sizeHint() const
{
    return minimumSize();
}

QSize FlowLayout::minimumSize() const
{
    QSize size;
    for (const QLayoutItem *item : std::as_const(m_itemList))
        size = size.expandedTo(item->minimumSize());

    const QMargins margins = contentsMargins();
    size += QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
    return size;
}

void FlowLayout::setUniformColumns(bool uniform)
{
    if (m_uniformColumns == uniform) return;
    m_uniformColumns = uniform;
    invalidate();
}

void FlowLayout::setCenterLines(bool center)
{
    if (m_centerLines == center) return;
    m_centerLines = center;
    invalidate();
}

int FlowLayout::doLayout(const QRect &rect, bool testOnly) const
{
    if (m_uniformColumns) return doUniformLayout(rect, testOnly);
    int left, top, right, bottom;
    getContentsMargins(&left, &top, &right, &bottom);
    QRect effectiveRect = rect.adjusted(+left, +top, -right, -bottom);
    int x = effectiveRect.x();
    int y = effectiveRect.y();
    int lineHeight = 0;

    // 行の高さが決まってから置く（縦の中央にそろえるときは行の高さが要る）
    // 各項目の sizeHint() を1回だけ取得して使い回す
    struct PlacedItem {
        QLayoutItem *item;
        int x;
        QSize hint;
    };
    QList<PlacedItem> line;
    const auto placeLine = [this, testOnly, &line](int lineY, int height) {
        if (!testOnly) {
            for (const PlacedItem &entry : std::as_const(line)) {
                const int offset = m_centerLines ? (height - entry.hint.height()) / 2 : 0;
                entry.item->setGeometry(QRect(QPoint(entry.x, lineY + offset), entry.hint));
            }
        }
        line.clear();
    };

    for (QLayoutItem *item : std::as_const(m_itemList)) {
        if (item->isEmpty()) continue;
        const QWidget *wid = item->widget();
        int spaceX = horizontalSpacing();
        if (spaceX == -1)
            spaceX = wid->style()->layoutSpacing(
                QSizePolicy::PushButton, QSizePolicy::PushButton, Qt::Horizontal);
        int spaceY = verticalSpacing();
        if (spaceY == -1)
            spaceY = wid->style()->layoutSpacing(
                QSizePolicy::PushButton, QSizePolicy::PushButton, Qt::Vertical);

        const QSize hint = item->sizeHint();
        int nextX = x + hint.width() + spaceX;
        if (nextX - spaceX > effectiveRect.right() && lineHeight > 0) {
            placeLine(y, lineHeight);
            x = effectiveRect.x();
            y = y + lineHeight + spaceY;
            nextX = x + hint.width() + spaceX;
            lineHeight = 0;
        }

        line.append({item, x, hint});
        x = nextX;
        lineHeight = qMax(lineHeight, hint.height());
    }
    placeLine(y, lineHeight);
    return y + lineHeight - rect.y() + bottom;
}

int FlowLayout::doUniformLayout(const QRect &rect, bool testOnly) const
{
    int left, top, right, bottom;
    getContentsMargins(&left, &top, &right, &bottom);
    const QRect effectiveRect = rect.adjusted(+left, +top, -right, -bottom);
    struct UniformItem {
        QLayoutItem *item;
        QSize hint;
    };
    QList<UniformItem> items;
    items.reserve(m_itemList.size());
    int itemWidth = 0;
    for (QLayoutItem *item : std::as_const(m_itemList)) {
        if (item->isEmpty()) continue;
        const QSize hint = item->sizeHint();
        items.append({item, hint});
        itemWidth = qMax(itemWidth, hint.width());
    }
    if (items.isEmpty()) return top + bottom;
    const QWidget *first = items.constFirst().item->widget();
    int spaceX = horizontalSpacing();
    if (spaceX == -1 && first)
        spaceX = first->style()->layoutSpacing(QSizePolicy::PushButton, QSizePolicy::PushButton, Qt::Horizontal);
    int spaceY = verticalSpacing();
    if (spaceY == -1 && first)
        spaceY = first->style()->layoutSpacing(QSizePolicy::PushButton, QSizePolicy::PushButton, Qt::Vertical);
    spaceX = qMax(0, spaceX);
    spaceY = qMax(0, spaceY);

    // 入るだけの列に分け、余った幅は列に等しく配る（1列に入らない幅では、項目の幅のままはみ出す）
    const int columns = qMax(1, (effectiveRect.width() + spaceX) / (itemWidth + spaceX));
    const int columnWidth = qMax(itemWidth, (effectiveRect.width() - (columns - 1) * spaceX) / columns);
    int y = effectiveRect.y();
    int lineHeight = 0;
    for (qsizetype index = 0; index < items.size(); ++index) {
        const int column = static_cast<int>(index % columns);
        if (column == 0 && index > 0) {
            y += lineHeight + spaceY;
            lineHeight = 0;
        }
        const UniformItem &entry = items.at(index);
        const int height = entry.hint.height();
        if (!testOnly)
            entry.item->setGeometry(QRect(effectiveRect.x() + column * (columnWidth + spaceX), y, columnWidth, height));
        lineHeight = qMax(lineHeight, height);
    }
    return y + lineHeight - rect.y() + bottom;
}

int FlowLayout::smartSpacing(QStyle::PixelMetric pm) const
{
    QObject *parent = this->parent();
    if (!parent) {
        return -1;
    } else if (parent->isWidgetType()) {
        QWidget *pw = static_cast<QWidget *>(parent);
        return pw->style()->pixelMetric(pm, nullptr, pw);
    } else {
        return static_cast<QLayout *>(parent)->spacing();
    }
}
