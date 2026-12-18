/// @file piecepackrepository.cpp
/// @brief カスタム駒パックのルート管理と単方向変更通知ハブの実装

#include "piecepackrepository.h"

#include "apppaths.h"

#include <QCoreApplication>
#include <QDir>

#include <cstdlib>
#include <cstring>

namespace {

bool envEquals(const char* name, const QByteArray& cached)
{
    const char* raw = std::getenv(name);
    if (!raw || raw[0] == '\0') return cached.isEmpty();
    return std::strlen(raw) == static_cast<std::size_t>(cached.size())
        && std::memcmp(raw, cached.constData(), static_cast<std::size_t>(cached.size())) == 0;
}

QByteArray readEnvBytes(const char* name)
{
    const char* raw = std::getenv(name);
    return raw ? QByteArray(raw) : QByteArray();
}

} // namespace

PiecePackRepository& PiecePackRepository::instance()
{
    static PiecePackRepository repo;
    return repo;
}

QString PiecePackRepository::defaultRootDirectory()
{
    const QString dataDir = AppPaths::dataDirectory();
    return dataDir.isEmpty() ? QString() : QDir(dataDir).filePath(QStringLiteral("pieces"));
}

void PiecePackRepository::syncEnvironment() const
{
    if (m_envSynced) {
        if (m_customOverride.has_value()) {
            if (m_loadedFromOverride && *m_customOverride == m_loadedRoot) return;
        } else if (!m_loadedFromOverride
                   && envEquals("SHOGIBOARDQ_DATA_HOME", m_loadedDataHomeEnv)
                   && envEquals("XDG_DATA_HOME", m_loadedXdgDataHomeEnv)
                   && QCoreApplication::applicationName() == m_loadedAppName) {
            return;
        }
    }
    const QString currentRoot = m_customOverride.has_value() ? *m_customOverride : defaultRootDirectory();
    const bool rootChanged = m_envSynced && currentRoot != m_loadedRoot;
    m_envSynced = true;
    m_loadedFromOverride = m_customOverride.has_value();
    m_loadedDataHomeEnv = readEnvBytes("SHOGIBOARDQ_DATA_HOME");
    m_loadedXdgDataHomeEnv = readEnvBytes("XDG_DATA_HOME");
    m_loadedAppName = QCoreApplication::applicationName();
    if (rootChanged) {
        m_loadedRoot = currentRoot;
        ++m_generation;
    } else if (m_loadedRoot.isEmpty()) {
        m_loadedRoot = currentRoot;
    }
}

QString PiecePackRepository::customPiecesDirectory() const
{
    syncEnvironment();
    return m_loadedRoot;
}

void PiecePackRepository::setCustomPiecesDirectoryOverride(const QString& directory)
{
    m_customOverride = directory;
    m_envSynced = false;
    m_loadedRoot.clear();
    notifyChanged(ChangeKind::Reloaded);
}

void PiecePackRepository::clearCustomPiecesDirectoryOverride()
{
    m_customOverride.reset();
    m_envSynced = false;
    m_loadedRoot.clear();
    notifyChanged(ChangeKind::Reloaded);
}

quint64 PiecePackRepository::generation() const
{
    syncEnvironment();
    return m_generation;
}

void PiecePackRepository::notifyChanged(ChangeKind kind, const QString& styleId)
{
    m_envSynced = false;
    m_loadedRoot.clear();
    syncEnvironment();
    ++m_generation;
    emit packsInvalidated(kind, styleId);
    emit packsChanged(kind, styleId);
}
