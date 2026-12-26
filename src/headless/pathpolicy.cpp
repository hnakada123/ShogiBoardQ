/// @file pathpolicy.cpp
/// @brief CLI・自動化 API で共有するパス安全性検査の実装

#include "pathpolicy.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>

namespace PathPolicy {

bool isWindowsReservedName(QStringView component)
{
    QString base = component.toString();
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
        && upper.at(3) >= QLatin1Char('0') && upper.at(3) <= QLatin1Char('9')) {
        return true;
    }
    return false;
}

bool hasUnsafeSyntax(QStringView path)
{
    if (path.contains(QChar(u'\0'))) return true;
    // UNC ネットワークパス（\\server\share・//server/share・/\server\share・\/server/share・\\?\UNC\...）を全プラットフォームで拒否（M18 / M-6）
    if (path.size() >= 2
        && (path.at(0) == QLatin1Char('\\') || path.at(0) == QLatin1Char('/'))
        && (path.at(1) == QLatin1Char('\\') || path.at(1) == QLatin1Char('/'))) {
        return true;
    }
#ifdef Q_OS_WIN
    qsizetype colonSearchStart = 0;
    if (path.size() >= 2 && path.at(0).isLetter() && path.at(1) == QLatin1Char(':')) {
        colonSearchStart = 2;
    }
    if (path.indexOf(QLatin1Char(':'), colonSearchStart) >= 0) return true;
    const QString text = path.toString();
    const QStringList parts = text.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        const QStringList subs = part.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (const QString& sub : subs) {
            if (isWindowsReservedName(sub)) return true;
        }
    }
#else
    // Unix でもファイル名中の ':' は Windows ADS 相当として拒否する
    if (QFileInfo(path.toString()).fileName().contains(QLatin1Char(':'))) return true;
#endif
    return false;
}

bool hasDotDotSegment(QStringView path)
{
    const QString text = path.toString();
    const QStringList segments = text.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& seg : segments) {
        const QStringList subs = seg.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
        for (const QString& sub : subs) {
            if (sub == QLatin1String("..")) return true;
        }
    }
    return false;
}

namespace {

bool isOsSystemSymlink(QStringView cleanPath)
{
#ifdef Q_OS_MACOS
    // macOS では /tmp・/var 自体が OS 管理のシンボリックリンク（/private/...）
    return cleanPath == u"/tmp" || cleanPath == u"/var";
#else
    Q_UNUSED(cleanPath);
    return false;
#endif
}

QString stripTrailingSeparators(QString text)
{
    while (text.size() > 1 && (text.endsWith(QLatin1Char('/')) || text.endsWith(QLatin1Char('\\')))) {
        if (text.size() == 3 && text.at(1) == QLatin1Char(':')) break; // Windows "C:/"
        text.chop(1);
    }
    return text;
}

} // namespace

std::optional<QString> findSymlinkAncestor(const QString& path, bool includeSelf)
{
    QString cur = stripTrailingSeparators(QDir::cleanPath(stripTrailingSeparators(path)));
    if (cur.isEmpty()) return std::nullopt;
    if (!includeSelf) {
        const QFileInfo selfInfo(cur);
        if (selfInfo.isRoot()) return std::nullopt;
        const QString parent = stripTrailingSeparators(selfInfo.path());
        if (parent == cur) return std::nullopt;
        cur = parent;
    }
    while (!cur.isEmpty()) {
        const QFileInfo info(cur);
        if (!isOsSystemSymlink(cur) && info.isSymLink()) return cur;
        if (info.isRoot()) break;
        const QString parent = stripTrailingSeparators(info.path());
        if (parent.isEmpty() || parent == cur) break;
        cur = parent;
    }
    return std::nullopt;
}

std::optional<Failure> checkExistingDirectory(const QString& path, const QString& label, bool rejectSymLink)
{
    if (path.isEmpty()) {
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("%1 must not be empty").arg(label)};
    }
    if (path.contains(QChar(u'\0'))) {
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("%1 must not contain NUL bytes").arg(label)};
    }
    if (hasUnsafeSyntax(path)) {
        return Failure{ErrorKind::InvalidArgument,
                       QStringLiteral("%1 contains invalid characters or syntax").arg(label)};
    }
    // 末尾スラッシュや "/." を正規化してから isSymLink() を評価しないと Unix でディレクトリ symlink を検出できない（M2）
    QString trimmed = stripTrailingSeparators(path);
    if (hasDotDotSegment(trimmed)) {
        return Failure{ErrorKind::InvalidArgument,
                       QStringLiteral("%1 must not contain '..' segments").arg(label)};
    }
    trimmed = stripTrailingSeparators(QDir::cleanPath(trimmed));
    const QFileInfo dirInfo(trimmed);
    if (!dirInfo.isAbsolute()) {
        return Failure{ErrorKind::InvalidArgument, QStringLiteral("%1 must be absolute: %2").arg(label, path)};
    }
    if ((rejectSymLink && findSymlinkAncestor(trimmed, /*includeSelf=*/true).has_value())
        || !dirInfo.exists() || !dirInfo.isDir()) {
        return Failure{ErrorKind::InvalidArgument,
                       QStringLiteral("%1 must be an existing non-symlink directory").arg(label)};
    }
    return std::nullopt;
}

} // namespace PathPolicy
