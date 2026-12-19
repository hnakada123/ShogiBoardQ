/// @file pvtableview.cpp
/// @brief 読み筋の表の実装

#include "pvtableview.h"

#include <QEvent>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QMenu>
#include <QPainter>
#include <QPalette>
#include <QStyle>

#include "itemtextdelegate.h"
#include "kifumovedelegate.h"
#include "numericrightaligncommadelegate.h"
#include "pvtextdelegate.h"
#include "tablebuttondelegate.h"
#include "tablestyles.h"

PvTableView::PvTableView(const PvTableView::Columns& columns, int rowPadding, QWidget* parent)
    : QTableView(parent)
    , m_columns(columns)
    , m_rowPadding(rowPadding)
{
    // QTableView::item CSS による毎セルの QStyleSheetStyle 評価と viewport の不透明性喪失を避け、
    // 見出しのみスタイルシート、本体は QPalette + デリゲート直接背景描画で同等の見た目を実現する
    setFrameShape(QFrame::Box);
    setFrameShadow(QFrame::Plain);
    setLineWidth(1);
    horizontalHeader()->setStyleSheet(TableStyles::header());
    applyTablePalette();

    setShowGrid(false);
    setMouseTracking(true);
    setWordWrap(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);

    auto* defaultDelegate = new ItemTextDelegate(this);
    defaultDelegate->setCellBackground(ItemTextPainter::CellBackground::FlatRowSeparator);
    setItemDelegate(defaultDelegate);

    // 数値列は列ごとに独立したデリゲートを持たせ、異なる列幅や連続追加によるキャッシュ競合を防ぐ
    for (const int column : std::as_const(m_columns.numeric)) {
        auto* numeric = new NumericRightAlignCommaDelegate(this);
        numeric->setCellBackground(ItemTextPainter::CellBackground::FlatRowSeparator);
        setItemDelegateForColumn(column, numeric);
    }
    if (m_columns.board >= 0) {
        // 読み筋を盤で見るボタンは、どの表も盤の印（BoardIcon）
        auto* button = new TableButtonDelegate(this, TableButtonDelegate::Face::BoardIcon);
        button->setCellBackground(ItemTextPainter::CellBackground::FlatRowSeparator);
        setItemDelegateForColumn(m_columns.board, button);
    }
    if (m_columns.pv >= 0) {
        auto* pv = new PvTextDelegate(this);
        pv->setCellBackground(ItemTextPainter::CellBackground::FlatRowSeparator);
        setItemDelegateForColumn(m_columns.pv, pv);
    }

    verticalHeader()->setVisible(false);
    verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    updateRowHeight();

    // 「盤面」はクリックでも Enter（activated）でも開く
    connect(this, &QTableView::clicked, this, &PvTableView::onClicked);
    connect(this, &QTableView::activated, this, &PvTableView::onActivated);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, &PvTableView::onCustomContextMenuRequested);
}

void PvTableView::applyTablePalette()
{
    QPalette pal = palette();
    pal.setColor(QPalette::Base, TableStyles::cellBackground());
    pal.setColor(QPalette::Text, TableStyles::cellText());
    for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive}) {
        pal.setColor(group, QPalette::Highlight, TableStyles::selectionBackground());
        pal.setColor(group, QPalette::HighlightedText, TableStyles::selectionText());
    }
    setPalette(pal);
    viewport()->setPalette(pal);
    viewport()->setAutoFillBackground(true);
}

bool PvTableView::event(QEvent* e)
{
    if (e->type() == QEvent::Paint) {
        QPainter painter(this);
        const QRect r = rect();
        if (r.isValid()) {
            painter.fillRect(r, TableStyles::cellBackground());
            painter.fillRect(QRect(r.left(), r.top(), r.width(), 1), TableStyles::frameLine());
            painter.fillRect(QRect(r.left(), r.bottom(), r.width(), 1), TableStyles::frameLine());
            painter.fillRect(QRect(r.left(), r.top(), 1, r.height()), TableStyles::frameLine());
            painter.fillRect(QRect(r.right(), r.top(), 1, r.height()), TableStyles::frameLine());
        }
        return true;
    }
    return QTableView::event(e);
}

void PvTableView::setFontPointSize(int pointSize)
{
    QFont font = this->font();
    font.setPointSize(pointSize);
    setFont(font);
    horizontalHeader()->setStyleSheet(TableStyles::header(pointSize));
    updateRowHeight();
    fitColumns();
}

void PvTableView::clearRowSelection()
{
    if (auto* selection = selectionModel()) {
        selection->clearSelection();
        selection->setCurrentIndex(QModelIndex(), QItemSelectionModel::NoUpdate);
    }
}

void PvTableView::onClicked(const QModelIndex& index)
{
    if (index.isValid() && index.column() == m_columns.board) emit boardRequested(index.row());
}

void PvTableView::onActivated(const QModelIndex& index)
{
    // 1回のクリックで activated も出す環境では、clicked で開いたものを開き直さない
    if (style()->styleHint(QStyle::SH_ItemView_ActivateItemOnSingleClick, nullptr, this)) return;
    onClicked(index);
}

void PvTableView::onCustomContextMenuRequested(const QPoint& pos)
{
    const QModelIndex index = indexAt(pos);
    if (!index.isValid()) return;
    // 行は選び直さない（棋譜解析の結果の表では、行を選ぶと棋譜がその手へ移る）
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    emit rowContextMenuAboutToShow(index.row(), &menu);
    if (!menu.isEmpty()) menu.exec(viewport()->mapToGlobal(pos));
}

void PvTableView::updateRowHeight()
{
    // 読み筋は日本語棋譜の書体で書くことがあるので、高い方の書体に合わせる
    const int textRow = KifuMoveDelegate::textHeight(font()) + m_rowPadding;
    verticalHeader()->setDefaultSectionSize(
        m_columns.board >= 0 ? qMax(textRow, TableButtonDelegate::minimumBoardRowHeight()) : textRow);
}
