#ifndef TSUMESHOGIGENERATORSETTINGSPANEL_H
#define TSUMESHOGIGENERATORSETTINGSPANEL_H

/// @file tsumeshogigeneratorsettingspanel.h
/// @brief 詰将棋局面生成ダイアログの、エンジンと生成設定の欄

#include "engineselectionsettings.h"
#include "settingsformbinding.h"
#include "tsumegeneratorrunner.h"
#include "tsumeshogigenerator.h"

#include <QWidget>

#include <optional>

class EngineSelector;
class FilePickerRow;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QGroupBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

/**
 * @brief 詰将棋局面生成ダイアログの上段（エンジンの選択と生成設定）
 *
 * 生成方式（ランダム配置／詰み局面から逆算・編集／手順接合）ごとの固有欄は 3 ページの
 * QStackedWidget で切り替え、方式別のタイムアウト・ファイル指定欄・設定の保存と復元を受け持つ。
 * ディスク I/O は行わず、純粋な入力構造体を返す。
 */
class TsumeshogiGeneratorSettingsPanel : public QWidget
{
    Q_OBJECT

public:
    /// 生成方式（コンボの位置と同じ）
    enum class Mode {
        Random = 0,
        Retrograde = 1,
        Splice = 2
    };

    explicit TsumeshogiGeneratorSettingsPanel(QWidget* parent = nullptr);

    void loadSettings();
    void saveSettings();

    Mode mode() const;
    bool hasEngines() const;
    bool isBuiltinEngineSelected() const;
    std::optional<EngineEntry> selectedEngine() const;
    /// 生成上限（0 は無制限）
    int maxPositions() const;
    /// 説明や長手数向けの設定を開いていて、欄が高くなっているか
    bool isExpanded() const;

    /// ランダム配置の生成の設定（engine が nullopt なら内蔵 df-pn）
    TsumeshogiGenerator::Settings randomSettings(const std::optional<EngineEntry>& engine) const;
    /// 逆算・編集の入力設定（ディスク I/O なしの純粋読み取り。engine が nullopt なら内蔵 df-pn）
    TsumeGeneratorRunner::RetrogradeInput retrogradeInput(const std::optional<EngineEntry>& engine) const;
    /// 手順接合の入力設定（ディスク I/O なしの純粋読み取り。内蔵 df-pn 固定）
    TsumeGeneratorRunner::SpliceInput spliceInput() const;

    /// 生成中は欄を変えられないようにする
    void setRunning(bool running);
    /// 説明や逆算・編集の設定の開閉で変わった高さを、欄の中のレイアウトに計算し直させる
    void refreshLayout();

signals:
    void maxPositionsChanged();
    /// 欄の高さが変わった（説明の開閉・生成方式の切り替え・既定値に戻す）
    void contentHeightChanged();

private slots:
    void onModeChanged(int index);
    void onEngineSelectionChanged();
    void onCheckpointCleared();
    void onResumeCheckpointToggled(bool checked);
    void onRestoreDefaults();
    void toggleHelp(bool visible);
    void showEngineSettingsDialog(const EngineEntry& engine);

private:
    void buildEngineGroup(QVBoxLayout* mainLayout);
    void buildConditionsGroup(QVBoxLayout* mainLayout);
    QWidget* buildCommonRow();
    QWidget* buildRandomPage();
    QWidget* buildRetrogradePage();
    QWidget* buildSplicePage();
    QWidget* buildLongModePieceRow();
    QWidget* buildRetrogradeExtras();
    void buildExtraFilePickers(QFormLayout* filesForm);
    void connectSignals();
    void bindSettings();
    void applyModeUi();
    void updateEngineUi();

    struct Ui {
        QComboBox* engine = nullptr;
        QPushButton* engineSettings = nullptr;
        QLabel* engineNote = nullptr;
        QGroupBox* conditionsGroup = nullptr;
        QComboBox* mode = nullptr;
        QStackedWidget* modeStack = nullptr;
        QWidget* longModePieceRow = nullptr;
        QSpinBox* targetMoves = nullptr;
        QSpinBox* maxPositions = nullptr;
        QSpinBox* maxAttack = nullptr;
        QSpinBox* maxDefend = nullptr;
        QSpinBox* attackRange = nullptr;
        QSpinBox* timeout = nullptr;
        QSpinBox* retroMaxAttack = nullptr;
        QSpinBox* retroMaxDefend = nullptr;
        QSpinBox* beamWidth = nullptr;
        QSpinBox* branchFactor = nullptr;
        QSpinBox* verifyBudget = nullptr;
        QSpinBox* retroTimeout = nullptr;
        QSpinBox* spliceIterations = nullptr;
        QSpinBox* spliceTimeout = nullptr;
        QCheckBox* allowFinalAlternatives = nullptr;
        QCheckBox* requireNoSurplus = nullptr;
        QCheckBox* excludeSimilar = nullptr;
        QCheckBox* splicePreferZeroLoss = nullptr;
        QWidget* retroFilesWidget = nullptr;
        QFormLayout* filesForm = nullptr;
        QLabel* seedFileLabel = nullptr;
        FilePickerRow* seedFileRow = nullptr;
        FilePickerRow* spliceDonorFileRow = nullptr;
        FilePickerRow* excludeFileRow = nullptr;
        FilePickerRow* checkpointFileRow = nullptr;
        QCheckBox* resumeCheckpoint = nullptr;
        QToolButton* help = nullptr;
        QLabel* helpText = nullptr;
        QPushButton* restoreDefaults = nullptr;
    };

    Ui m_ui;
    EngineSelector* m_engineSelector = nullptr;
    SettingsFormBinding m_conditionsForm;
    SettingsFormBinding m_displayForm;
    bool m_running = false;
};

#endif // TSUMESHOGIGENERATORSETTINGSPANEL_H
