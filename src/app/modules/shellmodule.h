#ifndef SHELLMODULE_H
#define SHELLMODULE_H

/// @file shellmodule.h
/// @brief ウィンドウ外殻・ドック・メニュー・状態ポリシー・通知・候補手矢印・自動化サーバーのモジュール

#include <QObject>
#include <memory>

#include "dockregistry.h"

class AnalysisModule;
class AppCoreServices;
class AutomationServer;
class BoardModule;
class CandidateArrowPresenter;
class ThinkingConcealPresenter;
#ifdef QT_DEBUG
class DebugScreenshotShortcut;
#endif
class DialogLauncher;
class DockLayoutManager;
class ImageExportController;
class JosekiModule;
class ColorSchemeController;
class LanguageController;
class MainWindowActions;
class MatchModule;
class MenuWindowController;
class NotificationPresenter;
class QMainWindow;
class RecordModule;
class SettingsResetController;
class UiStatePolicyManager;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief メインウィンドウの外殻・ドック・メニュー・状態ポリシー・通知・候補手矢印・自動化サーバーを束ねる最上位モジュール（Layer 2 / 順位 6）
 *
 * 他の全モジュール生成後に単一コンストラクタで全ドックと外殻コントローラを構築し、破棄時は最初に解放される。
 * 横断操作は MainWindowActions、デバッグ用 F12 スクリーンショットは DebugScreenshotShortcut へ委譲する。
 */
class ShellModule : public QObject
{
    Q_OBJECT

public:
    ShellModule(QMainWindow& window, Ui::MainWindow& ui, AppCoreServices& core,
                RecordModule& record, BoardModule& board, AnalysisModule& analysis,
                MatchModule& match, JosekiModule& joseki);
    ~ShellModule() override;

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
    UiStatePolicyManager* uiStatePolicy() const { return m_uiStatePolicy.get(); }
    NotificationPresenter* notifications() const { return m_notifications.get(); }
    DialogLauncher* dialogLauncher() const { return m_dialogLauncher.get(); }
    MenuWindowController* menuWindowController() const { return m_menuWindowController.get(); }
    ImageExportController* images() const { return m_images.get(); }
    CandidateArrowPresenter* arrows() const { return m_arrows.get(); }
    MainWindowActions* actions() const { return m_actions.get(); }
    AutomationServer* automationServer() const { return m_automationServer.get(); }

private:
    void createDocks(QMainWindow& window, Ui::MainWindow& ui, RecordModule& record,
                     AnalysisModule& analysis, JosekiModule& joseki);
    void createControllers(QMainWindow& window, Ui::MainWindow& ui, AppCoreServices& core,
                           RecordModule& record, BoardModule& board, AnalysisModule& analysis,
                           MatchModule& match, JosekiModule& joseki);

    RecordModule& m_record;
    BoardModule& m_board;

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<NotificationPresenter> m_notifications;
    std::unique_ptr<MenuWindowController> m_menuWindowController;
    std::unique_ptr<DockRegistry> m_dockRegistry;
    std::unique_ptr<DockLayoutManager> m_dockLayoutManager;
    std::unique_ptr<UiStatePolicyManager> m_uiStatePolicy;
    std::unique_ptr<LanguageController> m_languageController;
    std::unique_ptr<ColorSchemeController> m_colorScheme;
    std::unique_ptr<DialogLauncher> m_dialogLauncher;
    std::unique_ptr<ImageExportController> m_images;
    std::unique_ptr<SettingsResetController> m_settingsReset;
    std::unique_ptr<CandidateArrowPresenter> m_arrows;
    std::unique_ptr<ThinkingConcealPresenter> m_thinkingConceal;
    std::unique_ptr<MainWindowActions> m_actions;
    std::unique_ptr<AutomationServer> m_automationServer;
#ifdef QT_DEBUG
    std::unique_ptr<DebugScreenshotShortcut> m_debugScreenshot;
#endif
};

#endif // SHELLMODULE_H
