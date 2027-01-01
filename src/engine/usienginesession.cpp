/// @file usienginesession.cpp
/// @brief USI エンジン1台への接続の実装

#include "usienginesession.h"

#include <utility>

#include <QCoreApplication>
#include <QFileInfo>

#include "engineprocessmanager.h"
#include "engineprofilestore.h"
#include "logcategories.h"

UsiEngineSession::UsiEngineSession(QObject* parent)
    : QObject(parent)
    , m_process(new EngineProcessManager(this))
{
    m_clock.start();
    m_phaseTimer.setSingleShot(true);
    m_phaseTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_phaseTimer, &QTimer::timeout, this, &UsiEngineSession::onPhaseTimerTimeout);
    connect(m_process, &EngineProcessManager::processStarted, this, &UsiEngineSession::onProcessStarted);
    connect(m_process, &EngineProcessManager::dataReceived, this, &UsiEngineSession::onDataReceived);
    connect(m_process, &EngineProcessManager::processExited, this, &UsiEngineSession::onProcessExited);
    connect(m_process, &EngineProcessManager::processError, this, &UsiEngineSession::onProcessError);
}

UsiEngineSession::~UsiEngineSession()
{
    quit();
}

// ============================================================
// 起動・終了
// ============================================================

void UsiEngineSession::startAsync(const QString& enginePath, const QString& engineName)
{
    quit();
    m_machine.setLaunchOptions(EngineProfileStore::launchOptions(engineName));
    launch(enginePath, false);
}

void UsiEngineSession::probeAsync(const QString& enginePath)
{
    quit();
    launch(enginePath, true);
}

void UsiEngineSession::launch(const QString& enginePath, bool probeOnly)
{
    m_deferredSearch.reset();
    if (enginePath.isEmpty()) {
        executeEffects(m_machine.onLaunchFailed(
            UsiErrorKind::LaunchFailed,
            QCoreApplication::translate("Usi", "Engine file path is empty.")));
        return;
    }

    executeEffects(m_machine.beginStartup(m_initializationTimeoutMs, probeOnly, m_readyTimeoutMs));
    if (!m_process->startProcessAsync(enginePath)) {
        const QString displayName = QFileInfo(enginePath).fileName();
        executeEffects(m_machine.onLaunchFailed(
            UsiErrorKind::LaunchFailed,
            QCoreApplication::translate("Usi", "Failed to start engine: %1").arg(displayName)));
    }
}

void UsiEngineSession::quit()
{
    m_recoveryFailurePending = false;
    m_deferredSearch.reset();
    executeEffects(m_machine.quit());
}

void UsiEngineSession::finishGame(GameOverResult result)
{
    m_recoveryFailurePending = false;
    m_deferredSearch.reset();
    executeEffects(m_machine.finishGame(result));
}

bool UsiEngineSession::isRunning() const
{
    return m_process->isRunning();
}

// ============================================================
// 探索・同期・コマンド
// ============================================================

bool UsiEngineSession::search(const UsiSearchRequest& request)
{
    UsiEffects effects;
    if (!m_machine.requestSearch(request, m_clock.elapsed(), effects)) return false;
    m_deferredSearch.reset();
    executeEffects(std::move(effects));
    return true;
}

bool UsiEngineSession::searchDeferred(UsiSearchResolver resolver)
{
    if (!resolver) return false;
    const quint64 deferredId = ++m_nextDeferredId;
    UsiEffects effects;
    if (!m_machine.requestDeferredSearch(deferredId, effects)) return false;
    m_deferredSearch = DeferredSearchSlot{deferredId, std::move(resolver)};
    executeEffects(std::move(effects));
    return true;
}

void UsiEngineSession::stop()
{
    executeEffects(m_machine.stop());
}

void UsiEngineSession::cancelSearch()
{
    m_deferredSearch.reset();
    executeEffects(m_machine.cancelSearch());
}

void UsiEngineSession::cancelCurrentOperation()
{
    m_recoveryFailurePending = false;
    m_deferredSearch.reset();
    executeEffects(m_machine.cancelCurrentOperation());
}

bool UsiEngineSession::sendPonderHit(int replyTimeoutMs)
{
    UsiEffects effects;
    if (!m_machine.sendPonderHit(m_clock.elapsed(), effects, replyTimeoutMs)) return false;
    executeEffects(std::move(effects));
    return true;
}

void UsiEngineSession::recoverAfterTimeoutAsync(int stopTimeoutMs, int readyTimeoutMs, bool sendUsiNewGame)
{
    m_recoveryFailurePending = false;
    m_deferredSearch.reset();
    executeEffects(m_machine.recoverAfterTimeout(stopTimeoutMs, readyTimeoutMs, sendUsiNewGame));
}

void UsiEngineSession::sendSetOption(const QString& name, const QString& value)
{
    executeEffects(m_machine.sendSetOption(name, value));
}

void UsiEngineSession::sendConsoleCommand(const QString& command)
{
    executeEffects(m_machine.sendConsoleCommand(command));
}

void UsiEngineSession::sendUsiNewGame()
{
    executeEffects(m_machine.sendUsiNewGame());
}

void UsiEngineSession::sendGameOver(GameOverResult result)
{
    executeEffects(m_machine.sendGameOver(result));
}

// ============================================================
// プロセス・タイマーイベント
// ============================================================

void UsiEngineSession::onProcessStarted()
{
    executeEffects(m_machine.onProcessStarted());
}

void UsiEngineSession::onDataReceived(const QString& line)
{
    UsiInfo info;
    const auto infoResult = m_machine.tryHandleInfoLine(line, info);
    if (infoResult == UsiProtocolMachine::InfoLineResult::Emit) {
        emit infoReceived(info);
        return;
    }
    if (infoResult == UsiProtocolMachine::InfoLineResult::Ignored) {
        return;
    }
    executeEffects(m_machine.onLineReceived(line, m_clock.elapsed()));
}

void UsiEngineSession::onProcessExited()
{
    executeEffects(m_machine.onProcessExited());
}

void UsiEngineSession::onProcessError(QProcess::ProcessError error, const QString& message)
{
    const UsiErrorKind kind = (error == QProcess::FailedToStart)
        ? UsiErrorKind::LaunchFailed
        : UsiErrorKind::ProcessCrashed;
    executeEffects(m_machine.onProcessError(kind, message));
}

void UsiEngineSession::onPhaseTimerTimeout()
{
    executeEffects(m_machine.onPhaseTimerFired(m_process->currentEnginePath()));
}

void UsiEngineSession::reportLaunchFailure()
{
    executeEffects(m_machine.deliverLaunchFailure());
}

void UsiEngineSession::reportRecoveryFailure()
{
    if (!std::exchange(m_recoveryFailurePending, false)) return;
    emit recoveryFinished(false);
}

// ============================================================
// エフェクト実行
// ============================================================

void UsiEngineSession::executeEffects(UsiEffects effects)
{
    const QPointer<UsiEngineSession> guard(this);
    for (UsiEffect& effect : effects) {
        if (!guard) return;
        executeEffect(std::move(effect), guard);
    }
}

void UsiEngineSession::executeEffect(UsiEffect&& effect, const QPointer<UsiEngineSession>& guard)
{
    std::visit([this, &guard](auto&& e) {
        using T = std::decay_t<decltype(e)>;
        if constexpr (std::is_same_v<T, UsiEffectSendCommand>) {
            m_process->sendCommand(e.command);
        } else if constexpr (std::is_same_v<T, UsiEffectStopProcess>) {
            m_process->stopProcessAsync();
        } else if constexpr (std::is_same_v<T, UsiEffectArmTimer>) {
            if (e.timeoutMs > 0) m_phaseTimer.start(e.timeoutMs);
            else m_phaseTimer.stop();
        } else if constexpr (std::is_same_v<T, UsiEffectScheduleLaunchFailure>) {
            m_deferredSearch.reset();
            QMetaObject::invokeMethod(this, &UsiEngineSession::reportLaunchFailure, Qt::QueuedConnection);
        } else if constexpr (std::is_same_v<T, UsiEffectScheduleRecoveryFailure>) {
            m_recoveryFailurePending = true;
            QMetaObject::invokeMethod(this, &UsiEngineSession::reportRecoveryFailure, Qt::QueuedConnection);
        } else if constexpr (std::is_same_v<T, UsiEffectEmitReady>) {
            if (m_machine.isReady()) emit ready();
        } else if constexpr (std::is_same_v<T, UsiEffectEmitPositionChanged>) {
            emit positionChanged(e.position);
        } else if constexpr (std::is_same_v<T, UsiEffectEmitSearchStarted>) {
            emit searchStarted();
        } else if constexpr (std::is_same_v<T, UsiEffectEmitBestMove>) {
            emit bestMoveReceived(e.result);
        } else if constexpr (std::is_same_v<T, UsiEffectEmitCheckmate>) {
            emit checkmateReceived(e.result);
        } else if constexpr (std::is_same_v<T, UsiEffectEmitSearchEnded>) {
            emit searchEnded();
        } else if constexpr (std::is_same_v<T, UsiEffectEmitInfo>) {
            emit infoReceived(e.info);
        } else if constexpr (std::is_same_v<T, UsiEffectEmitSearchDiscarded>) {
            emit searchResultsDiscarded();
        } else if constexpr (std::is_same_v<T, UsiEffectEmitSearchTimedOut>) {
            emit searchTimedOut();
        } else if constexpr (std::is_same_v<T, UsiEffectEmitRecoveryFinished>) {
            if (!e.ok) m_deferredSearch.reset();
            emit recoveryFinished(e.ok);
        } else if constexpr (std::is_same_v<T, UsiEffectEmitError>) {
            m_deferredSearch.reset();
            qCWarning(lcEngine) << "UsiEngineSession error:" << e.message;
            emit errorOccurred(e.message);
        } else if constexpr (std::is_same_v<T, UsiEffectStartQueuedSearch>) {
            startQueuedSearch(std::move(e.queued), guard);
        }
    }, std::move(effect));
}

void UsiEngineSession::startQueuedSearch(UsiQueuedSearch&& queued, const QPointer<UsiEngineSession>& guard)
{
    if (!guard) return;
    const std::optional<bool> stopImmediately = m_machine.takePendingStart(queued.token);
    if (!stopImmediately) {
        if (queued.deferredId != 0 && m_deferredSearch && m_deferredSearch->id == queued.deferredId) {
            m_deferredSearch.reset();
        }
        return;
    }

    UsiSearchRequest request;
    if (queued.deferredId != 0) {
        if (!m_deferredSearch || m_deferredSearch->id != queued.deferredId) return;
        UsiSearchResolver resolver = std::move(m_deferredSearch->resolver);
        m_deferredSearch.reset();
        const std::optional<UsiSearchRequest> resolved = resolver();
        if (!guard || !resolved || resolved->position.isEmpty()) return;
        request = *resolved;
    } else {
        request = std::move(queued.request);
    }

    UsiEffects effects;
    if (m_machine.startSearch(request, *stopImmediately, m_clock.elapsed(), effects)) {
        executeEffects(std::move(effects));
    }
}
