#ifndef SHELLMODULE_H
#define SHELLMODULE_H

/// @file shellmodule.h
/// @brief ウィンドウ外殻・ドック・メニュー・状態ポリシー・通知・自動化サーバーサブシステムのモジュール

#include <QObject>
#include <memory>

#include "dockregistry.h"

class AnalysisSession;
class AppActivityState;
class AutomationServer;
class BranchTreeView;
class ByoyomiSoundPlayer;
class ConsiderationPanel;
class DebugScreenshotShortcut;
class DialogLauncher;
class DockLayoutManager;
class EngineSlots;
class EvaluationChartWidget;
class ImageExportController;
class JosekiWindow;
class KifuFileController;
class LanguageController;
class LocalGameUiController;
class MainWindowActions;
class MainWindowAppearanceController;
class MatchRecordSession;
class MenuWindowController;
class NotificationPresenter;
class OperationPolicy;
class PieceSoundPlayer;
class PositionEditSession;
class QMainWindow;
class RecordPane;
class SessionResetCoordinator;
class SettingsResetController;
class ShogiView;
class TimeDisplayPresenter;
class UiStatePolicyManager;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief メインウィンドウの外観・ドック・メニューウィンドウ・状態ポリシー・通知・自動化サーバーを束ねるモジュール
 */
class ShellModule : public QObject
{
    Q_OBJECT

public:
    struct ControllerDeps {
        QMainWindow* window = nullptr;
        Ui::MainWindow* ui = nullptr;
        AppActivityState* activity = nullptr;
        OperationPolicy* operationPolicy = nullptr;
        RecordPane* recordPane = nullptr;
        EvaluationChartWidget* evalChart = nullptr;
        BranchTreeView* branchTree = nullptr;
        ConsiderationPanel* considerationTab = nullptr;
        JosekiWindow* josekiWindow = nullptr;
        MatchRecordSession* recordSession = nullptr;
        LocalGameUiController* localGameUi = nullptr;
        PositionEditSession* positionEdit = nullptr;
        KifuFileController* kifuFileController = nullptr;
        SessionResetCoordinator* sessionReset = nullptr;
        AnalysisSession* analysisSession = nullptr;
        EngineSlots* engines = nullptr;
        ShogiView* shogiView = nullptr;
        PieceSoundPlayer* pieceSoundPlayer = nullptr;
        ByoyomiSoundPlayer* byoyomiSoundPlayer = nullptr;
    };

    ShellModule(QMainWindow& window, Ui::MainWindow& ui, ShogiView* shogiView, TimeDisplayPresenter* timePresenter);
    ~ShellModule() override;

    /// 全ドックと保存済みレイアウトメニューを構築する
    void setupDocks(QMainWindow& window, Ui::MainWindow& ui, const DockRegistry::Contents& contents);

    /// UI 状態ポリシー・言語・アクション・ダイアログ・画像書き出し・設定初期化を構築する
    void setupControllers(const ControllerDeps& deps);

    /// モジュール内部のシグナル接続（ErrorBus -> NotificationPresenter）
    void wireInternal();

    /// ウィンドウ外殻・表示・設定・ヘルプ関連のメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    /// ウィンドウサイズ・起動時レイアウト復元・ツールチップ設定
    void finalizeUi(QMainWindow& window);

    /// 終了時のウィンドウサイズ・ドック状態の保存
    void saveState(const QMainWindow& window);

    /// 自動化 API サーバーを所有権付きで設定する
    void setAutomationServer(std::unique_ptr<AutomationServer> server);

    DockRegistry* dockRegistry() const { return m_dockRegistry.get(); }
    DockLayoutManager* dockLayoutManager() const { return m_dockLayoutManager.get(); }
    MainWindowAppearanceController* appearance() const { return m_appearance.get(); }
    UiStatePolicyManager* uiStatePolicy() const { return m_uiStatePolicy.get(); }
    NotificationPresenter* notifications() const { return m_notifications.get(); }
    MainWindowActions* actions() const { return m_actions.get(); }
    DialogLauncher* dialogLauncher() const { return m_dialogLauncher.get(); }
    MenuWindowController* menuWindowController() const { return m_menuWindowController.get(); }
    LanguageController* languageController() const { return m_languageController.get(); }
    ImageExportController* images() const { return m_images.get(); }
    SettingsResetController* settingsReset() const { return m_settingsReset.get(); }
    AutomationServer* automationServer() const { return m_automationServer.get(); }

private:
    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<MainWindowAppearanceController> m_appearance;
    std::unique_ptr<NotificationPresenter> m_notifications;
    std::unique_ptr<MenuWindowController> m_menuWindowController;
    std::unique_ptr<DockRegistry> m_dockRegistry;
    std::unique_ptr<DockLayoutManager> m_dockLayoutManager;
    std::unique_ptr<UiStatePolicyManager> m_uiStatePolicy;
    std::unique_ptr<LanguageController> m_languageController;
    std::unique_ptr<MainWindowActions> m_actions;
    std::unique_ptr<DialogLauncher> m_dialogLauncher;
    std::unique_ptr<ImageExportController> m_images;
    std::unique_ptr<SettingsResetController> m_settingsReset;
    std::unique_ptr<AutomationServer> m_automationServer;
#ifdef QT_DEBUG
    std::unique_ptr<DebugScreenshotShortcut> m_debugScreenshot;
#endif
};

#endif // SHELLMODULE_H
