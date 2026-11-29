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
class QToolButton;
class QVBoxLayout;

/**
 * @brief 詰将棋局面生成ダイアログの上段（エンジンの選択と生成設定）
 *
 * 生成方式（ランダム配置／詰み局面から逆算・編集）ごとの欄の出し分け、欄の値と設定の保存・復元、
 * FilePickerRow によるファイル指定欄を受け持つ。ディスク I/O は行わず、純粋な入力構造体を返す。
 */
class TsumeshogiGeneratorSettingsPanel : public QWidget
{
    Q_OBJECT

public:
    /// 生成方式（コンボの位置と同じ）
    enum class Mode {
        Random = 0,
        Retrograde = 1
    };

    explicit TsumeshogiGeneratorSettingsPanel(QWidget* parent = nullptr);

    void loadSettings();
    void saveSettings();

    Mode mode() const;
    bool hasEngines() const;
    std::optional<EngineEntry> selectedEngine() const;
    /// 生成上限（0 は無制限）
    int maxPositions() const;
    /// 説明か逆算・編集の設定を開いていて、欄が高くなっているか
    bool isExpanded() const;

    /// ランダム配置の生成の設定
    TsumeshogiGenerator::Settings randomSettings(const EngineEntry& engine) const;
    /// 逆算・編集の入力設定（ディスク I/O なしの純粋読み取り）
    TsumeGeneratorRunner::RetrogradeInput retrogradeInput(const EngineEntry& engine) const;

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
    void onCheckpointCleared();
    void onResumeCheckpointToggled(bool checked);
    void onRestoreDefaults();
    void toggleHelp(bool visible);
    void showEngineSettingsDialog(const EngineEntry& engine);

private:
    void buildEngineGroup(QVBoxLayout* mainLayout);
    void buildConditionsGroup(QVBoxLayout* mainLayout);
    void buildConditionRows();
    QWidget* buildRetrogradeExtras();
    void connectSignals();
    void bindSettings();
    void applyModeUi();

    struct Ui {
        QComboBox* engine = nullptr;
        QPushButton* engineSettings = nullptr;
        QGroupBox* conditionsGroup = nullptr;
        QComboBox* mode = nullptr;
        QFormLayout* leftForm = nullptr;
        QFormLayout* rightForm = nullptr;
        QSpinBox* targetMoves = nullptr;
        QSpinBox* maxAttack = nullptr;
        QSpinBox* maxDefend = nullptr;
        QSpinBox* attackRange = nullptr;
        QSpinBox* retroMaxAttack = nullptr;
        QSpinBox* retroMaxDefend = nullptr;
        QSpinBox* beamWidth = nullptr;
        QSpinBox* branchFactor = nullptr;
        QSpinBox* verifyBudget = nullptr;
        QLabel* timeoutLabel = nullptr;
        QSpinBox* timeout = nullptr;
        QSpinBox* maxPositions = nullptr;
        QCheckBox* allowFinalAlternatives = nullptr;
        QCheckBox* requireNoSurplus = nullptr;
        QCheckBox* excludeSimilar = nullptr;
        QWidget* retroFilesWidget = nullptr;
        FilePickerRow* seedFileRow = nullptr;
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
