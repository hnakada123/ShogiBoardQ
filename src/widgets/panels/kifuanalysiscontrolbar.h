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

    /// 解析している局面を棋譜・盤・表で追うか（解析を始めるとオン。利用者が別の手へ移るとオフ）
    bool isFollowing() const;
    void setFollowing(bool on);

    /// 押せないと困るボタンと、状態の文の初めが入る幅（ドックはこれより狭くならない。解析の状態で変えない）
    QSize minimumSizeHint() const override;

signals:
    /// 「解析を追う」を利用者が替えた
    void followingChosen(bool on);
    void stopRequested();
    void drillRequested();
    void recordRequested();
    void helpRequested();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void showProgress(int analyzed);
    /// 解析中は「解析中止」「解析を追う」、それ以外は「棋譜に残す…」「復習ドリル…」を出す
    void updateButtons();
    /// 狭い幅では、進み具合の棒を縮め、棒・「判定の基準」（まとめの「?」と同じ）の順に隠して、状態の文を残す
    void fitToWidth();

    QPushButton* m_stopButton = nullptr;
    QPushButton* m_followButton = nullptr;
    QPushButton* m_drillButton = nullptr;
    QPushButton* m_recordButton = nullptr;
    QPushButton* m_helpButton = nullptr;
    QPushButton* m_fontDecrease = nullptr;
    QPushButton* m_fontIncrease = nullptr;
    ElideLabel* m_engineLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    RunState m_runState = RunState::Idle;
    bool m_progressWanted = false;   ///< 進み具合の棒を出す状態か（幅が足りなければ出さない）
    int m_totalPositions = 0;
};

#endif // KIFUANALYSISCONTROLBAR_H
