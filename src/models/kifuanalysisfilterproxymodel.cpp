/// @file kifuanalysisfilterproxymodel.cpp
/// @brief 棋譜解析結果テーブルの絞り込み用プロキシモデルの実装

#include "kifuanalysisfilterproxymodel.h"

#include "kifuanalysislistmodel.h"

KifuAnalysisFilterProxyModel::KifuAnalysisFilterProxyModel(QObject* parent)
    : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
}

void KifuAnalysisFilterProxyModel::setFilter(const KifuAnalysisFilter& filter)
{
    if (m_filter == filter) return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    beginFilterChange();
    m_filter = filter;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    m_filter = filter;
    invalidateFilter();
#endif
}

KifuAnalysisListModel* KifuAnalysisFilterProxyModel::sourceAnalysisModel() const
{
    return qobject_cast<KifuAnalysisListModel*>(sourceModel());
}

bool KifuAnalysisFilterProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    if (sourceParent.isValid()) return false;
    const KifuAnalysisListModel* model = sourceAnalysisModel();
    if (!model) return true;
    const KifuAnalysisRow* row = model->row(sourceRow);
    return !row || m_filter.accepts(*row);
}
