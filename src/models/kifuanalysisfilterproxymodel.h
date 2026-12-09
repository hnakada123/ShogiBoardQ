#ifndef KIFUANALYSISFILTERPROXYMODEL_H
#define KIFUANALYSISFILTERPROXYMODEL_H

/// @file kifuanalysisfilterproxymodel.h
/// @brief 棋譜解析結果テーブルの絞り込み用プロキシモデル

#include "kifuanalysisfilter.h"

#include <QSortFilterProxyModel>

class KifuAnalysisListModel;

/// KifuAnalysisListModel の行を KifuAnalysisFilter で絞り込むプロキシモデル
class KifuAnalysisFilterProxyModel final : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit KifuAnalysisFilterProxyModel(QObject* parent = nullptr);

    void setFilter(const KifuAnalysisFilter& filter);
    const KifuAnalysisFilter& filter() const { return m_filter; }

    KifuAnalysisListModel* sourceAnalysisModel() const;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    KifuAnalysisFilter m_filter;
};

#endif // KIFUANALYSISFILTERPROXYMODEL_H
