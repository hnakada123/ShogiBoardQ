/// @file piecebundledfont.cpp
/// @brief 駒の制作に使う同梱の楷書体の読み込み

#include "piecebundledfont.h"

#include "boundedfile.h"
#include "piecestylecatalog.h"
#include "safepackstorage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFont>

#include <atomic>

namespace {

/// フォントファイルの上限（同梱のファイルは約 8 MiB）
constexpr qint64 kMaxBytes = 32LL * 1024 * 1024;

/// 最後に読んだファイルと、その書体（同梱駒のフォルダを差し替える試験のために場所で覚える）
struct Loaded {
    QString path;
    QRawFont font;
};

Loaded& loaded()
{
    static Loaded s;
    return s;
}

void cleanupLoadedFont()
{
    Loaded& cache = loaded();
    cache.path.clear();
    cache.font = QRawFont();
}

void ensureCleanupRegistered()
{
    static std::atomic<bool> registered{false};
    if (!registered.exchange(true)) {
        // GUI 基盤終了前に QRawFont を解放する（I3）
        qAddPostRoutine(cleanupLoadedFont);
    }
}

} // namespace

QString PieceBundledFont::displayName()
{
    return QStringLiteral("Yuji Syuku");
}

QString PieceBundledFont::filePath()
{
    const QString piecesDir = PieceStyleCatalog::bundledPiecesDirectory();
    if (piecesDir.isEmpty()) return {};
    const QString path = QDir(piecesDir).filePath(QStringLiteral("fonts/YujiSyuku-Regular.ttf"));
    return SafePackStorage::isRegularFileNoSymlink(path) ? path : QString();
}

bool PieceBundledFont::isAvailable()
{
    return rawFont().isValid();
}

QRawFont PieceBundledFont::rawFont()
{
    ensureCleanupRegistered();
    const QString path = filePath();
    Loaded& cache = loaded();
    if (path == cache.path) return cache.font;

    cache.path = path;
    cache.font = QRawFont();
    if (path.isEmpty()) return cache.font;

    QByteArray bytes;
    if (BoundedFile::read(path, kMaxBytes, bytes) != BoundedFile::Result::Ok || bytes.isEmpty()) return cache.font;
    cache.font = QRawFont(bytes, 1000.0, QFont::PreferNoHinting);
    return cache.font;
}
