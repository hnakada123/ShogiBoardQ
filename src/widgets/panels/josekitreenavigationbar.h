#ifndef JOSEKITREENAVIGATIONBAR_H
#define JOSEKITREENAVIGATIONBAR_H

/// @file josekitreenavigationbar.h
/// @brief 定跡ツリーの局面送りの列（矢印ボタン・前後の分岐・手数の入力）

#include <QWidget>

class QLabel;
class QPushButton;
class QSpinBox;
class StepButtons;

/// 定跡ツリーの中だけを移る局面送りの列（棋譜は動かさない）。押された操作を知らせるだけで、移った後の状態は受け手が setState() で返す
class JosekiTreeNavigationBar : public QWidget
{
    Q_OBJECT

public:
    /// 矢印ボタン・手数の入力の状態
    struct State {
        bool enabled = false;         ///< 定跡が有効でナビゲーション欄を表示できるか
        int minPly = 0;               ///< 基準局面の手数（これより前へは戻れない）
        int currentPly = 0;           ///< 現在の表示起点の手数
        int maxPly = 0;               ///< 現在の本線で到達できる手数
        int inputMaxPly = 0;          ///< 手数入力の上限（別分岐選択時や上限到達時は広めに許可）
        bool maxPlyTruncated = false; ///< 本線が探索上限手数で打ち切られているか
        bool canGoBack = false;       ///< 戻る系ボタンが有効か
        bool canGoForward = false;    ///< 進む系ボタンが有効か
    };

    explicit JosekiTreeNavigationBar(QWidget *parent = nullptr);

    void setState(const JosekiTreeNavigationBar::State &state);

signals:
    /// 最初・相対の手数・最後への移動
    void firstRequested();
    void stepRequested(int delta);
    void lastRequested();
    /// 前後の分岐点への移動
    void previousBranchRequested();
    void nextBranchRequested();
    /// 手数の欄で移動先を指定した
    void plyRequested(int ply);

private slots:
    void onStepButtonClicked();

private:
    StepButtons *m_stepButtons = nullptr;
    QPushButton *m_prevBranchButton = nullptr;
    QPushButton *m_nextBranchButton = nullptr;
    QSpinBox *m_plySpin = nullptr;
    QLabel *m_maxPlyLabel = nullptr;
};

#endif // JOSEKITREENAVIGATIONBAR_H
