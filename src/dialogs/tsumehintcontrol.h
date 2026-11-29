#ifndef TSUMEHINTCONTROL_H
#define TSUMEHINTCONTROL_H

/// @file tsumehintcontrol.h
/// @brief 詰将棋を解く画面の「ヒント」「ヒント解除」の切替トグル部品

#include <QStackedWidget>

class QPushButton;

/**
 * @brief 「ヒント」と「ヒント解除」を同じ場所で切り替える純粋 UI ウィジェット
 *
 * ヒントの検索・盤面ハイライト・状態文の生成は TsumePlayCoordinator が担い、
 * この部品はボタン表示とクリック通知だけを受け持つ。
 */
class TsumeHintControl : public QStackedWidget
{
    Q_OBJECT
public:
    explicit TsumeHintControl(QWidget* parent = nullptr);

    /// 「ヒント」ボタンを押せるか（対局中の攻め方の手番）
    void setAvailable(bool available);
    /// true のとき「ヒント解除」、false のとき「ヒント」を表示する
    void setShowingClear(bool showingClear);

signals:
    void requestHint();
    void clearHint();

private:
    QPushButton* m_show = nullptr;
    QPushButton* m_clear = nullptr;
};

#endif
