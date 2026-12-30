#ifndef JOSEKIMODULE_H
#define JOSEKIMODULE_H

/// @file josekimodule.h
/// @brief 定跡サブシステム（ウィンドウ制御・定跡ツリー・登録）のモジュール

#include <QObject>
#include <memory>

class AnalysisModule;
class AppCoreServices;
class BoardModule;
class JosekiBookSession;
class JosekiOpeningPresenter;
class JosekiRegistrationController;
class JosekiStudyUiController;
class JosekiTreeWindowController;
class JosekiWindowController;
class KifuMistakeDrillController;
class MistakeReviewController;
class QDockWidget;
class QMainWindow;
class QStatusBar;
class RecordModule;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief 定跡ウィンドウ・定跡ツリー・定跡登録を束ねる自己完結モジュール（Layer 2 / 順位 5）
 *
 * 定跡データの正本（JosekiBookSession）は AppCoreServices が所有し、本モジュールは UI コントローラ群のみを担う。
 */
class JosekiModule : public QObject
{
    Q_OBJECT

public:
    JosekiModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core,
                 RecordModule& record, BoardModule& board, AnalysisModule& analysis);
    ~JosekiModule() override;

    /// ドック生成後に定跡ウィンドウ・定跡ツリードックを結び付ける
    void attachDocks(QDockWidget* josekiDock, QDockWidget* josekiTreeDock);

    /// モジュール内部のシグナル接続
    void wireInternal();

    /// 定跡学習などのメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    /// 未保存の定跡について閉じてよいか確認する
    [[nodiscard]] bool confirmClose();
    /// アプリを終えるときに呼ぶ（終了の確認の後で、定跡のドックが閉じられても確かめ直さない）
    void shutdown();

    JosekiBookSession* book() const;
    JosekiWindowController* windowController() const { return m_windowController.get(); }
    JosekiTreeWindowController* treeController() const { return m_treeController.get(); }
    JosekiRegistrationController* registration() const { return m_registration.get(); }
    JosekiStudyUiController* studyController() const { return m_studyController.get(); }
    MistakeReviewController* mistakeReview() const { return m_mistakeReview.get(); }
    KifuMistakeDrillController* mistakeDrill() const { return m_mistakeDrill.get(); }

private:
    AppCoreServices& m_core;
    AnalysisModule& m_analysis;

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<JosekiWindowController> m_windowController;
    std::unique_ptr<JosekiTreeWindowController> m_treeController;
    std::unique_ptr<JosekiRegistrationController> m_registration;
    std::unique_ptr<JosekiStudyUiController> m_studyController;
    std::unique_ptr<MistakeReviewController> m_mistakeReview;
    std::unique_ptr<KifuMistakeDrillController> m_mistakeDrill;
    std::unique_ptr<JosekiOpeningPresenter> m_openingPresenter;
};

#endif // JOSEKIMODULE_H
