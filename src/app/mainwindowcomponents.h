#ifndef MAINWINDOWCOMPONENTS_H
#define MAINWINDOWCOMPONENTS_H

/// @file mainwindowcomponents.h
/// @brief MainWindow が束ねる部品の 6 サブシステム構造。生成と所有は MainWindowComposer

#include <QDockWidget>
#include <memory>

// 棋譜の正本・表示・ファイル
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
class RecordPane;

// 盤・時計・音声・矢印
class BoardArrowActions;
class BoardInteractionController;
class BoardMoveController;
class ByoyomiSoundPlayer;
class CandidateArrowPresenter;
class GameBoard;
class PieceSoundPlayer;
class PositionEditSession;
class ShogiClock;
class ShogiView;
class TimeDisplayPresenter;

// 対局・通信対局・ポリシー
class ConsecutiveGameSeries;
class CsaGameCoordinator;
class CsaGameUiController;
class EngineSlots;
class GameChannels;
class LocalGameUiController;
class MatchCoordinator;
class MatchRecordSession;
class OperationPolicy;
class P2pGameCoordinator;
class P2pGameUiController;
class SessionResetCoordinator;

// 解析・検討・ログ・グラフ
class AnalysisResultsPanel;
class AnalysisSession;
class ConsiderationPanel;
class CsaLogPanel;
class EngineDisplayPresenter;
class EngineStatusModel;
class EvaluationChartWidget;
class EvaluationGraphPresenter;
class KifuAnalysisController;
class KifuAnalysisListModel;
class KifuAnalysisSession;
class PvBoardController;
class ShogiEngineThinkingModel;
class ThinkingPanel;
class TsumeSearchController;
class UsiCommandController;
class UsiLogPanel;

// 定跡
class JosekiBookSession;
class JosekiRegistrationController;
class JosekiTreeWindowController;
class JosekiWindowController;

// ウィンドウ外殻・ドック・メニュー・自動化
class AutomationServer;
class DialogLauncher;
class DockLayoutManager;
class DockRegistry;
class ImageExportController;
class LanguageController;
class MainWindowActions;
class MainWindowAppearanceController;
class MenuWindowController;
class NotificationPresenter;
class SettingsResetController;
class UiStatePolicyManager;

/**
 * @brief 起動時に MainWindowComposer が依存順に作る部品の 6 サブシステム一覧
 *
 * QObject は MainWindow または 4 層の m_owned* を親にして作る（生ポインタ、親が破棄する）。
 * QObject でないものは unique_ptr で持つ。どれも起動時に 1 回だけ作り、作り直さない
 * （自動化 API のサーバーだけは --automation 指定時に作る）。
 */
struct MainWindowComponents {
    /// 棋譜の正本・モデル・棋譜系パネル・ファイル入出力
    struct RecordSubsystem {
        KifuDocument* document = nullptr;                   ///< 開いている棋譜（対局情報・保存先・分岐ツリー所有）
        KifuBranchTree* branchTree = nullptr;
        KifuNavigationState* navState = nullptr;
        LiveGameSession* liveGameSession = nullptr;
        KifuNavigationController* kifuNavController = nullptr;
        KifuRecordListModel* kifuRecord = nullptr;
        KifuBranchListModel* kifuBranch = nullptr;
        RecordPane* recordPane = nullptr;
        BranchTreeView* branchTreeView = nullptr;           ///< 分岐ツリードック
        CommentEditorPanel* commentEditor = nullptr;        ///< 棋譜コメントドック
        GameInfoPane* gameInfoPane = nullptr;
        KifuDisplayPresenter* kifuDisplay = nullptr;        ///< 棋譜欄・分岐候補・分岐ツリー
        BranchTreeEditController* branchEdit = nullptr;     ///< 分岐の編集と盤上の変化の記録
        CommentController* commentController = nullptr;
        KifuLoader* kifuLoader = nullptr;
        KifuFileController* kifuFileController = nullptr;
        KifuClipboardController* kifuClipboard = nullptr;
    };

    /// 盤・時計・盤面操作・候補手矢印・効果音
    struct BoardSubsystem {
        GameBoard* gameBoard = nullptr;
        ShogiView* shogiView = nullptr;
        BoardInteractionController* boardController = nullptr;
        BoardMoveController* boardMoves = nullptr;          ///< 盤で指した手を動作状態に応じて処理する
        PositionEditSession* positionEdit = nullptr;
        ShogiClock* clock = nullptr;
        TimeDisplayPresenter* timePresenter = nullptr;
        BoardArrowActions* boardArrows = nullptr;           ///< 盤の矢印を出すかの切り替え
        CandidateArrowPresenter* arrows = nullptr;          ///< 候補手の矢印
        PieceSoundPlayer* pieceSoundPlayer = nullptr;
        ByoyomiSoundPlayer* byoyomiSoundPlayer = nullptr;
    };

    /// 対局司令塔（ローカル / CSA / P2P）・チャネル・操作ポリシー・リセット
    struct MatchSubsystem {
        EngineSlots* engines = nullptr;                     ///< エンジンの枠 E1・E2（対局と検討で共有）
        MatchCoordinator* coordinator = nullptr;            ///< ローカル対局の司令塔
        ConsecutiveGameSeries* consecutiveGames = nullptr;
        CsaGameCoordinator* csaGame = nullptr;              ///< 通信対局の司令塔
        P2pGameCoordinator* p2pGame = nullptr;              ///< P2P対局の司令塔（P2P対局を含むビルドだけ）
        MatchRecordSession* recordSession = nullptr;        ///< 全対局共用の棋譜の受け手とチャネル操作
        LocalGameUiController* localGameUi = nullptr;       ///< ローカル対局の開始・中断再開・連続対局と画面への反映
        CsaGameUiController* csaUi = nullptr;               ///< 通信対局の開始と画面への反映
        P2pGameUiController* p2pUi = nullptr;               ///< P2P対局の画面（P2P対局を含むビルドだけ）
        std::unique_ptr<GameChannels> channels;
        std::unique_ptr<OperationPolicy> operationPolicy;
        std::unique_ptr<SessionResetCoordinator> sessionReset;
    };

    /// 検討・棋譜解析・詰み探索・思考モデル・評価値グラフ・通信ログ
    struct AnalysisSubsystem {
        ShogiEngineThinkingModel* thinking1 = nullptr;
        ShogiEngineThinkingModel* thinking2 = nullptr;
        ShogiEngineThinkingModel* consideration = nullptr;  ///< 検討・読み筋表示・矢印が同じものを使う
        KifuAnalysisListModel* model = nullptr;             ///< 棋譜解析の結果
        EngineStatusModel* commLog1 = nullptr;
        EngineStatusModel* commLog2 = nullptr;
        ThinkingPanel* thinkingPanel = nullptr;             ///< 思考ドック
        ConsiderationPanel* considerationTab = nullptr;     ///< 検討ドック
        UsiLogPanel* usiLog = nullptr;                      ///< USI通信ログドック
        CsaLogPanel* csaLog = nullptr;                      ///< CSA通信ログドック
        EvaluationChartWidget* evalChart = nullptr;
        AnalysisResultsPanel* analysisResults = nullptr;
        AnalysisSession* analysisSession = nullptr;         ///< 検討・詰み探索
        KifuAnalysisSession* kifuAnalysisSession = nullptr; ///< 棋譜解析の実行（画面は KifuAnalysisController）
        EngineDisplayPresenter* engineDisplay = nullptr;    ///< エンジンの表示（思考・検討・通信ログ・系列名）
        EvaluationGraphPresenter* evalGraph = nullptr;
        KifuAnalysisController* kifuAnalysis = nullptr;
        TsumeSearchController* tsumeSearch = nullptr;
        PvBoardController* pvBoardController = nullptr;
        UsiCommandController* usiCommandController = nullptr;
    };

    /// 定跡セッション・定跡ウィンドウ制御・定跡登録
    struct JosekiSubsystem {
        JosekiBookSession* book = nullptr;                  ///< 開いている定跡ファイル
        JosekiWindowController* windowController = nullptr;
        JosekiTreeWindowController* treeController = nullptr; ///< 定跡ツリードック制御
        JosekiRegistrationController* registration = nullptr; ///< 思考の表・棋譜解析の結果から定跡に登録
    };

    /// ウィンドウ外殻・ドック・メニュー・状態ポリシー・通知・自動化サーバー
    struct WindowShell {
        DockRegistry* dockRegistry = nullptr;               ///< ドック（表・作成・規定の配置・状態の保存）
        DockLayoutManager* dockLayoutManager = nullptr;
        MainWindowAppearanceController* appearance = nullptr;
        UiStatePolicyManager* uiStatePolicy = nullptr;
        NotificationPresenter* notifications = nullptr;
        MainWindowActions* actions = nullptr;
        DialogLauncher* dialogLauncher = nullptr;
        MenuWindowController* menuWindowController = nullptr;
        LanguageController* languageController = nullptr;
        ImageExportController* images = nullptr;
        SettingsResetController* settingsReset = nullptr;
        AutomationServer* automationServer = nullptr;       ///< --automation 指定時だけ作る
    };

    RecordSubsystem record;
    BoardSubsystem board;
    MatchSubsystem match;
    AnalysisSubsystem analysis;
    JosekiSubsystem joseki;
    WindowShell shell;
};

#endif // MAINWINDOWCOMPONENTS_H
