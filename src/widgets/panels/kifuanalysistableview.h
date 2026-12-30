#ifndef KIFUANALYSISTABLEVIEW_H
#define KIFUANALYSISTABLEVIEW_H

/// @file kifuanalysistableview.h
/// @brief 棋譜解析の結果の表（絞り込み・元のモデルの行との対応・列幅）

#include <QTimer>

#include "kifuanalysisfilter.h"
#include "pvtableview.h"

class ColumnWidthMemory;
class KifuAnalysisFilterProxyModel;
class KifuAnalysisListModel;

/**
 * @brief 棋譜解析の結果の表
 *
 * 結果のモデル（KifuAnalysisListModel）を絞り込んで出す。ビューの行番号は絞り込んだ後の番号なので、
 * 外へは sourceRow・indexOfRow で元のモデルの行番号に直して渡す。列幅は、利用者が決めた列はその幅、
 * ほかの列は内容に合わせ、足した行だけを測る。
 */
class KifuAnalysisTableView : public PvTableView
{
    Q_OBJECT

public:
    explicit KifuAnalysisTableView(QWidget* parent = nullptr);

    void setAnalysisModel(KifuAnalysisListModel* model);
    /// 出しているモデル（setAnalysisModel の前は空のモデル）
    KifuAnalysisListModel* analysisModel() const { return m_source; }

    KifuAnalysisFilter filter() const;
    void setFilter(const KifuAnalysisFilter& filter);

    /// ビューの行の、元のモデルの行番号（無ければ -1）
    int sourceRow(int viewRow) const;
    /// 元のモデルの行の、ビューのインデックス（範囲外・絞り込みで隠れていれば無効）
    QModelIndex indexOfRow(int sourceRow) const;
    /// 行が見えるまで縦にだけ送る（横に送ると、押したボタンが指を離す前に動いて反応しない）
    void scrollToRow(const QModelIndex& index, ScrollHint hint = EnsureVisible);

protected:
    /// 選んだ手の説明が開いて表が低くなっても、見えていた現在の行を見える所に残す
    void resizeEvent(QResizeEvent* event) override;
    /// 文字の大きさを変えた後: 表の最小の高さを決め直し、列幅を測り直す
    void fitColumns() override;

private slots:
    void onRowsInserted(const QModelIndex& parent, int first, int last);
    void onDataChanged(const QModelIndex& topLeft);
    /// 全行を測り直して列幅を合わせる（次のイベントループで1回）
    void scheduleFullReflow();
    void reflowColumns();

private:
    void configureHeader();
    /// viewRow からの行を測って列幅を合わせる（次のイベントループで1回）
    void scheduleReflowFrom(int viewRow);

    KifuAnalysisFilterProxyModel* m_proxy = nullptr;
    KifuAnalysisListModel* m_source = nullptr;
    ColumnWidthMemory* m_columnWidths = nullptr;  ///< 利用者が決めた列幅（0 は自動。見出しが親）
    QTimer m_reflowTimer;
    bool m_reflowAllRows = true;                  ///< 次の列幅合わせで全行を測り直す
    int m_reflowFromRow = -1;                     ///< 次の列幅合わせで測り始めるビューの行（-1 は無し）
};

#endif // KIFUANALYSISTABLEVIEW_H
