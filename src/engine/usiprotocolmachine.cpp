/// @file usiprotocolmachine.cpp
/// @brief USI エンジン1台の純粋状態機械の実装（全遷移を std::visit で網羅）

#include "usiprotocolmachine.h"

#include <QCoreApplication>
#include <algorithm>
#include <utility>

#include "logcategories.h"
#include "usilineparser.h"

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};
template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

bool containsAsciiControl(QStringView text)
{
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if (u < 0x20 || u == 0x7F) return true;
    }
    return false;
}

/// 初期化済み状態から UsiLiveContext へのポインタを取得（未初期化/失敗状態は nullptr）
UsiLiveContext* liveContextOf(UsiState& state)
{
    return std::visit(Overloaded{
        [](UsiStateIdle&) -> UsiLiveContext* { return nullptr; },
        [](UsiStateLaunchFailed&) -> UsiLiveContext* { return nullptr; },
        [](UsiStateStartingProcess&) -> UsiLiveContext* { return nullptr; },
        [](UsiStateHandshaking&) -> UsiLiveContext* { return nullptr; },
        [](UsiStateFailed&) -> UsiLiveContext* { return nullptr; },
        [](auto& s) -> UsiLiveContext* { return &s.live; },
    }, state);
}

} // namespace

// ============================================================
// 状態参照
// ============================================================

bool UsiProtocolMachine::isInitializing() const
{
    return std::visit(Overloaded{
        [](const UsiStateStartingProcess&) { return true; },
        [](const UsiStateHandshaking&) { return true; },
        [](const auto&) { return false; },
    }, m_state);
}

bool UsiProtocolMachine::isInitialized() const
{
    return std::visit(Overloaded{
        [](const UsiStateReady&) { return true; },
        [](const UsiStateSyncing&) { return true; },
        [](const UsiStateSearching&) { return true; },
        [](const UsiStateStoppingUser&) { return true; },
        [](const UsiStateStoppingForNext&) { return true; },
        [](const UsiStateStoppingCancel&) { return true; },
        [](const UsiStateStoppingRecover&) { return true; },
        [](const UsiStateIdle&) { return false; },
        [](const UsiStateLaunchFailed&) { return false; },
        [](const UsiStateStartingProcess&) { return false; },
        [](const UsiStateHandshaking&) { return false; },
        [](const UsiStateFailed&) { return false; },
    }, m_state);
}

bool UsiProtocolMachine::isRecovering() const
{
    return std::visit(Overloaded{
        [](const UsiStateStoppingRecover&) { return true; },
        [](const UsiStateSyncing& s) { return s.purpose == UsiStateSyncing::Purpose::Recovery; },
        [](const auto&) { return false; },
    }, m_state);
}

bool UsiProtocolMachine::isSearching() const
{
    return std::visit(Overloaded{
        [](const UsiStateSearching&) { return true; },
        [](const UsiStateStoppingUser&) { return true; },
        [](const UsiStateStoppingForNext&) { return true; },
        [](const UsiStateStoppingCancel&) { return true; },
        [](const UsiStateStoppingRecover&) { return true; },
        [](const auto&) { return false; },
    }, m_state);
}

bool UsiProtocolMachine::isPondering() const
{
    return searchMode() == UsiSearchMode::Ponder;
}

std::optional<UsiSearchMode> UsiProtocolMachine::searchMode() const
{
    return std::visit(Overloaded{
        [](const UsiStateSearching& s) -> std::optional<UsiSearchMode> { return s.search.mode; },
        [](const UsiStateStoppingUser& s) -> std::optional<UsiSearchMode> { return s.search.mode; },
        [](const UsiStateStoppingForNext& s) -> std::optional<UsiSearchMode> { return s.search.mode; },
        [](const UsiStateStoppingCancel& s) -> std::optional<UsiSearchMode> { return s.search.mode; },
        [](const UsiStateStoppingRecover& s) -> std::optional<UsiSearchMode> { return s.search.mode; },
        [](const auto&) -> std::optional<UsiSearchMode> { return std::nullopt; },
    }, m_state);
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
    m_state = UsiStateFailed{kind, message};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectStopProcess{});
    if (wasRecovering) {
        effects.push_back(UsiEffectEmitRecoveryFinished{false});
    } else {
        effects.push_back(UsiEffectEmitError{kind, message});
    }
}

void UsiProtocolMachine::startSearchFromReady(UsiLiveContext live, const UsiSearchRequest& request,
                                              bool stopImmediately, qint64 nowMs, UsiEffects& effects)
{
    if (request.sendUsiNewGameBefore) {
        effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
    }
    for (const auto& option : std::as_const(request.options)) {
        if (const auto cmd = formatSetOption(option.first, option.second)) {
            effects.push_back(UsiEffectSendCommand{*cmd});
        }
    }

    UsiStateSearching next;
    next.live = live;
    next.search.mode = modeOf(request.go);
    next.search.position = request.position;
    next.search.startTimeMs = nowMs;
    next.stopAfterMs = qMax(0, request.stopAfterMs);
    next.search.replyTimeoutMs = qMax(0, request.replyTimeoutMs);

    const int timerMs = next.stopAfterMs > 0 ? next.stopAfterMs : next.search.replyTimeoutMs;
    m_state = std::move(next);

    effects.push_back(UsiEffectEmitPositionChanged{request.position});
    effects.push_back(UsiEffectSendCommand{request.position.command()});
    effects.push_back(UsiEffectEmitSearchStarted{});
    effects.push_back(UsiEffectSendCommand{request.go.command()});
    effects.push_back(UsiEffectArmTimer{timerMs});

    if (stopImmediately) {
        UsiEffects stopEffects = stop();
        effects.insert(effects.end(), std::make_move_iterator(stopEffects.begin()),
                       std::make_move_iterator(stopEffects.end()));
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

    const int clamped = qMax(1, timeoutMs);
    m_state = UsiStateStartingProcess{probeOnly, clamped};
    effects.push_back(UsiEffectArmTimer{clamped});
    return effects;
}

UsiEffects UsiProtocolMachine::onLaunchFailed(UsiErrorKind kind, const QString& message)
{
    UsiEffects effects;
    m_lastErrorKind = kind;
    m_lastErrorMessage = message;
    m_state = UsiStateLaunchFailed{kind, message};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectStopProcess{});
    effects.push_back(UsiEffectScheduleLaunchFailure{});
    return effects;
}

UsiEffects UsiProtocolMachine::deliverLaunchFailure()
{
    UsiEffects effects;
    std::visit(Overloaded{
        [&](UsiStateLaunchFailed& pending) {
            const UsiErrorKind kind = pending.kind;
            QString message = std::move(pending.message);
            m_state = UsiStateFailed{kind, message};
            effects.push_back(UsiEffectEmitError{kind, std::move(message)});
        },
        [](auto&) {},
    }, m_state);
    return effects;
}

UsiEffects UsiProtocolMachine::onProcessStarted()
{
    UsiEffects effects;
    std::visit(Overloaded{
        [&](UsiStateStartingProcess& starting) {
            const int timeoutMs = starting.timeoutMs;
            m_state = UsiStateHandshaking{UsiStateHandshaking::Step::WaitingUsiOk, starting.probeOnly, timeoutMs};
            effects.push_back(UsiEffectArmTimer{timeoutMs});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("usi")});
        },
        [](auto&) {},
    }, m_state);
    return effects;
}

UsiEffects UsiProtocolMachine::onProcessError(UsiErrorKind kind, const QString& message)
{
    UsiEffects effects;
    const bool ignore = std::visit(Overloaded{
        [](const UsiStateIdle&) { return true; },
        [](const UsiStateFailed&) { return true; },
        [](const UsiStateLaunchFailed&) { return true; },
        [](const auto&) { return false; },
    }, m_state);
    if (!ignore) failTo(kind, message, effects);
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
    m_state = UsiStateIdle{};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectStopProcess{});
    return effects;
}

UsiEffects UsiProtocolMachine::finishGame(GameOverResult result)
{
    UsiEffects effects;
    std::visit(Overloaded{
        [&](const UsiStateSearching&) {
            effects.push_back(UsiEffectSendCommand{QStringLiteral("stop")});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
        },
        [&](const UsiStateStoppingUser&) {
            effects.push_back(UsiEffectEmitSearchDiscarded{});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
        },
        [&](const UsiStateStoppingForNext&) {
            effects.push_back(UsiEffectEmitSearchDiscarded{});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
        },
        [&](const UsiStateStoppingCancel&) {
            effects.push_back(UsiEffectEmitSearchDiscarded{});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
        },
        [&](const UsiStateStoppingRecover&) {
            effects.push_back(UsiEffectEmitSearchDiscarded{});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
        },
        [&](const UsiStateReady&) {
            effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
        },
        [&](const UsiStateSyncing&) {
            effects.push_back(UsiEffectSendCommand{QStringLiteral("gameover ") + gameOverResultToString(result)});
        },
        [](const UsiStateIdle&) {},
        [](const UsiStateLaunchFailed&) {},
        [](const UsiStateStartingProcess&) {},
        [](const UsiStateHandshaking&) {},
        [](const UsiStateFailed&) {},
    }, m_state);
    m_state = UsiStateIdle{};
    effects.push_back(UsiEffectArmTimer{0});
    effects.push_back(UsiEffectStopProcess{});
    return effects;
}

// ============================================================
// 探索・同期・キャンセル・復旧
// ============================================================

bool UsiProtocolMachine::requestSearch(const UsiSearchRequest& request, qint64 nowMs, UsiEffects& effects)
{
    if (request.position.isEmpty()) {
        qCWarning(lcEngine) << "search rejected: no position";
        return false;
    }
    UsiQueuedSearch queued{request, false};

    return std::visit(Overloaded{
        [&](UsiStateReady& s) {
            startSearchFromReady(s.live, queued.request, false, nowMs, effects);
            return true;
        },
        [&](UsiStateSyncing& s) {
            s.nextSearch = std::move(queued);
            return true;
        },
        [&](UsiStateSearching& s) {
            m_state = UsiStateStoppingForNext{s.live, std::move(s.search), std::move(queued)};
            effects.push_back(UsiEffectSendCommand{QStringLiteral("stop")});
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
            return true;
        },
        [&](UsiStateStoppingUser& s) {
            m_state = UsiStateStoppingForNext{s.live, std::move(s.search), std::move(queued)};
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
            return true;
        },
        [&](UsiStateStoppingForNext& s) {
            s.nextSearch = std::move(queued);
            return true;
        },
        [&](UsiStateStoppingCancel& s) {
            m_state = UsiStateStoppingForNext{s.live, std::move(s.search), std::move(queued)};
            return true;
        },
        [&](UsiStateStoppingRecover& s) {
            s.nextSearch = std::move(queued);
            return true;
        },
        [](UsiStateIdle&) { return false; },
        [](UsiStateLaunchFailed&) { return false; },
        [](UsiStateStartingProcess&) { return false; },
        [](UsiStateHandshaking&) { return false; },
        [](UsiStateFailed&) { return false; },
    }, m_state);
}

bool UsiProtocolMachine::startSearch(const UsiSearchRequest& request, bool stopImmediately,
                                     qint64 nowMs, UsiEffects& effects)
{
    if (request.position.isEmpty()) return false;
    auto* ready = std::get_if<UsiStateReady>(&m_state);
    if (!ready) return false;
    startSearchFromReady(ready->live, request, stopImmediately, nowMs, effects);
    return true;
}

UsiEffects UsiProtocolMachine::stop()
{
    UsiEffects effects;
    std::visit(Overloaded{
        [](UsiStateSyncing& s) {
            if (s.nextSearch) s.nextSearch->stopImmediately = true;
        },
        [](UsiStateStoppingForNext& s) {
            s.nextSearch.stopImmediately = true;
        },
        [](UsiStateStoppingRecover& s) {
            if (s.nextSearch) s.nextSearch->stopImmediately = true;
        },
        [&](UsiStateSearching& s) {
            const int replyTimeoutMs = s.search.timedOutNotified ? 0 : s.search.replyTimeoutMs;
            m_state = UsiStateStoppingUser{s.live, std::move(s.search)};
            effects.push_back(UsiEffectSendCommand{QStringLiteral("stop")});
            effects.push_back(UsiEffectArmTimer{replyTimeoutMs});
        },
        [](UsiStateIdle&) {},
        [](UsiStateLaunchFailed&) {},
        [](UsiStateStartingProcess&) {},
        [](UsiStateHandshaking&) {},
        [](UsiStateReady&) {},
        [](UsiStateStoppingUser&) {},
        [](UsiStateStoppingCancel&) {},
        [](UsiStateFailed&) {},
    }, m_state);
    return effects;
}

UsiEffects UsiProtocolMachine::cancelSearch()
{
    UsiEffects effects;
    std::visit(Overloaded{
        [](UsiStateSyncing& s) { s.nextSearch.reset(); },
        [&](UsiStateSearching& s) {
            m_state = UsiStateStoppingCancel{s.live, std::move(s.search)};
            effects.push_back(UsiEffectSendCommand{QStringLiteral("stop")});
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStoppingUser& s) {
            m_state = UsiStateStoppingCancel{s.live, std::move(s.search)};
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStoppingForNext& s) {
            m_state = UsiStateStoppingCancel{s.live, std::move(s.search)};
        },
        [](UsiStateStoppingRecover& s) { s.nextSearch.reset(); },
        [](UsiStateIdle&) {},
        [](UsiStateLaunchFailed&) {},
        [](UsiStateStartingProcess&) {},
        [](UsiStateHandshaking&) {},
        [](UsiStateReady&) {},
        [](UsiStateStoppingCancel&) {},
        [](UsiStateFailed&) {},
    }, m_state);
    return effects;
}

UsiEffects UsiProtocolMachine::cancelCurrentOperation()
{
    UsiEffects effects;
    std::visit(Overloaded{
        [&](UsiStateLaunchFailed&) {
            m_state = UsiStateIdle{};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStartingProcess&) {
            m_state = UsiStateIdle{};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectStopProcess{});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateHandshaking&) {
            m_state = UsiStateIdle{};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectStopProcess{});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateSyncing& s) {
            UsiLiveContext live = s.live;
            ++live.staleReadyOk;
            m_state = UsiStateReady{live};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateSearching& s) {
            m_state = UsiStateStoppingCancel{s.live, std::move(s.search)};
            effects.push_back(UsiEffectSendCommand{QStringLiteral("stop")});
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStoppingUser& s) {
            m_state = UsiStateStoppingCancel{s.live, std::move(s.search)};
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStoppingForNext& s) {
            m_state = UsiStateStoppingCancel{s.live, std::move(s.search)};
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStoppingCancel&) {
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStoppingRecover& s) {
            m_state = UsiStateStoppingCancel{s.live, std::move(s.search)};
            effects.push_back(UsiEffectArmTimer{UsiSearchRequest::kStopReplyMs});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateIdle&) { effects.push_back(UsiEffectEmitSearchDiscarded{}); },
        [&](UsiStateReady&) { effects.push_back(UsiEffectEmitSearchDiscarded{}); },
        [&](UsiStateFailed&) { effects.push_back(UsiEffectEmitSearchDiscarded{}); },
    }, m_state);
    return effects;
}

bool UsiProtocolMachine::sendPonderHit(qint64 nowMs, UsiEffects& effects, int replyTimeoutMs)
{
    auto* searching = std::get_if<UsiStateSearching>(&m_state);
    if (!searching || searching->search.mode != UsiSearchMode::Ponder) return false;
    searching->search.mode = UsiSearchMode::Main;
    searching->search.startTimeMs = nowMs;
    searching->search.replyTimeoutMs = qMax(0, replyTimeoutMs);
    searching->search.timedOutNotified = false;
    effects.push_back(UsiEffectSendCommand{QStringLiteral("ponderhit")});
    if (searching->search.replyTimeoutMs > 0) {
        effects.push_back(UsiEffectArmTimer{searching->search.replyTimeoutMs});
    }
    return true;
}

bool UsiProtocolMachine::requestReadySync(int timeoutMs, UsiEffects& effects)
{
    auto* ready = std::get_if<UsiStateReady>(&m_state);
    if (!ready) return false;
    const int clamped = qMax(1, timeoutMs);
    m_state = UsiStateSyncing{ready->live, UsiStateSyncing::Purpose::Explicit, clamped, std::nullopt};
    effects.push_back(UsiEffectSendCommand{QStringLiteral("isready")});
    effects.push_back(UsiEffectArmTimer{clamped});
    return true;
}

UsiEffects UsiProtocolMachine::recoverAfterTimeout(int stopTimeoutMs, int readyTimeoutMs, bool sendUsiNewGame)
{
    UsiEffects effects;
    const int clampedStop = qMax(1, stopTimeoutMs);
    const int clampedReady = qMax(1, readyTimeoutMs);

    std::visit(Overloaded{
        [&](UsiStateReady& s) {
            m_state = UsiStateSyncing{s.live, UsiStateSyncing::Purpose::Recovery, clampedReady, std::nullopt};
            if (sendUsiNewGame) effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("isready")});
            effects.push_back(UsiEffectArmTimer{clampedReady});
        },
        [&](UsiStateSearching& s) {
            m_state = UsiStateStoppingRecover{s.live, std::move(s.search), std::nullopt, clampedReady, sendUsiNewGame};
            effects.push_back(UsiEffectSendCommand{QStringLiteral("stop")});
            effects.push_back(UsiEffectArmTimer{clampedStop});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStoppingUser& s) {
            m_state = UsiStateStoppingRecover{s.live, std::move(s.search), std::nullopt, clampedReady, sendUsiNewGame};
            effects.push_back(UsiEffectArmTimer{clampedStop});
            effects.push_back(UsiEffectEmitSearchDiscarded{});
        },
        [&](UsiStateStoppingForNext& s) {
            m_state = UsiStateStoppingRecover{s.live, std::move(s.search), std::nullopt, clampedReady, sendUsiNewGame};
            effects.push_back(UsiEffectArmTimer{clampedStop});
        },
        [&](UsiStateStoppingCancel& s) {
            m_state = UsiStateStoppingRecover{s.live, std::move(s.search), std::nullopt, clampedReady, sendUsiNewGame};
            effects.push_back(UsiEffectArmTimer{clampedStop});
        },
        [&](UsiStateStoppingRecover& s) {
            s.nextSearch.reset();
            s.recoveryReadyTimeoutMs = clampedReady;
            s.recoverySendUsiNewGame = sendUsiNewGame;
            effects.push_back(UsiEffectArmTimer{clampedStop});
        },
        [&](UsiStateIdle&) { effects.push_back(UsiEffectScheduleRecoveryFailure{}); },
        [&](UsiStateLaunchFailed&) { effects.push_back(UsiEffectScheduleRecoveryFailure{}); },
        [&](UsiStateStartingProcess&) { effects.push_back(UsiEffectScheduleRecoveryFailure{}); },
        [&](UsiStateHandshaking&) { effects.push_back(UsiEffectScheduleRecoveryFailure{}); },
        [&](UsiStateSyncing&) { effects.push_back(UsiEffectScheduleRecoveryFailure{}); },
        [&](UsiStateFailed&) { effects.push_back(UsiEffectScheduleRecoveryFailure{}); },
    }, m_state);
    return effects;
}

UsiEffects UsiProtocolMachine::sendSetOption(const QString& name, const QString& value)
{
    UsiEffects effects;
    if (!isInitialized()) return effects;
    if (const auto cmd = formatSetOption(name, value)) {
        effects.push_back(UsiEffectSendCommand{*cmd});
    }
    return effects;
}

UsiEffects UsiProtocolMachine::sendConsoleCommand(const QString& command)
{
    UsiEffects effects;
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
// 受信（先頭トークン QStringView 1回判定ディスパッチ）
// ============================================================

UsiEffects UsiProtocolMachine::onLineReceived(const QString& line, qint64 nowMs)
{
    UsiEffects effects;
    const QStringView head = UsiLineParser::firstToken(line);
    if (head.isEmpty()) return effects;

    if (head == u"info") {
        if (const auto info = UsiLineParser::parseInfo(line)) {
            handleInfo(*info, effects);
        }
        return effects;
    }
    if (head == u"bestmove") {
        handleBestMove(line, nowMs, effects);
        return effects;
    }
    if (head == u"checkmate") {
        if (const auto checkmate = UsiLineParser::parseCheckmate(line)) {
            handleCheckmate(*checkmate, effects);
        }
        return effects;
    }
    if (head == u"readyok") {
        if (QStringView(line).trimmed() == u"readyok") handleReadyOk(effects);
        return effects;
    }
    if (head == u"usiok") {
        if (QStringView(line).trimmed() == u"usiok") handleUsiOk(effects);
        return effects;
    }

    // id name / id author / option はハンドシェイク中のみ記録する
    if (std::holds_alternative<UsiStateHandshaking>(m_state)) {
        if (head == u"option") {
            const QString trimmed = line.trimmed();
            if (trimmed.startsWith(QLatin1String("option "))) {
                m_reportedOptionLines.append(trimmed);
                if (const auto option = UsiLineParser::parseOption(line)) {
                    m_reportedOptions.insert(option->name, *option);
                }
            }
            return effects;
        }
        if (head == u"id") {
            if (const auto name = UsiLineParser::parseIdName(line)) {
                m_reportedEngineName = *name;
            } else if (const auto author = UsiLineParser::parseIdAuthor(line)) {
                m_reportedEngineAuthor = *author;
            }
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
    if (UsiLiveContext* live = liveContextOf(m_state)) {
        if (live->staleReadyOk > 0) {
            --live->staleReadyOk;
            return;
        }
    }

    std::visit(Overloaded{
        [&](UsiStateSyncing& syncing) {
            const auto purpose = syncing.purpose;
            const UsiLiveContext live = syncing.live;
            std::optional<UsiQueuedSearch> next = std::move(syncing.nextSearch);
            m_state = UsiStateReady{live};
            effects.push_back(UsiEffectArmTimer{0});
            if (purpose == UsiStateSyncing::Purpose::Recovery) {
                effects.push_back(UsiEffectEmitRecoveryFinished{true});
            } else {
                effects.push_back(UsiEffectEmitReadySynced{true});
            }
            if (next) effects.push_back(UsiEffectStartQueuedSearch{std::move(*next)});
        },
        [&](UsiStateHandshaking& hs) {
            if (hs.step != UsiStateHandshaking::Step::WaitingReadyOk) return;
            m_state = UsiStateReady{};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
            effects.push_back(UsiEffectEmitReady{});
        },
        [](auto&) {},
    }, m_state);
}

void UsiProtocolMachine::handleBestMove(const QString& line, qint64 nowMs, UsiEffects& effects)
{
    const auto deliverResult = [&](UsiLiveContext live, const UsiActiveSearch& active, bool stopped) {
        std::optional<UsiBestMove> parsed = UsiLineParser::parseBestMove(line);
        if (!parsed) {
            failTo(UsiErrorKind::ProtocolError,
                   QCoreApplication::translate("UsiProtocolMachine", "Invalid bestmove format: %1").arg(line),
                   effects);
            return;
        }
        UsiBestMove result = std::move(*parsed);
        result.elapsedMs = std::max<qint64>(0, nowMs - active.startTimeMs);
        result.score = active.bestScore;
        result.baseSfen = active.position.sfen();
        result.stopped = stopped;
        result.pondering = active.mode == UsiSearchMode::Ponder;

        // State-First: 状態とタイマーを確定させてからシグナルエフェクトを積む
        m_state = UsiStateReady{live};
        effects.push_back(UsiEffectArmTimer{0});
        effects.push_back(UsiEffectEmitBestMove{std::move(result)});
        effects.push_back(UsiEffectEmitSearchEnded{});
    };

    std::visit(Overloaded{
        [&](UsiStateSearching& s) {
            deliverResult(s.live, s.search, false);
        },
        [&](UsiStateStoppingUser& s) {
            deliverResult(s.live, s.search, true);
        },
        [&](UsiStateStoppingForNext& s) {
            qCDebug(lcEngine) << "[drop-bestmove] (cancelled search)" << line;
            const UsiLiveContext live = s.live;
            UsiQueuedSearch next = std::move(s.nextSearch);
            m_state = UsiStateReady{live};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectEmitSearchEnded{});
            effects.push_back(UsiEffectStartQueuedSearch{std::move(next)});
        },
        [&](UsiStateStoppingCancel& s) {
            qCDebug(lcEngine) << "[drop-bestmove] (cancelled search)" << line;
            const UsiLiveContext live = s.live;
            m_state = UsiStateReady{live};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectEmitSearchEnded{});
        },
        [&](UsiStateStoppingRecover& s) {
            qCDebug(lcEngine) << "[drop-bestmove] (cancelled search)" << line;
            const UsiLiveContext live = s.live;
            const int readyMs = s.recoveryReadyTimeoutMs;
            const bool sendNewGame = s.recoverySendUsiNewGame;
            std::optional<UsiQueuedSearch> next = std::move(s.nextSearch);
            m_state = UsiStateSyncing{live, UsiStateSyncing::Purpose::Recovery, readyMs, std::move(next)};
            if (sendNewGame) effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("isready")});
            effects.push_back(UsiEffectArmTimer{readyMs});
            effects.push_back(UsiEffectEmitSearchEnded{});
        },
        [&](auto&) {
            qCDebug(lcEngine) << "[ignore-bestmove] (not searching)" << line;
        },
    }, m_state);
}

void UsiProtocolMachine::handleCheckmate(const UsiCheckmate& checkmate, UsiEffects& effects)
{
    const auto deliverResult = [&](UsiLiveContext live, bool stopped) {
        UsiCheckmate result = checkmate;
        result.stopped = stopped;
        m_state = UsiStateReady{live};
        effects.push_back(UsiEffectArmTimer{0});
        effects.push_back(UsiEffectEmitCheckmate{std::move(result)});
        effects.push_back(UsiEffectEmitSearchEnded{});
    };

    std::visit(Overloaded{
        [&](UsiStateSearching& s) {
            deliverResult(s.live, false);
        },
        [&](UsiStateStoppingUser& s) {
            deliverResult(s.live, true);
        },
        [&](UsiStateStoppingForNext& s) {
            qCDebug(lcEngine) << "[drop-checkmate] (cancelled search)";
            const UsiLiveContext live = s.live;
            UsiQueuedSearch next = std::move(s.nextSearch);
            m_state = UsiStateReady{live};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectEmitSearchEnded{});
            effects.push_back(UsiEffectStartQueuedSearch{std::move(next)});
        },
        [&](UsiStateStoppingCancel& s) {
            qCDebug(lcEngine) << "[drop-checkmate] (cancelled search)";
            const UsiLiveContext live = s.live;
            m_state = UsiStateReady{live};
            effects.push_back(UsiEffectArmTimer{0});
            effects.push_back(UsiEffectEmitSearchEnded{});
        },
        [&](UsiStateStoppingRecover& s) {
            qCDebug(lcEngine) << "[drop-checkmate] (cancelled search)";
            const UsiLiveContext live = s.live;
            const int readyMs = s.recoveryReadyTimeoutMs;
            const bool sendNewGame = s.recoverySendUsiNewGame;
            std::optional<UsiQueuedSearch> next = std::move(s.nextSearch);
            m_state = UsiStateSyncing{live, UsiStateSyncing::Purpose::Recovery, readyMs, std::move(next)};
            if (sendNewGame) effects.push_back(UsiEffectSendCommand{QStringLiteral("usinewgame")});
            effects.push_back(UsiEffectSendCommand{QStringLiteral("isready")});
            effects.push_back(UsiEffectArmTimer{readyMs});
            effects.push_back(UsiEffectEmitSearchEnded{});
        },
        [](auto&) {
            qCDebug(lcEngine) << "[ignore-checkmate] (not searching)";
        },
    }, m_state);
}

void UsiProtocolMachine::handleInfo(const UsiInfo& info, UsiEffects& effects)
{
    std::visit(Overloaded{
        [&](UsiStateSearching& s) {
            if (info.multipv == 1 && info.hasScore()) s.search.bestScore = info.score;
            effects.push_back(UsiEffectEmitInfo{info});
        },
        [&](UsiStateStoppingUser& s) {
            if (info.multipv == 1 && info.hasScore()) s.search.bestScore = info.score;
            effects.push_back(UsiEffectEmitInfo{info});
        },
        [](auto&) {},
    }, m_state);
}

UsiEffects UsiProtocolMachine::onPhaseTimerFired(const QString& currentEnginePath)
{
    UsiEffects effects;
    std::visit(Overloaded{
        [&](UsiStateStartingProcess&) {
            failTo(UsiErrorKind::StartTimeout,
                   QCoreApplication::translate("Usi", "Failed to start engine: %1").arg(currentEnginePath),
                   effects);
        },
        [&](const UsiStateHandshaking& hs) {
            const bool waitingUsiOk = hs.step == UsiStateHandshaking::Step::WaitingUsiOk;
            failTo(UsiErrorKind::HandshakeTimeout,
                   waitingUsiOk ? QCoreApplication::translate("UsiProtocolMachine", "Timeout waiting for usiok")
                                : QCoreApplication::translate("UsiProtocolMachine", "Timeout waiting for readyok"),
                   effects);
        },
        [&](UsiStateSyncing& syncing) {
            const auto purpose = syncing.purpose;
            UsiLiveContext live = syncing.live;
            ++live.staleReadyOk;
            m_state = UsiStateReady{live};
            effects.push_back(UsiEffectArmTimer{0});
            if (purpose == UsiStateSyncing::Purpose::Recovery) {
                effects.push_back(UsiEffectEmitRecoveryFinished{false});
            } else {
                effects.push_back(UsiEffectEmitReadySynced{false});
            }
        },
        [&](UsiStateSearching& searching) {
            if (searching.stopAfterMs > 0) {
                effects = stop();
                return;
            }
            if (!searching.search.timedOutNotified) {
                searching.search.timedOutNotified = true;
                effects.push_back(UsiEffectArmTimer{0});
                effects.push_back(UsiEffectEmitSearchTimedOut{});
            }
        },
        [&](UsiStateStoppingUser& stopping) {
            if (!stopping.search.timedOutNotified) {
                stopping.search.timedOutNotified = true;
                effects.push_back(UsiEffectArmTimer{0});
                effects.push_back(UsiEffectEmitSearchTimedOut{});
            }
        },
        [&](UsiStateStoppingForNext&) {
            failTo(UsiErrorKind::StopTimeout,
                   QCoreApplication::translate("Usi", "Timeout waiting for bestmove."),
                   effects);
        },
        [&](UsiStateStoppingCancel&) {
            failTo(UsiErrorKind::StopTimeout,
                   QCoreApplication::translate("Usi", "Timeout waiting for bestmove."),
                   effects);
        },
        [&](UsiStateStoppingRecover&) {
            // ソフト復旧中の stop タイムアウトもプロセスを止めてゾンビ Stopping を残さない
            failTo(UsiErrorKind::StopTimeout,
                   QCoreApplication::translate("Usi", "Timeout waiting for bestmove."),
                   effects);
        },
        [](UsiStateIdle&) {},
        [](UsiStateLaunchFailed&) {},
        [](UsiStateReady&) {},
        [](UsiStateFailed&) {},
    }, m_state);
    return effects;
}

void UsiProtocolMachine::forceReadyForTesting()
{
    m_state = UsiStateReady{};
}
