/// @file tablebuttondelegate.h
/// @brief 表のセルを控えめなボタンとして描画する（読み筋の盤面・定跡手の着手と編集など）

#ifndef TABLEBUTTONDELEGATE_H
#define TABLEBUTTONDELEGATE_H

#include "tablestyles.h"

#include <QApplication>
#include <QPainter>
#include <QStyledItemDelegate>

/**
 * @brief 表のセルを控えめなボタンとして描く（文字のないセルはボタンを描かず、押せない行）
 *
 * ボタンの表面は、セルの文字か、盤の印（Face::BoardIcon。セルの文字は自動化 API と読み上げの名前に使う）。
 */
class TableButtonDelegate : public QStyledItemDelegate
{
public:
    /// ボタンの表面
    enum class Face {
        Text,       ///< セルの文字
        BoardIcon,  ///< 盤の印（9マスの格子）
    };

    explicit TableButtonDelegate(QObject* parent = nullptr, Face face = Face::Text)
        : QStyledItemDelegate(parent)
        , m_face(face)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (m_face == Face::Text) {
            const QString label = index.data(Qt::DisplayRole).toString();
            if (label.isEmpty()) return QStyledItemDelegate::sizeHint(option, index);
            return QSize(option.fontMetrics.horizontalAdvance(label) + 24, option.fontMetrics.height() + 12);
        }
        const int side = option.fontMetrics.height();
        return QSize(side + 20, side + 4);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        QStyleOptionViewItem cell(option);
        initStyleOption(&cell, index);
        const QString label = cell.text;
        cell.text.clear();
        const QStyle* style = cell.widget ? cell.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, cell.widget);
        // 文字のないセルはボタンを描かない（押せない行）
        if (label.isEmpty()) return;

        const bool enabled = (cell.state & QStyle::State_Enabled) && (index.flags() & Qt::ItemIsEnabled);
        const bool emphasized = enabled && (cell.state & (QStyle::State_MouseOver | QStyle::State_Selected
                                                          | QStyle::State_HasFocus));
        const QRect rect = cell.rect.adjusted(4, 2, -4, -2);
        painter->save();
        painter->setClipRect(cell.rect);
        painter->setRenderHint(QPainter::Antialiasing);
        if (!enabled) {
            painter->setPen(QColor(0xe0, 0xe4, 0xe8));
            painter->setBrush(QColor(0xf1, 0xf3, 0xf5));
        } else {
            painter->setPen(emphasized ? TableStyles::selectionAccent() : QColor(0xcc, 0xd4, 0xdc));
            painter->setBrush(emphasized ? TableStyles::selectionBackground() : QColor(0xf7, 0xf8, 0xfa));
        }
        painter->drawRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        painter->setPen(enabled ? TableStyles::selectionText() : QColor(0x8c, 0x96, 0xa0));
        if (m_face == Face::BoardIcon) {
            drawBoardIcon(painter, rect);
        } else {
            painter->setFont(cell.font);
            painter->drawText(rect, Qt::AlignCenter,
                              cell.fontMetrics.elidedText(label, Qt::ElideRight, rect.width() - 4));
        }
        painter->restore();
    }

private:
    /// 盤の印（外枠と縦横2本ずつの線）を rect の中央に描く
    static void drawBoardIcon(QPainter* painter, const QRect& rect)
    {
        const qreal side = qMax<qreal>(8, qMin(rect.width(), rect.height()) - 8);
        const QRectF board(rect.center().x() - side / 2 + 0.5, rect.center().y() - side / 2 + 0.5, side, side);
        QPen pen = painter->pen();
        pen.setWidthF(1.2);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(board, 1.5, 1.5);
        for (int i = 1; i < 3; ++i) {
            const qreal x = board.left() + board.width() * i / 3;
            const qreal y = board.top() + board.height() * i / 3;
            painter->drawLine(QPointF(x, board.top()), QPointF(x, board.bottom()));
            painter->drawLine(QPointF(board.left(), y), QPointF(board.right(), y));
        }
    }

    Face m_face = Face::Text;
};

#endif // TABLEBUTTONDELEGATE_H
