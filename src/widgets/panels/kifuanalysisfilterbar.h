#ifndef KIFUANALYSISFILTERBAR_H
#define KIFUANALYSISFILTERBAR_H

/// @file kifuanalysisfilterbar.h
/// @brief 棋譜解析の結果の表の絞り込みの帯（表示する手・手番のボタンと、絞り込んでいるときの札）

#include <QWidget>

#include "kifuanalysisfilter.h"

class QButtonGroup;
class QHBoxLayout;
class QLabel;

/// 今の条件を示し、条件を替える操作を知らせる（表の絞り込みは受け手が行い、結果を setFilter で返す）
class KifuAnalysisFilterBar : public QWidget
{
    Q_OBJECT

public:
    explicit KifuAnalysisFilterBar(QWidget* parent = nullptr);

    /// 今の条件と、表に出している手の数に合わせる
    void setFilter(const KifuAnalysisFilter& filter, int shownCount);

    /// ボタンの文字が切れない幅（ドックはこれより狭くならない）
    QSize minimumSizeHint() const override;

signals:
    /// 条件を替える操作をした（ボタン・絞り込みの解除）
    void filterRequested(const KifuAnalysisFilter& filter);

protected:
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void onMovesChosen(int id);
    void onSideChosen(int id);
    void onClearClicked();

private:
    QButtonGroup* addGroup(QHBoxLayout* layout, const QString& caption,
                           const QList<std::pair<QString, QString>>& buttons);
    QWidget* createPill();
    /// 狭い幅では、ボタンの文字を省略せずに見出しを隠し、札を次の行へ送る
    void fitToWidth();
    /// 2つの組のボタンだけを並べた幅
    int buttonsWidth() const;

    KifuAnalysisFilter m_filter;
    QHBoxLayout* m_row = nullptr;           ///< ボタンの行（広ければ札も入る）
    QList<QLabel*> m_captions;              ///< 「表示する手」「手番」
    QButtonGroup* m_movesGroup = nullptr;   ///< 表示する手（KifuAnalysisFilter::Moves の番号）
    QButtonGroup* m_sideGroup = nullptr;    ///< 手番（KifuAnalysisFilter::Side の番号）
    QWidget* m_pillBox = nullptr;           ///< 絞り込んでいるときだけ出す札
    QLabel* m_pill = nullptr;               ///< 何を出しているかと、出している手の数
};

#endif // KIFUANALYSISFILTERBAR_H
