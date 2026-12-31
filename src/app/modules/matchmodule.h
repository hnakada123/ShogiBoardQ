#ifndef MATCHMODULE_H
#define MATCHMODULE_H

/// @file matchmodule.h
/// @brief 対局 UI サブシステム（リセット・対局棋譜セッション・ローカル/CSA/P2P UI コントローラ）のモジュール

#include <QObject>
#include <memory>

class AnalysisModule;
class AppCoreServices;
class BoardModule;
class CoachController;
class ConsecutiveGameSeries;
class CsaGameCoordinator;
class CsaGameUiController;
class EngineSlots;
class GameChannels;
class LocalGameUiController;
class MatchCommandController;
class GameResultPanel;
class GameResultPresenter;
class MatchCoordinator;
class MatchRecordSession;
class OperationPolicy;
class P2pGameUiController;
class QMainWindow;
class QStatusBar;
class RecordModule;
class SessionResetCoordinator;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief ローカル・CSA・P2P の対局 UI コントローラとリセット連携を束ねるモジュール（Layer 2 / 順位 4）
 *
 * AppCoreServices・RecordModule・BoardModule・AnalysisModule の後に単一コンストラクタで構築され、
 * それらより先に破棄される（厳密 LIFO）。
 */
class MatchModule : public QObject
{
    Q_OBJECT

public:
    MatchModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core,
                RecordModule& record, BoardModule& board, AnalysisModule& analysis);
    ~MatchModule() override;

    /// モジュール内部のシグナル接続
    void wireInternal();

    /// 対局関連のメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    /// 終了時の対局停止・エンジン終了・盤入力無効化
    void shutdown();

    // AppCoreServices への委譲アクセサ（既存呼び出し元互換）
    EngineSlots* engines() const { return m_engines; }
    MatchCoordinator* coordinator() const;
    ConsecutiveGameSeries* consecutiveGames() const;
    CsaGameCoordinator* csaGame() const;
    GameChannels* channels() const;
    OperationPolicy* operationPolicy() const;

    MatchRecordSession* recordSession() const { return m_recordSession.get(); }
    MatchCommandController* commands() const { return m_commands.get(); }
    LocalGameUiController* localGameUi() const { return m_localGameUi.get(); }
    CoachController* coach() const { return m_coach.get(); }
    CsaGameUiController* csaUi() const { return m_csaUi.get(); }
    P2pGameUiController* p2pUi() const;
    SessionResetCoordinator* sessionReset() const { return m_sessionReset.get(); }

private:
    AppCoreServices& m_core;
    EngineSlots* m_engines = nullptr; ///< AppCoreServices が所有

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<SessionResetCoordinator> m_sessionReset;
    std::unique_ptr<MatchRecordSession> m_recordSession;
    std::unique_ptr<MatchCommandController> m_commands;
    GameResultPanel* m_resultPanel = nullptr; ///< 棋譜欄（RecordPane）が所有
    std::unique_ptr<GameResultPresenter> m_gameResult;
    std::unique_ptr<LocalGameUiController> m_localGameUi;
    std::unique_ptr<CoachController> m_coach;
    std::unique_ptr<CsaGameUiController> m_csaUi;
#ifdef SBQ_ENABLE_P2P
    std::unique_ptr<P2pGameUiController> m_p2pUi;
#endif
};

#endif // MATCHMODULE_H
