#ifndef RECORDMODULE_H
#define RECORDMODULE_H

/// @file recordmodule.h
/// @brief 棋譜サブシステム（モデル・棋譜系パネル・ナビゲーション・編集・入出力）のモジュール

#include <QObject>
#include <QPointer>
#include <memory>

class AppCoreServices;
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
class KifuLibraryUiController;
class KifuLoader;
class KifuNavigationController;
class KifuNavigationState;
class KifuRecordListModel;
class LiveGameSession;
class QMainWindow;
class QStatusBar;
class RecentKifuController;
class RecordPane;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief 棋譜の表示・ナビゲーション・編集・ファイル入出力を束ねる自己完結モジュール（Layer 2 / 順位 1）
 *
 * AppCoreServices（Layer 1）のみに依存し、単一コンストラクタで全コントローラを生成する。
 */
class RecordModule : public QObject
{
    Q_OBJECT

public:
    RecordModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core);
    ~RecordModule() override;

    /// モジュール内部のシグナル接続と未確定エディタ登録
    void wireInternal(QStatusBar* statusBar);

    /// 棋譜関連のメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    /// 起動時の棋譜欄・対局情報欄の初期表示
    void initializeDisplay();

    /// 未保存の棋譜について閉じてよいか確認する
    [[nodiscard]] bool confirmClose();

    // AppCoreServices への委譲アクセサ（既存呼び出し元互換）
    KifuDocument* document() const;
    KifuBranchTree* branchTree() const;
    KifuNavigationState* navState() const;
    LiveGameSession* liveGameSession() const;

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
    KifuLibraryUiController* kifuLibraryUi() const { return m_kifuLibraryUi.get(); }

private:
    AppCoreServices& m_core;

    // パネル（QMainWindow / ドックが所有）
    QPointer<RecordPane> m_recordPane;
    QPointer<CommentEditorPanel> m_commentEditor;
    QPointer<BranchTreeView> m_branchTreeView;
    QPointer<GameInfoPane> m_gameInfoPane;

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<KifuRecordListModel> m_kifuRecord;
    std::unique_ptr<KifuBranchListModel> m_kifuBranch;
    std::unique_ptr<KifuDisplayPresenter> m_kifuDisplay;
    std::unique_ptr<CommentController> m_commentController;
    std::unique_ptr<KifuLoader> m_kifuLoader;
    std::unique_ptr<KifuNavigationController> m_kifuNavController;
    std::unique_ptr<BranchTreeEditController> m_branchEdit;
    std::unique_ptr<KifuFileController> m_kifuFileController;
    std::unique_ptr<KifuLibraryUiController> m_kifuLibraryUi;
    std::unique_ptr<KifuClipboardController> m_kifuClipboard;
    std::unique_ptr<RecentKifuController> m_recentKifu;
};

#endif // RECORDMODULE_H
