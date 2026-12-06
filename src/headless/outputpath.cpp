/// @file outputpath.cpp
/// @brief 書き出し先のファイルの事前検査の実装

#include "outputpath.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>

namespace {

bool isWindowsReservedName(const QString& component)
{
    QString base = component;
    const qsizetype dot = base.indexOf(QLatin1Char('.'));
    if (dot >= 0) base = base.left(dot);
    while (base.endsWith(QLatin1Char(' '))) {
        base.chop(1);
    }
    const QString upper = base.toUpper();
    if (upper == QLatin1String("CON") || upper == QLatin1String("PRN")
        || upper == QLatin1String("AUX") || upper == QLatin1String("NUL")
        || upper == QLatin1String("CONIN$") || upper == QLatin1String("CONOUT$")) {
        return true;
    }
    if (upper.size() == 4
        && (upper.startsWith(QLatin1String("COM")) || upper.startsWith(QLatin1String("LPT")))
        && upper.at(3) >= QLatin1Char('1') && upper.at(3) <= QLatin1Char('9')) {
        return true;
    }
    return false;
}

bool hasUnsafePathSyntax(const QString& path)
{
    if (path.contains(QChar(u'\0'))) return true;
#ifdef Q_OS_WIN
    qsizetype colonSearchStart = 0;
    if (path.size() >= 2 && path.at(0).isLetter() && path.at(1) == QLatin1Char(':')) {
        colonSearchStart = 2;
    }
    if (path.indexOf(QLatin1Char(':'), colonSearchStart) >= 0) return true;
    const QStringList parts = path.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        for (const QString& sub : part.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
            if (isWindowsReservedName(sub)) return true;
        }
    }
#else
    if (QFileInfo(path).fileName().contains(QLatin1Char(':'))) return true;
    Q_UNUSED(isWindowsReservedName)
#endif
    return false;
}

} // namespace

std::optional<Failure> OutputPath::check(const QString& path, bool overwrite, const QString& overwriteHint)
{
    if (path.isEmpty() || hasUnsafePathSyntax(path))
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("Output path contains invalid characters or syntax")};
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
    if (!info.dir().exists()) {
        return Failure{ErrorKind::NotFound, QStringLiteral("Output directory does not exist: %1").arg(info.dir().path())};
    }
    return std::nullopt;
}
