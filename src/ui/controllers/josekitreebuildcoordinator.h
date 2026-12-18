#ifndef JOSEKITREEBUILDCOORDINATOR_H
#define JOSEKITREEBUILDCOORDINATOR_H

/// @file josekitreebuildcoordinator.h
/// @brief 定跡ツリーの非同期構築・デバウンス・ピン留め・オンデマンド展開状態の管理

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <functional>
#include <optional>

#include "asynctaskrunner.h"
#include "josekitree.h"
#include "josekitreekifubridge.h"
#include "josekitreewindow.h"

class JosekiBookSession;
class QAction;

/**
 * @brief 定跡ツリーの非同期ビルド・デバウンス・ピン留め状態・展開状態を統括するコーディネータ
 */
class JosekiTreeBuildCoordinator : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        JosekiBookSession *book = nullptr;
        const QAction *josekiDisplay = nullptr;
        const JosekiTreeKifuBridge *kifu = nullptr;
        const JosekiTreeWindow *window = nullptr;
        std::function<bool()> isActive; ///< 非設定時は常にアクティブ扱い
    };

    explicit JosekiTreeBuildCoordinator(const Deps &deps, QObject *parent = nullptr);
    ~JosekiTreeBuildCoordinator() override;

    /// 再構築を予約する（immediate=true でデバウンスせず即開始）
    void scheduleRebuild(bool immediate = false);

    /// 予約中デバウンスと実行中バックグラウンド構築を停止する
    void cancel();

    /// ツリー上の任意ノードを起点としてピン留めする
    void pinNodeAsRoot(int nodeId);

    /// 合流ノードの配下をこの枝にも展開する
    void expandTransposition(const QString &pathKey);

    /// ツリー上で選択中のノード ID を通知する（別分岐選択時の前方移動・手数上限に反映）
    void setSelectedNodeId(int nodeId);

    bool isPinned() const { return m_pinnedRoot.has_value(); }
    bool isBrowsing() const { return !m_browseTrail.isEmpty(); }
    JosekiTreeWindow::NavigationState currentNavigationState() const;
    const JosekiTree::Snapshot &snapshot() const { return m_snapshot; }
    const JosekiTreeRootSpec &activeRoot() const { return m_activeRoot; }

public slots:
    /// デバウンス付き再構築を予約する（非アクティブ時は何もしない）
    void scheduleDeferredRebuild();
    /// ピン留めの切替（ON のときは現在解決される起点を固定）
    void setPinned(bool pinned);
    /// オンデマンド展開状態をすべてリセットする
    void resetExpansions();
    /// 指定ノードからさらに規定手数だけ深く展開する
    void expandBranch(int nodeId);
    /// 指定ノード配下で省略されている全候補手を表示する
    void showAllMoves(int parentNodeId);
    /// 定跡ツリー内だけで起点を移動する（棋譜・メイン盤面は変更しない）
    void navigateFirst();
    void navigateStep(int delta);
    void navigateLast();
    void navigatePrevBranch();
    void navigateNextBranch();
    void navigateToPly(int ply);

signals:
    void buildingChanged(bool building);
    void clearCollapsedStateRequested();
    void resetSelectionKeyRequested();
    void breadcrumbsReady(const QList<JosekiTreeWindow::BreadcrumbItem> &items, bool followsKifu);
    void navigationStateChanged(const JosekiTreeWindow::NavigationState &state);
    void pinnedStateChanged(bool pinned, const QString &description);
    void emptyStateReady(const QString &message, const QString &status);
    void snapshotReady(const JosekiTree::Snapshot &snapshot,
                       const QString &rootLabel,
                       const QString &status,
                       const QString &emptyMessage);

private slots:
    void onRebuildTimerTimeout();
    void onBuildFinished();

private:
    enum class JumpMode {
        None = 0,
        ToOffset,
        ToEnd,
        NextBranch,
    };

    struct PendingJump {
        JumpMode mode = JumpMode::None;
        int targetOffset = 0;
        QList<JosekiTree::LineStep> seedTrail;
        bool checkSeedEndAsBranch = false;

        bool isActive() const { return mode != JumpMode::None; }
    };

    struct BuildTaskResult {
        JosekiTree::Snapshot snapshot;
        QList<JosekiTree::LineStep> resolvedTrail;
        bool jumpApplied = false;
        bool canceled = false;
    };

    bool isActive() const { return !m_deps.isActive || m_deps.isActive(); }
    bool isDisplayEnabled() const;
    JosekiTreeRootSpec resolveBaseRoot() const;
    JosekiTreeRootSpec buildEffectiveRoot(const JosekiTreeRootSpec &baseRoot,
                                          const QList<JosekiTree::LineStep> &trail) const;
    QList<JosekiTreeWindow::BreadcrumbItem> buildBreadcrumbs() const;
    QList<JosekiTree::LineStep> stepsFromRootToSelectedNode() const;
    bool matchesForwardLinePrefix(const QList<JosekiTree::LineStep> &steps) const;
    void navigateToOffset(int targetOffset, bool toEnd, bool immediate);
    void clearBrowseState();
    void enterEmptyState(const QString &message, const QString &status);
    JosekiTree::Options makeBuildOptions(const JosekiTreeRootSpec &root,
                                         bool bookReadOnly,
                                         bool ignoreExpansions) const;
    static BuildTaskResult executeBuildTask(const JosekiBookView &book,
                                            JosekiTree::Options options,
                                            const PendingJump &pendingJump,
                                            const JosekiTreeRootSpec &baseRoot,
                                            const CancelFlag &cancel);
    void syncBookSourceChange();
    void startBuild();
    QString buildStatusText(const JosekiTree::Snapshot &snapshot) const;

    Deps m_deps;
    QTimer m_debounceTimer;
    AsyncTaskRunner<BuildTaskResult> m_runner;
    JosekiTree::Snapshot m_snapshot;

    JosekiTreeRootSpec m_baseRoot;
    QString m_baseAnchorKey;
    JosekiTreeRootSpec m_pendingRoot;
    JosekiTreeRootSpec m_activeRoot;
    std::optional<JosekiTreeRootSpec> m_pinnedRoot;

    // 定跡ツリー内探索状態（棋譜は動かさず、基準局面から辿った手順と前方本線を保持）
    bool m_bookAvailable = false;
    QList<JosekiTree::LineStep> m_browseTrail;
    QList<JosekiTree::LineStep> m_forwardLine;
    bool m_forwardTruncated = false;
    int m_selectedNodeId = 0;
    PendingJump m_pendingJump;

    // オンデマンド展開状態（ルートが変わるとリセット）
    QString m_lastBookSourceKey;
    QString m_expansionAnchorKey;
    QHash<QString, int> m_extraDepthByPath;
    QSet<QString> m_showAllMovesPaths;
    QSet<QString> m_expandTranspositionPaths;
};

#endif // JOSEKITREEBUILDCOORDINATOR_H
