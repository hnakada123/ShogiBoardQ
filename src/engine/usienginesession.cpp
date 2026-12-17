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
    m_launchErrorMessage.clear();
    m_pendingInit = {};
    if (enginePath.isEmpty()) {
        executeEffects(m_machine.onLaunchFailed(
            UsiErrorKind::LaunchFailed,
            QCoreApplication::translate("Usi", "Engine file path is empty.")));
        return;
    }

    executeEffects(m_machine.beginStartup(m_initializationTimeoutMs, probeOnly));
    m_launching = true;
    const bool accepted = m_process->startProcessAsync(enginePath);
    m_launching = false;
    if (!accepted || !m_launchErrorMessage.isEmpty()) {
        const QString displayName = QFileInfo(enginePath).fileName();
        const QString msg = m_launchErrorMessage.isEmpty()
            ? QCoreApplication::translate("Usi", "Failed to start engine: %1").arg(displayName)
            : m_launchErrorMessage;
        executeEffects(m_machine.onLaunchFailed(UsiErrorKind::LaunchFailed, msg));
    }
}

void UsiEngineSession::quit()
{
    m_launchFailurePending = false;
    m_recoveryFailurePending = false;
    m_pendingInit = {};
    executeEffects(m_machine.quit());
}

void UsiEngineSession::finishGame(GameOverResult result)
{
    m_launchFailurePending = false;
    m_recoveryFailurePending = false;
    m_pendingInit = {};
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
    if (request.position.isEmpty()) {
        qCWarning(lcEngine) << "search rejected: no position";
        return false;
    }
    if (m_machine.isInitializing()) {
        m_pendingInit.search = UsiQueuedSearch{request, false};
        return true;
    }
    UsiEffects effects;
    if (!m_machine.requestSearch(request, m_clock.elapsed(), effects)) return false;
    executeEffects(std::move(effects));
    return true;
}

void UsiEngineSession::stop()
{
    if (m_machine.isInitializing()) {
        if (m_pendingInit.search) m_pendingInit.search->stopImmediately = true;
        return;
    }
    executeEffects(m_machine.stop());
}

void UsiEngineSession::cancelSearch()
{
    if (m_machine.isInitializing()) {
        m_pendingInit.search.reset();
        return;
    }
    executeEffects(m_machine.cancelSearch());
}

void UsiEngineSession::cancelCurrentOperation()
{
    m_launchFailurePending = false;
    m_recoveryFailurePending = false;
    m_pendingInit = {};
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
    executeEffects(m_machine.recoverAfterTimeout(stopTimeoutMs, readyTimeoutMs, sendUsiNewGame));
}

void UsiEngineSession::sendSetOption(const QString& name, const QString& value)
{
    if (m_machine.isInitializing()) {
        if (UsiProtocolMachine::formatSetOption(name, value)) {
            m_pendingInit.options.append({name, value});
        }
        return;
    }
    executeEffects(m_machine.sendSetOption(name, value));
}

void UsiEngineSession::sendConsoleCommand(const QString& command)
{
    if (m_machine.isInitializing()) {
        m_pendingInit.consoleCommands.append(command);
        return;
    }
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
    Q_UNUSED(error)
    if (m_launching) {
        m_launchErrorMessage = message;
        return;
    }
    executeEffects(m_machine.onProcessError(UsiErrorKind::ProcessCrashed, message));
}

void UsiEngineSession::onPhaseTimerTimeout()
{
    executeEffects(m_machine.onPhaseTimerFired(m_process->currentEnginePath()));
}

void UsiEngineSession::reportLaunchFailure()
{
    if (!std::exchange(m_launchFailurePending, false)) return;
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
            m_launchFailurePending = true;
            QMetaObject::invokeMethod(this, &UsiEngineSession::reportLaunchFailure, Qt::QueuedConnection);
        } else if constexpr (std::is_same_v<T, UsiEffectScheduleRecoveryFailure>) {
            m_recoveryFailurePending = true;
            QMetaObject::invokeMethod(this, &UsiEngineSession::reportRecoveryFailure, Qt::QueuedConnection);
        } else if constexpr (std::is_same_v<T, UsiEffectEmitReady>) {
            PendingInitOps pending = std::exchange(m_pendingInit, {});
            for (const auto& opt : std::as_const(pending.options)) {
                if (const auto cmd = UsiProtocolMachine::formatSetOption(opt.first, opt.second)) {
                    m_process->sendCommand(*cmd);
                }
            }
            for (const QString& cmd : std::as_const(pending.consoleCommands)) {
                m_process->sendCommand(cmd);
            }
            emit ready();
            if (guard && m_machine.isReady() && pending.search) {
                startQueuedSearch(std::move(*pending.search));
            }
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
            emit recoveryFinished(e.ok);
        } else if constexpr (std::is_same_v<T, UsiEffectEmitError>) {
            m_pendingInit = {};
            qCWarning(lcEngine) << "UsiEngineSession error:" << e.message;
            emit errorOccurred(e.message);
        } else if constexpr (std::is_same_v<T, UsiEffectStartQueuedSearch>) {
            if (guard && m_machine.isReady()) startQueuedSearch(std::move(e.queued));
        }
    }, std::move(effect));
}

void UsiEngineSession::startQueuedSearch(UsiQueuedSearch&& queued)
{
    UsiEffects effects;
    if (m_machine.startSearch(queued.request, queued.stopImmediately, m_clock.elapsed(), effects)) {
        executeEffects(std::move(effects));
    }
}
