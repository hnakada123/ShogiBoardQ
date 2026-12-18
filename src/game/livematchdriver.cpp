/// @file livematchdriver.cpp
/// @brief 対局中ランタイム（盤面・手順・時計・棋譜シンク・動作状態リース）の共通ドライバ実装

#include "livematchdriver.h"

#include <QSignalBlocker>
#include <algorithm>

#include "enginemovevalidator.h"
#include "gameboard.h"
#include "logcategories.h"
#include "shogiboard.h"

namespace {

SennichiteDetector::PositionEntry makeSennichiteEntry(const Position& position)
{
    const Turn side = position.sideToMove();
    return {position.positionKey(), side, EngineMoveValidator::isInCheck(position, side), true};
}

} // namespace

LiveMatchDriver::StartParams LiveMatchDriver::StartParams::forLocal(
    RecordLine record, const TimeControl& tc, bool enforceTimeout,
    std::optional<ShogiClock::Snapshot> clockSnapshot)
{
    StartParams p;
    p.activity = AppActivityState::Activity::DuringGame;
    p.clockMode = ClockMode::Authoritative;
    p.initialRecord = std::move(record);
    p.timeControl = tc;
    p.loseOnTimeout = enforceTimeout;
    p.startClockImmediately = false;
    p.resetBoardWithNewGame = true;
    p.restoreClock = std::move(clockSnapshot);
    return p;
}

LiveMatchDriver::StartParams LiveMatchDriver::StartParams::forMirror(
    AppActivityState::Activity matchActivity, RecordLine record, MatchRecordStart startRecord,
    const TimeControl& tc, bool startClockNow, bool useNewGameReset,
    std::optional<std::pair<qint64, qint64>> remainingMs, std::optional<Turn> turn)
{
    StartParams p;
    p.activity = matchActivity;
    p.clockMode = ClockMode::Mirror;
    p.initialRecord = std::move(record);
    p.recordStart = std::move(startRecord);
    p.timeControl = tc;
    p.loseOnTimeout = false;
    p.initialRemainingMs = std::move(remainingMs);
    p.initialTurn = turn;
    p.startClockImmediately = startClockNow;
    p.resetBoardWithNewGame = useNewGameReset;
    return p;
}

LiveMatchDriver::EndingParams LiveMatchDriver::EndingParams::forLocal(
    const MatchGameEndInfo& endInfo, Turn mover, bool shouldAutoSave, std::function<void()> beforeAppend)
{
    EndingParams p;
    p.info = endInfo;
    p.sideToMove = mover;
    p.autoSave = shouldAutoSave;
    p.markClockGameOver = true;
    p.commitClockForEnding = true;
    p.requireCanAppendForEnding = true;
    p.releaseActivity = true;
    p.beforeAppendEnding = std::move(beforeAppend);
    return p;
}

LiveMatchDriver::EndingParams LiveMatchDriver::EndingParams::forMirror(
    const MatchGameEndInfo& endInfo, Turn mover, bool shouldAutoSave, bool shouldReleaseActivity,
    std::optional<RecordEntry> endingEntry, std::function<void()> beforeFinish)
{
    EndingParams p;
    p.info = endInfo;
    p.sideToMove = mover;
    p.autoSave = shouldAutoSave;
    p.markClockGameOver = false;
    p.commitClockForEnding = false;
    p.requireCanAppendForEnding = false;
    p.releaseActivity = shouldReleaseActivity;
    p.explicitEndingEntry = std::move(endingEntry);
    p.beforeFinishRecord = std::move(beforeFinish);
    return p;
}

LiveMatchDriver::LiveMatchDriver(const Deps& deps)
    : m_gameBoard(deps.gameBoard)
    , m_clock(deps.clock)
    , m_activity(deps.activity)
    , m_leaseOwner(deps.leaseOwner)
{
}

Turn LiveMatchDriver::sideToMove() const
{
    if (m_gameBoard && m_gameBoard->board()) return m_gameBoard->board()->currentPlayer();
    return Turn::Black;
}

bool LiveMatchDriver::isLegalMove(const UsiMove& move) const
{
    return m_gameBoard && m_gameBoard->isLegal(move);
}

SennichiteDetector::Result LiveMatchDriver::checkSennichite() const
{
    if (!m_record.isEmpty() && m_sennichiteHistory.size() == m_record.moveCount() + 1) {
        return SennichiteDetector::check(m_sennichiteHistory);
    }
    return SennichiteDetector::check(m_record.sfens());
}

void LiveMatchDriver::rebuildDerivedState()
{
    m_usiPosition.reset();
    m_sennichiteHistory.clear();
    if (m_record.isEmpty()) return;

    std::optional<UsiPosition> pos = UsiPosition::fromSfen(m_record.startSfen);
    if (!pos) return;

    m_sennichiteHistory.reserve(m_record.moveCount() + 1);
    m_sennichiteHistory.append(makeSennichiteEntry(pos->position()));
    for (const RecordEntry& entry : std::as_const(m_record.entries)) {
        if (!pos->applyMove(entry.move.move)) {
            m_sennichiteHistory.clear();
            return;
        }
        m_sennichiteHistory.append(makeSennichiteEntry(pos->position()));
    }
    m_usiPosition = std::move(pos);
}

void LiveMatchDriver::appendDerivedMove(const UsiMove& move)
{
    if (m_usiPosition && m_usiPosition->applyMove(move)) {
        m_sennichiteHistory.append(makeSennichiteEntry(m_usiPosition->position()));
        return;
    }
    m_usiPosition.reset();
    m_sennichiteHistory.clear();
}

void LiveMatchDriver::beginMatch(const StartParams& params)
{
    m_record = params.initialRecord;
    rebuildDerivedState();
    m_spentTotalMs = {0, 0};
    m_recordFinished = false;

    if (m_gameBoard) {
        if (params.resetBoardWithNewGame) {
            m_gameBoard->newGame(m_record.lastSfen());
        } else if (m_gameBoard->board()) {
            m_gameBoard->board()->setSfen(m_record.lastSfen());
        }
    }

    if (m_clock) {
        if (params.restoreClock) {
            m_clock->restoreSnapshot(*params.restoreClock);
        } else {
            const TimeControl rules = params.timeControl.normalized();
            m_clock->setLoseOnTimeout(params.clockMode == ClockMode::Authoritative
                                      && !rules.isUnlimited() && params.loseOnTimeout);
            m_clock->setTimeControl(rules);
            if (params.initialRemainingMs) {
                m_clock->setRemainingTimes(params.initialRemainingMs->first, params.initialRemainingMs->second);
            }
            m_clock->setCurrentPlayer(params.initialTurn.value_or(sideToMove()));
            if (params.startClockImmediately) m_clock->startClock();
        }
    }

    if (m_sink && params.recordStart) {
        m_sink->beginRecord(*params.recordStart);
        for (const RecordEntry& entry : std::as_const(m_record.entries)) {
            m_sink->appendRecord(entry);
        }
    }

    if (m_activity) {
        m_activityLease = m_activity->begin(params.activity, m_leaseOwner);
    }
}

void LiveMatchDriver::notifyMoveSent(Turn mover, int ply,
                                     std::optional<std::pair<qint64, qint64>> frozenRemainingMs,
                                     bool notifySound)
{
    if (m_recordFinished) return;
    if (m_clock) {
        const QSignalBlocker clockNotifications(m_clock);
        m_clock->stopClock();
        if (frozenRemainingMs) {
            m_clock->setRemainingTimes(frozenRemainingMs->first, frozenRemainingMs->second);
        }
    }
    if (m_clock && frozenRemainingMs) m_clock->notifyTimeUpdated();
    if (notifySound && m_gameBoard) m_gameBoard->notifyPiecePlaced(mover, ply);
}

std::optional<RecordEntry> LiveMatchDriver::commitLocalMove(RecordEntry played,
                                                            std::optional<qint64> measuredElapsedMs)
{
    if (m_recordFinished) return std::nullopt;
    const Turn mover = played.mover;
    if (m_clock) {
        if (measuredElapsedMs) m_clock->setMeasuredConsiderationTime(mover, *measuredElapsedMs);
        // 時計の値は一手を確定し終えてからまとめて知らせる
        const QSignalBlocker clockNotifications(m_clock);
        m_clock->commitMove(mover);
        played.time = m_clock->recordTime(mover);
        m_clock->setConsiderationTimeMs(mover, 0);
        m_clock->setCurrentPlayer(sideToMove());
    }
    m_record.entries.append(played);
    appendDerivedMove(played.move.move);
    if (m_sink) m_sink->appendRecord(played);
    if (m_clock) m_clock->notifyTimeUpdated();
    return played;
}

std::optional<RecordEntry> LiveMatchDriver::commitMirrorMove(const MirrorMoveParams& params)
{
    if (!m_gameBoard || m_recordFinished) return std::nullopt;
    const BoardSquare prevTo = lastMoveDestination();
    std::optional<RecordEntry> played = params.validateLegality
        ? m_gameBoard->applyMove(params.move, prevTo)
        : m_gameBoard->applyRecordedMove(params.move, prevTo);
    if (!played) return std::nullopt;

    const Turn mover = played->mover;
    const std::size_t idx = turnIndex(mover);
    const qint64 prevTotal = m_spentTotalMs[idx];
    m_spentTotalMs[idx] += std::max<qint64>(0, params.spentMs);
    played->time = params.explicitTime.value_or(RecordTime::wholeSeconds(prevTotal, m_spentTotalMs[idx]));

    syncMirrorClock(params.clock, /*notifyNow=*/false);
    m_record.entries.append(*played);
    appendDerivedMove(played->move.move);
    if (m_sink) m_sink->appendRecord(*played);
    if (m_clock) m_clock->notifyTimeUpdated();
    if (params.notifyPieceSound) m_gameBoard->notifyPiecePlaced(mover, currentPly());
    return played;
}

void LiveMatchDriver::syncMirrorClock(const MirrorClockUpdate& update, bool notifyNow)
{
    if (!m_clock || m_recordFinished) return;
    {
        const QSignalBlocker clockNotifications(m_clock);
        if (update.remainingMs) {
            m_clock->setRemainingTimes(update.remainingMs->first, update.remainingMs->second);
        }
        m_clock->setCurrentPlayer(update.nextTurn);
        if (update.startClock) m_clock->startClock();
    }
    if (notifyNow) m_clock->notifyTimeUpdated();
}

void LiveMatchDriver::notifyPiecePlaced(Turn mover, int ply) const
{
    if (m_gameBoard) m_gameBoard->notifyPiecePlaced(mover, ply);
}

bool LiveMatchDriver::finishMatch(const EndingParams& params)
{
    if (m_recordFinished) return false;
    m_recordFinished = true;

    if (m_clock) {
        if (params.markClockGameOver) m_clock->markGameOver();
        m_clock->stopClock();
    }

    if (params.beforeAppendEnding) params.beforeAppendEnding();

    if (params.explicitEndingEntry) {
        if (m_sink) m_sink->appendRecord(*params.explicitEndingEntry);
    } else {
        const RecordEntry::Ending ending = MatchEnding::endingOf(params.info, params.sideToMove);
        RecordEntry entry;
        if (params.commitClockForEnding && m_clock) {
            m_clock->commitMove(ending.side);
            entry = RecordEntry::ending(ending.terminal, ending.side, m_clock->recordTime(ending.side));
        } else {
            entry = RecordEntry::ending(ending.terminal, ending.side);
        }
        if (m_sink && (!params.requireCanAppendForEnding || m_sink->canAppendRecord())) {
            m_sink->appendRecord(entry);
        }
    }

    if (params.beforeFinishRecord) params.beforeFinishRecord();

    if (m_sink) m_sink->finishRecord(params.autoSave);
    if (params.releaseActivity) m_activityLease.reset();
    return true;
}

bool LiveMatchDriver::undoPlies(int count)
{
    if (m_recordFinished || count <= 0 || m_record.moveCount() < count) return false;
    if (!m_gameBoard || !m_gameBoard->board()) return false;
    if (m_sink && !m_sink->canUndoRecords(count)) return false;

    {
        const QSignalBlocker clockNotifications(m_clock);
        const int targetPly = currentPly() - count;
        m_gameBoard->board()->setSfen(m_record.sfenAt(targetPly));
        m_record.entries.resize(targetPly);
        rebuildDerivedState();
        if (m_clock) m_clock->undoPlies(count);
        if (m_sink) m_sink->undoRecords(count);
    }
    return true;
}

void LiveMatchDriver::ensureActivity(AppActivityState::Activity activity)
{
    if (!m_activity) return;
    if (!m_activityLease.isCurrent() || !m_activity->is(activity)) {
        m_activityLease = m_activity->begin(activity, m_leaseOwner);
    }
}

void LiveMatchDriver::releaseActivity()
{
    m_activityLease.reset();
}

void LiveMatchDriver::stopClock()
{
    if (m_clock) m_clock->stopClock();
}

void LiveMatchDriver::reset()
{
    m_activityLease.reset();
    m_record = RecordLine{};
    m_usiPosition.reset();
    m_sennichiteHistory.clear();
    m_spentTotalMs = {0, 0};
    m_recordFinished = false;
}
