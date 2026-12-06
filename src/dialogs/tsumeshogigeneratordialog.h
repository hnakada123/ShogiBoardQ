#ifndef TSUMESHOGIGENERATORDIALOG_H
#define TSUMESHOGIGENERATORDIALOG_H

/// @file tsumeshogigeneratordialog.h
/// @brief 詰将棋局面生成ダイアログクラスの定義

#include "engineselectionsettings.h"
#include "settingsformbinding.h"
#include "tsumegeneratorrunner.h"

#include "appdialog.h"
#include <QList>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QTableView;
class QToolButton;
class QVBoxLayout;
class TsumeGeneratorResultsModel;
class TsumeshogiGeneratorSettingsPanel;

/**
 * @brief 詰将棋局面生成ダイアログ
 *
 * 生成の開始と停止、進み具合の表示、結果の表と書き出しを受け持つ。
 * エンジンの選択と生成設定の欄は TsumeshogiGeneratorSettingsPanel、
 * 2 つの生成器の実行管理は TsumeGeneratorRunner へ委譲する。
 */
class TsumeshogiGeneratorDialog : public AppDialog
{
    Q_OBJECT

public:
    /// 採択した局面（結果の表の行と同じ順。保存・コピー・盤の表示はここから読む）
    struct Result {
        QString sfen;
        QStringList pv;
    };

    explicit TsumeshogiGeneratorDialog(QWidget* parent = nullptr);
    ~TsumeshogiGeneratorDialog() override;

protected:
    void done(int result) override;
    void showEvent(QShowEvent* event) override;

private slots:
    void onStartClicked();
    void onStopClicked();
    void onPositionFound(const QString& sfen, const QStringList& pv);
    void onProgressUpdated(int tried, int found, qint64 elapsedMs);
    void onGeneratorFinished();
    void onGeneratorError(const QString& message);
    void onSearchPhaseStarted();
    void onTrimmingProgress(int candidate, int total);
    void onVerificationProgress(int queries);
    void onVerificationStatsUpdated(int rejected, int inconclusive);
    void onRetroPositionFound(const QString& sfen, const QStringList& pv, int removedPieces, int verifyQueries);
    void onRetroProgressUpdated(const TsumeRetrogradeGenerator::Progress& progress);
    void onRetroCheckpointSaved(const QString& path);
    void onRetroFinished(bool stopped);
    void onSplicePositionFound(const QString& sfen, const QStringList& pv, int removedPieces, int verifyQueries);
    void onSpliceProgressUpdated(const TsumeSpliceRunner::Stats& stats);
    void onSpliceFinished(bool stopped);
    void onSettingsHeightChanged();
    void onSaveToFile();
    void onCopySelected();
    void onCopyAll();
    void onResultTableClicked(const QModelIndex& index);
    void onResultTableActivated(const QModelIndex& index);
    void updateResultActions();
    void updateProgressBar();
    void fitSettingsArea();

private:
    enum ResultColumn {
        ColIndex = 0,
        ColSfen,
        ColBoard,
        ColMoves,
        ColCount
    };

    /// 生成の進み
    enum class RunState {
        NotStarted,  ///< まだ開始していない
        Running,
        Stopping,    ///< 停止を頼み、終わるのを待っている
        Finished,    ///< 目標の数を採択した・探索を終えた
        Stopped,     ///< 利用者が止めた
        Failed       ///< エラーで終わった
    };

    void setupUi();
    void buildProgressSection(QVBoxLayout* mainLayout);
    void buildResultsSection(QVBoxLayout* mainLayout);
    void connectDialogSignals();
    void loadSettings();
    void saveSettings();
    void fitToFont();
    void applyTableHeaderStyle();
    void beginRun(const QString& initialStatus);
    void startRandom(const std::optional<EngineEntry>& engine);
    void startRetrograde(const std::optional<EngineEntry>& engine);
    void startSplice();
    void appendResultRow(const QString& sfen, const QStringList& pv);
    void appendRestoredResults(const QList<TsumeRetrogradeGenerator::FoundPosition>& restored);
    void setRunState(RunState state);
    bool isRunning() const { return m_state == RunState::Running || m_state == RunState::Stopping; }
    void setStatusText(const QString& status);
    QString formatElapsedTime(qint64 ms) const;
    QString exportLine(const Result& result) const;
    QString formatRetroPhase(const TsumeRetrogradeGenerator::Progress& progress) const;

    struct ProgressPanel {
        QPushButton* start = nullptr;
        QPushButton* stop = nullptr;
        QLabel* counts = nullptr;
        QLabel* elapsed = nullptr;
        QLabel* status = nullptr;
        QLabel* verification = nullptr;
        QProgressBar* bar = nullptr;
    };
    struct ResultsPanel {
        TsumeGeneratorResultsModel* model = nullptr;
        QTableView* table = nullptr;
        QLabel* emptyText = nullptr;
        QCheckBox* includePv = nullptr;
        QPushButton* save = nullptr;
        QPushButton* copySelected = nullptr;
        QPushButton* copyAll = nullptr;
    };
    struct FooterPanel {
        QToolButton* fontDecrease = nullptr;
        QToolButton* fontIncrease = nullptr;
        QPushButton* close = nullptr;
    };

    QScrollArea* m_settingsScroll = nullptr;
    TsumeshogiGeneratorSettingsPanel* m_settingsPanel = nullptr;
    ProgressPanel m_progressUi;
    ResultsPanel m_resultsUi;
    FooterPanel m_footerUi;
    SettingsFormBinding m_displayForm;
    TsumeGeneratorRunner* m_runner = nullptr;
    RunState m_state = RunState::NotStarted;
};

#endif // TSUMESHOGIGENERATORDIALOG_H
