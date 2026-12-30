#ifndef KIFUANALYSISDELEGATES_H
#define KIFUANALYSISDELEGATES_H

/// @file kifuanalysisdelegates.h
/// @brief 棋譜解析の結果の表の判定・損失・形勢の列の描き方

#include <QStyledItemDelegate>

/// 3つの列で共通: セルの背景（選択・交互の色）を描いてから中身を描く
class KifuAnalysisCellDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    /// セルの背景だけを描き、セルの設定（場所・書体・状態）を返す
    QStyleOptionViewItem paintBackground(QPainter* painter, const QStyleOptionViewItem& option,
                                         const QModelIndex& index) const;
};

/**
 * @brief 判定の列: 判定の札（緩手・疑問手・悪手・最善手・定跡）を描く
 *
 * 判定は KifuAnalysisListModel::VerdictRole、札の文字はセルの文字。
 */
class KifuAnalysisVerdictDelegate : public KifuAnalysisCellDelegate
{
public:
    using KifuAnalysisCellDelegate::KifuAnalysisCellDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

/**
 * @brief 損失の列: 損失（勝率の下がり幅）の棒と数字を描く
 *
 * 棒は 40% で端に届く。色は判定（KifuAnalysisListModel::VerdictRole）で決める。比べられない行は文字だけ。
 */
class KifuAnalysisLossDelegate : public KifuAnalysisCellDelegate
{
public:
    using KifuAnalysisCellDelegate::KifuAnalysisCellDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    /// 棒が端に届く損失（勝率の下がり幅。%）
    static constexpr double kFullScale = 40.0;
};

/**
 * @brief 形勢の列: 中央から有利な側へ伸びる棒・形勢の言葉・評価値を描く
 *
 * 棒は KifuAnalysisListModel::BalanceRole（先手は右へ青、後手は左へ橙）、言葉は JudgementRole、評価値はセルの文字。
 */
class KifuAnalysisBalanceDelegate : public KifuAnalysisCellDelegate
{
public:
    using KifuAnalysisCellDelegate::KifuAnalysisCellDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

#endif // KIFUANALYSISDELEGATES_H
