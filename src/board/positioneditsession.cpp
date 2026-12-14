/// @file positioneditsession.cpp
/// @brief 局面編集の実装

#include "positioneditsession.h"
#include "positioneditrules.h"


#include "appactivitystate.h"
#include "boardchromewidget.h"
#include "boardinteractioncontroller.h"
#include "logcategories.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiview.h"

namespace {
/// 詰将棋の初期局面の見本（使わない駒は玉方の持駒）
constexpr char kTsumeSample[] = "5+r1kl/6p2/6Bpn/9/7P1/9/9/9/9 b RSb4g3s3n3l15p 1";
} // namespace

PositionEditSession::PositionEditSession(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.view && m_deps.view->board() && m_deps.board && m_deps.activity);
    connect(m_deps.view->chrome(), &BoardChromeWidget::editExitRequested, this, &PositionEditSession::finish);
    connect(m_deps.view->chrome(), &BoardChromeWidget::pieceBoxSideClicked, this, &PositionEditSession::setPieceBoxSide);
    connect(m_deps.activity, &AppActivityState::revoked, this, &PositionEditSession::onActivityRevoked);
}

bool PositionEditSession::isEditing() const
{
    return m_activityLease.isCurrent();
}

// ============================================================
// 開始・終了
// ============================================================

void PositionEditSession::begin()
{
    ShogiBoard* board = m_deps.view->board();
    // 編集は待機中だけ始める（編集メニューと同じ規則。対局・検討などの途中では始めない）
    if (!board || !m_deps.activity->is(AppActivityState::Activity::Idle)) return;

    // 表示中の局面を、表示している手番のまま1手目として編集する（棋譜を読み込んだ直後も同じ）
    const Turn turn = board->currentPlayer();
    const QString initialSfen = m_deps.currentSfen ? m_deps.currentSfen() : QString();
    const std::optional<Position> displayed = initialSfen.isEmpty() ? std::nullopt : Position::fromSfen(initialSfen);
    const QString sfen = displayed ? displayed->toSfen(turn, 1) : board->position().toSfen(turn, 1);

    resetInteraction();
    board->setSfen(sfen);
    m_activityLease = m_deps.activity->begin(AppActivityState::Activity::DuringPositionEdit, this);
    m_deps.view->setPieceBoxSide(m_pieceBoxSide);
    m_deps.view->setPositionEditMode(true);
    m_deps.view->setEditExitButtonVisible(true);
    m_deps.view->update();
    emit editingStarted(sfen);
}

void PositionEditSession::finish()
{
    if (isEditing()) endEditing(true);
}

void PositionEditSession::onActivityRevoked(QObject* owner)
{
    // 編集中にほかの部品が別の動作を始めた。盤を編集の表示のまま残さず解除するが、
    // 新しい動作がすでに開始した盤面・棋譜を上書きしないよう editingFinished は発火しない
    if (owner == this) endEditing(false);
}

void PositionEditSession::endEditing(bool commitPosition)
{
    ShogiBoard* board = m_deps.view->board();
    if (!board) return;

    QString sfen;
    if (commitPosition) {
        // 編集中に替えた手番で、編集した局面を1手目にする
        sfen = board->position().toSfen(board->currentPlayer(), 1);
    }
    resetInteraction();
    if (commitPosition) {
        board->setSfen(sfen);
    }
    m_deps.view->setPositionEditMode(false);
    m_deps.view->setEditExitButtonVisible(false);
    m_activityLease.reset();
    m_deps.view->update();
    if (commitPosition) {
        qCDebug(lcBoard) << "finishPositionEditing: startSfen=" << sfen;
        emit editingFinished(sfen);
    }
}

void PositionEditSession::resetInteraction()
{
    m_deps.view->endDrag();
    m_deps.board->clearAllHighlights();
}

// ============================================================
// 編集中の着手
// ============================================================

bool PositionEditSession::applyEditMove(const BoardLocation& from, const BoardLocation& to)
{
    if (!isEditing()) return false;
    const bool ok = PositionEditRules::apply(*m_deps.view->board(), from, to, m_pieceBoxSide);
    // 盤・駒台・駒箱の変化は ShogiBoard の通知で変わった所だけ描き直されるので、ここで盤全体は描き直さない
    m_deps.view->endDrag();
    m_deps.board->onMoveApplied(from, to, ok);
    return ok;
}

bool PositionEditSession::cycleEditPiece(BoardSquare square)
{
    if (!isEditing()) return false;
    return PositionEditRules::cyclePiece(*m_deps.view->board(), square);
}

// ============================================================
// 編集メニュー
// ============================================================

void PositionEditSession::setPieceBoxSide(Turn side)
{
    m_pieceBoxSide = side;
    m_deps.view->setPieceBoxSide(side);
}

void PositionEditSession::returnAllPiecesToBox()
{
    if (!isEditing()) return;
    resetInteraction();
    PositionEditRules::clear(*m_deps.view->board());
}

void PositionEditSession::setHiratePosition()
{
    if (!isEditing()) return;
    resetInteraction();
    m_deps.view->board()->setSfen(SfenUtils::hirateSfen());
    m_deps.view->board()->setCurrentPlayer(Turn::Black);
}

void PositionEditSession::setTsumePosition()
{
    if (!isEditing()) return;
    resetInteraction();
    m_deps.view->board()->setSfen(QString::fromLatin1(kTsumeSample));
    m_deps.view->board()->setCurrentPlayer(Turn::Black);
}

void PositionEditSession::toggleSideToMove()
{
    if (!isEditing()) return;
    // 編集中の配置は作り直さず、手番だけ替える
    ShogiBoard* board = m_deps.view->board();
    board->setCurrentPlayer(board->currentPlayer() == Turn::Black ? Turn::White : Turn::Black);
    m_deps.view->update();
}
