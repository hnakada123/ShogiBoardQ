#ifndef KIFUANALYSISDIALOG_H
#define KIFUANALYSISDIALOG_H

/// @file kifuanalysisdialog.h
/// @brief 棋譜解析ダイアログクラスの定義

#include "analysisoptions.h"
#include "engineselectionsettings.h"
#include "settingsformbinding.h"
#include "appdialog.h"
#include <memory>
#include <optional>

class EngineSelector;

namespace Ui {
class KifuAnalysisDialog;
}

/**
 * @brief 棋譜解析の条件（エンジン・解析の範囲・1局面の思考時間）を選ぶダイアログ
 *
 * 思考時間の欄と範囲のラジオの組（開始局面から最終手まで・範囲指定）は SettingsFormBinding で設定と結ぶ。
 * 範囲の開始・終了手数は、欄の上限を決める setMaxPly の後で戻すので表に入れない。
 * 「解析開始」（accept）で範囲と思考時間を決め、エンジンの選択と一緒に保存する。
 */
class KifuAnalysisDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit KifuAnalysisDialog(QWidget *parent = nullptr);
    ~KifuAnalysisDialog() override;

    /// 選んでいるエンジン（未登録なら std::nullopt）
    std::optional<EngineEntry> engine() const;

    /// 選んだ解析の範囲と1局面の思考時間（「開始局面から最終手まで」なら 0〜最大手数。範囲は最大手数に収める）
    KifuAnalysisOptions options() const { return m_options; }

    // 最大手数を設定する（ダイアログ表示前に呼び出す）
    void setMaxPly(int maxPly);

public slots:
    /// エンジンを選んでいれば、範囲と思考時間を決めて、エンジンの選択と一緒に保存して閉じる（選んでいなければ閉じない）
    void accept() override;

private slots:
    /// 選んだエンジンの設定ダイアログを開く
    void showEngineSettingsDialog(const EngineEntry& engine);

    // 範囲指定ラジオボタンが選択された場合
    void onRangeRadioToggled(bool checked);
    
    // 開始手数が変更された場合
    void onStartPlyChanged(int value);

    void updateSummary();

private:
    // UI
    std::unique_ptr<Ui::KifuAnalysisDialog> ui;

    /// エンジンの選択（コンボ・設定ボタン・未登録の案内。QObject parent 所有）
    EngineSelector* m_engineSelector = nullptr;

    /// 思考時間の欄・範囲のラジオの組と設定（「解析開始」で保存する）
    SettingsFormBinding m_form;

    /// OK で決めた範囲と思考時間
    KifuAnalysisOptions m_options;

    // 最大手数
    int m_maxPly = 0;

    // 設定から読み込んだ開始・終了手数（setMaxPly時に適用）
    int m_savedStartPly = 0;   ///< 前回の開始手数（欄の上限が決まる setMaxPly で入れる）
    int m_savedEndPly = 0;     ///< 前回の終了手数（同上）


    // 範囲指定の数値欄の前後に置く文字列を設定する
    void applyRangeLabels();
};

#endif // KIFUANALYSISDIALOG_H
