/// @file builtinengines.cpp
/// @brief アプリに内蔵している通常対局用 USI エンジン（Hayanagi）の検出と既定オプションの実装

#include "builtinengines.h"

#include "executabledirectory.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace BuiltinEngines {

namespace {

#ifndef Q_OS_WIN
bool hasTrustedOwnershipAndMode(const struct stat& st)
{
    const uid_t myUid = ::geteuid();
    if (st.st_uid != 0 && st.st_uid != myUid) return false;
    if ((st.st_mode & S_IWOTH) != 0) return false;
    if ((st.st_mode & S_IWGRP) != 0) {
        if (st.st_uid == 0 || st.st_gid != ::getegid()) return false;
    }
    return true;
}
#endif

bool isTrustedExecutableIn(const QString& candidate, const QString& canonicalBase)
{
    if (candidate.isEmpty() || candidate.contains(QChar(u'\0'))) return false;
    const QFileInfo info(candidate);
    if (info.isSymLink() || !info.exists() || !info.isFile() || !info.isExecutable()) return false;
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty() || canonicalBase.isEmpty()) return false;
    const QString prefix = canonicalBase.endsWith(QLatin1Char('/'))
        ? canonicalBase
        : canonicalBase + QLatin1Char('/');
    if (!canonical.startsWith(prefix)) return false;
#ifndef Q_OS_WIN
    struct stat fileSt {};
    if (::lstat(QFile::encodeName(candidate).constData(), &fileSt) != 0
        || !S_ISREG(fileSt.st_mode) || !hasTrustedOwnershipAndMode(fileSt)) {
        return false;
    }
    struct stat dirSt {};
    if (::stat(QFile::encodeName(info.absolutePath()).constData(), &dirSt) != 0
        || !S_ISDIR(dirSt.st_mode) || !hasTrustedOwnershipAndMode(dirSt)) {
        return false;
    }
#endif
    return true;
}

QString resolvedPath(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

EngineOption makeCheck(const char* name, bool defaultValue)
{
    const QString def = defaultValue ? QStringLiteral("true") : QStringLiteral("false");
    return {QString::fromLatin1(name), QString::fromLatin1(EngineOption::kTypeCheck), def, {}, {}, def, {}};
}

EngineOption makeSpin(const char* name, const char* defaultValue, const char* minValue, const char* maxValue)
{
    const QString def = QString::fromLatin1(defaultValue);
    return {QString::fromLatin1(name), QString::fromLatin1(EngineOption::kTypeSpin),
            def, QString::fromLatin1(minValue), QString::fromLatin1(maxValue), def, {}};
}

EngineOption makeString(const char* name, const QString& defaultValue)
{
    return {QString::fromLatin1(name), QString::fromLatin1(EngineOption::kTypeString),
            defaultValue, {}, {}, defaultValue, {}};
}

EngineOption makeCombo(const char* name, const char* defaultValue, const QStringList& values)
{
    const QString def = QString::fromLatin1(defaultValue);
    return {QString::fromLatin1(name), QString::fromLatin1(EngineOption::kTypeCombo),
            def, {}, {}, def, values};
}

} // namespace

QString hayanagiVersion()
{
#ifdef SBQ_HAYANAGI_VERSION
    return QStringLiteral(SBQ_HAYANAGI_VERSION);
#else
    return {};
#endif
}

QString hayanagiExecutablePathIn(const QString& executableDirectory)
{
    if (executableDirectory.isEmpty()) return {};
    const QDir base(executableDirectory);
    const QString canonicalBase = QFileInfo(executableDirectory).canonicalFilePath();
    if (canonicalBase.isEmpty()) return {};
#ifdef Q_OS_WIN
    const QStringList candidates{
        base.filePath(QStringLiteral("Hayanagi/hayanagi.exe")),
    };
#elif defined(Q_OS_MACOS)
    // macOS .app バンドルは Contents/MacOS/hayanagi、開発ビルドは <exeDir>/Hayanagi/hayanagi に配置する
    const QStringList candidates{
        base.filePath(QStringLiteral("Hayanagi/hayanagi")),
        base.filePath(QStringLiteral("hayanagi")),
    };
#else
    // Linux / 開発ビルド / AppImage / パッケージは <exeDir>/Hayanagi/hayanagi に配置する
    const QStringList candidates{
        base.filePath(QStringLiteral("Hayanagi/hayanagi")),
    };
#endif
    for (const QString& candidate : candidates) {
        if (isTrustedExecutableIn(candidate, canonicalBase)) return resolvedPath(candidate);
    }
    return {};
}

QString hayanagiExecutablePath()
{
    return hayanagiExecutablePathIn(ExecutableDirectory::path());
}

QString hayanagiDefaultBookDir(const QString& executablePath)
{
    if (!executablePath.isEmpty()) {
        const QDir exeDir(QFileInfo(executablePath).absolutePath());
        if (QFileInfo::exists(exeDir.filePath(QStringLiteral("book/hayanagi_book.db")))) {
            return QStringLiteral("book");
        }
        if (QFileInfo::exists(exeDir.filePath(QStringLiteral("../Resources/Hayanagi/book/hayanagi_book.db")))) {
            return QStringLiteral("../Resources/Hayanagi/book");
        }
    }
    return QStringLiteral("book");
}

std::optional<EngineEntry> hayanagiIn(const QString& executableDirectory)
{
    const QString path = hayanagiExecutablePathIn(executableDirectory);
    if (path.isEmpty()) return std::nullopt;
    EngineEntry entry;
    entry.name = QString::fromLatin1(kHayanagiName);
    entry.path = path;
    entry.author = QString::fromLatin1(kHayanagiAuthor);
    entry.builtin = true;
    return entry;
}

std::optional<EngineEntry> hayanagi()
{
    return hayanagiIn(ExecutableDirectory::path());
}

QList<EngineEntry> entries()
{
    QList<EngineEntry> result;
    if (const std::optional<EngineEntry> entry = hayanagi()) result.append(*entry);
    return result;
}

bool isBuiltinName(const QString& engineName)
{
    return engineName == QLatin1String(kHayanagiName);
}

QString displayName(const QString& engineName)
{
    if (!isBuiltinName(engineName)) return engineName;
    const QString version = hayanagiVersion();
    return version.isEmpty() ? engineName : QStringLiteral("%1 %2").arg(engineName, version);
}

QString displayName(const EngineEntry& entry)
{
    return entry.builtin ? displayName(entry.name) : entry.name;
}

QList<EngineOption> defaultOptions(const QString& engineName, const QString& executablePath)
{
    if (!isBuiltinName(engineName)) return {};
    const QString resolvedExe = executablePath.isEmpty() ? hayanagiExecutablePath() : executablePath;
    const QString bookDir = hayanagiDefaultBookDir(resolvedExe);
    // Hayanagi の usi 応答（Hayanagi/src/usi_engine.cpp）と完全一致させる（tst_builtin_engine で自動検証）
    return {
        makeCheck("USI_Ponder", false),
        makeSpin("MultiPV", "1", "1", "32"),
        makeCheck("USI_ShowCurrLine", false),
        makeCheck("USI_ShowRefutations", false),
        makeCheck("USI_LimitStrength", false),
        makeSpin("USI_Strength", "1", "-15", "6"),
        makeCheck("USI_AnalyseMode", false),
        makeSpin("Threads", "1", "1", "128"),
        makeSpin("Hash", "16", "1", "65536"),
        makeSpin("USI_Hash", "16", "1", "65536"),
        makeSpin("MinimumThinkingTime", "0", "0", "600000"),
        makeSpin("NetworkDelay", "0", "0", "600000"),
        makeSpin("NetworkDelay2", "0", "0", "600000"),
        makeSpin("SlowMover", "100", "1", "1000"),
        makeSpin("ResignValue", "99999", "0", "99999"),
        makeSpin("MaxMovesToDraw", "500", "0", "600000"),
        makeCombo("EnteringKingRule", "CSARule24",
                  {QStringLiteral("NoEnteringKing"), QStringLiteral("CSARule24"),
                   QStringLiteral("CSARule24H"), QStringLiteral("CSARule27"),
                   QStringLiteral("CSARule27H"), QStringLiteral("TryRule")}),
        makeCheck("GenerateAllLegalMoves", true),
        makeCheck("USI_OwnBook", true),
        makeString("BookDir", bookDir),
        makeCombo("BookFile", "hayanagi_book.db",
                  {QStringLiteral("no_book"), QStringLiteral("hayanagi_book.db")}),
        makeCheck("TsumeMode", false),
    };
}

QList<EngineOption> mergeSavedOptions(const QString& engineName, const QList<EngineOption>& saved,
                                      const QString& executablePath)
{
    QList<EngineOption> options = defaultOptions(engineName, executablePath);
    if (options.isEmpty() || saved.isEmpty()) return options;
    QHash<QString, QString> savedValues;
    savedValues.reserve(saved.size());
    for (const EngineOption& item : saved) {
        savedValues.insert(item.name, item.currentValue);
    }
    for (EngineOption& option : options) {
        const auto it = savedValues.constFind(option.name);
        if (it != savedValues.cend()) option.currentValue = it.value();
    }
    return options;
}

} // namespace BuiltinEngines
