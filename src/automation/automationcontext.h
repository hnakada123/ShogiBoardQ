#ifndef AUTOMATIONCONTEXT_H
#define AUTOMATIONCONTEXT_H

/// @file automationcontext.h
/// @brief 自動化 API のメソッド実装に渡すアプリ側の状態と部品

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

#include "appactivitystate.h"
#include "coachsnapshot.h"

class QMainWindow;
class ShogiBoard;
class ShogiView;
class KifuBranchTree;
class KifuNavigationState;
class KifuNavigationController;
class KifuFileController;
class KifuDocument;
class OperationPolicy;
class PendingDocumentEditors;
class AnalysisSession;
class AutomationInteractionTracker;
class AutomationSelectorRegistry;
class DockRegistry;

/**
 * @brief 自動化 API が参照するアプリの状態と部品（すべて非所有）
 *
 * 部品は起動時に全部作られているので、そのまま指す。設定されていないもの（テストなど）は nullptr。
 */
struct AutomationContext {
    QMainWindow* mainWindow = nullptr;
    const ShogiBoard* board = nullptr;
    ShogiView* shogiView = nullptr;
    KifuBranchTree* branchTree = nullptr;

    const AppActivityState* activity = nullptr;               ///< 動作状態
    const KifuDocument* document = nullptr;                   ///< 開いている棋譜（対局者・上書き保存先・書き出し）
    const AnalysisSession* analysis = nullptr;                ///< 検討・詰み探索（エンジン名）
    const KifuNavigationState* navState = nullptr;            ///< 表示中の手数（分岐ツリーのカーソル）
    KifuNavigationController* navigationController = nullptr;
    const OperationPolicy* operationPolicy = nullptr;              ///< 棋譜を移ってよいか・保存してよいか（kifu.goto・kifu.save。GUI の入口と同じ規則）
    const PendingDocumentEditors* pendingEditors = nullptr;        ///< 未確定の画面編集（コメント・対局情報）の有無
    KifuFileController* kifuFileController = nullptr;
    /// 通信対局の状態 JSON（通信対局が Idle なら nullopt。network 層への直接依存を避けるフック）
    std::function<std::optional<QJsonObject>()> csaStatus;
    /// 指導対局ダイアログのスナップショット（dialogs/ui 層への直接依存を避けるフック）
    std::function<CoachSnapshot()> coachSnapshot;
    AutomationInteractionTracker* interactions = nullptr;     ///< サーバー所有の遅延 UI 操作トラッカー
    AutomationSelectorRegistry* selectorRegistry = nullptr;   ///< サーバー所有のセレクタレジストリ
    const DockRegistry* dockRegistry = nullptr;               ///< メインウィンドウのドック登録表（未設定時は findChildren へフォールバック）

    // メニューウィンドウ（widgets 層）の操作。automation 層からは直接触れないので関数で受け取る
    std::function<QStringList()> menuFavorites;
    std::function<QStringList()> availableMenuActions;
    std::function<void(const QStringList&)> setMenuFavorites;
    std::function<void()> quitApplication;

    /// 表示中の手数（navState が無ければ 0）
    int currentPly() const;
};

#endif // AUTOMATIONCONTEXT_H
