#ifndef CONTENTHEIGHTLISTWIDGET_H
#define CONTENTHEIGHTLISTWIDGET_H

/// @file contentheightlistwidget.h
/// @brief 折り返した項目がすべて見える高さを推奨の高さにする一覧

#include <QListWidget>

/**
 * @brief 項目を並べ直すたびに、中身の高さを推奨の高さとして知らせる一覧
 *
 * QAbstractScrollArea::AdjustToContents は、項目を入れ替えたときに折り返した後の高さへ追従せず、
 * 前の中身の高さが残って文が切れる。上限（maximumHeight）を超えた分は一覧の中でスクロールする。
 */
class ContentHeightListWidget : public QListWidget
{
    Q_OBJECT

public:
    using QListWidget::QListWidget;

    void doItemsLayout() override
    {
        QListWidget::doItemsLayout();
        const int height = contentsSize().height() + 2 * frameWidth();
        if (height == m_contentHeight) return;
        m_contentHeight = height;
        updateGeometry();
    }

    QSize sizeHint() const override { return {QListWidget::sizeHint().width(), m_contentHeight}; }

private:
    int m_contentHeight = 0;
};

#endif // CONTENTHEIGHTLISTWIDGET_H
