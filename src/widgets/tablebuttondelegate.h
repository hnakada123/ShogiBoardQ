/// @file tablebuttondelegate.h
/// @brief 表のセルを控えめなボタンとして描画する（読み筋の盤面・定跡手の着手と編集など）

#ifndef TABLEBUTTONDELEGATE_H
#define TABLEBUTTONDELEGATE_H

#include "itemtextpainter.h"
#include "tablestyles.h"

#include <QApplication>
#include <QPainter>
#include <QPixmap>
#include <QStyleOptionFocusRect>
#include <QStyledItemDelegate>
#include <cmath>
#include <vector>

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

    void setCellBackground(ItemTextPainter::CellBackground mode) { m_cellBackground = mode; }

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
        paintCellBackground(painter, cell);
        // 文字のないセルはボタンを描かない（押せない行）
        if (label.isEmpty()) return;

        const QRect rect = cell.rect.adjusted(4, 2, -4, -2);
        if (rect.width() <= 0 || rect.height() <= 0) return;

        const bool enabled = (cell.state & QStyle::State_Enabled) && (index.flags() & Qt::ItemIsEnabled);
        const bool emphasized = enabled && (cell.state & (QStyle::State_MouseOver | QStyle::State_Selected
                                                          | QStyle::State_HasFocus));
        const int state = !enabled ? 0 : (emphasized ? 2 : 1);
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        const QPixmap& pixmap = cachedButtonPixmap(rect.size(), dpr, cell.font, label, state);
        painter->drawPixmap(rect.topLeft(), pixmap);
    }

private:
    struct CachedButton {
        QSize size;
        int dprMilli = 0;
        int state = 0;
        QFont font;
        QString label;
        QPixmap pixmap;
    };

    void paintCellBackground(QPainter* painter, const QStyleOptionViewItem& cell) const
    {
        if (m_cellBackground == ItemTextPainter::CellBackground::FlatRowSeparator) {
            ItemTextPainter::paintFlatCellBackground(painter, cell);
            if (cell.state & QStyle::State_HasFocus) {
                const QStyle* style = cell.widget ? cell.widget->style() : QApplication::style();
                QStyleOptionFocusRect focusOpt;
                focusOpt.QStyleOption::operator=(cell);
                focusOpt.rect = cell.rect.adjusted(0, 0, 0, -1);
                focusOpt.state |= QStyle::State_KeyboardFocusChange | QStyle::State_Item;
                const QPalette::ColorGroup cg = (cell.state & QStyle::State_Enabled)
                    ? QPalette::Normal : QPalette::Disabled;
                focusOpt.backgroundColor = cell.palette.color(cg, (cell.state & QStyle::State_Selected)
                                                                  ? QPalette::Highlight : QPalette::Base);
                style->drawPrimitive(QStyle::PE_FrameFocusRect, &focusOpt, painter, cell.widget);
            }
            return;
        }
        const QStyle* style = cell.widget ? cell.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, cell.widget);
    }

    const QPixmap& cachedButtonPixmap(const QSize& size, qreal dpr, const QFont& font,
                                      const QString& label, int state) const
    {
        constexpr std::size_t kMaxCachedButtons = 24;
        const int dprMilli = qRound(dpr * 1000.0);
        const bool usesText = (m_face == Face::Text);
        for (const CachedButton& entry : m_cache) {
            if (entry.state == state && entry.dprMilli == dprMilli && entry.size == size
                && (!usesText || (entry.label == label && entry.font == font))) {
                return entry.pixmap;
            }
        }
        if (m_cache.size() >= kMaxCachedButtons) m_cache.clear();

        CachedButton entry;
        entry.size = size;
        entry.dprMilli = dprMilli;
        entry.state = state;
        if (usesText) {
            entry.font = font;
            entry.label = label;
        }
        entry.pixmap = renderButtonPixmap(size, dpr, font, label, state);
        m_cache.push_back(std::move(entry));
        return m_cache.back().pixmap;
    }

    QPixmap renderButtonPixmap(const QSize& size, qreal dpr, const QFont& font,
                               const QString& label, int state) const
    {
        const int physW = qMax(1, static_cast<int>(std::ceil(size.width() * dpr)));
        const int physH = qMax(1, static_cast<int>(std::ceil(size.height() * dpr)));
        QPixmap pm(physW, physH);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);

        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const bool enabled = (state != 0);
        const bool emphasized = (state == 2);
        if (!enabled) {
            p.setPen(QColor(0xe0, 0xe4, 0xe8));
            p.setBrush(QColor(0xf1, 0xf3, 0xf5));
        } else {
            p.setPen(emphasized ? TableStyles::selectionAccent() : QColor(0xcc, 0xd4, 0xdc));
            p.setBrush(emphasized ? TableStyles::selectionBackground() : QColor(0xf7, 0xf8, 0xfa));
        }
        const QRect local(QPoint(0, 0), size);
        p.drawRoundedRect(QRectF(local).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        p.setPen(enabled ? TableStyles::selectionText() : QColor(0x8c, 0x96, 0xa0));
        if (m_face == Face::BoardIcon) {
            drawBoardIcon(&p, local);
        } else {
            p.setFont(font);
            const QFontMetrics fm(font);
            p.drawText(local, Qt::AlignCenter,
                       fm.elidedText(label, Qt::ElideRight, local.width() - 4));
        }
        return pm;
    }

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
    ItemTextPainter::CellBackground m_cellBackground = ItemTextPainter::CellBackground::Styled;
    mutable std::vector<CachedButton> m_cache;
};

#endif // TABLEBUTTONDELEGATE_H
