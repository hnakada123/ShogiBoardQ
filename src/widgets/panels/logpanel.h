#ifndef LOGPANEL_H
#define LOGPANEL_H

/// @file logpanel.h
/// @brief 通信ログのパネルの共通部分（USI・CSA）

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <deque>

#include "fontsizehelper.h"
#include "setting.h"

class QAction;
class QHBoxLayout;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QToolBar;
class QToolButton;

/**
 * @brief 通信ログのパネル（USI 通信ログ・CSA 通信ログで共通）
 *
 * 等幅のログ（5000行まで）・文字の大きさ（A-/A+）・折り返し・最新へ・全てコピー・消去の操作列と、
 * コマンドの入力欄を持つ。追記は閲覧位置と選択範囲を保ち、末尾を見ているときだけ新着に追従する。
 * 派生クラスは操作列に部品を足し（addToolbarWidget）、コマンドの欄の前に部品を置き（commandLayout）、
 * 送ってよいか（canSend）と入力したコマンドの行き先（commandEntered）を決める。
 * 同じ設定を使うパネル（CSA 通信ログのドックと通信対局の待機ダイアログのログ）は、文字の大きさと
 * 折り返しを変えたら互いに合わせる（作るときに読んだ古い値で保存し直さない）。
 */
class LogPanel : public QWidget
{
    Q_OBJECT

public:
    /// 部品の objectName（自動化 API・テストが探す名前。パネルごとに決める）
    struct Names {
        QString view;
        QString toolbar;
        QString wrap;
        QString latest;
        QString copy;
        QString clear;
        QString commandInput;
        QString sendButton;
    };

    LogPanel(const BoundedSetting<int>& fontSize, const Setting<bool>& wrapLines, const Names& names, QWidget* parent);
    ~LogPanel() override;

    /// 1行足す（色を指定しなければ文字の既定の色）
    void appendLine(const QString& line, const QColor& color = QColor());
    /// 複数行を1回の編集トランザクションでまとめて足す（高頻度ログのバッチ追記用）
    void appendLines(const QStringList& lines, const QColor& color = QColor());
    /// ログを消す
    void clear();

signals:
    /// コマンドの欄で送った（Enter・送信ボタン。前後の空白は除く）
    void commandEntered(const QString& command);

protected:
    void showEvent(QShowEvent* event) override;
    QPlainTextEdit* logView() const { return m_logView; }
    QLineEdit* commandInput() const { return m_commandInput; }
    QPushButton* sendButton() const { return m_sendButton; }
    /// 操作列の文字の大きさの後ろ（右寄せの操作の前）に部品を足す
    void addToolbarWidget(QWidget* widget);
    /// コマンドの欄の並び（入力欄の前に部品を差し込める）
    QHBoxLayout* commandLayout() const { return m_commandLayout; }
    /// コマンドを送ってよいか（CSA は接続中だけ）
    virtual bool canSend() const { return true; }

protected slots:
    void updateSendButton();

private slots:
    void onCommandEntered();
    void onWrapToggled(bool checked);
    void scrollToLatest();
    void copyAll();
    void updateLogActions();
    void onFontSizeChanged(int size);
    void onSettingChanged(const QString& key);

private:
    struct DeferredBatch {
        std::deque<QString> lines;
        QColor color;
        qsizetype chars = 0;
    };

    void buildToolbar(const Names& names);
    void buildLogView(const Names& names);
    void buildCommandBar(const Names& names);
    void applyFontSize();
    void applyWrapMode(bool checked);
    bool shouldDeferUpdates() const;
    void appendLinesNow(const QStringList& lines, const QColor& color);
    void flushDeferredBatches();
    /// 最新の行（末尾）を見ていて、追記・折り返しの切り替えで末尾に付いていく（選んでいる文字があれば付いていかない）
    bool followsLatest() const;

    BoundedSetting<int> m_fontSizeSetting;
    Setting<bool> m_wrapLines;
    FontSizeHelper m_fontSize;   ///< ログ・コマンドの欄の文字の大きさ（変更のたびに保存する）
    QToolBar* m_toolbar = nullptr;
    QAction* m_spacerAction = nullptr;   ///< 派生クラスの部品はこの前に置く
    QPlainTextEdit* m_logView = nullptr;
    QAction* m_wrapAction = nullptr;
    QAction* m_latestAction = nullptr;
    QAction* m_copyAction = nullptr;
    QAction* m_clearAction = nullptr;
    QWidget* m_commandBar = nullptr;
    QHBoxLayout* m_commandLayout = nullptr;
    QLineEdit* m_commandInput = nullptr;
    QPushButton* m_sendButton = nullptr;
    std::deque<DeferredBatch> m_deferredBatches;
    qsizetype m_deferredLineCount = 0;
    qsizetype m_deferredCharCount = 0;
};

#endif // LOGPANEL_H
