#ifndef BOARDMOVECONTROLLER_H
#define BOARDMOVECONTROLLER_H

/// @file boardmovecontroller.h
/// @brief 盤上で指した手を、動作状態に合わせて処理する（局面編集・棋譜の変化の記録・通信対局・対局）

#include <QObject>

#include "boardinputroute.h"
#include "boardlocation.h"
#include "operationpolicy.h"
#include "usimove.h"

class AppActivityState;
class BoardInteractionController;
class BranchTreeEditController;
class GameChannels;
class PositionEditSession;
class GameBoard;

/**
 * @brief 主画面の盤で指した手の行き先（BoardInputRoute）
 *
 * 受け付けるかと行き先は OperationPolicy::boardInput() の1か所で決まる。このクラスは行き先ごとに処理する。
 * - 局面編集: 駒の配置を変える（PositionEditSession）
 * - 変化: 表示中の手の次の手として棋譜に記録する（BranchTreeEditController）
 * - 対局（ローカル・通信・P2P）: 対局相手の窓口（GameChannel::playMove）へ渡す。ローカル対局は司令塔が合法手を
 *   確かめて盤に指し、通信対局・P2P対局は相手・サーバーへ送る（盤は確認を受けてから動かす）
 * 局面編集のほかは、クリックの移動元・移動先を UsiMove にしてから同じ処理に渡す。
 * 盤で指した手・受け付けなかった手は、結果を盤の操作へ返す（つまんだ駒の表示を戻すため）。送って確認を待つ手は、
 * 盤の操作に確認待ちの表示をさせる（BoardInteractionController::showSentMove。駒を移動元へ戻して見せない）。
 */
class BoardMoveController : public QObject, public BoardInputRoute
{
    Q_OBJECT

public:
    struct Deps {
        GameBoard* gameBoard = nullptr;                     ///< 変化の記録の盤と手番（必須）
        BoardInteractionController* board = nullptr;        ///< 盤の操作（必須）
        const AppActivityState* activity = nullptr;         ///< 動作状態（必須）
        PositionEditSession* positionEdit = nullptr;        ///< 局面編集（必須）
        BranchTreeEditController* branchEdit = nullptr;     ///< 変化の記録（必須）
        const OperationPolicy* operationPolicy = nullptr;        ///< 盤の手の行き先（必須）
        const GameChannels* channels = nullptr;             ///< 対局中の手の渡し先（必須）
    };

    /// 盤の操作（deps.board）の行き先になる
    explicit BoardMoveController(const Deps& deps, QObject* parent = nullptr);
    ~BoardMoveController() override;

    // --- BoardInputRoute ---
    bool acceptsInput() const override;
    bool isEditing() const override;
    void submit(const BoardLocation& from, const BoardLocation& to) override;
    /// 局面編集中の右クリックを局面編集（PositionEditSession）へ渡す
    void cycle(BoardSquare square) override;

    /**
     * @brief 型安全位置（BoardLocation）で手を指す（今の動作状態に合った処理をする）
     * @return 手を受け付けた（通信対局ではサーバーへ送った）
     */
    bool playMove(const BoardLocation& from, const BoardLocation& to);
    /**
     * @brief 成り・不成まで決まった手（定跡の手）を、盤で指した手と同じ行き先で指す（局面編集中は指さない）
     * @return 手を受け付けた（通信対局ではサーバーへ送った）
     */
    bool playUsiMove(const UsiMove& move);

private:
    using Input = OperationPolicy::BoardInput;
    /// 指した手の結果を盤の操作へ返す（ハイライト・つまんだ駒の表示）
    void reportResult(const UsiMove& move, bool ok);

    Deps m_deps;
};

#endif // BOARDMOVECONTROLLER_H
