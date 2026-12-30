#ifndef STARTGAMEDIALOG_H
#define STARTGAMEDIALOG_H

/// @file startgamedialog.h
/// @brief 対局開始ダイアログクラスの定義

#include "appdialog.h"

#include <array>
#include <memory>

#include "settingsformbinding.h"
#include "shogitypes.h"
#include "startgamedialogdata.h"

namespace Ui {
class StartGameDialog;
}

class PlayerSetupWidget;
class TimeControlPanel;

/**
 * @brief 対局開始時の条件を選ぶダイアログ
 *
 * 先手・後手それぞれの対局者（PlayerSetupWidget。カードの見出しに人間かエンジンかの札）と持ち時間
 * （TimeControlPanel）、開始局面・最大手数・連続対局・棋譜の自動保存を選ぶ。選んだ条件は下の帯に1行で
 * まとめて見せ、data() で値として渡す。
 */
class StartGameDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit StartGameDialog(QWidget *parent = nullptr);
    ~StartGameDialog() override;

    /// 画面で選んだ対局の条件（「後手に異なる時間を設定」がなければ後手の時間は先手と同じ）
    StartGameDialogData data() const;

    /// 開始局面を「現在の局面」にする
    void forceCurrentPositionSelection();
    /// 現在の局面から、humanSide 側を人間・相手側を内蔵 Shidare にプリセットする
    void presetHumanVsBuiltinShidare(Turn humanSide);
    /// 定跡ウィンドウで開いている定跡の名前（空なら開いていないので、エンジンの「定跡を使う」を押せない）
    void setJosekiBookName(const QString &name);

private:
    std::unique_ptr<Ui::StartGameDialog> ui; ///< UIオブジェクト

    std::array<PlayerSetupWidget*, 2> m_players{};  ///< 先手／下手・後手／上手の対局者（親が所有）
    TimeControlPanel* m_timePanel = nullptr;        ///< 持ち時間の欄（親が所有）
    SettingsFormBinding m_form;                     ///< 対局者・時間・開始局面以外の欄と設定の対応

    /// 対局者・時間の欄を作り、カードに入れる
    void buildPlayerSections();
    /// 見出し・カード・ボタンの見た目を決める
    void applyAppearance();
    /// 開始局面の一覧（「現在の局面」と手合割の表）
    void populateStartingPositions();
    /// 入力欄と設定の対応を作る
    void bindSettings();

    /// ダイアログ内のUIパーツとスロットを結線する（コンストラクタから呼ばれる）
    void connectSignalsAndSlots();

    /// 設定ファイルから対局設定を読み込みGUIに反映する
    void loadGameSettings();

    /// 今の時間設定で対局を始められない理由（始められるなら空）
    QString timeProblem() const;

private slots:
    /// 対局開始ボタン押下時に、設定を保存しダイアログを閉じる（始められない時間設定ならボタンを押せない）
    void onStartRequested();

    /// 選んだエンジンの設定ダイアログを表示する
    void showEngineSettingsDialog(const EngineEntry& engine);
    /// 対局者 side（1=先手／下手、2=後手／上手）の定跡を使う条件のダイアログを表示する
    void showJosekiConditionsDialog(int side);

    /// 先後の対局者設定を入れ替える
    void swapSides();

    /// 現在の対局設定を設定ファイルに保存する
    void saveGameSettings();

    /// 設定だけを保存し、画面内に完了を表示する
    void saveSettingsOnly();

    /// 始められない時間設定を、既定の持ち時間に直す
    void applyDefaultTime();

    /// 設定を初期値にリセットする
    void resetSettingsToDefault();

    /// 棋譜保存ディレクトリ選択ダイアログを表示する
    void onSelectKifuDirClicked();

    /// 連続対局スピンボックスの有効/無効を更新する（両方エンジン時のみ有効）
    void updateConsecutiveGamesEnabled();

    void updateKifuSaveEnabled();
    /// 対局者のカードの札（人間・エンジン）を今の選択に合わせる
    void updatePlayerKinds();
    /// 下の帯を今の条件に合わせる（始められるなら条件のまとめ、始められない時間設定なら理由と直すボタン）
    void updateSummary();

private:
    // --- フォント設定 ---

    static constexpr int MinFontSize = 7;               ///< 最小フォントサイズ
    static constexpr int MaxFontSize = 16;              ///< 最大フォントサイズ
};

#endif // STARTGAMEDIALOG_H
