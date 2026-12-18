#ifndef JOSEKITREEBROWSESTATE_H
#define JOSEKITREEBROWSESTATE_H

/// @file josekitreebrowsestate.h
/// @brief 定跡ツリー内ブラウズ履歴・前方本線・保留ジャンプを管理する純状態機械

#include <QList>
#include <QSet>
#include <QString>

#include "josekitree.h"
#include "josekitreekifubridge.h"
#include "josekitreewindow.h"

/**
 * @brief 定跡ツリー内の局面送り・分岐ジャンプ状態を保持する非 QObject 状態機械
 *
 * 棋譜やメイン盤面を動かさずに、基準局面（m_baseRoot）から辿った手順（m_browseTrail）と
 * 前方本線（m_forwardLine）、ワーカースレッドでの延長ジャンプ予約（m_pendingJump）を管理する。
 */
class JosekiTreeBrowseState
{
public:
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

    struct NavigationResult {
        enum class Action {
            None,        ///< 移動なし
            LocalMove,   ///< 既知履歴・本線で即時移動済み（UI即更新＋再構築）
            PendingJump, ///< ワーカースレッドでの本線延長・ジャンプが必要（即時再構築）
        };

        Action action = Action::None;
        bool immediate = false; ///< LocalMove 時の再構築即時フラグ（PendingJump は常に true）

        bool isChanged() const { return action != Action::None; }
    };

    struct JumpResolution {
        QList<JosekiTree::LineStep> resolvedTrail;
        bool jumpApplied = false;
        bool canceled = false;
    };

    /// 基準局面を同期する（アンカーが変わった場合は探索状態をクリアし true を返す）
    bool syncBaseRoot(const JosekiTreeRootSpec &baseRoot);

    /// 探索履歴・前方本線・選択ノード・保留ジャンプをリセットする
    void clear();

    bool isBrowsing() const { return !m_browseTrail.isEmpty(); }
    const JosekiTreeRootSpec &baseRoot() const { return m_baseRoot; }

    /// 基準局面と探索履歴から現在の有効起点を構築する
    JosekiTreeRootSpec effectiveRoot() const;

    /// 基準局面および探索履歴上の既出局面キー集合を返す（循環停止用）
    QSet<QString> visitedKeys() const;

    /// 選択中ノード ID を更新する（変化した場合に true）
    bool setSelectedNodeId(int nodeId);

    /// 予約中のジャンプを取り出して内部状態をクリアする
    PendingJump takePendingJump();

    /// 現在のナビゲーションバー状態を計算する
    JosekiTreeWindow::NavigationState currentNavigationState(const JosekiTree::Snapshot &snapshot,
                                                             bool bookAvailable = true) const;

    /// 探索履歴に基づくパンくずリストを構築する（未探索時は空）
    QList<JosekiTreeWindow::BreadcrumbItem> buildBreadcrumbs() const;

    /// ツリー内移動計画メソッド群
    NavigationResult planNavigateFirst();
    NavigationResult planNavigateStep(const JosekiTree::Snapshot &snapshot, int delta);
    NavigationResult planNavigateLast(const JosekiTree::Snapshot &snapshot);
    NavigationResult planNavigatePrevBranch();
    NavigationResult planNavigateNextBranch(const JosekiTree::Snapshot &snapshot);
    NavigationResult planNavigateToPly(const JosekiTree::Snapshot &snapshot, int ply);

    /// ビルド完了スナップショット（および適用済みジャンプ手順）を状態へ反映する
    void applyBuildResult(const JosekiTree::Snapshot &snapshot,
                          bool jumpApplied,
                          QList<JosekiTree::LineStep> resolvedTrail);

    /// ワーカースレッド用: 保留ジャンプを解決し、options の起点・既出局面・ハイライトを更新する
    static JumpResolution resolvePendingJump(const JosekiBookView &book,
                                             JosekiTree::Options &options,
                                             const PendingJump &pendingJump,
                                             const JosekiTreeRootSpec &baseRoot,
                                             const CancelFlag &cancel);

private:
    QList<JosekiTree::LineStep> stepsFromRootToSelectedNode(const JosekiTree::Snapshot &snapshot) const;
    bool matchesForwardLinePrefix(const QList<JosekiTree::LineStep> &steps) const;
    NavigationResult rewindToOffset(int targetOffset, bool immediate);
    NavigationResult advanceAlongForwardLine(int advance, bool immediate);
    NavigationResult advanceAlongBranchSteps(const QList<JosekiTree::LineStep> &branchSteps,
                                             int advance,
                                             bool immediate);
    NavigationResult navigateToOffset(const JosekiTree::Snapshot &snapshot,
                                      int targetOffset,
                                      bool toEnd,
                                      bool immediate);

    JosekiTreeRootSpec m_baseRoot;
    QString m_baseAnchorKey;
    QList<JosekiTree::LineStep> m_browseTrail;
    QList<JosekiTree::LineStep> m_forwardLine;
    bool m_forwardTruncated = false;
    int m_selectedNodeId = 0;
    PendingJump m_pendingJump;
};

#endif // JOSEKITREEBROWSESTATE_H
