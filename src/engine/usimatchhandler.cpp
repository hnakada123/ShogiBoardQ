/// @file usimatchhandler.cpp
/// @brief 対局での position/go/bestmove のやり取りの実装

#include "usimatchhandler.h"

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
    connect(m_session, &UsiEngineSession::searchEnded, this, &UsiMatchHandler::onSessionSearchEnded);
    connect(m_session, &UsiEngineSession::bestMoveReceived, this, &UsiMatchHandler::onBestMoveReceived);
    connect(m_session, &UsiEngineSession::searchTimedOut, this, &UsiMatchHandler::onSearchTimeout);
}

void UsiMatchHandler::cancelAsync()
{
    m_bookTimer.stop();
    m_pending = Pending::None;
    m_ponder = {};
    m_pendingInit = PendingInit::None;
    m_immediateRequested = false;
    m_initPosition = {};
    m_initBookRatio.reset();
}

void UsiMatchHandler::requestMove(const UsiPosition& position)
{
    const UsiPosition prevPonder = std::exchange(m_ponder, {});
    cancelAsync();
    if (m_session->isInitializing()) {
        m_pendingInit = PendingInit::Move;
        m_initPosition = position;
        return;
    }

    m_position = position;
    const SearchTiming timing = searchTiming(m_position.sideToMove());
    if (timing.expired) return;

    // 先読みの予想が当たれば ponderhit で続ける（応答期限は UsiEngineSession 単一タイマーへ一元化）
    if (!prevPonder.isEmpty() && position == prevPonder && m_session->sendPonderHit(timing.timeoutMs)) {
        m_pending = Pending::Move;
        return;
    }
    // 外れた先読み等の探索中なら、先に回収して searchEnded 時点で最新の残り時間から go を送る
    if (m_session->isSearching()) {
        m_pending = Pending::WaitingPonderStop;
        m_session->cancelSearch();
        return;
    }
    startAsyncSearch();
}

void UsiMatchHandler::requestBookMove(const UsiPosition& position, const UsiMove& move, int delayMs,
                                      std::optional<double> bookRatio)
{
    // 持ち時間に対して、待つ時間はこれだけ残す（時計の精算と盤への反映の間に時間切れにならないように）
    constexpr int kTimeMarginMs = 500;
    cancelAsync();
    if (m_session->isInitializing()) {
        m_pendingInit = PendingInit::BookMove;
        m_initPosition = position;
        m_initBookMove = move;
        m_initBookDelayMs = delayMs;
        m_initBookRatio = bookRatio;
        return;
    }

    m_position = position;
    const SearchTiming timing = searchTiming(m_position.sideToMove());
    if (timing.expired) return;
    if (bookRatio.has_value()) emit bookMovePresented(position, move, bookRatio);
    // 先読みしていれば止め、返ってくる bestmove は捨てる
    m_session->cancelSearch();
    m_bookMove = move;
    m_pending = Pending::BookMove;
    m_bookElapsed.start();
    m_bookTimer.start(qBound(0, timing.timeoutMs - kTimeMarginMs, delayMs));
}

bool UsiMatchHandler::playBookMoveNow()
{
    if (m_pending != Pending::BookMove) return false;
    m_bookTimer.stop();
    onBookMoveTimer();
    return true;
}

void UsiMatchHandler::requestImmediateMove()
{
    if (playBookMoveNow()) return;
    if (m_pendingInit != PendingInit::None || m_pending == Pending::WaitingPonderStop) {
        m_immediateRequested = true;
        return;
    }
    m_session->stop();
}

void UsiMatchHandler::onSessionSearchEnded()
{
    if (m_pending != Pending::WaitingPonderStop) return;
    const bool immediate = std::exchange(m_immediateRequested, false);
    startAsyncSearch();
    if (immediate && m_pending == Pending::Move) m_session->stop();
}

void UsiMatchHandler::onSessionReady()
{
    if (m_pendingInit == PendingInit::None) return;
    const PendingInit pending = std::exchange(m_pendingInit, PendingInit::None);
    const bool immediate = std::exchange(m_immediateRequested, false);
    if (pending == PendingInit::Move) {
        const UsiPosition position = std::move(m_initPosition);
        requestMove(position);
        if (immediate) m_session->stop();
        return;
    }
    if (pending == PendingInit::BookMove) {
        const UsiPosition position = std::move(m_initPosition);
        const UsiMove move = m_initBookMove;
        const int delayMs = m_initBookDelayMs;
        const std::optional<double> bookRatio = m_initBookRatio;
        requestBookMove(position, move, delayMs, bookRatio);
        if (immediate) playBookMoveNow();
    }
}

void UsiMatchHandler::onBookMoveTimer()
{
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

void UsiMatchHandler::startAsyncSearch()
{
    const Turn side = m_position.sideToMove();
    const SearchTiming timing = searchTiming(side);
    if (timing.expired) {
        cancelAsync();
        return;
    }
    m_pending = Pending::Move;
    UsiSearchRequest request;
    request.position = m_position;
    request.go = UsiGo::clock(UsiGoTimeCalculator::compute(timing.input));
    request.replyTimeoutMs = timing.timeoutMs;
    if (!m_session->search(request)) cancelAsync();
}

void UsiMatchHandler::onBestMoveReceived(const UsiBestMove& result)
{
    if (m_pending != Pending::Move || result.pondering) return;
    m_pending = Pending::None;
    const Turn side = m_position.sideToMove();
    // 投了・宣言勝ちは時計を確定する前に知らせる（終局の処理が時計を止める）
    if (result.special == SpecialMove::Resign) {
        emit resigned(side);
        return;
    }
    if (result.special == SpecialMove::Win) {
        emit declaredWin(side);
        return;
    }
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
