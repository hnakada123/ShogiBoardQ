#ifndef BOARDMODULE_H
#define BOARDMODULE_H

/// @file boardmodule.h
/// @brief 盤面・時計・操作・候補手矢印・効果音・盤同期サブシステムのモジュール

#include <QObject>
#include <QPointer>
#include <array>
#include <memory>

class AnalysisSession;
class AppActivityState;
class BoardArrowActions;
class BoardInteractionController;
class BoardMoveController;
class BranchTreeEditController;
class ByoyomiSoundPlayer;
class CandidateArrowPresenter;
class EngineSlots;
class GameBoard;
class GameChannels;
class JosekiBookSession;
class KifuDocument;
class KifuNavigationState;
class OperationPolicy;
class PieceSoundPlayer;
class PlayerInfoPresenter;
class PositionEditSession;
class QAction;
class QMainWindow;
class ShogiClock;
class ShogiEngineThinkingModel;
class ShogiView;
class TimeDisplayPresenter;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief 盤・時計・盤面操作・候補手矢印・効果音を束ねる自己完結モジュール
 *
 * KifuNavigationState::changed に応じて盤面と最終手ハイライトを同期する責務も直接保持する。
 */
class BoardModule : public QObject
{
    Q_OBJECT

public:
    BoardModule(QMainWindow& window, QAction* josekiArrowsAction,
                KifuNavigationState* navState, const QString& initialSfen);
    ~BoardModule() override;

    /// 動作状態・チャネル・分岐編集の生成後に局面編集と盤上着手コントローラを構築する
    void setupMoves(AppActivityState* activity, OperationPolicy* policy,
                    GameChannels* channels, BranchTreeEditController* branchEdit);

    /// 定跡・思考モデル・対局者情報のプレゼンタを構築する
    void setupPresenters(const KifuDocument* document, AppActivityState* activity,
                         EngineSlots* engines, AnalysisSession* analysis,
                         const std::array<const ShogiEngineThinkingModel*, 2>& thinking,
                         ShogiEngineThinkingModel* consideration,
                         JosekiBookSession* josekiBook, QAction* josekiDisplay,
                         OperationPolicy* policy);

    /// モジュール内部のシグナル接続
    void wireInternal();

    /// 盤面操作・局面編集・効果音関連のメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    GameBoard* gameBoard() const { return m_gameBoard.get(); }
    ShogiView* shogiView() const;
    BoardInteractionController* boardController() const { return m_boardController.get(); }
    BoardMoveController* boardMoves() const { return m_boardMoves.get(); }
    PositionEditSession* positionEdit() const { return m_positionEdit.get(); }
    ShogiClock* clock() const { return m_clock.get(); }
    TimeDisplayPresenter* timePresenter() const { return m_timePresenter.get(); }
    BoardArrowActions* boardArrows() const { return m_boardArrows.get(); }
    CandidateArrowPresenter* arrows() const { return m_arrows.get(); }
    PieceSoundPlayer* pieceSoundPlayer() const { return m_pieceSoundPlayer.get(); }
    ByoyomiSoundPlayer* byoyomiSoundPlayer() const { return m_byoyomiSoundPlayer.get(); }

private slots:
    /// 表示中のノードへ盤面と最終手ハイライトを合わせる
    void syncToCurrentNode();

private:
    QPointer<ShogiView> m_shogiView;
    KifuNavigationState* m_navState = nullptr;

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<GameBoard> m_gameBoard;
    std::unique_ptr<ShogiClock> m_clock;
    std::unique_ptr<TimeDisplayPresenter> m_timePresenter;
    std::unique_ptr<BoardInteractionController> m_boardController;
    std::unique_ptr<BoardArrowActions> m_boardArrows;
    std::unique_ptr<PieceSoundPlayer> m_pieceSoundPlayer;
    std::unique_ptr<ByoyomiSoundPlayer> m_byoyomiSoundPlayer;
    std::unique_ptr<PositionEditSession> m_positionEdit;
    std::unique_ptr<BoardMoveController> m_boardMoves;
    std::unique_ptr<PlayerInfoPresenter> m_playerInfo;
    std::unique_ptr<CandidateArrowPresenter> m_arrows;
};

#endif // BOARDMODULE_H
