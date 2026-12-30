/// @file kifuanalysistableview.cpp
/// @brief 棋譜解析の結果の表の実装

#include "kifuanalysistableview.h"

#include "analysissettings.h"
#include "columnwidthmemory.h"
#include "kifuanalysisdelegates.h"
#include "kifuanalysisfilterproxymodel.h"
#include "kifuanalysislistmodel.h"
#include "tablemodelutils.h"

#include <QHeaderView>
#include <QResizeEvent>
#include <QScrollBar>

namespace {
/// 幅を内容に合わせ、利用者が変えた幅を保存する列（読み筋より前の列）
constexpr int kSizedColumns = KifuAnalysisListModel::PvColumn;
constexpr int kMinColumnWidths[kSizedColumns] = {140, 70, 100, 190, 120, 40};
constexpr int kRowPadding = 10;

PvTableView::Columns tableColumns()
{
    PvTableView::Columns columns;
    columns.board = KifuAnalysisListModel::BoardColumn;
    columns.pv = KifuAnalysisListModel::PvColumn;
    return columns;
}
} // namespace

KifuAnalysisTableView::KifuAnalysisTableView(QWidget* parent)
    : PvTableView(tableColumns(), kRowPadding, parent)
    , m_proxy(new KifuAnalysisFilterProxyModel(this))
    , m_source(new KifuAnalysisListModel(this))   // 見出しを出すための空のモデル
{
    setObjectName(QStringLiteral("analysisResultsTable"));
    setAccessibleName(tr("棋譜解析結果"));
    // 判定・損失・形勢は札と棒で描く
    setItemDelegateForColumn(KifuAnalysisListModel::QualityColumn, new KifuAnalysisVerdictDelegate(this));
    setItemDelegateForColumn(KifuAnalysisListModel::LossColumn, new KifuAnalysisLossDelegate(this));
    setItemDelegateForColumn(KifuAnalysisListModel::EvaluationColumn, new KifuAnalysisBalanceDelegate(this));
    setAlternatingRowColors(true);
    setTextElideMode(Qt::ElideRight);

    m_proxy->setSourceModel(m_source);
    TableModelUtils::setModel(this, m_proxy);

    horizontalHeader()->setMinimumSectionSize(30);
    horizontalHeader()->setDefaultSectionSize(30);
    horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    configureHeader();
    // 利用者が見出しの境目をドラッグした列だけ保存する（内容に合わせた自動の幅は保存しない）
    m_columnWidths = new ColumnWidthMemory(horizontalHeader(), AnalysisSettings::kifuAnalysisColumnWidths(),
                                           kSizedColumns);

    m_reflowTimer.setSingleShot(true);
    m_reflowTimer.setInterval(0);
    connect(&m_reflowTimer, &QTimer::timeout, this, &KifuAnalysisTableView::reflowColumns);
}

void KifuAnalysisTableView::setAnalysisModel(KifuAnalysisListModel* model)
{
    disconnect(m_source, nullptr, this, nullptr);
    m_source = model;
    m_proxy->setSourceModel(model);
    connect(model, &QAbstractItemModel::modelReset, this, &KifuAnalysisTableView::scheduleFullReflow);
    connect(model, &QAbstractItemModel::layoutChanged, this, &KifuAnalysisTableView::scheduleFullReflow);
    connect(model, &QAbstractItemModel::rowsInserted, this, &KifuAnalysisTableView::onRowsInserted);
    connect(model, &QAbstractItemModel::dataChanged, this, &KifuAnalysisTableView::onDataChanged);
    configureHeader();
    scheduleFullReflow();
}

void KifuAnalysisTableView::scrollToRow(const QModelIndex& index, ScrollHint hint)
{
    const int left = horizontalScrollBar()->value();
    scrollTo(index, hint);
    horizontalScrollBar()->setValue(left);
}

void KifuAnalysisTableView::resizeEvent(QResizeEvent* event)
{
    const QModelIndex current = currentIndex();
    const int top = current.isValid() ? rowViewportPosition(current.row()) : -1;
    const bool wasVisible = top >= 0 && top < event->oldSize().height();
    PvTableView::resizeEvent(event);
    if (wasVisible) scrollToRow(current);
}

KifuAnalysisFilter KifuAnalysisTableView::filter() const
{
    return m_proxy->filter();
}

void KifuAnalysisTableView::setFilter(const KifuAnalysisFilter& filter)
{
    m_proxy->setFilter(filter);
}

int KifuAnalysisTableView::sourceRow(int viewRow) const
{
    // 範囲外の行は無効なインデックスになり、その行番号は -1
    return m_proxy->mapToSource(m_proxy->index(viewRow, 0)).row();
}

QModelIndex KifuAnalysisTableView::indexOfRow(int sourceRow) const
{
    return m_proxy->mapFromSource(m_source->index(sourceRow, 0));
}

// ============================================================
// 列幅
// ============================================================

void KifuAnalysisTableView::configureHeader()
{
    horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    horizontalHeader()->setStretchLastSection(true);
    horizontalHeader()->resizeSection(KifuAnalysisListModel::PvColumn, 320);
}

void KifuAnalysisTableView::fitColumns()
{
    // 表は見出しと2行あれば使える。まとめと絞り込みを足しても、下段のドックで主画面を高くさせない
    setMinimumHeight(horizontalHeader()->sizeHint().height() + 2 * verticalHeader()->defaultSectionSize()
                     + 2 * frameWidth());
    scheduleFullReflow();
}

void KifuAnalysisTableView::onRowsInserted(const QModelIndex&, int first, int last)
{
    for (int row = first; row <= last; ++row) {
        const QModelIndex index = indexOfRow(row);
        if (!index.isValid()) continue;
        scheduleReflowFrom(index.row());
        return;
    }
    // 足した行がすべて絞り込みで隠れている
    m_reflowTimer.start();
}

void KifuAnalysisTableView::onDataChanged(const QModelIndex& topLeft)
{
    if (!topLeft.isValid()) scheduleFullReflow();
    else scheduleReflowFrom(m_proxy->mapFromSource(topLeft).row());
}

void KifuAnalysisTableView::scheduleFullReflow()
{
    m_reflowAllRows = true;
    m_reflowTimer.start();
}

void KifuAnalysisTableView::scheduleReflowFrom(int viewRow)
{
    if (viewRow >= 0) m_reflowFromRow = m_reflowFromRow < 0 ? viewRow : qMin(m_reflowFromRow, viewRow);
    m_reflowTimer.start();
}

void KifuAnalysisTableView::reflowColumns()
{
    // ユーザーが調整した列幅を保ち、自動列だけを内容に合わせる。
    QHeaderView* header = horizontalHeader();
    const int rowCount = m_proxy->rowCount();
    const bool measureAll = m_reflowAllRows || m_reflowFromRow < 0 || rowCount == 0;
    for (int column = 0; column < kSizedColumns; ++column) {
        int width = m_columnWidths->userWidth(column);
        if (width <= 0) {
            if (measureAll) {
                resizeColumnToContents(column);
                width = qMax(kMinColumnWidths[column], header->sectionSize(column));
            } else {
                int content = 0;
                for (int row = m_reflowFromRow; row < rowCount; ++row)
                    content = qMax(content, sizeHintForIndex(m_proxy->index(row, column)).width());
                if (showGrid()) content += 1;
                width = qMax(kMinColumnWidths[column], qMax(content, header->sectionSizeHint(column)));
                width = qMax(width, header->sectionSize(column));
            }
        }
        header->resizeSection(column, width);
    }
    m_reflowAllRows = false;
    m_reflowFromRow = -1;
}
