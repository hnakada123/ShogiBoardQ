#ifndef RECORDMODULE_H
#define RECORDMODULE_H

/// @file recordmodule.h
/// @brief 棋譜サブシステム（正本・モデル・棋譜系パネル・ナビゲーション・編集・入出力）のモジュール

#include <QObject>
#include <QPointer>
#include <memory>

class AppActivityState;
class BranchTreeEditController;
class BranchTreeView;
class CommentController;
class CommentEditorPanel;
class GameInfoPane;
class KifuBranchListModel;
class KifuBranchTree;
class KifuClipboardController;
class KifuDisplayPresenter;
class KifuDocument;
class KifuFileController;
class KifuLoader;
class KifuNavigationController;
class KifuNavigationState;
class KifuRecordListModel;
class LiveGameSession;
class OperationPolicy;
class PendingDocumentEditors;
class QMainWindow;
class QStatusBar;
class RecordPane;
class ShogiBoard;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief 棋譜の正本・表示・編集・ファイル入出力を束ねる自己完結モジュール
 *
 * 所有する非ウィジェット部品は std::unique_ptr で宣言順（低層→高層）に保持し、
 * C++ の逆順破棄（LIFO）で安全に解放する。
 */
class RecordModule : public QObject
{
    Q_OBJECT

public:
    RecordModule(QMainWindow& window, QStatusBar* statusBar);
    ~RecordModule() override;

    /// OperationPolicy・盤面・共有基盤の生成後に操作コントローラを構築する
    void setupControllers(QMainWindow& window, OperationPolicy* policy, AppActivityState* activity,
                          PendingDocumentEditors* pendingEditors, ShogiBoard* board);

    /// モジュール内部のシグナル接続と未確定エディタ登録
    void wireInternal(PendingDocumentEditors& pendingEditors, QStatusBar* statusBar);

    /// 棋譜関連のメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    /// 起動時の棋譜欄・対局情報欄の初期表示
    void initializeDisplay();

    /// 未保存の棋譜について閉じてよいか確認する
    [[nodiscard]] bool confirmClose();

    KifuDocument* document() const { return m_document.get(); }
    KifuBranchTree* branchTree() const { return m_branchTree; }
    KifuNavigationState* navState() const { return m_navState.get(); }
    LiveGameSession* liveGameSession() const { return m_liveGameSession.get(); }
    KifuNavigationController* kifuNavController() const { return m_kifuNavController.get(); }
    KifuRecordListModel* kifuRecord() const { return m_kifuRecord.get(); }
    KifuBranchListModel* kifuBranch() const { return m_kifuBranch.get(); }
    RecordPane* recordPane() const;
    BranchTreeView* branchTreeView() const;
    CommentEditorPanel* commentEditor() const;
    GameInfoPane* gameInfoPane() const;
    KifuDisplayPresenter* kifuDisplay() const { return m_kifuDisplay.get(); }
    BranchTreeEditController* branchEdit() const { return m_branchEdit.get(); }
    CommentController* commentController() const { return m_commentController.get(); }
    KifuLoader* kifuLoader() const { return m_kifuLoader.get(); }
    KifuFileController* kifuFileController() const { return m_kifuFileController.get(); }
    KifuClipboardController* kifuClipboard() const { return m_kifuClipboard.get(); }

private:
    // パネル（QMainWindow / ドックが所有）
    QPointer<RecordPane> m_recordPane;
    QPointer<BranchTreeView> m_branchTreeView;
    QPointer<CommentEditorPanel> m_commentEditor;
    QPointer<GameInfoPane> m_gameInfoPane;

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<KifuDocument> m_document;
    KifuBranchTree* m_branchTree = nullptr; ///< m_document が所有
    std::unique_ptr<KifuNavigationState> m_navState;
    std::unique_ptr<LiveGameSession> m_liveGameSession;
    std::unique_ptr<KifuRecordListModel> m_kifuRecord;
    std::unique_ptr<KifuBranchListModel> m_kifuBranch;
    std::unique_ptr<KifuDisplayPresenter> m_kifuDisplay;
    std::unique_ptr<CommentController> m_commentController;
    std::unique_ptr<KifuLoader> m_kifuLoader;
    std::unique_ptr<KifuNavigationController> m_kifuNavController;
    std::unique_ptr<BranchTreeEditController> m_branchEdit;
    std::unique_ptr<KifuFileController> m_kifuFileController;
    std::unique_ptr<KifuClipboardController> m_kifuClipboard;
};

#endif // RECORDMODULE_H
