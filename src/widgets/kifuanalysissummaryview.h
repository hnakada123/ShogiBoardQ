#ifndef KIFUANALYSISSUMMARYVIEW_H
#define KIFUANALYSISSUMMARYVIEW_H

/// @file kifuanalysissummaryview.h
/// @brief 棋譜解析の結果のまとめ（先手・後手の一致率・平均損失・判定の数と、損失の大きかった手）

#include <QList>
#include <QWidget>

#include "kifuanalysisrow.h"

class KifuAnalysisListModel;
class QAbstractButton;
class QBoxLayout;
class QFrame;
class QLabel;
class QToolButton;
class QVBoxLayout;

/**
 * @brief 先手・後手のまとめの表と、損失の大きかった手の一覧
 *
 * 一致率・平均損失は大きな数字で、判定の数は押せる札で出す。札を押すと qualityRequested（その手番のその判定の手だけを
 * 表に出す）、損失の大きかった手を押すと rowRequested、「?」を押すと helpRequested で知らせる。
 * 狭いときは損失の大きかった手の一覧を隠す（横の最小の幅を持たず、ドックの幅を広げさせない）。
 */
class KifuAnalysisSummaryView : public QWidget
{
    Q_OBJECT

public:
    explicit KifuAnalysisSummaryView(QWidget* parent = nullptr);

    /// model の今の行からまとめを作り直す（無ければ空にする）
    void refresh(const KifuAnalysisListModel* model);
    /// まとめる行がない
    bool isEmpty() const { return m_empty; }

signals:
    /// 判定の数の札が押された（side の quality の手だけを出す）
    void qualityRequested(Turn side, KifuAnalysisRow::MoveQuality quality);
    /// 損失の大きかった手が押された（結果の表の行）
    void rowRequested(int row);
    /// 「?」が押された
    void helpRequested();

protected:
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void onChipClicked();
    void onLossItemClicked();

private:
    /// 1手番の行の部品
    struct SideRow {
        QLabel* name = nullptr;
        QLabel* rate = nullptr;
        QLabel* rateDetail = nullptr;
        QWidget* rateMeter = nullptr;
        QLabel* loss = nullptr;
        QList<QToolButton*> chips;   ///< 悪手・疑問手・緩手
    };

    void buildSide(SideRow& row, Turn side, int gridRow);
    void updateSide(const SideRow& row, Turn side, int count, double rate, int matchCount, int matchTotal,
                    bool hasLoss, double loss, const QList<int>& qualityCounts);
    void updateLosses(const KifuAnalysisListModel* model);
    /// 損失の大きかった手の一覧を、入る幅のときだけ出す
    void updateLossesVisibility();
    QToolButton* makeHelpButton(const QString& accessibleName);

    QWidget* m_grid = nullptr;
    SideRow m_black;
    SideRow m_white;
    QFrame* m_lossBox = nullptr;
    QVBoxLayout* m_lossItems = nullptr;
    QLabel* m_noLosses = nullptr;
    QList<QAbstractButton*> m_lossButtons;
    bool m_empty = true;
};

#endif // KIFUANALYSISSUMMARYVIEW_H
