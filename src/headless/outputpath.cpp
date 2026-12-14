/// @file outputpath.cpp
/// @brief 書き出し先のファイルの事前検査の実装

#include "outputpath.h"
#include "pathpolicy.h"

#include <QDir>
#include <QFileInfo>

std::optional<Failure> OutputPath::check(const QString& path, bool overwrite, const QString& overwriteHint)
{
    if (path.isEmpty() || PathPolicy::hasUnsafeSyntax(path))
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("Output path contains invalid characters or syntax")};
    if (PathPolicy::hasDotDotSegment(path))
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("Output path must not contain '..' segments")};
    if (path.endsWith(QLatin1Char('/')) || path.endsWith(QLatin1Char('\\')))
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("Output path must name a file, not a directory: %1").arg(path)};
    const QFileInfo info(path);
    if (!info.isAbsolute())
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("Output path must be absolute: %1").arg(path)};
    // シンボリックリンクには書かない（リンク先がまだ無いと、上書きの許可なしにリンク先に作ってしまう。セキュリティ監査 S15）
    if (info.isSymLink())
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("Output path is a symbolic link: %1").arg(path)};
    if (info.exists() && !info.isFile())
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("Output path is not a regular file: %1").arg(path)};
    if (info.exists() && !overwrite) {
        return Failure{ErrorKind::FileExists, QStringLiteral("Output file already exists: %1").arg(path),
                       QStringLiteral("Pass %1 to replace it").arg(overwriteHint)};
    }
    const QString parentPath = info.path();
    const QFileInfo parentInfo(parentPath);
    if (!parentInfo.exists() || !parentInfo.isDir()) {
        return Failure{ErrorKind::NotFound, QStringLiteral("Output directory does not exist: %1").arg(parentPath)};
    }
#ifdef Q_OS_MACOS
    // macOS では /tmp・/var 自体が OS 管理のシンボリックリンク（/private/...）
    const bool isOsRootLink = (parentPath == QLatin1String("/tmp") || parentPath == QLatin1String("/var"));
#else
    const bool isOsRootLink = false;
#endif
    if (!isOsRootLink && parentInfo.isSymLink()) {
        return Failure{ErrorKind::InvalidArgument,
                       QStringLiteral("Output directory must not be a symbolic link: %1").arg(parentPath)};
    }
    return std::nullopt;
}
