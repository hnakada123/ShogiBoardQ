#ifndef MATCHMODULE_H
#define MATCHMODULE_H

/// @file matchmodule.h
/// @brief 対局サブシステム（ローカル・CSA・P2P・チャネル・操作ポリシー・リセット）のモジュール

#include <QObject>
#include <memory>

class AppActivityState;
class ConsecutiveGameSeries;
class CsaGameCoordinator;
class CsaGameUiController;
class EngineDisplayPresenter;
class EngineSlots;
class EvaluationGraphPresenter;
class GameBoard;
class GameChannels;
class JosekiBookSession;
class KifuDocument;
class KifuFileController;
class KifuLoader;
class KifuNavigationState;
class LiveGameSession;
class LocalGameUiController;
class MainWindowAppearanceController;
class MatchCommandController;
class MatchCoordinator;
class MatchRecordSession;
class OperationPolicy;
class P2pGameCoordinator;
class P2pGameUiController;
class PendingDocumentEditors;
class QMainWindow;
class QStatusBar;
class SessionResetCoordinator;
class ShogiClock;
class ShogiView;
class TimeDisplayPresenter;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief ローカル・CSA・P2P の全対局司令塔・チャネル・操作ポリシー・UI コントローラを束ねるモジュール
 */
class MatchModule : public QObject
{
    Q_OBJECT

public:
    struct UiDeps {
        QMainWindow* window = nullptr;
        QStatusBar* statusBar = nullptr;
        AppActivityState* activity = nullptr;
        KifuDocument* document = nullptr;
        KifuNavigationState* navState = nullptr;
        LiveGameSession* liveSession = nullptr;
        KifuLoader* kifuLoader = nullptr;
        KifuFileController* kifuFileController = nullptr;
        EvaluationGraphPresenter* evalGraph = nullptr;
        EngineDisplayPresenter* engineDisplay = nullptr;
        PendingDocumentEditors* pendingEditors = nullptr;
        TimeDisplayPresenter* timePresenter = nullptr;
        ShogiView* shogiView = nullptr;
        MainWindowAppearanceController* appearance = nullptr;
        JosekiBookSession* josekiBook = nullptr;
    };

    MatchModule(EngineSlots* engines, GameBoard* gameBoard, ShogiClock* clock,
                AppActivityState* activity, KifuDocument* document, LiveGameSession* liveSession);
    ~MatchModule() override;

    /// 表示・ドック・棋譜コントローラ生成後にセッションと対局 UI コントローラを構築する
    void setupUi(const UiDeps& deps);

    /// モジュール内部のシグナル接続
    void wireInternal();

    /// 対局関連のメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    /// 終了時の対局停止・エンジン終了・盤入力無効化
    void shutdown();

    EngineSlots* engines() const { return m_engines; }
    MatchCoordinator* coordinator() const { return m_coordinator.get(); }
    ConsecutiveGameSeries* consecutiveGames() const { return m_consecutiveGames.get(); }
    CsaGameCoordinator* csaGame() const { return m_csaGame.get(); }
    MatchRecordSession* recordSession() const { return m_recordSession.get(); }
    MatchCommandController* commands() const { return m_commands.get(); }
    LocalGameUiController* localGameUi() const { return m_localGameUi.get(); }
    CsaGameUiController* csaUi() const { return m_csaUi.get(); }
    P2pGameUiController* p2pUi() const;
    GameChannels* channels() const { return m_channels.get(); }
    OperationPolicy* operationPolicy() const { return m_operationPolicy.get(); }
    SessionResetCoordinator* sessionReset() const { return m_sessionReset.get(); }

private:
    EngineSlots* m_engines = nullptr; ///< MainWindowComposer が所有（解析とも共有し最後に破棄）

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<MatchCoordinator> m_coordinator;
    std::unique_ptr<ConsecutiveGameSeries> m_consecutiveGames;
    std::unique_ptr<CsaGameCoordinator> m_csaGame;
#ifdef SBQ_ENABLE_P2P
    std::unique_ptr<P2pGameCoordinator> m_p2pGame;
#endif
    std::unique_ptr<GameChannels> m_channels;
    std::unique_ptr<OperationPolicy> m_operationPolicy;
    std::unique_ptr<SessionResetCoordinator> m_sessionReset;
    std::unique_ptr<MatchRecordSession> m_recordSession;
    std::unique_ptr<MatchCommandController> m_commands;
    std::unique_ptr<LocalGameUiController> m_localGameUi;
    std::unique_ptr<CsaGameUiController> m_csaUi;
#ifdef SBQ_ENABLE_P2P
    std::unique_ptr<P2pGameUiController> m_p2pUi;
#endif
};

#endif // MATCHMODULE_H
