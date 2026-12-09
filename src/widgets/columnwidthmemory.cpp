/// @file columnwidthmemory.cpp
/// @brief 利用者が決めた表の列幅の覚えと保存の実装

#include "columnwidthmemory.h"

#include <QEvent>
#include <QHeaderView>
#include <QMouseEvent>

ColumnWidthMemory::ColumnWidthMemory(QHeaderView* header, const ListSetting<int>& setting, int columns)
    : QObject(header)
    , m_header(header)
    , m_viewport(header->viewport())
    , m_setting(setting)
{
    load(columns);
    header->installEventFilter(this);
    if (m_viewport) m_viewport->installEventFilter(this);
    connect(header, &QHeaderView::sectionResized, this, &ColumnWidthMemory::onSectionResized);
}

void ColumnWidthMemory::load(int columns)
{
    m_widths = m_setting();
    m_widths.resize(columns);   // 足りない列は自動、多い分は捨てる
    for (int& width : m_widths) width = qMax(0, width);
}

void ColumnWidthMemory::reload()
{
    load(static_cast<int>(m_widths.size()));
}

int ColumnWidthMemory::widthOr(int column, int automatic) const
{
    const int width = userWidth(column);
    return width > 0 ? width : automatic;
}

bool ColumnWidthMemory::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_header || (m_viewport && watched == m_viewport)) {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
            if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) m_mouseOperating = true;
            break;
        case QEvent::MouseMove:
            if (static_cast<QMouseEvent*>(event)->buttons() & Qt::LeftButton) m_mouseOperating = true;
            break;
        case QEvent::MouseButtonRelease:
        case QEvent::FocusOut:
            m_mouseOperating = false;
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

void ColumnWidthMemory::onSectionResized(int column, int, int newSize)
{
    if (!m_mouseOperating) return;
    if (column < 0 || column >= m_widths.size() || newSize <= 0) return;
    // 伸び縮みする最後の列は、境目のドラッグで隣の列と一緒に変わるだけなので覚えない
    if (m_header->stretchLastSection() && column == m_header->count() - 1) return;
    m_widths[column] = newSize;
    m_setting.set(m_widths);
    emit userWidthChanged(column);
}
