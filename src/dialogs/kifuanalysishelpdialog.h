#ifndef KIFUANALYSISHELPDIALOG_H
#define KIFUANALYSISHELPDIALOG_H

/// @file kifuanalysishelpdialog.h
/// @brief 棋譜解析の「判定の基準と用語」（評価値・形勢・損失・判定・まとめの数値の説明）

#include "appdialog.h"

/**
 * @brief 棋譜解析の結果の読み方を説明するダイアログ
 *
 * 結果ドックの「判定の基準」と、まとめの「?」から開く（開くのは KifuAnalysisController）。結果の表を見ながら読めるよう
 * モーダルにしない。基準の数値は KifuAnalysisRow・KifuAnalysisListModel の定数から作る。
 */
class KifuAnalysisHelpDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit KifuAnalysisHelpDialog(QWidget* parent = nullptr);
};

#endif // KIFUANALYSISHELPDIALOG_H
