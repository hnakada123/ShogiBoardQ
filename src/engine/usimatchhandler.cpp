/// @file usimatchhandler.cpp
/// @brief 対局での position/go/bestmove のやり取りの実装

#include "usimatchhandler.h"

#include <QPointer>
#include <QRandomGenerator>
#include <algorithm>
#include <utility>

#include "logcategories.h"
#include "usienginesession.h"
#include "usimessages.h"

UsiMatchHandler::UsiMatchHandler(UsiEngineSession* session, QObject* parent)
    : QObject(parent)
    , m_session(session)
{
    m_bookTimer.setSingleShot(true);
    m_bookTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_bookTimer, &QTimer::timeout, this, &UsiMatchHandler::onBookMoveTimer);
    connect(m_session, &UsiEngineSession::ready, this, &UsiMatchHandler::onSessionReady);
    connect(m_session, &UsiEngineSession::bestMoveReceived, this, &UsiMatchHandler::onBestMoveReceived);
    connect(m_session, &UsiEngineSession::searchTimedOut, this, &UsiMatchHandler::onSearchTimeout);
}

void UsiMatchHandler::cancelAsync()
{
    m_bookTimer.stop();
    m_pending = Pending::None;
    m_ponder = {};
    m_deferredBook.reset();
}

void UsiMatchHandler::requestMove(const UsiPosition& position)
{
    const UsiPosition prevPonder = std::exchange(m_ponder, {});
    cancelAsync();
    m_position = position;
    m_turnElapsed.start();
    m_moveDelayMs = m_moveDelay.isEnabled()
        ? QRandomGenerator::global()->bounded(m_moveDelay.minMs, m_moveDelay.maxMs + 1) : 0;

    // 先読みの予想が当たれば ponderhit で続ける（応答期限は UsiEngineSession 単一タイマーへ一元化）
    if (!prevPonder.isEmpty() && position == prevPonder && m_session->isPondering()) {
        const SearchTiming timing = searchTiming(m_position.sideToMove());
        if (timing.expired) {
            m_session->cancelSearch();
            return;
        }
        if (m_session->sendPonderHit(timing.timeoutMs)) {
            m_pending = Pending::Move;
            return;
        }
    }

    // Ready・初期化中・先読み停止待ち（Searching / Stopping* 等）をすべて UsiEngineSession::searchDeferred へ
    // 一元化し、go 送信直前に最新の持ち時間をスナップショットする
    m_pending = Pending::Move;
    const QPointer<UsiMatchHandler> self(this);
    const bool accepted = m_session->searchDeferred([self, position]() -> std::optional<UsiSearchRequest> {
        if (!self || self->m_pending != Pending::Move) return std::nullopt;
        const SearchTiming timing = self->searchTiming(position.sideToMove());
        if (timing.expired) {
            self->cancelAsync();
            return std::nullopt;
        }
        UsiSearchRequest request;
        request.position = position;
        request.go = UsiGo::clock(UsiGoTimeCalculator::compute(timing.input));
        request.replyTimeoutMs = timing.timeoutMs;
        return request;
    });
    if (!accepted) cancelAsync();
}

void UsiMatchHandler::requestBookMove(const UsiPosition& position, const UsiMove& move, int delayMs,
                                      std::optional<double> bookRatio)
{
    cancelAsync();
    // 先行する保留探索や先読みがあれば止め、返ってくる bestmove は捨てる
    m_session->cancelSearch();
    if (m_session->isInitializing()) {
        m_deferredBook = DeferredBookMove{position, move, delayMs, bookRatio, false};
        return;
    }
    startBookMove(position, move, delayMs, bookRatio);
}

void UsiMatchHandler::startBookMove(const UsiPosition& position, const UsiMove& move, int delayMs,
                                    std::optional<double> bookRatio)
{
    // 持ち時間に対して、待つ時間はこれだけ残す（時計の精算と盤への反映の間に時間切れにならないように）
    constexpr int kTimeMarginMs = 500;
    m_position = position;
    const SearchTiming timing = searchTiming(m_position.sideToMove());
    if (timing.expired) return;
    if (bookRatio.has_value()) emit bookMovePresented(position, move, bookRatio);
    m_bookMove = move;
    m_pending = Pending::BookMove;
    m_bookElapsed.start();
    m_bookTimer.start(qBound(0, timing.timeoutMs - kTimeMarginMs, delayMs));
}

bool UsiMatchHandler::playBookMoveNow()
{
    if (m_pending != Pending::BookMove && m_pending != Pending::HeldMove) return false;
    m_bookTimer.stop();
    onBookMoveTimer();
    return true;
}

void UsiMatchHandler::requestImmediateMove()
{
    if (playBookMoveNow()) return;
    if (m_deferredBook) {
        m_deferredBook->immediate = true;
        return;
    }
    m_session->stop();
}

void UsiMatchHandler::onSessionReady()
{
    if (!m_deferredBook) return;
    const DeferredBookMove book = std::move(*m_deferredBook);
    m_deferredBook.reset();
    startBookMove(book.position, book.move, book.delayMs, book.bookRatio);
    if (book.immediate) playBookMoveNow();
}

int UsiMatchHandler::remainingDelayMs() const
{
    if (m_moveDelayMs <= 0) return 0;
    // 残り時間が少なければ、間はその1割までにする（間を置くために時間切れに近づかない）
    constexpr int kShareOfTime = 10;
    const SearchTiming timing = searchTiming(m_position.sideToMove());
    if (timing.expired) return 0;
    const qint64 wait = m_moveDelayMs - m_turnElapsed.elapsed();
    return static_cast<int>(std::clamp<qint64>(wait, 0, qMax(0, timing.timeoutMs / kShareOfTime)));
}

void UsiMatchHandler::onBookMoveTimer()
{
    if (m_pending == Pending::HeldMove) {
        m_pending = Pending::None;
        // 時計は間の分も進んでいるので、考えた時間もそれに合わせる
        m_heldMove.elapsedMs = qMax(m_heldMove.elapsedMs, m_turnElapsed.elapsed());
        playSearchedMove(m_heldMove);
        return;
    }
    if (m_pending != Pending::BookMove) return;
    m_pending = Pending::None;
    const Turn side = m_position.sideToMove();
    if (!finishTurn()) return;
    UsiMatchMove played;
    played.side = side;
    played.move = m_bookMove;
    played.elapsedMs = m_bookElapsed.elapsed();
    if (const std::optional<UsiPosition> after = m_position.withMove(m_bookMove)) m_position = *after;
    emit moveReady(played);
}

void UsiMatchHandler::onBestMoveReceived(const UsiBestMove& result)
{
    if (m_pending != Pending::Move || result.pondering) return;
    m_pending = Pending::None;
    const Turn side = m_position.sideToMove();
    // 投了・宣言勝ち・非対応特殊手は時計を確定する前に知らせる（終局・異常中断の処理が時計を止める）
    switch (result.special) {
    case SpecialMove::Resign:
        emit resigned(side);
        return;
    case SpecialMove::Win:
        emit declaredWin(side);
        return;
    case SpecialMove::Draw:
        emit errorOccurred(tr("Invalid bestmove format: \"%1\"").arg(result.move));
        return;
    case SpecialMove::None:
        break;
    }
    if (const int wait = remainingDelayMs(); wait > 0 && result.isMove()) {
        m_heldMove = result;
        m_pending = Pending::HeldMove;
        m_bookTimer.start(wait);
        return;
    }
    playSearchedMove(result);
}

void UsiMatchHandler::playSearchedMove(const UsiBestMove& result)
{
    const Turn side = m_position.sideToMove();
    if (!finishTurn() || !result.isMove()) return;
    const std::optional<UsiMove> move = UsiMove::parse(result.move.trimmed());
    if (!move) {
        emit errorOccurred(tr("Invalid bestmove format: \"%1\"").arg(result.move));
        return;
    }

    UsiMatchMove played;
    played.side = side;
    played.move = *move;
    played.elapsedMs = result.elapsedMs;
    played.score = result.score;
    // 指せない手（反則）かは対局の側が確かめて終局にする。指せない手の後は先読みしない
    if (const std::optional<UsiPosition> after = m_position.withMove(*move)) {
        m_position = *after;
        startPondering(result);
    } else {
        m_ponder = {};
    }
    emit moveReady(played);
}

void UsiMatchHandler::startPondering(const UsiBestMove& result)
{
    m_ponder = {};
    if (result.ponder.isEmpty() || !m_session->isPonderEnabled()) return;
    const std::optional<UsiMove> predicted = UsiMove::parse(result.ponder.trimmed());
    const std::optional<UsiPosition> ponder = predicted ? m_position.withMove(*predicted) : std::nullopt;
    if (!ponder) return;
    m_ponder = *ponder;
    // 先読みの手番は自分の手の後（相手の手番）だが、持ち時間は自分のものを読む
    const SearchTiming timing = searchTiming(opponent(m_position.sideToMove()), true);
    UsiSearchRequest request;
    request.position = m_ponder;
    request.go = UsiGo::ponder(UsiGoTimeCalculator::compute(timing.input));
    m_session->search(request);
}

bool UsiMatchHandler::finishTurn()
{
    return !m_timeSource || m_timeSource->finishTurn();
}

UsiMatchHandler::SearchTiming UsiMatchHandler::searchTiming(Turn side, bool pondering) const
{
    return (m_timeSource ? static_cast<const MatchTimeSource&>(*m_timeSource) : m_noTime).snapshot(side, pondering);
}

void UsiMatchHandler::onSearchTimeout()
{
    if (m_pending != Pending::Move) return;
    cancelAsync();
    if (searchTiming(m_position.sideToMove()).expired) return;
    emit timedOut();
}
