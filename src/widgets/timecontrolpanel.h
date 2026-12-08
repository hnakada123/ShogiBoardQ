#ifndef TIMECONTROLPANEL_H
#define TIMECONTROLPANEL_H

/// @file timecontrolpanel.h
/// @brief 対局開始ダイアログの「持ち時間」の欄（よく使う設定・方式・両者の時間・時間切れ負け）

#include <QWidget>

#include <array>

#include "timecontroleditor.h"

class QButtonGroup;
class QCheckBox;
class QLabel;

/**
 * @brief 先手・後手の持ち時間をまとめて選ぶ欄
 *
 * 持ち時間の後の方式（なし・秒読み・1手ごとの加算）は両者で同じなので、並べたボタンで1つだけ選ぶ
 * （TimeControlEditor::setMethod で両者の行に渡す）。「後手／上手に別の時間を設定」がなければ「両者」の
 * 1行だけを出し、両者に先手の行の時間を使う。「よく使う設定」のボタンは、時間・方式・時間切れ負けを
 * まとめて入れる。
 */
class TimeControlPanel : public QWidget
{
    Q_OBJECT

public:
    using Method = TimeControlEditor::Method;

    explicit TimeControlPanel(QWidget* parent = nullptr);

    /// 対局者 index（0=先手／下手、1=後手／上手）の時間（「後手に別の時間」がなければ先手の行の時間）
    TimeControlSide value(int index) const;
    /// 行 index の入力欄の値（「後手に別の時間」によらない。保存に使う）
    TimeControlSide rowValue(int index) const;
    /// 両者の行に時間を入れ、方式を値から決める（「後手に別の時間」がなければ先手の行だけから決める）
    void setValues(const TimeControlSide& first, const TimeControlSide& second);
    /// 「後手に別の時間」があれば、先後の行の時間を入れ替える
    void swapSides();

    bool isSeparate() const;
    Method method() const { return m_method; }

    /// 「後手／上手に別の時間を設定」のチェック（設定と結ぶ）
    QCheckBox* separateBox() const { return m_separate; }
    /// 「時間切れを負けにする」のチェック（設定と結ぶ）
    QCheckBox* loseOnTimeoutBox() const { return m_loseOnTimeout; }

    /// 時間を読める文にする（「10分＋秒読み30秒」。制限がなければ「時間無制限」）
    static QString describe(const TimeControlSide& time);

signals:
    /// 時間・方式・「後手に別の時間」が変わった
    void changed();

private slots:
    void onMethodClicked(int id);
    void onPresetClicked(int id);
    void onSeparateToggled(bool separate);
    void selectByoyomi();
    void selectIncrement();

private:
    void createPresets();
    void createMethodButtons();
    /// 方式を選び、両者の行とボタンに反映する
    void applyMethod(TimeControlPanel::Method method);

    Method m_method = Method::None;
    QCheckBox* m_separate = nullptr;
    QCheckBox* m_loseOnTimeout = nullptr;
    QButtonGroup* m_methods = nullptr;
    QButtonGroup* m_presets = nullptr;
    std::array<TimeControlEditor*, 2> m_editors{};
    std::array<QLabel*, 2> m_rowLabels{};
};

#endif // TIMECONTROLPANEL_H
