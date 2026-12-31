/// @file josekicoursepackstorage.cpp
/// @brief ユーザー追加の定跡コースパックの安全な取り込み・書き出し・削除実装

#include "josekicoursepackstorage.h"

#include "boundedfile.h"
#include "josekicoursecatalog.h"
#include "josekicourseparser.h"
#include "packpathguard.h"
#include "privatefileio.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>

namespace JosekiCoursePackStorage {

namespace {

constexpr QLatin1StringView kCustomPrefix("custom:");
namespace Limits = JosekiCourseLimits;

bool prepareTargetRoot(const QString& rootPath, const QString& labelError, QString& canonicalOut, QString* errorOut)
{
    canonicalOut.clear();
    if (rootPath.isEmpty() || rootPath.contains(QChar(u'\0')) || PrivateFileIO::isUncLikePath(rootPath)) {
        if (errorOut) *errorOut = labelError;
        return false;
    }
    const QString cleaned = PackPathGuard::stripTrailingSlashes(rootPath);
    if (cleaned.isEmpty() || QFileInfo(cleaned).isSymLink()) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "シンボリックリンクには保存できません。");
        return false;
    }
    if (!PrivateFileIO::ensureSafeDirectory(cleaned) || !PackPathGuard::prepareDirectory(cleaned, canonicalOut)) {
        if (errorOut) *errorOut = labelError;
        return false;
    }
    return true;
}

/// 検証済みパック（canonicalSourceDir）から course.json と i18n/*.json のみを destDir へ安全コピーする
bool copyValidatedCourseFiles(const QString& canonicalSourceDir, const QString& destDir, QString* errorOut)
{
    QString canonicalCourseJson;
    qint64 totalBytes = 0;
    const QString srcCourseJson = QDir(canonicalSourceDir).filePath(QStringLiteral("course.json"));
    if (!PackPathGuard::isRegularFileWithin(srcCourseJson, canonicalSourceDir, canonicalCourseJson,
                                            &totalBytes, Limits::kMaxCourseJsonBytes)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "course.json が見つからないか、サイズ上限を超えています。");
        return false;
    }
    QByteArray courseBytes;
    if (BoundedFile::read(canonicalCourseJson, Limits::kMaxCourseJsonBytes, courseBytes) != BoundedFile::Result::Ok) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "course.json を読み込めませんでした。");
        return false;
    }
    if (!PrivateFileIO::writeRegularAtomicFile(QDir(destDir).filePath(QStringLiteral("course.json")),
                                               courseBytes, errorOut)) {
        return false;
    }

    QString canonicalSrcI18n;
    const QString srcI18nPath = QDir(canonicalSourceDir).filePath(QStringLiteral("i18n"));
    if (!PackPathGuard::isRegularDirWithin(srcI18nPath, canonicalSourceDir, canonicalSrcI18n)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "i18n フォルダが見つからないか安全ではありません。");
        return false;
    }
    const QString destI18nPath = QDir(destDir).filePath(QStringLiteral("i18n"));
    if (!PrivateFileIO::ensureSafeDirectory(destI18nPath)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "i18n フォルダを作成できませんでした。");
        return false;
    }

    const QDir srcI18nDir(canonicalSrcI18n);
    const QFileInfoList entries = srcI18nDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden);
    int copiedLangs = 0;
    for (const QFileInfo& info : entries) {
        const QString fileName = info.fileName();
        if (!fileName.endsWith(QLatin1String(".json"))) continue;
        const QString lang = fileName.left(fileName.size() - 5);
        if (!PackPathGuard::isSafeRelativeName(lang)) continue;

        QString canonicalFile;
        qint64 fileSize = 0;
        if (!PackPathGuard::isRegularFileWithin(info.filePath(), canonicalSrcI18n, canonicalFile,
                                                &fileSize, Limits::kMaxI18nJsonBytes)) {
            if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "翻訳ファイルが安全でないか上限を超えています: %1").arg(fileName);
            return false;
        }
        totalBytes += fileSize;
        if (totalBytes > Limits::kMaxPackTotalBytes) {
            if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "コースパックの合計サイズが上限（4 MiB）を超えています。");
            return false;
        }
        QByteArray langBytes;
        if (BoundedFile::read(canonicalFile, Limits::kMaxI18nJsonBytes, langBytes) != BoundedFile::Result::Ok) {
            if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "翻訳ファイルを読み込めませんでした: %1").arg(fileName);
            return false;
        }
        if (!PrivateFileIO::writeRegularAtomicFile(QDir(destI18nPath).filePath(fileName), langBytes, errorOut)) {
            return false;
        }
        ++copiedLangs;
    }
    if (copiedLangs == 0) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "有効な翻訳ファイル（i18n/*.json）が見つかりませんでした。");
        return false;
    }
    return true;
}

bool removeCourseDirectorySafely(const QString& canonicalPackDir, QString* errorOut)
{
    QDir packDir(canonicalPackDir);
    const QFileInfoList topEntries =
        packDir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& entry : topEntries) {
        if (entry.isSymLink()) {
            if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "予期しないシンボリックリンクが含まれているため削除を中止しました。");
            return false;
        }
        if (entry.isDir()) {
            if (entry.fileName() != QLatin1String("i18n")) {
                if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "予期しないサブフォルダが含まれているため削除を中止しました。");
                return false;
            }
            const QDir i18nDir(entry.filePath());
            const QFileInfoList subEntries =
                i18nDir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
            for (const QFileInfo& sub : subEntries) {
                if (sub.isSymLink() || sub.isDir()) {
                    if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "i18n フォルダ内に予期しない項目が含まれているため削除を中止しました。");
                    return false;
                }
            }
        }
    }

    const QString i18nPath = packDir.filePath(QStringLiteral("i18n"));
    if (QFileInfo::exists(i18nPath)) {
        QDir i18nDir(i18nPath);
        const QFileInfoList subEntries = i18nDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden);
        for (const QFileInfo& sub : subEntries) {
            if (!QFile::remove(i18nDir.filePath(sub.fileName()))) {
                if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "ファイルの削除に失敗しました: %1").arg(sub.fileName());
                return false;
            }
        }
        if (!QDir().rmdir(i18nPath)) {
            if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "i18n フォルダの削除に失敗しました。");
            return false;
        }
    }

    const QFileInfoList remainingFiles = packDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QFileInfo& f : remainingFiles) {
        if (!QFile::remove(packDir.filePath(f.fileName()))) {
            if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "ファイルの削除に失敗しました: %1").arg(f.fileName());
            return false;
        }
    }
    if (!QDir().rmdir(canonicalPackDir)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "コースフォルダの削除に失敗しました。");
        return false;
    }
    return true;
}

} // namespace

bool isCustomStorageId(const QString& storageId)
{
    return !extractCustomPackId(storageId).isEmpty();
}

QString extractCustomPackId(const QString& storageId)
{
    if (!storageId.startsWith(kCustomPrefix)) return {};
    const QString packId = storageId.mid(kCustomPrefix.size());
    return PackPathGuard::isSafePackId(packId) ? packId : QString();
}

QString ensureCustomCoursesDirectory(QString* errorOut)
{
    const QString root = JosekiCourseCatalog::customCoursesDirectory();
    QString canonicalRoot;
    if (!prepareTargetRoot(root, QCoreApplication::translate("JosekiCoursePackStorage", "カスタムコースフォルダを準備できませんでした。"), canonicalRoot, errorOut)) {
        return {};
    }
    return canonicalRoot;
}

QString importFromDirectory(const QString& sourceDir, QString* errorOut, QStringList* issueMessagesOut)
{
    JosekiCourseParser::ParseOptions opts;
    opts.sourceKind = JosekiCourseSourceKind::Custom;
    opts.requireAllFourLanguages = false;
    const JosekiCourseParser::ParseResult parsed = JosekiCourseParser::parseDirectory(sourceDir, opts);
    if (!parsed.ok()) {
        if (issueMessagesOut) {
            for (const JosekiCourseIssue& issue : parsed.issues) {
                issueMessagesOut->append(QStringLiteral("[%1] %2").arg(issue.code, issue.message));
            }
        }
        if (errorOut) {
            *errorOut = parsed.issues.isEmpty()
                ? QCoreApplication::translate("JosekiCoursePackStorage", "コースパックの検証に失敗しました。")
                : parsed.issues.first().message;
        }
        return {};
    }

    const QString canonicalRoot = ensureCustomCoursesDirectory(errorOut);
    if (canonicalRoot.isEmpty()) return {};

    const QString baseId = PackPathGuard::sanitizePackId(parsed.course.id, QStringLiteral("custom_course"));
    const QString targetPackId = PackPathGuard::allocateUniquePackId(QDir(canonicalRoot), baseId);
    if (targetPackId.isEmpty()) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "保存先のフォルダ名を確保できませんでした。");
        return {};
    }

    const QString stagingName = QStringLiteral(".staging-course-%1")
                                    .arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
    const QString stagingDir = QDir(canonicalRoot).filePath(stagingName);
    if (!PrivateFileIO::ensureSafeDirectory(stagingDir)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "一時作業フォルダを作成できませんでした。");
        return {};
    }

    if (!copyValidatedCourseFiles(parsed.course.directoryPath, stagingDir, errorOut)) {
        (void)QDir(stagingDir).removeRecursively();
        return {};
    }

    if (!PackPathGuard::commitStagedDirectory(canonicalRoot, stagingDir, targetPackId, false)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "カスタムコースの保存に失敗しました。");
        return {};
    }
    return QStringLiteral("custom:") + targetPackId;
}

bool exportCourse(const JosekiCourse& course, const QString& destParentDir,
                  QString* exportedDirOut, QString* errorOut)
{
    if (course.directoryPath.isEmpty() || !PackPathGuard::isRegularDirNoSymlink(course.directoryPath)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "書き出し元のコースフォルダが見つかりません。");
        return false;
    }

    QString canonicalDestParent;
    if (!prepareTargetRoot(destParentDir, QCoreApplication::translate("JosekiCoursePackStorage", "書き出し先フォルダを準備できませんでした。"),
                           canonicalDestParent, errorOut)) {
        return false;
    }

    const QString baseId = PackPathGuard::sanitizePackId(course.id, QStringLiteral("joseki_course"));
    const QString targetName = PackPathGuard::allocateUniquePackId(QDir(canonicalDestParent), baseId);
    if (targetName.isEmpty()) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "書き出し先のフォルダ名を確保できませんでした。");
        return false;
    }

    const QString stagingName = QStringLiteral(".staging-export-%1")
                                    .arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
    const QString stagingDir = QDir(canonicalDestParent).filePath(stagingName);
    if (!PrivateFileIO::ensureSafeDirectory(stagingDir)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "書き出し用の一時フォルダを作成できませんでした。");
        return false;
    }

    if (!copyValidatedCourseFiles(course.directoryPath, stagingDir, errorOut)) {
        (void)QDir(stagingDir).removeRecursively();
        return false;
    }

    if (!PackPathGuard::commitStagedDirectory(canonicalDestParent, stagingDir, targetName, false)) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "コースフォルダの書き出しに失敗しました。");
        return false;
    }

    if (exportedDirOut) *exportedDirOut = QDir(canonicalDestParent).filePath(targetName);
    return true;
}

bool removeCustomCourse(const QString& storageId, QString* errorOut)
{
    const QString packId = extractCustomPackId(storageId);
    if (packId.isEmpty()) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "同梱コースは削除できません。");
        return false;
    }
    const QString customRoot = JosekiCourseCatalog::customCoursesDirectory();
    const QString resolvedPack = PackPathGuard::resolvePackDirectory(customRoot, packId);
    if (resolvedPack.isEmpty()) {
        if (errorOut) *errorOut = QCoreApplication::translate("JosekiCoursePackStorage", "削除対象のカスタムコースフォルダが見つかりません。");
        return false;
    }
    return removeCourseDirectorySafely(resolvedPack, errorOut);
}

} // namespace JosekiCoursePackStorage
