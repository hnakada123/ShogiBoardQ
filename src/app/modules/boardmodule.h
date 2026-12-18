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
 * @brief 盤面ビュー・外観・盤上操作・効果音・対局者表示を束ねる自己完結モジュール（Layer 2 / 順位 2）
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
    PositionEditSession* positionEdit() const { return m_positionEdit.get(); }
    TimeDisplayPresenter* timePresenter() const { return m_timePresenter.get(); }
    BoardArrowActions* boardArrows() const { return m_boardArrows.get(); }
    PieceSoundPlayer* pieceSoundPlayer() const { return m_pieceSoundPlayer.get(); }
    ByoyomiSoundPlayer* byoyomiSoundPlayer() const { return m_byoyomiSoundPlayer.get(); }

private slots:
    /// 表示中のノードへ盤面と最終手ハイライトを合わせる
    void syncToCurrentNode();

private:
    AppCoreServices& m_core;
    QPointer<ShogiView> m_shogiView;

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<TimeDisplayPresenter> m_timePresenter;
    std::unique_ptr<MainWindowAppearanceController> m_appearance;
    std::unique_ptr<BoardInteractionController> m_boardController;
    std::unique_ptr<BoardArrowActions> m_boardArrows;
    std::unique_ptr<PieceSoundPlayer> m_pieceSoundPlayer;
    std::unique_ptr<ByoyomiSoundPlayer> m_byoyomiSoundPlayer;
    std::unique_ptr<PositionEditSession> m_positionEdit;
    std::unique_ptr<BoardMoveController> m_boardMoves;
    std::unique_ptr<PlayerInfoPresenter> m_playerInfo;
};

#endif // BOARDMODULE_H
