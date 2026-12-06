/// @file boardmovecontroller.cpp
/// @brief 盤上で指した手の処理の実装

#include "boardmovecontroller.h"

#include "appactivitystate.h"
#include "boardcoordinates.h"
#include "boardinteractioncontroller.h"
#include "branchtreeeditcontroller.h"
#include "gameboard.h"
#include "gamechannels.h"
#include "logcategories.h"
#include "positioneditsession.h"
#include "shogiboard.h"

BoardMoveController::BoardMoveController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.gameBoard && m_deps.board && m_deps.activity && m_deps.positionEdit && m_deps.branchEdit
             && m_deps.operationPolicy);
    m_deps.board->setInputRoute(this);
    // 動作状態が変わったら（対局の開始・局面編集の開始など）、つまんでいた駒を戻す
    connect(m_deps.activity, &AppActivityState::changed,
            m_deps.board, &BoardInteractionController::cancelPendingClick);
}

BoardMoveController::~BoardMoveController()
{
    if (m_deps.board) m_deps.board->setInputRoute(nullptr);
}

bool BoardMoveController::acceptsInput() const
{
    return m_deps.operationPolicy->boardInput() != Input::None;
}

bool BoardMoveController::isEditing() const
{
    return m_deps.operationPolicy->boardInput() == Input::Edit;
}

void BoardMoveController::submit(const QPoint& from, const QPoint& to)
{
    (void)playMove(from, to);
}

void BoardMoveController::cycle(const QPoint& square)
{
    if (m_deps.operationPolicy->boardInput() == Input::Edit) (void)m_deps.positionEdit->cycleEditPiece(square);
}

bool BoardMoveController::playMove(const QPoint& from, const QPoint& to)
{
    qCDebug(lcUi) << "playMove from=" << from << " to=" << to;
    const Input input = m_deps.operationPolicy->boardInput();
    if (input == Input::Edit) return m_deps.positionEdit->applyEditMove(from, to);
    // クリックの移動元・移動先を手にする（成り・不成の両方が合法なら利用者に選ばせる。盤の操作が尋ねる）
    const std::optional<UsiMove> move =
        input == Input::None ? std::nullopt : m_deps.board->moveFromClick(from, to);
    if (move) return playUsiMove(*move);
    m_deps.board->onMoveApplied(from, to, false);
    return false;
}

bool BoardMoveController::playUsiMove(const UsiMove& move)
{
    qCDebug(lcUi).noquote() << "playUsiMove" << move.toString();
    switch (m_deps.operationPolicy->boardInput()) {
    case Input::Variation: {
        // 対局していないとき：指した手を表示中の手の次の手（変化）として記録する
        const bool ok = m_deps.branchEdit->recordMove(move, m_deps.gameBoard);
        reportResult(move, ok);
        return ok;
    }
    case Input::Game: {
        // ローカル対局は司令塔が合法手を確かめて盤に指し、通信対局・P2P対局は相手・サーバーへ送る（盤は確認を受けてから動かす）
        GameChannel* channel = m_deps.channels->active();
        const GameChannel::MoveResult result = channel ? channel->playMove(move) : GameChannel::MoveResult::Rejected;
        // 送った手は、確認を受けて盤が動くまで、指した後の表示にしておく（つまんだ駒を移動元へ戻して見せない）
        if (result == GameChannel::MoveResult::Sent) m_deps.board->showSentMove(move);
        else reportResult(move, result == GameChannel::MoveResult::Played);
        if (result == GameChannel::MoveResult::Rejected) qCDebug(lcUi) << "human move rejected";
        return result != GameChannel::MoveResult::Rejected;
    }
    case Input::Edit:   // 局面編集では成り・不成まで決まった手（定跡の手）は指さない
    case Input::None:
        break;
    }
    reportResult(move, false);
    return false;
}

void BoardMoveController::reportResult(const UsiMove& move, bool ok)
{
    // 指した後は手番が替わっているので、移動元の駒台は指した側（指せなければ今の手番）から決める
    const Turn current = m_deps.gameBoard->board()->currentPlayer();
    const Turn mover = ok ? (current == Turn::Black ? Turn::White : Turn::Black) : current;
    m_deps.board->onMoveApplied(BoardCoordinates::fromSquare(move, mover), BoardCoordinates::toSquare(move), ok);
}
