/// @file tsumebundledcollections.cpp
/// @brief アプリに付属する詰将棋問題集の場所と一覧の実装

#include "tsumebundledcollections.h"

#include "executabledirectory.h"

#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>

namespace {
constexpr QLatin1String kStoredPrefix{"bundled:"};

QString& directoryOverride()
{
    static QString path;
    return path;
}

/// ファイル名から手数と題数を読む（問題集の名前でなければ手数 0）
TsumeBundledCollections::Entry entryOf(const QFileInfo& file)
{
    static const QRegularExpression pattern(QStringLiteral("^tsume_([0-9]{1,3})ply_([0-9]{1,5})_[0-9.]+\\.txt$"));
    const QRegularExpressionMatch match = pattern.match(file.fileName());
    if (!match.hasMatch()) return {};
    return {match.captured(1).toInt(), match.captured(2).toInt(), file.absoluteFilePath()};
}
} // namespace

QString TsumeBundledCollections::directory()
{
    QStringList candidates;
    if (!directoryOverride().isEmpty()) {
        candidates.append(directoryOverride());
    } else {
        const QDir exeDir(ExecutableDirectory::path());
        candidates = {
            exeDir.filePath(QStringLiteral("../Resources/tsumeshogi")),               // macOS のバンドル
            exeDir.filePath(QStringLiteral("data/tsumeshogi")),                       // Windows の配布物
            exeDir.filePath(QStringLiteral("tsumeshogi")),                            // ビルドしたフォルダ
            exeDir.filePath(QStringLiteral("../share/shogiboardq/tsumeshogi")),       // AppImage・cmake --install
            exeDir.filePath(QStringLiteral("../../share/shogiboardq/tsumeshogi")),    // Linux のパッケージ
        };
    }
    for (const QString& candidate : std::as_const(candidates)) {
        const QFileInfo info(candidate);
        if (info.isDir()) return info.canonicalFilePath();
    }
    return {};
}

QList<TsumeBundledCollections::Entry> TsumeBundledCollections::list()
{
    const QString path = directory();
    if (path.isEmpty()) return {};
    QMap<int, Entry> byPlies;   // 名前の順（同じ手数なら日付の順）に見るので、後のものが新しい
    const QFileInfoList files = QDir(path).entryInfoList({QStringLiteral("tsume_*ply_*.txt")}, QDir::Files, QDir::Name);
    for (const QFileInfo& file : files) {
        const Entry entry = entryOf(file);
        if (entry.plies > 0) byPlies.insert(entry.plies, entry);
    }
    return byPlies.values();
}

int TsumeBundledCollections::pliesOf(const QString& path)
{
    const QFileInfo file(path);
    const QString bundled = directory();
    if (path.isEmpty() || bundled.isEmpty() || file.canonicalPath() != bundled) return 0;
    return entryOf(file).plies;
}

QString TsumeBundledCollections::pathFor(int plies)
{
    const QList<Entry> entries = list();
    for (const Entry& entry : entries)
        if (entry.plies == plies) return entry.path;
    return {};
}

QString TsumeBundledCollections::storedName(const QString& path)
{
    const int plies = pliesOf(path);
    return plies > 0 ? kStoredPrefix + QString::number(plies) : path;
}

QString TsumeBundledCollections::resolve(const QString& storedName)
{
    if (!storedName.startsWith(kStoredPrefix)) return storedName;
    return pathFor(storedName.mid(kStoredPrefix.size()).toInt());
}

void TsumeBundledCollections::setDirectoryOverride(const QString& directory)
{
    directoryOverride() = directory;
}
