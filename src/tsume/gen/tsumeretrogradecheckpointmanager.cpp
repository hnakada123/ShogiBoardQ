/// @file tsumeretrogradecheckpointmanager.cpp
/// @brief 逆算生成のチェックポイント JSON 組立・復元・定期/非同期保存のコーディネータの実装

#include "tsumeretrogradecheckpointmanager.h"

#include "tsumecertificationserializer.h"
#include "tsumeretrogradebeamserializer.h"
#include "tsumeretrogradecheckpoint.h"
#include "tsumeretrogradequerycache.h"

#include <QtConcurrentRun>

TsumeRetrogradeCheckpointManager::TsumeRetrogradeCheckpointManager(QObject* parent)
    : QObject(parent)
{
    connect(&m_timer, &QTimer::timeout, this, &TsumeRetrogradeCheckpointManager::onPeriodicTimer);
    connect(&m_watcher, &QFutureWatcher<bool>::finished, this, &TsumeRetrogradeCheckpointManager::onAsyncFinished);
}

TsumeRetrogradeCheckpointManager::~TsumeRetrogradeCheckpointManager()
{
    invalidate();
    stopPeriodic();
    waitForAsync();
}

QJsonObject TsumeRetrogradeCheckpointManager::buildJson(const Snapshot& snapshot)
{
    QJsonObject root = TsumeRetrogradeCheckpoint::begin(*snapshot.settings);
    TsumeRetrogradeBeamSerializer::writeJson(*snapshot.beam, root, snapshot.elapsedMs, snapshot.inFlight);
    snapshot.cache->writeCheckpoint(root);
    if (snapshot.activeCertifier && !snapshot.activeCertifier->isDone()) {
        root[QStringLiteral("active_certifier")] = TsumeCertificationSerializer::toJson(*snapshot.activeCertifier);
        root[QStringLiteral("active_certifier_allow_trim")] = snapshot.activeCertifierAllowTrim;
    }
    return root;
}

bool TsumeRetrogradeCheckpointManager::loadInto(const QString& path, const TsumeRetrogradeSettings& settings,
                                                TsumeRetrogradeBeam& beam, TsumeRetrogradeQueryCache& cache,
                                                const TsumeCertificationPipeline::Policy& certPolicy,
                                                RestoredCertifier& outCertifier, QString* errorMessage)
{
    const std::optional<QJsonObject> root = TsumeRetrogradeCheckpoint::load(path, settings, errorMessage);
    if (!root) return false;

    TsumeRetrogradeBeamSerializer::readJson(beam, *root);
    cache.readCheckpoint(*root);
    outCertifier.allowTrim = root->value(QStringLiteral("active_certifier_allow_trim")).toBool(true);
    outCertifier.certifier.reset();
    if (root->contains(QStringLiteral("active_certifier"))) {
        outCertifier.certifier = TsumeCertificationSerializer::fromJson(
            root->value(QStringLiteral("active_certifier")).toObject(), certPolicy, cache.strictCache());
    }
    return true;
}

void TsumeRetrogradeCheckpointManager::configure(const QString& path, int intervalSec)
{
    m_path = path;
    m_intervalSec = intervalSec;
}

void TsumeRetrogradeCheckpointManager::startPeriodic()
{
    if (!m_path.isEmpty() && m_intervalSec > 0) {
        m_timer.start(m_intervalSec * 1000);
    }
}

void TsumeRetrogradeCheckpointManager::stopPeriodic()
{
    m_timer.stop();
}

void TsumeRetrogradeCheckpointManager::invalidate()
{
    ++m_generation;
}

void TsumeRetrogradeCheckpointManager::saveAsync(const QJsonObject& snapshot)
{
    if (m_path.isEmpty() || m_watcher.isRunning()) return;
    const QString path = m_path;
    m_asyncPath = path;
    m_asyncGeneration = m_generation;
    m_watcher.setFuture(QtConcurrent::run([path, snapshot]() {
        return TsumeRetrogradeCheckpoint::save(path, snapshot);
    }));
}

bool TsumeRetrogradeCheckpointManager::saveNow(const QJsonObject& snapshot, QString* errorMessage)
{
    if (m_path.isEmpty()) return false;
    waitForAsync();
    if (!TsumeRetrogradeCheckpoint::save(m_path, snapshot, errorMessage)) return false;
    emit saved(m_path);
    return true;
}

void TsumeRetrogradeCheckpointManager::waitForAsync()
{
    if (m_watcher.isRunning()) {
        m_watcher.waitForFinished();
    }
}

void TsumeRetrogradeCheckpointManager::onPeriodicTimer()
{
    emit periodicSaveRequested();
}

void TsumeRetrogradeCheckpointManager::onAsyncFinished()
{
    const bool ok = m_watcher.future().isValid() ? m_watcher.result() : false;
    if (ok && m_asyncGeneration == m_generation && !m_asyncPath.isEmpty()) {
        emit saved(m_asyncPath);
    }
}
