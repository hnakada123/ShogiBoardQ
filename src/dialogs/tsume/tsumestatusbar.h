#ifndef TSUMESTATUSBAR_H
#define TSUMESTATUSBAR_H

/// @file tsumestatusbar.h
/// @brief 詰将棋対局の盤の下の案内（手番・正誤・次にすること）

#include <QFrame>

class QLabel;
class QPushButton;

/**
 * 手番の案内と、正解・不正解の結果を盤の下に出す。結果には、すぐ次に進めるボタン（「次の問題」「一手戻す」）を添える。
 * 盤を隠すダイアログは出さないので、玉方の応手を見ながら考え直せる。
 */
class TsumeStatusBar : public QFrame
{
    Q_OBJECT

public:
    enum class Kind {
        Guide,    ///< 手番・再生などの案内
        Solved,   ///< 正解
        Failed,   ///< この手では詰まない
        Notice    ///< 判定が終わらなかったなどの注意
    };

    explicit TsumeStatusBar(QWidget* parent = nullptr);

    void showMessage(Kind kind, const QString& text);
    void setText(const QString& text) { showMessage(Kind::Guide, text); }
    /// 「一手戻す」「次の問題」を押せるか（出すかは結果で決まる）
    void setActions(bool canUndo, bool hasNext);
    /// 案内が rows 行入る高さを取る（文が替わっても盤が動かない）
    void reserveRows(int rows);

signals:
    void undoRequested();
    void nextRequested();

private:
    void updateButtons();

    Kind m_kind = Kind::Guide;
    bool m_canUndo = false;
    bool m_hasNext = false;
    QLabel* m_text = nullptr;
    QPushButton* m_undo = nullptr;
    QPushButton* m_next = nullptr;
};

#endif // TSUMESTATUSBAR_H
