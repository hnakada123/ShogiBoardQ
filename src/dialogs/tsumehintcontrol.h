#ifndef TSUMEHINTCONTROL_H
#define TSUMEHINTCONTROL_H

/// @file tsumehintcontrol.h
/// @brief 詰将棋を解く画面の「ヒント」「ヒント解除」と、ヒントの駒を光らせる表示

#include <QStackedWidget>

class QPushButton;
class ShogiView;
class TsumeGameSession;
class TsumeHint;
class TsumeProgressStore;

/**
 * @brief 「ヒント」と、駒を光らせている間の「ヒント解除」を同じ場所で切り替える部品（TsumePlayDialog が使う）
 *
 * 「ヒント」で、対局（TsumeGameSession）の今の局面（攻め方の手番）から詰ませるために指す手を TsumeHint に求め、
 * その手で動かす駒（盤の駒は移動元のマス、打つ駒は攻め方の駒台のセル）を盤の Hint の層で光らせる。
 * 「ヒント解除」か clear()（画面は、局面が変わったとき・手順の再生に移るときに呼ぶ）でやめる。
 * 状態が変わったら changed を出す（画面は状態の文と部品の有効・無効を合わせ直す）。
 */
class TsumeHintControl : public QStackedWidget
{
    Q_OBJECT
public:
    TsumeHintControl(TsumeGameSession* session, ShogiView* view, QWidget* parent = nullptr);

    /// 判定器（登録した詰将棋エンジンか内蔵の判定）と、結果のキャッシュ（問題を開くたびに渡す）
    void configure(const QString& enginePath, TsumeProgressStore* store);
    /// 今の局面を判定する時間（画面の判定時間）
    void setTimeLimit(int milliseconds) { m_timeLimit = milliseconds; }
    /// 「ヒント」を押せるか（対局中の攻め方の手番）
    void setAvailable(bool available);
    /// 光るのをやめる（求めている途中ならやめる）
    void clear();
    /// 状態の文（対局中の状態の文の後ろに足す。ヒントを出していなければ空）
    QString statusText() const;

signals:
    void changed();

private slots:
    void request();
    void onHintChanged();

private:
    TsumeGameSession* m_session;
    ShogiView* m_view;
    TsumeHint* m_hint;
    QPushButton* m_show;
    QPushButton* m_clear;
    int m_timeLimit = 5000;
};

#endif
