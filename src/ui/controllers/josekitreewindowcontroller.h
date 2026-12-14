#ifndef JOSEKITREEWINDOWCONTROLLER_H
#define JOSEKITREEWINDOWCONTROLLER_H

/// @file josekitreewindowcontroller.h
/// @brief 定跡ツリードックの UI 連携・盤面プレビュー・右クリックメニュー制御コントローラ

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <memory>

#include "josekitree.h"
#include "josekitreekifubridge.h"
#include "josekitreewindow.h"

class AppActivityState;
class BoardMoveController;
class BranchTreeEditController;
class JosekiBookSession;
class JosekiTreeBuildCoordinator;
class KifuNavigationController;
class KifuNavigationState;
class OperationPolicy;
class QAction;
class QDockWidget;
class QMenu;
class QStatusBar;
class QWidget;
class ScaledBoardPreviewWidget;

/**
 * @brief 定跡ツリードックの薄い UI オーケストレータ
 *
 * - 非同期構築・デバウンス・ピン留め・オンデマンド展開は JosekiTreeBuildCoordinator に委譲する。
 * - 棋譜起点解決・パンくず・移動/着手・変化展開は JosekiTreeKifuBridge に委譲する。
 * - 定跡手の追加・編集・削除ダイアログは JosekiMoveEditService に委譲する。
 */
class JosekiTreeWindowController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget *parentWidget = nullptr;
        JosekiBookSession *book = nullptr;                 ///< 開いている定跡（必須・非所有）
        const QAction *josekiDisplay = nullptr;            ///< 定跡ウィンドウの「■ 停止 / ▶ 再開」（非所有・任意）
        const KifuNavigationState *navState = nullptr;     ///< 表示中の手（必須・非所有）
        const OperationPolicy *operationPolicy = nullptr;  ///< 動作可否・助言可否（非所有）
        const AppActivityState *activity = nullptr;        ///< 動作状態（必須・非所有）
        BoardMoveController *boardMoves = nullptr;         ///< 対局中の定跡着手（必須・非所有）
        BranchTreeEditController *branchEdit = nullptr;    ///< 棋譜への変化追加（必須・非所有）
        KifuNavigationController *navController = nullptr; ///< 棋譜の局面移動（必須・非所有）
        QStatusBar *statusBar = nullptr;                   ///< Undo 完了等のステータス通知先（任意・非所有）
    };

    explicit JosekiTreeWindowController(const Deps &deps, QObject *parent = nullptr);
    ~JosekiTreeWindowController() override;

    JosekiTreeWindow *treeWindow() const;

    /// 定跡ツリードックを登録する（前面に出ている間だけ構築・更新する）
    void attachDock(QDockWidget *dock);

    /// 定跡ツリードックを開いて前面へ出す（定跡ウィンドウのボタンから呼ぶ）
    void showAndRaiseDock();

    /// テスト・同期用: 即座に再構築をスケジュールする
    void scheduleRebuild(bool immediate = false);

private slots:
    void onDockVisibilityChanged(bool visible);
    void onNavigationOrActivityChanged();
    void onBookContentChanged();
    void onFilterSettingsChanged();
    void onPinToggled(bool pinned);
    void onResetExpansionsRequested();
    void onUndoRequested();
    void onUndoAvailabilityChanged();
    void onBreadcrumbPlyRequested(int ply);
    void onNavigateFirstRequested();
    void onNavigateBack10Requested();
    void onNavigatePrevRequested();
    void onNavigateNextRequested();
    void onNavigateFwd10Requested();
    void onNavigateLastRequested();
    void onNavigatePrevBranchRequested();
    void onNavigateNextBranchRequested();
    void onNavigateToPlyRequested(int ply);

    void onBuildingChanged(bool building);
    void onClearCollapsedStateRequested();
    void onResetSelectionKeyRequested();
    void onBreadcrumbsReady(const QList<JosekiTreeWindow::BreadcrumbItem> &items);
    void onNavigationStateChanged(const JosekiTreeWindow::NavigationState &state);
    void onPinnedStateChanged(bool pinned, const QString &description);
    void onEmptyStateReady(const QString &message, const QString &status);
    void onSnapshotReady(const JosekiTree::Snapshot &snapshot,
                         const QString &rootLabel,
                         const QString &status,
                         const QString &emptyMessage);

    void onNodeSelected(int nodeId);
    void onNodeActivated(int nodeId);
    void onActivateSelectedRequested();
    void onExpandBranchRequested(int nodeId);
    void onShowAllMovesRequested(int parentNodeId);
    void onNodeContextMenuAboutToShow(int nodeId, QMenu *menu);
    void onContextActionTriggered(QAction *action);
    void onPreviewFlipToggled(bool flipped);
    void onPreviewVisibilityChanged(bool visible);

private:
    enum class ContextAction {
        Activate = 1,
        ExpandMore,
        ShowAllMoves,
        ExpandTransposition,
        JumpToTransposition,
        PinThisPosition,
        ApplyLineToKifu,
        ApplySubtreeToKifu,
        CopySfen,
        CopyMoves,
        AddBookMove,
        EditBookMove,
        DeleteBookMove,
        MoveBookMoveToTop,
        SortByFrequency,
        SortByValue,
    };

    bool isDockActive() const;
    void updateSelectionPresentation(int nodeId);
    void updatePreviewBoard(const JosekiTree::Node *node);

    Deps m_deps;
    JosekiTreeKifuBridge m_kifuBridge;
    QPointer<JosekiTreeWindow> m_window;
    QPointer<ScaledBoardPreviewWidget> m_previewBoard;
    QPointer<QDockWidget> m_dock;
    std::unique_ptr<JosekiTreeBuildCoordinator> m_builder;
    bool m_dockShown = false;

    int m_contextNodeId = -1;
    QString m_contextPathKey;
};

#endif // JOSEKITREEWINDOWCONTROLLER_H
