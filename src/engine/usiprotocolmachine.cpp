/// @file usiprotocolmachine.cpp
/// @brief USI エンジン1台の純粋状態機械の実装

#include "usiprotocolmachine.h"

#include <QCoreApplication>
#include <algorithm>
#include <utility>

#include "logcategories.h"
#include "usilineparser.h"

// ============================================================
// 状態参照
// ============================================================

bool UsiProtocolMachine::isInitializing() const
{
    return std::holds_alternative<UsiStateStartingProcess>(m_state)
        || std::holds_alternative<UsiStateHandshaking>(m_state);
}

bool UsiProtocolMachine::isInitialized() const
{
    return std::holds_alternative<UsiStateReady>(m_state)
        || std::holds_alternative<UsiStateSyncing>(m_state)
        || std::holds_alternative<UsiStateSearching>(m_state)
        || std::holds_alternative<UsiStateStopping>(m_state);
}

bool UsiProtocolMachine::isRecovering() const
{
    if (const auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        return stopping->reason == UsiStateStopping::Reason::Recovering;
    }
    if (const auto* syncing = std::get_if<UsiStateSyncing>(&m_state)) {
        return syncing->purpose == UsiStateSyncing::Purpose::Recovery;
    }
    return false;
}

bool UsiProtocolMachine::isSearching() const
{
    return std::holds_alternative<UsiStateSearching>(m_state)
        || std::holds_alternative<UsiStateStopping>(m_state);
}

bool UsiProtocolMachine::isPondering() const
{
    return searchMode() == UsiSearchMode::Ponder;
}

std::optional<UsiSearchMode> UsiProtocolMachine::searchMode() const
{
    if (const auto* searching = std::get_if<UsiStateSearching>(&m_state)) {
        return searching->search.mode;
    }
    if (const auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        return stopping->search.mode;
    }
    return std::nullopt;
}

std::optional<EngineOption> UsiProtocolMachine::reportedOption(const QString& name) const
{
    const auto it = m_reportedOptions.constFind(name);
    if (it == m_reportedOptions.cend()) return std::nullopt;
    return *it;
}

// ============================================================
// 内部ヘルパ
// ============================================================

namespace {
bool containsAsciiControl(QStringView text)
{
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if (u < 0x20 || u == 0x7F) return true;
    }
    return false;
}
} // namespace

bool UsiProtocolMachine::isValidOptionName(QStringView name)
{
    if (name.isEmpty() || containsAsciiControl(name)) return false;
    if (name.contains(QLatin1String(" value ")) || name.endsWith(QLatin1String(" value"))
        || name.startsWith(QLatin1String("value ")) || name == QLatin1String("value")) {
        return false;
    }
    return true;
}

std::optional<QString> UsiProtocolMachine::formatSetOption(const QString& name, const QString& value)
{
    if (!isValidOptionName(name) || containsAsciiControl(value)) {
        qCWarning(lcEngine) << "Rejected unsafe USI setoption:" << name;
        return std::nullopt;
    }
    return QStringLiteral("setoption name ") + name + QStringLiteral(" value ") + value;
}

UsiSearchMode UsiProtocolMachine::modeOf(const UsiGo& go)
{
    switch (go.kind) {
    case UsiGo::Kind::Ponder: return UsiSearchMode::Ponder;
    case UsiGo::Kind::Mate: return UsiSearchMode::Mate;
    default: return UsiSearchMode::Main;
    }
}

void UsiProtocolMachine::clearReportedInfo()
{
    m_reportedOptions.clear();
    m_reportedOptionLines.clear();
    m_reportedEngineName.clear();
    m_reportedEngineAuthor.clear();
}

void UsiProtocolMachine::appendConfiguredOptions(UsiEffects& effects) const
{
    for (const EngineProfileStore::LaunchOptions::Option& option : std::as_const(m_launchOptions.options)) {
        if (!m_reportedOptions.contains(option.name)) {
            qCDebug(lcEngine) << "Skipping unsupported option:" << option.name;
            continue;
        }
        if (option.button) {
            if (!isValidOptionName(option.name)) {
                qCWarning(lcEngine) << "Rejected unsafe USI button option:" << option.name;
                continue;
            }
            effects.push_back(UsiEffectSendCommand{QStringLiteral("setoption name ") + option.name});
        } else if (const auto cmd = formatSetOption(option.name, option.value)) {
            effects.push_back(UsiEffectSendCommand{*cmd});
        }
    }

    for (const auto& option : std::as_const(m_sessionOptions)) {
        if (m_reportedOptions.contains(option.first)) {
            if (const auto cmd = formatSetOption(option.first, option.second)) {
                effects.push_back(UsiEffectSendCommand{*cmd});
            }
        }
    }

    const QString ponder = QLatin1String(EngineProfileStore::kPonderOptionName);
    if (m_launchOptions.sendUnreportedPonder || m_reportedOptions.contains(ponder)) {
        if (const auto cmd = formatSetOption(
                ponder, m_launchOptions.ponderEnabled ? QStringLiteral("true") : QStringLiteral("false"))) {
            effects.push_back(UsiEffectSendCommand{*cmd});
        }
    }
}

void UsiProtocolMachine::failTo(UsiErrorKind kind, const QString& message, UsiEffects& effects)
{
    const bool wasRecovering = isRecovering();
    m_lastErrorKind = kind;
    m_lastErrorMessage = message;
    m_unmatchedReadyOk = 0;
    m_state = UsiStateFailed{kind, message};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectStopProcess{});
    if (wasRecovering) {
        effects.push_back(UsiEffectEmitRecoveryFinished{false});
    } else {
        effects.push_back(UsiEffectEmitError{kind, message});
    }
}

// ============================================================
// 起動・終了・エラーイベント
// ============================================================

UsiEffects UsiProtocolMachine::beginStartup(int timeoutMs, bool probeOnly)
{
    UsiEffects effects;
    clearReportedInfo();
    m_lastErrorKind = UsiErrorKind::None;
    m_lastErrorMessage.clear();
    m_unmatchedReadyOk = 0;

    UsiStateStartingProcess next;
    next.probeOnly = probeOnly;
    next.timeoutMs = qMax(1, timeoutMs);
    m_state = std::move(next);
    effects.push_back(UsiEffectArmTimer{qMax(1, timeoutMs)});
    return effects;
}

UsiEffects UsiProtocolMachine::onLaunchFailed(UsiErrorKind kind, const QString& message)
{
    UsiEffects effects;
    m_lastErrorKind = kind;
    m_lastErrorMessage = message;
    m_unmatchedReadyOk = 0;
    m_state = UsiStateLaunchFailed{kind, message};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectStopProcess{});
    effects.push_back(UsiEffectScheduleLaunchFailure{});
    return effects;
}

UsiEffects UsiProtocolMachine::deliverLaunchFailure()
{
    UsiEffects effects;
    auto* pending = std::get_if<UsiStateLaunchFailed>(&m_state);
    if (!pending) return effects;
    const UsiErrorKind kind = pending->kind;
    const QString message = pending->message;
    m_state = UsiStateFailed{kind, message};
    effects.push_back(UsiEffectEmitError{kind, message});
    return effects;
}

UsiEffects UsiProtocolMachine::onProcessStarted()
{
    UsiEffects effects;
    auto* starting = std::get_if<UsiStateStartingProcess>(&m_state);
    if (!starting) return effects;

    UsiStateHandshaking next;
    next.step = UsiStateHandshaking::Step::WaitingUsiOk;
    next.probeOnly = starting->probeOnly;
    next.timeoutMs = starting->timeoutMs;
    next.pending = std::move(starting->pending);
    const int timeoutMs = next.timeoutMs;
    m_state = std::move(next);

    effects.push_back(UsiEffectArmTimer{timeoutMs});
    effects.push_back(UsiEffectSendCommand{QStringLiteral("usi")});
    return effects;
}

UsiEffects UsiProtocolMachine::onProcessError(UsiErrorKind kind, const QString& message)
{
    UsiEffects effects;
    if (std::holds_alternative<UsiStateIdle>(m_state) || std::holds_alternative<UsiStateFailed>(m_state)
        || std::holds_alternative<UsiStateLaunchFailed>(m_state)) {
        return effects;
    }
    failTo(kind, message, effects);
    return effects;
}

UsiEffects UsiProtocolMachine::onProcessExited()
{
    return onProcessError(UsiErrorKind::ProcessExited,
                          QCoreApplication::translate("Usi", "Engine exited unexpectedly."));
}

UsiEffects UsiProtocolMachine::quit()
{
    UsiEffects effects;
    m_unmatchedReadyOk = 0;
    m_state = UsiStateIdle{};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectStopProcess{});
    return effects;
}

UsiEffects UsiProtocolMachine::finishGame(GameOverResult result)
{
    UsiEffects effects;
    if (std::holds_alternative<UsiStateSearching>(m_state)) {
        effects.push_back(UsiEffectSendCommand{QStringLiteral("stop")});
        effects.push_back(UsiEffectEmitSearchDiscarded{});
    } else if (std::holds_alternative<UsiStateStopping>(m_state)) {
        effects.push_back(UsiEffectEmitSearchDiscarded{});
    }
    if (isInitialized()) {
        effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
    }
    m_unmatchedReadyOk = 0;
    m_state = UsiStateIdle{};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectStopProcess{});
    return effects;
}

// ============================================================
// 探索・同期・キャンセル・復旧
// ============================================================

void UsiProtocolMachine::transitionToStopping(UsiStateSearching& searching, UsiStateStopping::Reason reason,
                                              int timerMs, UsiEffects& effects, bool emitDiscarded,
                                              std::optional<UsiQueuedSearch> nextSearch,
                                              int recoveryReadyTimeoutMs, bool recoverySendUsiNewGame)
{
    UsiStateStopping next;
    next.reason = reason;
    next.search = std::move(searching.search);
    next.nextSearch = std::move(nextSearch);
    next.recoveryReadyTimeoutMs = recoveryReadyTimeoutMs;
    next.recoverySendUsiNewGame = recoverySendUsiNewGame;
    m_state = std::move(next);
    effects.push_back(UsiEffectSendCommand{QStringLiteral("stop")});
    effects.push_back(UsiEffectArmTimer{timerMs});
    if (emitDiscarded) effects.push_back(UsiEffectEmitSearchDiscarded{});
}

bool UsiProtocolMachine::requestSearch(const UsiSearchRequest& request, UsiEffects& effects)
{
    if (request.position.isEmpty()) {
        qCWarning(lcEngine) << "search rejected: no position";
        return false;
    }
    UsiQueuedSearch queued{request, false};

    if (auto* starting = std::get_if<UsiStateStartingProcess>(&m_state)) {
        starting->pending.search = std::move(queued);
        return true;
    }
    if (auto* handshaking = std::get_if<UsiStateHandshaking>(&m_state)) {
        handshaking->pending.search = std::move(queued);
        return true;
    }
    if (auto* syncing = std::get_if<UsiStateSyncing>(&m_state)) {
        syncing->nextSearch = std::move(queued);
        return true;
    }
    if (std::holds_alternative<UsiStateReady>(m_state)) {
        effects.push_back(UsiEffectStartQueuedSearch{std::move(queued)});
        return true;
    }
    if (auto* searching = std::get_if<UsiStateSearching>(&m_state)) {
        transitionToStopping(*searching, UsiStateStopping::Reason::AbandonForNext,
                             UsiSearchRequest::kStopReplyMs, effects, true, std::move(queued));
        return true;
    }
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        if (stopping->reason == UsiStateStopping::Reason::Recovering) {
            stopping->nextSearch = std::move(queued);
            return true;
        }
        const bool wasUserStop = stopping->reason == UsiStateStopping::Reason::UserStop;
        stopping->reason = UsiStateStopping::Reason::AbandonForNext;
        stopping->nextSearch = std::move(queued);
        if (wasUserStop) {
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        }
        return true;
    }
    // Idle / LaunchFailed / Failed は探索を受け付けない
    return false;
}

bool UsiProtocolMachine::startResolvedSearch(const UsiSearchRequest& request, const UsiGo& resolvedGo,
                                             bool stopImmediately, qint64 nowMs, UsiEffects& effects)
{
    if (!std::holds_alternative<UsiStateReady>(m_state) || request.position.isEmpty()) {
        return false;
    }

    if (request.sendUsiNewGameBefore) {
        effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
    }
    for (const auto& option : std::as_const(request.options)) {
        if (const auto cmd = formatSetOption(option.first, option.second)) {
            effects.push_back(UsiEffectSendCommand{*cmd});
        }
    }

    UsiStateSearching next;
    next.search.mode = modeOf(resolvedGo);
    next.search.position = request.position;
    next.search.startTimeMs = nowMs;
    next.stopAfterMs = qMax(0, request.stopAfterMs);
    next.search.replyTimeoutMs = qMax(0, request.replyTimeoutMs);

    const int timerMs = next.stopAfterMs > 0 ? next.stopAfterMs : next.search.replyTimeoutMs;
    m_state = std::move(next);

    effects.push_back(UsiEffectEmitPositionChanged{request.position});
    effects.push_back(UsiEffectSendCommand{request.position.command()});
    effects.push_back(UsiEffectEmitSearchStarted{});
    effects.push_back(UsiEffectSendCommand{resolvedGo.command()});
    effects.push_back(UsiEffectArmTimer{timerMs});

    if (stopImmediately) {
        UsiEffects stopEffects = stop();
        effects.insert(effects.end(), std::make_move_iterator(stopEffects.begin()),
                       std::make_move_iterator(stopEffects.end()));
    }
    return true;
}

UsiEffects UsiProtocolMachine::stop()
{
    UsiEffects effects;
    if (auto* starting = std::get_if<UsiStateStartingProcess>(&m_state)) {
        if (starting->pending.search) starting->pending.search->stopImmediately = true;
        return effects;
    }
    if (auto* handshaking = std::get_if<UsiStateHandshaking>(&m_state)) {
        if (handshaking->pending.search) handshaking->pending.search->stopImmediately = true;
        return effects;
    }
    if (auto* syncing = std::get_if<UsiStateSyncing>(&m_state)) {
        if (syncing->nextSearch) syncing->nextSearch->stopImmediately = true;
        return effects;
    }
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        if (stopping->nextSearch) stopping->nextSearch->stopImmediately = true;
        return effects;
    }
    auto* searching = std::get_if<UsiStateSearching>(&m_state);
    if (!searching) return effects;

    const int replyTimeoutMs = searching->search.timedOutNotified ? 0 : searching->search.replyTimeoutMs;
    transitionToStopping(*searching, UsiStateStopping::Reason::UserStop, replyTimeoutMs, effects, false);
    return effects;
}

UsiEffects UsiProtocolMachine::cancelSearch()
{
    UsiEffects effects;
    if (auto* starting = std::get_if<UsiStateStartingProcess>(&m_state)) {
        starting->pending.search.reset();
        return effects;
    }
    if (auto* handshaking = std::get_if<UsiStateHandshaking>(&m_state)) {
        handshaking->pending.search.reset();
        return effects;
    }
    if (auto* syncing = std::get_if<UsiStateSyncing>(&m_state)) {
        syncing->nextSearch.reset();
        return effects;
    }
    if (auto* searching = std::get_if<UsiStateSearching>(&m_state)) {
        transitionToStopping(*searching, UsiStateStopping::Reason::CancelOnly,
                             UsiSearchRequest::kStopReplyMs, effects, true);
        return effects;
    }
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        stopping->nextSearch.reset();
        if (stopping->reason == UsiStateStopping::Reason::UserStop) {
            stopping->reason = UsiStateStopping::Reason::CancelOnly;
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        } else if (stopping->reason == UsiStateStopping::Reason::AbandonForNext) {
            stopping->reason = UsiStateStopping::Reason::CancelOnly;
        }
    }
    return effects;
}

UsiEffects UsiProtocolMachine::cancelCurrentOperation()
{
    UsiEffects effects;
    if (std::holds_alternative<UsiStateLaunchFailed>(m_state)) {
        m_state = UsiStateIdle{};
        effects.push_back(UsiEffectArmTimer{0});
        effects.push_back(UsiEffectEmitSearchDiscarded{});
        return effects;
    }
    if (std::holds_alternative<UsiStateStartingProcess>(m_state)
        || std::holds_alternative<UsiStateHandshaking>(m_state)) {
        // 初期化キャンセル時はプロセスも止めて孤立プロセス・偽 isReady() を防ぐ
        m_unmatchedReadyOk = 0;
        m_state = UsiStateIdle{};
        effects.push_back(UsiEffectArmTimer{0});
        effects.push_back(UsiEffectStopProcess{});
        effects.push_back(UsiEffectEmitSearchDiscarded{});
        return effects;
    }
    if (std::holds_alternative<UsiStateSyncing>(m_state)) {
        ++m_unmatchedReadyOk;
        m_state = UsiStateReady{};
        effects.push_back(UsiEffectArmTimer{0});
        effects.push_back(UsiEffectEmitSearchDiscarded{});
        return effects;
    }
    if (auto* searching = std::get_if<UsiStateSearching>(&m_state)) {
        transitionToStopping(*searching, UsiStateStopping::Reason::CancelOnly,
                             UsiSearchRequest::kStopReplyMs, effects, true);
        return effects;
    }
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        const bool wasUserOrRecovery = stopping->reason == UsiStateStopping::Reason::UserStop
            || stopping->reason == UsiStateStopping::Reason::Recovering;
        stopping->nextSearch.reset();
        stopping->reason = UsiStateStopping::Reason::CancelOnly;
        if (wasUserOrRecovery) {
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
        }
        effects.push_back(UsiEffectEmitSearchDiscarded{});
        return effects;
    }
    effects.push_back(UsiEffectEmitSearchDiscarded{});
    return effects;
}

bool UsiProtocolMachine::sendPonderHit(qint64 nowMs, UsiEffects& effects)
{
    auto* searching = std::get_if<UsiStateSearching>(&m_state);
    if (!searching || searching->search.mode != UsiSearchMode::Ponder) return false;
    searching->search.mode = UsiSearchMode::Main;
    searching->search.startTimeMs = nowMs;
    effects.push_back(UsiEffectSendCommand{QStringLiteral("ponderhit")});
    return true;
}

bool UsiProtocolMachine::requestReadySync(int timeoutMs, UsiEffects& effects)
{
    if (!std::holds_alternative<UsiStateReady>(m_state)) return false;
    const int clamped = qMax(1, timeoutMs);
    m_state = UsiStateSyncing{UsiStateSyncing::Purpose::Explicit, clamped, std::nullopt};
    effects.push_back(UsiEffectSendCommand{QStringLiteral("isready")});
    effects.push_back(UsiEffectArmTimer{clamped});
    return true;
}

UsiEffects UsiProtocolMachine::recoverAfterTimeout(int stopTimeoutMs, int readyTimeoutMs, bool sendUsiNewGame)
{
    UsiEffects effects;
    const int clampedStop = qMax(1, stopTimeoutMs);
    const int clampedReady = qMax(1, readyTimeoutMs);

    if (std::holds_alternative<UsiStateReady>(m_state)) {
        m_state = UsiStateSyncing{UsiStateSyncing::Purpose::Recovery, clampedReady, std::nullopt};
        if (sendUsiNewGame) effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
        effects.push_back(UsiEffectSendCommand{QStringLiteral("isready")});
        effects.push_back(UsiEffectArmTimer{clampedReady});
        return effects;
    }
    if (auto* searching = std::get_if<UsiStateSearching>(&m_state)) {
        transitionToStopping(*searching, UsiStateStopping::Reason::Recovering, clampedStop, effects, true,
                             std::nullopt, clampedReady, sendUsiNewGame);
        return effects;
    }
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        const bool wasUserStop = stopping->reason == UsiStateStopping::Reason::UserStop;
        stopping->reason = UsiStateStopping::Reason::Recovering;
        stopping->nextSearch.reset();
        stopping->recoveryReadyTimeoutMs = clampedReady;
        stopping->recoverySendUsiNewGame = sendUsiNewGame;
        effects.push_back(UsiEffectArmTimer{clampedStop});
        if (wasUserStop) effects.push_back(UsiEffectEmitSearchDiscarded{});
        return effects;
    }

    // Idle / LaunchFailed / StartingProcess / Handshaking / Syncing / Failed はソフト復旧不可
    effects.push_back(UsiEffectScheduleRecoveryFailure{});
    return effects;
}

UsiEffects UsiProtocolMachine::sendSetOption(const QString& name, const QString& value)
{
    UsiEffects effects;
    const auto cmd = formatSetOption(name, value);
    if (!cmd) return effects;
    if (auto* starting = std::get_if<UsiStateStartingProcess>(&m_state)) {
        starting->pending.options.append({name, value});
        return effects;
    }
    if (auto* handshaking = std::get_if<UsiStateHandshaking>(&m_state)) {
        handshaking->pending.options.append({name, value});
        return effects;
    }
    if (isInitialized()) {
        effects.push_back(UsiEffectSendCommand{*cmd});
    }
    return effects;
}

UsiEffects UsiProtocolMachine::sendConsoleCommand(const QString& command)
{
    UsiEffects effects;
    if (auto* starting = std::get_if<UsiStateStartingProcess>(&m_state)) {
        starting->pending.consoleCommands.append(command);
        return effects;
    }
    if (auto* handshaking = std::get_if<UsiStateHandshaking>(&m_state)) {
        handshaking->pending.consoleCommands.append(command);
        return effects;
    }
    if (isInitialized()) {
        effects.push_back(UsiEffectSendCommand{command});
    }
    return effects;
}

UsiEffects UsiProtocolMachine::sendUsiNewGame()
{
    UsiEffects effects;
    if (std::holds_alternative<UsiStateReady>(m_state) || std::holds_alternative<UsiStateSyncing>(m_state)) {
        effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
    }
    return effects;
}

UsiEffects UsiProtocolMachine::sendGameOver(GameOverResult result)
{
    UsiEffects effects;
    if (isInitialized()) {
        effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
    }
    return effects;
}

// ============================================================
// 受信・タイマー満了
// ============================================================

UsiEffects UsiProtocolMachine::onLineReceived(const QString& line, qint64 nowMs)
{
    UsiEffects effects;
    if (UsiLineParser::isBestMoveLine(line)) {
        handleBestMove(line, nowMs, effects);
        return effects;
    }
    if (const auto checkmate = UsiLineParser::parseCheckmate(line)) {
        handleCheckmate(*checkmate, effects);
        return effects;
    }
    if (const auto info = UsiLineParser::parseInfo(line)) {
        handleInfo(*info, effects);
        return effects;
    }

    const QString trimmed = line.trimmed();
    if (trimmed == QLatin1String("readyok")) {
        handleReadyOk(effects);
        return effects;
    }
    if (trimmed == QLatin1String("usiok")) {
        handleUsiOk(effects);
        return effects;
    }

    // id name / id author / option はハンドシェイク中のみ記録する
    if (std::holds_alternative<UsiStateHandshaking>(m_state)) {
        if (trimmed.startsWith(QLatin1String("option "))) {
            m_reportedOptionLines.append(trimmed);
            if (const auto option = UsiLineParser::parseOption(line)) {
                m_reportedOptions.insert(option->name, *option);
            }
            return effects;
        }
        if (const auto name = UsiLineParser::parseIdName(line)) {
            m_reportedEngineName = *name;
            return effects;
        }
        if (const auto author = UsiLineParser::parseIdAuthor(line)) {
            m_reportedEngineAuthor = *author;
            return effects;
        }
    }
    return effects;
}

void UsiProtocolMachine::handleUsiOk(UsiEffects& effects)
{
    auto* hs = std::get_if<UsiStateHandshaking>(&m_state);
    if (!hs || hs->step != UsiStateHandshaking::Step::WaitingUsiOk) return;

    if (hs->probeOnly) {
        m_state = UsiStateReady{};
        effects.push_back(UsiEffectArmTimer{0});
        effects.push_back(UsiEffectEmitReady{});
        return;
    }

    hs->step = UsiStateHandshaking::Step::WaitingReadyOk;
    const int timeoutMs = hs->timeoutMs;
    appendConfiguredOptions(effects);
    effects.push_back(UsiEffectSendCommand{QStringLiteral("isready")});
    effects.push_back(UsiEffectArmTimer{timeoutMs});
}

void UsiProtocolMachine::handleReadyOk(UsiEffects& effects)
{
    // キャンセル・タイムアウト済み isready に対する遅延 readyok は全生存状態で優先消費する
    if (isInitialized() && m_unmatchedReadyOk > 0) {
        --m_unmatchedReadyOk;
        return;
    }

    if (auto* syncing = std::get_if<UsiStateSyncing>(&m_state)) {
        const auto purpose = syncing->purpose;
        std::optional<UsiQueuedSearch> next = std::move(syncing->nextSearch);
        m_state = UsiStateReady{};
        effects.push_back(UsiEffectArmTimer{0});
        if (purpose == UsiStateSyncing::Purpose::Recovery) {
            effects.push_back(UsiEffectEmitRecoveryFinished{true});
        } else {
            effects.push_back(UsiEffectEmitReadySynced{true});
        }
        if (next) effects.push_back(UsiEffectStartQueuedSearch{std::move(*next)});
        return;
    }

    if (auto* hs = std::get_if<UsiStateHandshaking>(&m_state)) {
        if (hs->step != UsiStateHandshaking::Step::WaitingReadyOk) return;
        UsiPendingInitOps pending = std::move(hs->pending);
        m_state = UsiStateReady{};
        effects.push_back(UsiEffectArmTimer{0});
        effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
        for (const auto& opt : std::as_const(pending.options)) {
            if (const auto cmd = formatSetOption(opt.first, opt.second)) {
                effects.push_back(UsiEffectSendCommand{*cmd});
            }
        }
        for (const QString& cmd : std::as_const(pending.consoleCommands)) {
            effects.push_back(UsiEffectSendCommand{cmd});
        }
        effects.push_back(UsiEffectEmitReady{});
        if (pending.search) {
            effects.push_back(UsiEffectStartQueuedSearch{std::move(*pending.search)});
        }
    }
}

void UsiProtocolMachine::finishDiscardedSearch(UsiStateStopping&& stopping, UsiEffects& effects)
{
    if (stopping.reason == UsiStateStopping::Reason::Recovering) {
        const int readyMs = stopping.recoveryReadyTimeoutMs;
        const bool sendNewGame = stopping.recoverySendUsiNewGame;
        std::optional<UsiQueuedSearch> next = std::move(stopping.nextSearch);
        m_state = UsiStateSyncing{UsiStateSyncing::Purpose::Recovery, readyMs, std::move(next)};
        if (sendNewGame) effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
        effects.push_back(UsiEffectSendCommand{QStringLiteral("isready")});
        effects.push_back(UsiEffectArmTimer{readyMs});
        effects.push_back(UsiEffectEmitSearchEnded{});
        return;
    }

    std::optional<UsiQueuedSearch> next = std::move(stopping.nextSearch);
    const bool startNext = stopping.reason == UsiStateStopping::Reason::AbandonForNext && next.has_value();
    m_state = UsiStateReady{};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectEmitSearchEnded{});
    if (startNext) {
        effects.push_back(UsiEffectStartQueuedSearch{std::move(*next)});
    }
}

void UsiProtocolMachine::handleBestMove(const QString& line, qint64 nowMs, UsiEffects& effects)
{
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        if (stopping->reason != UsiStateStopping::Reason::UserStop) {
            qCDebug(lcEngine) << "[drop-bestmove] (cancelled search)" << line;
            UsiStateStopping moved = std::move(*stopping);
            finishDiscardedSearch(std::move(moved), effects);
            return;
        }
    } else if (!std::holds_alternative<UsiStateSearching>(m_state)) {
        qCDebug(lcEngine) << "[ignore-bestmove] (not searching)" << line;
        return;
    }

    std::optional<UsiBestMove> parsed = UsiLineParser::parseBestMove(line);
    if (!parsed) {
        failTo(UsiErrorKind::ProtocolError,
               QCoreApplication::translate("UsiProtocolMachine", "Invalid bestmove format: %1").arg(line),
               effects);
        return;
    }

    UsiBestMove result = std::move(*parsed);
    const UsiActiveSearch* active = nullptr;
    bool stopped = false;
    if (const auto* searching = std::get_if<UsiStateSearching>(&m_state)) {
        active = &searching->search;
    } else if (const auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        active = &stopping->search;
        stopped = true;
    }
    if (active) {
        result.elapsedMs = std::max<qint64>(0, nowMs - active->startTimeMs);
        result.score = active->bestScore;
        result.baseSfen = active->position.sfen();
        result.stopped = stopped;
        result.pondering = active->mode == UsiSearchMode::Ponder;
    }

    // State-First: 状態とタイマーを確定させてからシグナルエフェクトを積む
    m_state = UsiStateReady{};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectEmitBestMove{std::move(result)});
    effects.push_back(UsiEffectEmitSearchEnded{});
}

void UsiProtocolMachine::handleCheckmate(const UsiCheckmate& checkmate, UsiEffects& effects)
{
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        if (stopping->reason != UsiStateStopping::Reason::UserStop) {
            qCDebug(lcEngine) << "[drop-checkmate] (cancelled search)";
            UsiStateStopping moved = std::move(*stopping);
            finishDiscardedSearch(std::move(moved), effects);
            return;
        }
    } else if (!std::holds_alternative<UsiStateSearching>(m_state)) {
        qCDebug(lcEngine) << "[ignore-checkmate] (not searching)";
        return;
    }

    UsiCheckmate result = checkmate;
    result.stopped = std::holds_alternative<UsiStateStopping>(m_state);

    m_state = UsiStateReady{};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectEmitCheckmate{std::move(result)});
    effects.push_back(UsiEffectEmitSearchEnded{});
}

void UsiProtocolMachine::handleInfo(const UsiInfo& info, UsiEffects& effects)
{
    if (auto* searching = std::get_if<UsiStateSearching>(&m_state)) {
        if (info.multipv == 1 && info.hasScore()) searching->search.bestScore = info.score;
        effects.push_back(UsiEffectEmitInfo{info});
        return;
    }
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        if (stopping->reason != UsiStateStopping::Reason::UserStop) return;
        if (info.multipv == 1 && info.hasScore()) stopping->search.bestScore = info.score;
        effects.push_back(UsiEffectEmitInfo{info});
    }
}

UsiEffects UsiProtocolMachine::onPhaseTimerFired(const QString& currentEnginePath)
{
    UsiEffects effects;
    if (std::holds_alternative<UsiStateStartingProcess>(m_state)) {
        failTo(UsiErrorKind::StartTimeout,
               QCoreApplication::translate("Usi", "Failed to start engine: %1").arg(currentEnginePath),
               effects);
        return effects;
    }
    if (const auto* hs = std::get_if<UsiStateHandshaking>(&m_state)) {
        const bool waitingUsiOk = hs->step == UsiStateHandshaking::Step::WaitingUsiOk;
        failTo(UsiErrorKind::HandshakeTimeout,
               waitingUsiOk ? QCoreApplication::translate("UsiProtocolMachine", "Timeout waiting for usiok")
                            : QCoreApplication::translate("UsiProtocolMachine", "Timeout waiting for readyok"),
               effects);
        return effects;
    }
    if (auto* syncing = std::get_if<UsiStateSyncing>(&m_state)) {
        const auto purpose = syncing->purpose;
        ++m_unmatchedReadyOk;
        m_state = UsiStateReady{};
        effects.push_back(UsiEffectArmTimer{0});
        if (purpose == UsiStateSyncing::Purpose::Recovery) {
            effects.push_back(UsiEffectEmitRecoveryFinished{false});
        } else {
            effects.push_back(UsiEffectEmitReadySynced{false});
        }
        return effects;
    }
    if (auto* searching = std::get_if<UsiStateSearching>(&m_state)) {
        if (searching->stopAfterMs > 0) {
            return stop();
        }
        if (!searching->search.timedOutNotified) {
            searching->search.timedOutNotified = true;
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectEmitSearchTimedOut{});
        }
        return effects;
    }
    if (auto* stopping = std::get_if<UsiStateStopping>(&m_state)) {
        switch (stopping->reason) {
        case UsiStateStopping::Reason::UserStop:
            if (!stopping->search.timedOutNotified) {
                stopping->search.timedOutNotified = true;
                effects.push_back(UsiEffectArmTimer{0});
                effects.push_back(UsiEffectEmitSearchTimedOut{});
            }
            return effects;
        case UsiStateStopping::Reason::AbandonForNext:
        case UsiStateStopping::Reason::CancelOnly:
        case UsiStateStopping::Reason::Recovering:
            // ソフト復旧中の stop タイムアウトもプロセスを止めてゾンビ Stopping を残さない
            failTo(UsiErrorKind::StopTimeout,
                   QCoreApplication::translate("Usi", "Timeout waiting for bestmove."),
                   effects);
            return effects;
        }
    }
    return effects;
}

void UsiProtocolMachine::forceReadyForTesting()
{
    m_unmatchedReadyOk = 0;
    m_state = UsiStateReady{};
}
