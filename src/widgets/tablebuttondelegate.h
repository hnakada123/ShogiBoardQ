/// @file tablebuttondelegate.h
/// @brief 表のセルを控えめなボタンとして描画する（読み筋の盤面・定跡手の着手と編集など）

#ifndef TABLEBUTTONDELEGATE_H
#define TABLEBUTTONDELEGATE_H

#include "themecolors.h"
#include "boardicon.h"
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
        BoardIcon,  ///< 盤の印（9マスの格子。BoardIcon）
    };

    explicit TableButtonDelegate(QObject* parent = nullptr, Face face = Face::Text)
        : QStyledItemDelegate(parent)
        , m_face(face)
    {
    }

    void setCellBackground(ItemTextPainter::CellBackground mode) { m_cellBackground = mode; }

    /// 盤の印の一辺（ボタンの大きさから決める）。上下左右に kBoardIconMargin 以上の余白を残して収まる、
    /// マスの幅が整数の最大の大きさ。「余白を引いて四捨五入」で決めると、行の高さが1ピクセル違うだけで
    /// （日本語と英語の画面の書体の違い）印が1段（3ピクセル）小さくなる
    static int boardIconSide(const QSize& button)
    {
        const int room = qMin(button.width(), button.height()) - 2 * kBoardIconMargin;
        return qMax(2, room / 3) * 3;
    }

    /// 盤の印のボタンを置く行の高さの下限。印のマスの幅が3ピクセル（一辺 9）になる高さで、これより低いと線で
    /// 埋まって格子に見えない（macOS の日本語の画面は、文字の高さだけで決めると行が 17 ピクセルになる）。
    /// 行の高さを自分で決める表が使い、内容に合わせる表には sizeHint で伝わる
    static constexpr int minimumBoardRowHeight()
    {
        constexpr int side = 3 * 3;
        constexpr int line = 1;
        return side + line + 2 * kBoardIconMargin + 2 * kVerticalInset;
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (m_face == Face::Text) {
            const QString label = index.data(Qt::DisplayRole).toString();
            if (label.isEmpty()) return QStyledItemDelegate::sizeHint(option, index);
            return QSize(option.fontMetrics.horizontalAdvance(label) + 24, option.fontMetrics.height() + 12);
        }
        const int side = option.fontMetrics.height();
        return QSize(side + 20, qMax(side + 2 * kVerticalInset, minimumBoardRowHeight()));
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

        const QRect rect = cell.rect.adjusted(4, kVerticalInset, -4, -kVerticalInset);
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
    /// 盤の印とボタンの枠の間に残す余白の下限
    static constexpr int kBoardIconMargin = 3;
    /// セルの上下の端とボタンの間
    static constexpr int kVerticalInset = 2;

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
            p.setPen(AppTheme::shade(QColor(0xe0, 0xe4, 0xe8)));
            p.setBrush(AppTheme::shade(QColor(0xf1, 0xf3, 0xf5)));
        } else {
            p.setPen(emphasized ? TableStyles::selectionAccent() : AppTheme::shade(QColor(0xcc, 0xd4, 0xdc)));
            p.setBrush(emphasized ? TableStyles::selectionBackground() : AppTheme::shade(QColor(0xf7, 0xf8, 0xfa)));
        }
        const QRect local(QPoint(0, 0), size);
        p.drawRoundedRect(QRectF(local).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        p.setPen(enabled ? TableStyles::selectionText() : AppTheme::shade(QColor(0x8c, 0x96, 0xa0)));
        if (m_face == Face::BoardIcon) {
            // 盤の印（表の外のボタンと同じ形）
            BoardIcon::paintCentered(&p, QRectF(local), boardIconSide(size), 1.2);
        } else {
            p.setFont(font);
            const QFontMetrics fm(font);
            p.drawText(local, Qt::AlignCenter,
                       fm.elidedText(label, Qt::ElideRight, local.width() - 4));
        }
        return pm;
    }

    Face m_face = Face::Text;
    ItemTextPainter::CellBackground m_cellBackground = ItemTextPainter::CellBackground::Styled;
    mutable std::vector<CachedButton> m_cache;
};

#endif // TABLEBUTTONDELEGATE_H
