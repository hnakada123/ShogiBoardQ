#ifndef JOSEKISTATUSBAR_H
#define JOSEKISTATUSBAR_H

/// @file josekistatusbar.h
/// @brief 定跡ウィンドウの下端の状態表示（ファイルの場所・件数と処理の状態・読込と未保存の札）

#include <QFrame>
#include <QString>
#include <QTimer>

class JosekiBookSession;
class QLabel;

/// 開いている定跡の状態を1行で示す
class JosekiStatusBar : public QFrame
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    friend class TestJosekiWindow;
#endif

public:
    /// 開いている定跡からは分からない、表示の状態
    struct View {
        bool displayed = true;     ///< 定跡を表に出している（「■ 停止」していない）
        bool recording = false;    ///< 盤の手を登録している
        int moveCount = 0;         ///< 表示中の局面の定跡手の数
    };

    explicit JosekiStatusBar(const JosekiBookSession *session, QWidget *parent = nullptr);

    /// 開いている定跡と view に合わせる
    void sync(const View &view);
    /// 件数の代わりに text を 2 秒間出す（続けて呼ぶと時間を数え直す）
    void showTransient(const QString &text);

private slots:
    void onFilePathChanged();
    void updateStatusText();

private:
    void updateFilePath();
    void updateBadge();

    const JosekiBookSession *m_session = nullptr;
    View m_view;
    bool m_startedNewBook = false;   ///< 「新規」で作った（起動した直後の「未選択」と区別する）
    QLabel *m_filePathLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_fileStatusLabel = nullptr;
    QTimer m_transientTimer;
};

#endif // JOSEKISTATUSBAR_H
