#ifndef LOCALGAMEUICONTROLLER_H
#define LOCALGAMEUICONTROLLER_H

/// @file localgameuicontroller.h
/// @brief ローカル対局の画面操作コントローラ（対局開始ダイアログ・連続対局・中断と再開・待った・終局表示）

#include <QObject>
#include <QPointer>
#include <QString>

#include "gamestartoptionsbuilder.h"
#include "matchcoordinator.h"

class ConsecutiveGameSeries;
class GameResultPresenter;
class JosekiBookSession;
class KifuDocument;
class KifuFileController;
class KifuNavigationState;
class LiveGameSession;
class MainWindowAppearanceController;
class MatchRecordSession;
class QMessageBox;
class SessionResetCoordinator;
class ShogiView;
class TimeDisplayPresenter;

/**
 * @brief ローカル対局の画面操作コントローラ（CsaGameUiController / P2pGameUiController と対称）
 *
 * 対局開始ダイアログの起動、連続対局の進行、待った、中断した対局の再開と破棄、
 * 終局メッセージの表示を受け持つ。通信対局や P2P 対局には依存せず、棋譜の記録は
 * 全対局共通の MatchRecordSession に委譲する。
 */
class LocalGameUiController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        MatchCoordinator* match = nullptr;                    ///< ローカル対局の司令塔（必須）
        MatchRecordSession* recordSession = nullptr;          ///< 全対局共通の棋譜セッション（必須）
        ConsecutiveGameSeries* consecutive = nullptr;         ///< 連続対局（必須）
        SessionResetCoordinator* reset = nullptr;             ///< 棋譜と表示の作り直し（必須）
        KifuNavigationState* navState = nullptr;              ///< 表示中の手（必須）
        LiveGameSession* liveSession = nullptr;               ///< 対局の手順の書き先（必須）
        KifuDocument* document = nullptr;                     ///< 棋譜の文書（必須）
        TimeDisplayPresenter* timePresenter = nullptr;        ///< 時計の表示（必須）
        KifuFileController* kifuFileController = nullptr;     ///< 未保存の棋譜の確認（必須）
        ShogiView* shogiView = nullptr;                       ///< 手前に表示している側とダイアログ親（必須）
        MainWindowAppearanceController* appearance = nullptr; ///< 「人を手前に表示する」の盤の反転（必須）
        GameResultPresenter* result = nullptr;                ///< 終局の結果の帯（必須）
        const JosekiBookSession* josekiBook = nullptr;        ///< 定跡ウィンドウで開いている定跡（省略可）
    };

    explicit LocalGameUiController(const Deps& deps, QObject* parent = nullptr);
    ~LocalGameUiController() override;

    /// 計画どおりに対局を始める。beginSeries なら連続対局の1局目として局数を数え始める
    bool startGame(const GameStartPlan& plan, bool beginSeries);

public slots:
    /// 対局開始ダイアログを出し、選んだ条件で対局を始める
    void startGameFromDialog();
    /// 現在の局面から humanSide 側を人間・相手側を内蔵 Shidare にプリセットして対局開始ダイアログを開く
    void startGameFromCurrentPositionWithShidare(Turn humanSide);
    /// 最後の対局と同じ条件・同じ局面から、もう一局始める
    void rematch();
    /// 終局の帯で勧めた強さで、もう一局始める（強さは次の対局開始画面にも残す）
    void playSuggestedStrength();
    void undoTwoMoves();
    void resumeInterruptedGame();
    /// 「新規」時のローカル対局固有の後始末（連続対局・中断した対局を捨てる）
    void abandonLocalGame();
    /// 中断した対局を再開できなくする（棋譜を変えたとき・別の対局を始めたとき）
    void discardInterruptedGame();

    // --- 司令塔・連続対局から ---
    void onGameEnded(const MatchCoordinator::GameEndInfo& info);
    void onGameEndProcessed(const MatchCoordinator::GameEndInfo& info);
    void showGameOverMessage(const QString& title, const QString& message);
    void onGameInterrupted();
    void startNextGame(const GameStartPlan& plan);

private:
    void openStartGameDialog(std::optional<Turn> presetShidareHumanSide);
    /// 条件 request で対局を始める（始められなければ理由を知らせて false）
    bool startRequested(GameStartRequest request);
    /// 終局した対局の勝敗を強さの記録に加え、次に勧める強さを決める
    void updateStrengthSuggestion(const MatchCoordinator::GameEndInfo& info);
    /// 終局の結果を帯に出す（棋譜欄が見えていなければダイアログ）
    void presentResult(const MatchCoordinator::GameEndInfo& info);
    /// 最後の対局でエンジンが指した側（人間対エンジンでなければ -1。StartGameDialogData::players の番号）
    int soleEngineIndex() const;
    QString recordStartSfen() const;
    bool seriesContinues() const;
    QString josekiBookName() const;

    Deps m_deps;
    QPointer<QMessageBox> m_gameOverNotice; ///< 連続対局の途中の局の終局通知（次の通知で閉じる）
    std::optional<GameStartRequest> m_lastRequest; ///< 最後に始めた対局の条件（「もう一局」の元）
    QString m_suggestedStrength;                   ///< 終局の帯で勧めた強さ（EngineStrengthPreset の ID。空なら無し）
};

#endif // LOCALGAMEUICONTROLLER_H
