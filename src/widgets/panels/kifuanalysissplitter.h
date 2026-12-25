#ifndef KIFUANALYSISSPLITTER_H
#define KIFUANALYSISSPLITTER_H

/// @file kifuanalysissplitter.h
/// @brief 棋譜解析の結果の表と、選んだ手の説明の間の境目

#include <QSplitter>

class KifuAnalysisDetailView;
class QTableView;

/// 利用者が境目を決めるまでは表と説明の高さを領域の高さから決め、決めた後はその位置を保存する
class KifuAnalysisSplitter : public QSplitter
{
    Q_OBJECT

public:
    KifuAnalysisSplitter(QTableView* table, KifuAnalysisDetailView* detail, QWidget* parent = nullptr);

    /// 表と説明の高さを決め直す（次のイベントループで1回）。説明の要る高さが変わったら呼ぶ
    void scheduleFit();

protected:
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void onMoved();
    void fit();

private:
    QTableView* m_table = nullptr;
    KifuAnalysisDetailView* m_detail = nullptr;
    bool m_auto = true;         ///< 境目を保存していない（領域の高さから配分する）
    bool m_fitPending = false;
};

#endif // KIFUANALYSISSPLITTER_H
