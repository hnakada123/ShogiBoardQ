#ifndef KIFUANALYSISCONTROLBAR_H
#define KIFUANALYSISCONTROLBAR_H

/// @file kifuanalysiscontrolbar.h
/// @brief 棋譜解析の結果ドックの操作列（中止・エンジン名・進み具合・判定の基準・文字の大きさ）

#include <QWidget>

class ElideLabel;
class FontSizeHelper;
class QLabel;
class QProgressBar;
class QPushButton;

/// 棋譜解析の進みを持ち、進み具合の文・棒と中止ボタンをそれに合わせる
class KifuAnalysisControlBar : public QWidget
{
    Q_OBJECT

public:
    /// 解析の進み
    enum class RunState {
        Idle,       ///< まだ解析していない
        Running,
        Stopped,    ///< 途中で止めた
        Completed,  ///< 最後まで解析した
        Stored,     ///< 棋譜のコメントに書き込まれていた結果を出している
    };

    /// fontSize は A-/A+ のボタンで変える文字の大きさ
    explicit KifuAnalysisControlBar(FontSizeHelper* fontSize, QWidget* parent = nullptr);

    RunState runState() const { return m_runState; }
    bool isRunning() const { return m_runState == RunState::Running; }

    // analyzed は解析の済んだ局面の数（結果の行の数）
    void begin(int totalPositions, const QString& engineName, int analyzed);
    /// 解析中でなければ何もしない
    void finish(bool completed, int analyzed);
    /// 棋譜のコメントに書き込まれていた結果を出した
    void showStored(const QString& engineName, int analyzed);
    /// 解析中でなく、結果が無くなったら初めの案内に戻す
    void setAnalyzedCount(int analyzed);
    /// 復習ドリルボタンの有効・無効を更新する
    void setDrillEnabled(bool enabled);
    QPushButton* drillButton() const { return m_drillButton; }
    /// 「棋譜に残す」ボタンの有効・無効を更新する
    void setRecordEnabled(bool enabled);
    QPushButton* recordButton() const { return m_recordButton; }

signals:
    void stopRequested();
    void drillRequested();
    void recordRequested();
    void helpRequested();

private:
    void showProgress(int analyzed);

    QPushButton* m_stopButton = nullptr;
    QPushButton* m_drillButton = nullptr;
    QPushButton* m_recordButton = nullptr;
    ElideLabel* m_engineLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    RunState m_runState = RunState::Idle;
    int m_totalPositions = 0;
};

#endif // KIFUANALYSISCONTROLBAR_H
