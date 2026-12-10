#ifndef JOSEKIMODULE_H
#define JOSEKIMODULE_H

/// @file josekimodule.h
/// @brief 定跡サブシステム（セッション・ウィンドウ制御・定跡ツリー・登録）のモジュール

#include <QObject>
#include <memory>

class AppActivityState;
class BoardMoveController;
class BranchTreeEditController;
class JosekiBookSession;
class JosekiRegistrationController;
class JosekiTreeWindowController;
class JosekiWindowController;
class KifuAnalysisListModel;
class KifuNavigationController;
class KifuNavigationState;
class OperationPolicy;
class QAction;
class QDockWidget;
class QMainWindow;
class QStatusBar;

/**
 * @brief 定跡セッション・定跡ウィンドウ・定跡ツリー・定跡登録を束ねる自己完結モジュール
 */
class JosekiModule : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QMainWindow* window = nullptr;
        QStatusBar* statusBar = nullptr;
        QAction* josekiArrowsAction = nullptr;
        KifuNavigationState* navState = nullptr;
        OperationPolicy* operationPolicy = nullptr;
        AppActivityState* activity = nullptr;
        BoardMoveController* boardMoves = nullptr;
        BranchTreeEditController* branchEdit = nullptr;
        KifuNavigationController* navController = nullptr;
        KifuAnalysisListModel* analysisModel = nullptr;
    };

    explicit JosekiModule(const Deps& deps);
    ~JosekiModule() override;

    /// ドック生成後に定跡ウィンドウ・定跡ツリードックを結び付ける
    void attachDocks(QDockWidget* josekiDock, QDockWidget* josekiTreeDock);

    /// モジュール内部のシグナル接続
    void wireInternal();

    /// 未保存の定跡について閉じてよいか確認する
    [[nodiscard]] bool confirmClose();
    /// アプリを終えるときに呼ぶ（終了の確認の後で、定跡のドックが閉じられても確かめ直さない）
    void shutdown();

    JosekiBookSession* book() const { return m_book.get(); }
    JosekiWindowController* windowController() const { return m_windowController.get(); }
    JosekiTreeWindowController* treeController() const { return m_treeController.get(); }
    JosekiRegistrationController* registration() const { return m_registration.get(); }

private:
    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<JosekiBookSession> m_book;
    std::unique_ptr<JosekiWindowController> m_windowController;
    std::unique_ptr<JosekiTreeWindowController> m_treeController;
    std::unique_ptr<JosekiRegistrationController> m_registration;
};

#endif // JOSEKIMODULE_H
