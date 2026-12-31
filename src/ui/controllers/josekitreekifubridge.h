#ifndef JOSEKITREEKIFUBRIDGE_H
#define JOSEKITREEKIFUBRIDGE_H

/// @file josekitreekifubridge.h
/// @brief 定跡ツリーと棋譜ナビゲーション・着手・変化追加の橋渡しロジック

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

#include "josekitree.h"
#include "josekitreewindow.h"
#include "usimove.h"

class AppActivityState;
class BoardMoveController;
class BranchTreeEditController;
class KifuBranchNode;
class KifuNavigationController;
class KifuNavigationState;
class OperationPolicy;
class QWidget;

/**
 * @brief 定跡ツリーの起点局面情報（通常追従・開始局面・ピン留め共通の値型）
 */
struct JosekiTreeRootSpec {
    QString sfen;
    int ply = 0;
    std::optional<UsiMove> prevMove;
    QString label;
    int kifuNodeId = -1;
    QStringList kifuHighlightMoves;

    // 定跡ツリー内探索で基準の棋譜ノードから進んだ場合のアンカー情報
    int anchorKifuNodeId = -1;
    QString anchorSfen;
    std::optional<UsiMove> anchorPrevMove;
    QList<JosekiTree::LineStep> trailFromAnchor; ///< anchor の1手先〜現在起点まで（未探索時は空）

    /// ピン留め表示用の短い説明文
    QString pinDescription() const;

    /// 基準の棋譜ノードからツリー内で1手以上探索移動しているか
    bool hasTrailFromAnchor() const { return !trailFromAnchor.isEmpty(); }
};

/**
 * @brief 定跡ツリーの起点解決・パンくず生成・棋譜移動・対局着手・棋譜展開を担う純ロジック層
 */
class JosekiTreeKifuBridge
{
public:
    struct Deps {
        QWidget *parentWidget = nullptr;
        const KifuNavigationState *navState = nullptr;
        const OperationPolicy *operationPolicy = nullptr;
        const AppActivityState *activity = nullptr;
        BoardMoveController *boardMoves = nullptr;
        BranchTreeEditController *branchEdit = nullptr;
        KifuNavigationController *navController = nullptr;
    };

    explicit JosekiTreeKifuBridge(const Deps &deps);

    bool allowsAdvice() const;
    bool canEditKifu() const;

    /// 現在の棋譜状態とルート種別から起点情報を構築する
    JosekiTreeRootSpec resolveCurrentRoot(JosekiTreeWindow::RootMode mode) const;

    /// 現在の棋譜位置に基づくパンくずリストを構築する
    QList<JosekiTreeWindow::BreadcrumbItem> buildBreadcrumbs(bool pinned, JosekiTreeWindow::RootMode mode) const;

    /// 起点情報に対応する現在の棋譜ノードを解決する（一致しなければ nullptr）
    KifuBranchNode *resolveAnchorNode(const JosekiTreeRootSpec &root) const;

    /// ツリーノードの活性化（局面移動 / 対局着手）可否とボタン文言を返す
    bool canActivateNode(const JosekiTreeRootSpec &activeRoot,
                         const JosekiTree::Node *node,
                         QString *buttonText = nullptr) const;

    /// ツリーノードを活性化する（局面移動、または対局中人間手番の 1 手先着手）。
    /// 移る前の確認のダイアログの間に、activeRoot・snapshot の中身や棋譜が作り直されてもよい
    void activateNode(const JosekiTreeRootSpec &activeRoot,
                      const JosekiTree::Snapshot &snapshot,
                      int nodeId) const;

    /// 選択ノードの手順または配下サブツリーを棋譜の変化として展開する
    void applyToKifu(const JosekiTreeRootSpec &activeRoot,
                     const JosekiTree::Snapshot &snapshot,
                     int nodeId,
                     bool includeDescendants) const;

    /// パンくずクリック時の手数移動
    void selectPly(int ply) const;

    /// アンカーノードから USI 指し手列を辿って一致する既存棋譜ノードを返す
    static KifuBranchNode *followUsiMoves(KifuBranchNode *anchor, const QStringList &usiMoves);

private:
    Deps m_deps;
};

#endif // JOSEKITREEKIFUBRIDGE_H
