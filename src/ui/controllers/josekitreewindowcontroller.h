#ifndef JOSEKITREEWINDOWCONTROLLER_H
#define JOSEKITREEWINDOWCONTROLLER_H

/// @file josekitreewindowcontroller.h
/// @brief 定跡ツリードックの非同期構築・盤面プレビュー・棋譜連動・定跡編集コントローラ

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <optional>

#include "asynctaskrunner.h"
#include "josekitree.h"
#include "usimove.h"

class AppActivityState;
class BoardMoveController;
class BranchTreeEditController;
class JosekiBookSession;
class JosekiTreeWindow;
class KifuBranchNode;
class KifuNavigationController;
class KifuNavigationState;
class OperationPolicy;
class QAction;
class QDockWidget;
class QMenu;
class QWidget;
class ScaledBoardPreviewWidget;

/**
 * @brief 定跡ツリードックの制御（非同期ツリー構築・デバウンス・ミニ盤面・棋譜移動・定跡編集）
 *
 * - JosekiBookSession を定跡ウィンドウと共有し、定跡データの二重保持を行わない。
 * - ドックが前面に表示されている間だけ更新する（QDockWidget::visibilityChanged）。
 * - 構築処理は AsyncTaskRunner<JosekiTree::Snapshot> でワーカースレッド実行し、
 *   連続操作はデバウンス＋世代キャンセルで旧計算を即座に破棄する。
 * - P2P 対局などの助言禁止状態（allowsMoveAdvice == false）ではツリー表示を伏せる。
 */
class JosekiTreeWindowController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget *parentWidget = nullptr;
        JosekiBookSession *book = nullptr;               ///< 開いている定跡（必須・非所有）
        const QAction *josekiDisplay = nullptr;          ///< 定跡ウィンドウの「■ 停止 / ▶ 再開」（非所有・任意）
        const KifuNavigationState *navState = nullptr;   ///< 表示中の手（必須・非所有）
        const OperationPolicy *operationPolicy = nullptr; ///< 動作可否・助言可否（非所有）
        const AppActivityState *activity = nullptr;      ///< 動作状態（必須・非所有）
        BoardMoveController *boardMoves = nullptr;       ///< 対局中の定跡着手（必須・非所有）
        BranchTreeEditController *branchEdit = nullptr;  ///< 棋譜への変化追加（必須・非所有）
        KifuNavigationController *navController = nullptr; ///< 棋譜の局面移動（必須・非所有）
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
    void onBreadcrumbPlyRequested(int ply);
    void onRebuildTimerTimeout();
    void onBuildFinished();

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

    struct RootSpec {
        QString sfen;
        int ply = 0;
        std::optional<UsiMove> prevMove;
        QString label;
        int kifuNodeId = -1;
        QStringList kifuHighlightMoves;
    };

    bool isDockActive() const;
    bool allowsAdvice() const;
    bool isDisplayEnabled() const;
    RootSpec resolveRootSpec() const;
    void updateBreadcrumbs();
    void syncAutoDepthForBook();
    void startBuild();
    void showEmptyState(const QString &message, const QString &status);
    QString buildStatusText(const JosekiTree::Snapshot &snapshot) const;
    void updateSelectionPresentation(int nodeId);
    void updatePreviewBoard(const JosekiTree::Node *node);
    bool canActivateNode(const JosekiTree::Node *node, QString *buttonText = nullptr) const;
    KifuBranchNode *resolveAnchorKifuNode() const;
    void activateNode(int nodeId);
    void applyToKifu(int nodeId, bool includeDescendants);
    void pinNodeAsRoot(int nodeId);

    // 定跡編集（JosekiBookSession::canEdit() 時のみ）
    void editAddBookMove(const QString &sfen);
    void editModifyBookMove(const QString &sfen, const JosekiMove &move);
    void editDeleteBookMove(const QString &sfen, const QString &usiMove);

    Deps m_deps;
    QPointer<JosekiTreeWindow> m_window;
    QPointer<ScaledBoardPreviewWidget> m_previewBoard;
    QPointer<QDockWidget> m_dock;
    bool m_dockShown = false;

    QTimer m_debounceTimer;
    AsyncTaskRunner<JosekiTree::Snapshot> m_runner;
    JosekiTree::Snapshot m_snapshot;

    // 構築開始時のルート情報（完了時に照合・棋譜移動へ使う）
    RootSpec m_pendingRoot;
    RootSpec m_activeRoot;

    // ピン留め状態
    bool m_pinned = false;
    QString m_pinnedSfen;
    int m_pinnedPly = 0;
    std::optional<UsiMove> m_pinnedPrevMove;
    QString m_pinnedLabel;
    int m_pinnedKifuNodeId = -1;

    // オンデマンド展開状態（ルートが変わるとリセット）
    QString m_lastBookSourceKey;
    QString m_expansionAnchorKey;
    QHash<QString, int> m_extraDepthByPath;
    QSet<QString> m_showAllMovesPaths;
    QSet<QString> m_expandTranspositionPaths;

    int m_contextNodeId = -1;
};

#endif // JOSEKITREEWINDOWCONTROLLER_H
