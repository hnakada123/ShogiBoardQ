#ifndef BOARDMODULE_H
#define BOARDMODULE_H

/// @file boardmodule.h
/// @brief 盤面・時計表示・外観制御・盤上操作・効果音・盤同期サブシステムのモジュール

#include <QObject>
#include <QPointer>
#include <memory>

class AppCoreServices;
class BoardArrowActions;
class BoardInteractionController;
class BoardMoveController;
class BoardSyncController;
class BranchTreeEditController;
class ByoyomiSoundPlayer;
class GameBoard;
class MainWindowAppearanceController;
class PieceSoundPlayer;
class PlayerInfoPresenter;
class PositionEditSession;
class QMainWindow;
class ShogiClock;
class ShogiView;
class TimeDisplayPresenter;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief 盤面ビュー・外観・盤上操作・効果音・対局者表示・盤同期を束ねる自己完結モジュール（Layer 2 / 順位 2）
 *
 * AppCoreServices と RecordModule::branchEdit() のみに依存し、単一コンストラクタで全部品を生成する。
 * CandidateArrowPresenter は最上位の ShellModule に配置し、厳密な LIFO 破棄順序を保つ。
 */
class BoardModule : public QObject
{
    Q_OBJECT

public:
    BoardModule(QMainWindow& window, Ui::MainWindow& ui, AppCoreServices& core,
                BranchTreeEditController* branchEdit);
    ~BoardModule() override;

    /// モジュール内部のシグナル接続
    void wireInternal();

    /// 盤面操作・局面編集・効果音関連のメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    // AppCoreServices への委譲アクセサ（既存呼び出し元互換）
    GameBoard* gameBoard() const;
    ShogiClock* clock() const;

    ShogiView* shogiView() const;
    MainWindowAppearanceController* appearance() const { return m_appearance.get(); }
    BoardInteractionController* boardController() const { return m_boardController.get(); }
    BoardMoveController* boardMoves() const { return m_boardMoves.get(); }
    BoardSyncController* boardSync() const { return m_boardSync.get(); }
    PositionEditSession* positionEdit() const { return m_positionEdit.get(); }
    TimeDisplayPresenter* timePresenter() const { return m_timePresenter.get(); }
    BoardArrowActions* boardArrows() const { return m_boardArrows.get(); }
    PieceSoundPlayer* pieceSoundPlayer() const { return m_pieceSoundPlayer.get(); }
    ByoyomiSoundPlayer* byoyomiSoundPlayer() const { return m_byoyomiSoundPlayer.get(); }

private:
    /// 全コントローラ破棄後に ShogiView から ShogiBoard への参照を外す RAII ガード
    struct ShogiViewBoardGuard {
        QPointer<ShogiView> view;
        explicit ShogiViewBoardGuard(ShogiView* v = nullptr);
        ~ShogiViewBoardGuard();
        ShogiViewBoardGuard(const ShogiViewBoardGuard&) = delete;
        ShogiViewBoardGuard& operator=(const ShogiViewBoardGuard&) = delete;
    };

    AppCoreServices& m_core;
    QPointer<ShogiView> m_shogiView;
    ShogiViewBoardGuard m_shogiViewBoardGuard;

    // 依存順（破棄は逆順 LIFO: 全 unique_ptr 解放後に m_shogiViewBoardGuard が盤参照を解除）
    std::unique_ptr<TimeDisplayPresenter> m_timePresenter;
    std::unique_ptr<MainWindowAppearanceController> m_appearance;
    std::unique_ptr<BoardInteractionController> m_boardController;
    std::unique_ptr<BoardArrowActions> m_boardArrows;
    std::unique_ptr<PieceSoundPlayer> m_pieceSoundPlayer;
    std::unique_ptr<ByoyomiSoundPlayer> m_byoyomiSoundPlayer;
    std::unique_ptr<PositionEditSession> m_positionEdit;
    std::unique_ptr<BoardMoveController> m_boardMoves;
    std::unique_ptr<PlayerInfoPresenter> m_playerInfo;
    std::unique_ptr<BoardSyncController> m_boardSync;
};

#endif // BOARDMODULE_H
