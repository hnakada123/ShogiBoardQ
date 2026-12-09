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
    };

    explicit JosekiTreeBuildCoordinator(const Deps &deps, QObject *parent = nullptr);
    ~JosekiTreeBuildCoordinator() override;

    /// 再構築を予約する（immediate=true でデバウンスせず即開始）
    void scheduleRebuild(bool immediate = false);

    /// 予約中デバウンスと実行中バックグラウンド構築を停止する
    void cancel();

    /// ピン留めの切替（ON のときは現在解決される起点を固定）
    void setPinned(bool pinned);

    /// ツリー上の任意ノードを起点としてピン留めする
    void pinNodeAsRoot(int nodeId);

    /// オンデマンド展開状態をすべてリセットする
    void resetExpansions();

    /// 指定ノードからさらに規定手数だけ深く展開する
    void expandBranch(int nodeId);

    /// 指定ノード配下で省略されている全候補手を表示する
    void showAllMoves(int parentNodeId);

    /// 合流ノードの配下をこの枝にも展開する
    void expandTransposition(const QString &pathKey);

    bool isPinned() const { return m_pinnedRoot.has_value(); }
    const JosekiTree::Snapshot &snapshot() const { return m_snapshot; }
    const JosekiTreeRootSpec &activeRoot() const { return m_activeRoot; }

signals:
    void buildingChanged(bool building);
    void maxDepthAdjustmentRequested(int maxDepth, bool temporaryOverride);
    void clearCollapsedStateRequested();
    void breadcrumbsReady(const QList<JosekiTreeWindow::BreadcrumbItem> &items);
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
    bool isDisplayEnabled() const;
    JosekiTreeRootSpec resolveEffectiveRoot() const;
    void syncAutoDepthForBook();
    void startBuild();
    QString buildStatusText(const JosekiTree::Snapshot &snapshot) const;

    Deps m_deps;
    QTimer m_debounceTimer;
    AsyncTaskRunner<JosekiTree::Snapshot> m_runner;
    JosekiTree::Snapshot m_snapshot;

    JosekiTreeRootSpec m_pendingRoot;
    JosekiTreeRootSpec m_activeRoot;
    std::optional<JosekiTreeRootSpec> m_pinnedRoot;

    // オンデマンド展開状態（ルートが変わるとリセット）
    QString m_lastBookSourceKey;
    QString m_expansionAnchorKey;
    QHash<QString, int> m_extraDepthByPath;
    QSet<QString> m_showAllMovesPaths;
    QSet<QString> m_expandTranspositionPaths;
};

#endif // JOSEKITREEBUILDCOORDINATOR_H
