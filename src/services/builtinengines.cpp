/// @file builtinengines.cpp
/// @brief アプリに内蔵している通常対局用 USI エンジン（Shidare）の検出と既定オプションの実装

#include "builtinengines.h"

#include "executabledirectory.h"
#include "privatefileio.h"

#include <QCoreApplication>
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
/// 起動した利用者と、アプリ本体（動いている実行ファイル）の所有者。本体の所有者が分からなければ自分とみなす
InstallUsers currentInstallUsers()
{
    InstallUsers users{::geteuid(), ::getegid(), ::geteuid()};
    const QString application = QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
    struct stat st {};
    if (!application.isEmpty() && ::lstat(QFile::encodeName(application).constData(), &st) == 0
        && S_ISREG(st.st_mode)) {
        users.application = st.st_uid;
    }
    return users;
}

bool hasTrustedOwnershipAndMode(const struct stat& st, const InstallUsers& users)
{
    return isTrustedInstall(st.st_uid, st.st_gid, st.st_mode, users);
}
#endif

bool isTrustedExecutableIn(const QString& candidate, const QString& canonicalBase)
{
    if (candidate.isEmpty() || candidate.contains(QChar(u'\0'))) return false;
    const QFileInfo info(candidate);
    if (info.isSymLink() || !info.exists() || !info.isFile() || !info.isExecutable()) return false;
    if (!PrivateFileIO::isNonSymlinkRegularOrAbsent(candidate)) return false;
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty() || canonicalBase.isEmpty()) return false;
    const QString prefix = canonicalBase.endsWith(QLatin1Char('/'))
        ? canonicalBase
        : canonicalBase + QLatin1Char('/');
    if (!canonical.startsWith(prefix)) return false;
#ifndef Q_OS_WIN
    const InstallUsers users = currentInstallUsers();
    struct stat fileSt {};
    if (::lstat(QFile::encodeName(candidate).constData(), &fileSt) != 0
        || !S_ISREG(fileSt.st_mode) || !hasTrustedOwnershipAndMode(fileSt, users)) {
        return false;
    }
    // 候補ファイルから canonicalBase までの全親ディレクトリを lstat で辿り symlink と書込権限を検証する（L7）
    const QString cleanBase = QDir::cleanPath(canonicalBase);
    QString dirPath = QDir::cleanPath(info.absolutePath());
    for (int depth = 0; depth < 32 && !dirPath.isEmpty(); ++depth) {
        struct stat dirSt {};
        if (::lstat(QFile::encodeName(dirPath).constData(), &dirSt) != 0
            || !S_ISDIR(dirSt.st_mode) || !hasTrustedOwnershipAndMode(dirSt, users)) {
            return false;
        }
        if (dirPath == cleanBase) break;
        const QString parent = QFileInfo(dirPath).path();
        if (parent == dirPath) break;
        dirPath = parent;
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

EngineOption makeFilename(const char* name, const QString& defaultValue)
{
    return {QString::fromLatin1(name), QString::fromLatin1(EngineOption::kTypeFilename),
            defaultValue, {}, {}, defaultValue, {}};
}

EngineOption makeCombo(const char* name, const char* defaultValue, const QStringList& values)
{
    const QString def = QString::fromLatin1(defaultValue);
    return {QString::fromLatin1(name), QString::fromLatin1(EngineOption::kTypeCombo),
            def, {}, {}, def, values};
}

bool isRegularNonSymlinkFile(const QString& path)
{
    const QFileInfo fi(path);
    return !fi.isSymLink() && fi.exists() && fi.isFile() && PrivateFileIO::isNonSymlinkRegularOrAbsent(path);
}

} // namespace

QString shidareVersion()
{
#ifdef SBQ_SHIDARE_VERSION
    return QStringLiteral(SBQ_SHIDARE_VERSION);
#else
    return {};
#endif
}

#ifndef Q_OS_WIN
bool isTrustedInstall(uint owner, uint group, uint mode, const InstallUsers& users)
{
    if (owner != 0 && owner != users.self && owner != users.application) return false;
    if ((mode & S_IWOTH) != 0) return false;
    // グループへの書込みは、自分の所有で自分のグループのときだけ認める（umask 002 の開発環境）
    if ((mode & S_IWGRP) != 0 && (owner == 0 || owner != users.self || group != users.selfGroup)) return false;
    return true;
}
#endif

QString shidareExecutablePathIn(const QString& executableDirectory)
{
    if (executableDirectory.isEmpty()) return {};
    const QDir base(executableDirectory);
    const QString canonicalBase = QFileInfo(executableDirectory).canonicalFilePath();
    if (canonicalBase.isEmpty()) return {};
#ifdef Q_OS_WIN
    const QStringList candidates{
        base.filePath(QStringLiteral("Shidare/shidare.exe")),
    };
#elif defined(Q_OS_MACOS)
    // macOS .app バンドルは Contents/MacOS/shidare、開発ビルドは <exeDir>/Shidare/shidare に配置する
    const QStringList candidates{
        base.filePath(QStringLiteral("Shidare/shidare")),
        base.filePath(QStringLiteral("shidare")),
    };
#else
    // Linux / 開発ビルド / AppImage / パッケージは <exeDir>/Shidare/shidare に配置する
    const QStringList candidates{
        base.filePath(QStringLiteral("Shidare/shidare")),
    };
#endif
    for (const QString& candidate : candidates) {
        if (isTrustedExecutableIn(candidate, canonicalBase)) return resolvedPath(candidate);
    }
    return {};
}

QString shidareExecutablePath()
{
    return shidareExecutablePathIn(ExecutableDirectory::path());
}

QString shidareDefaultBookDir(const QString& executablePath)
{
    if (!executablePath.isEmpty()) {
        const QDir exeDir(QFileInfo(executablePath).absolutePath());
        if (PrivateFileIO::isSafeExistingDirectory(exeDir.filePath(QStringLiteral("book")))
            && isRegularNonSymlinkFile(exeDir.filePath(QStringLiteral("book/shidare_book.db")))) {
            return QStringLiteral("book");
        }
#ifdef Q_OS_MACOS
        if (PrivateFileIO::isSafeExistingDirectory(exeDir.filePath(QStringLiteral("../Resources/Shidare/book")))
            && isRegularNonSymlinkFile(exeDir.filePath(QStringLiteral("../Resources/Shidare/book/shidare_book.db")))) {
            return QStringLiteral("../Resources/Shidare/book");
        }
#endif
    }
    return QStringLiteral("book");
}

QString shidareDefaultEvalFile(const QString& executablePath)
{
    if (!executablePath.isEmpty()) {
        const QDir exeDir(QFileInfo(executablePath).absolutePath());
        if (isRegularNonSymlinkFile(exeDir.filePath(QStringLiteral("eval/shidare.nnue")))) {
            return QStringLiteral("eval/shidare.nnue");
        }
#ifdef Q_OS_MACOS
        if (isRegularNonSymlinkFile(exeDir.filePath(QStringLiteral("../Resources/Shidare/eval/shidare.nnue")))) {
            return QStringLiteral("../Resources/Shidare/eval/shidare.nnue");
        }
#endif
    }
    return QStringLiteral("<empty>");
}

std::optional<EngineEntry> shidareIn(const QString& executableDirectory)
{
    const QString path = shidareExecutablePathIn(executableDirectory);
    if (path.isEmpty()) return std::nullopt;
    EngineEntry entry;
    entry.name = QString::fromLatin1(kShidareName);
    entry.path = path;
    entry.author = QString::fromLatin1(kShidareAuthor);
    entry.builtin = true;
    return entry;
}

std::optional<EngineEntry> shidare()
{
    return shidareIn(ExecutableDirectory::path());
}

QList<EngineEntry> entries()
{
    QList<EngineEntry> result;
    if (const std::optional<EngineEntry> entry = shidare()) result.append(*entry);
    return result;
}

bool isBuiltinName(const QString& engineName)
{
    return engineName == QLatin1String(kShidareName);
}

QString displayName(const QString& engineName)
{
    if (!isBuiltinName(engineName)) return engineName;
    const QString version = shidareVersion();
    return version.isEmpty() ? engineName : QStringLiteral("%1 %2").arg(engineName, version);
}

QString displayName(const EngineEntry& entry)
{
    return entry.builtin ? displayName(entry.name) : entry.name;
}

QList<EngineOption> defaultOptions(const QString& engineName, const QString& executablePath)
{
    if (!isBuiltinName(engineName)) return {};
    const QString resolvedExe = executablePath.isEmpty() ? shidareExecutablePath() : executablePath;
    const QString bookDir = shidareDefaultBookDir(resolvedExe);
    const QString evalFile = shidareDefaultEvalFile(resolvedExe);
    // Shidare の usi 応答（Shidare/src/usi_engine.cpp）と完全一致させる（tst_builtin_engine で自動検証）
    return {
        makeCheck("USI_Ponder", false),
        makeSpin("MultiPV", "1", "1", "32"),
        makeCheck("USI_ShowCurrLine", false),
        makeCheck("USI_ShowRefutations", false),
        makeCheck("USI_LimitStrength", false),
        makeCheck("UseStateSpaceTime", true),
        makeCheck("UseReverseFutility", true),
        makeCheck("UseNullMove", true),
        makeCheck("UseQsearchPruning", true),
        makeSpin("USI_Strength", "1", "-15", "6"),
        makeCheck("USI_AnalyseMode", false),
        makeString("EvalFile", evalFile),
        makeFilename("EvalWeights", QStringLiteral("<empty>")),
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
        makeString("BookFile", QStringLiteral("shidare_book.db")),
        makeCheck("UseLearnedTsumeOrder", false),
        makeCombo("PostSearchLevel", "MinLength",
                  {QStringLiteral("None"), QStringLiteral("MinLength")}),
        makeCheck("RootIsAndNodeIfChecked", true),
        makeSpin("NodesLimit", "0", "0", "10000000000"),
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
        // 保存した時点の既定値のままの項目は、利用者が選んだ値ではない。保存には全項目の値が入るので、そのまま
        // 重ねると、既定値が変わった版（評価関数の同梱など）でも古い既定値に固定される
        if (item.currentValue == item.defaultValue) continue;
        savedValues.insert(item.name, item.currentValue);
    }
    for (EngineOption& option : options) {
        const auto it = savedValues.constFind(option.name);
        if (it != savedValues.cend()) option.currentValue = it.value();
    }
    return options;
}

} // namespace BuiltinEngines
