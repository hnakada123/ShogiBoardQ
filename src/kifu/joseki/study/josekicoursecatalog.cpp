/// @file josekicoursecatalog.cpp
/// @brief 定跡コースカタログの探索・読み込み実装

#include "josekicoursecatalog.h"

#include "apppaths.h"
#include "executabledirectory.h"
#include "josekicourseparser.h"
#include "packpathguard.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace {

QString& bundledOverride()
{
    static QString s_dir;
    return s_dir;
}

QString& customOverride()
{
    static QString s_dir;
    return s_dir;
}

int categoryOrder(JosekiCourseCategory category)
{
    switch (category) {
    case JosekiCourseCategory::Castle:    return 0;
    case JosekiCourseCategory::Ibisha:    return 1;
    case JosekiCourseCategory::Furibisha: return 2;
    case JosekiCourseCategory::Other:     return 3;
    }
    return 9;
}

} // namespace

void JosekiCourseCatalog::setBundledCoursesDirectoryOverride(const QString& dirPath)
{
    bundledOverride() = dirPath;
}

void JosekiCourseCatalog::setCustomCoursesDirectoryOverride(const QString& dirPath)
{
    customOverride() = dirPath;
}

QString JosekiCourseCatalog::resolveBundledCoursesDirectory()
{
    if (!bundledOverride().isEmpty()) {
        return PackPathGuard::isRegularDirNoSymlink(bundledOverride())
            ? QFileInfo(PackPathGuard::stripTrailingSlashes(bundledOverride())).canonicalFilePath()
            : QString();
    }

    const QString exeDir = ExecutableDirectory::path();
    if (exeDir.isEmpty()) return {};

    QStringList candidates = {
        QDir(exeDir).filePath(QStringLiteral("../Resources/courses")),
        QDir(exeDir).filePath(QStringLiteral("courses")),
        QDir(exeDir).filePath(QStringLiteral("../share/shogiboardq/courses")),
        QDir(exeDir).filePath(QStringLiteral("../../share/shogiboardq/courses")),
    };
#ifdef SHOGIBOARDQ_TESTING
    candidates.append(QDir(exeDir).filePath(QStringLiteral("../courses")));
#endif
    for (const QString& candidate : candidates) {
        if (PackPathGuard::isRegularDirNoSymlink(candidate)) {
            const QString canonical = QFileInfo(PackPathGuard::stripTrailingSlashes(candidate)).canonicalFilePath();
            if (!canonical.isEmpty()) return canonical;
        }
    }
    return {};
}

QString JosekiCourseCatalog::customCoursesDirectory()
{
    if (!customOverride().isEmpty()) return customOverride();
    const QString dataDir = AppPaths::dataDirectory();
    return dataDir.isEmpty() ? QString() : QDir(dataDir).filePath(QStringLiteral("courses"));
}

void JosekiCourseCatalog::reload()
{
    m_courses.clear();
    m_warnings.clear();
    m_resolvedBundledDir = resolveBundledCoursesDirectory();

    if (!m_resolvedBundledDir.isEmpty()) {
        scanLayer(m_resolvedBundledDir, JosekiCourseSourceKind::Bundled, true);
    }

    const QString customDir = customCoursesDirectory();
    if (!customDir.isEmpty() && PackPathGuard::isRegularDirNoSymlink(customDir)) {
        const QString canonicalCustom = QFileInfo(PackPathGuard::stripTrailingSlashes(customDir)).canonicalFilePath();
        if (!canonicalCustom.isEmpty()) {
            scanLayer(canonicalCustom, JosekiCourseSourceKind::Custom, false);
        }
    }

    std::sort(m_courses.begin(), m_courses.end(), [](const JosekiCourse& a, const JosekiCourse& b) {
        if (a.sourceKind != b.sourceKind) {
            return a.sourceKind == JosekiCourseSourceKind::Bundled;
        }
        // 利用者が足したコースは分類で分けずに並べる
        if (a.sourceKind == JosekiCourseSourceKind::Custom && a.difficulty != b.difficulty) {
            return a.difficulty < b.difficulty;
        }
        const int ca = categoryOrder(a.category);
        const int cb = categoryOrder(b.category);
        if (ca != cb) return ca < cb;
        if (a.difficulty != b.difficulty) return a.difficulty < b.difficulty;
        return a.storageId < b.storageId;
    });
}

void JosekiCourseCatalog::scanLayer(const QString& rootDir, JosekiCourseSourceKind kind,
                                    bool requireAllFourLanguages)
{
    const QDir dir(rootDir);
    const QFileInfoList entries =
        dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& info : entries) {
        const QString folderName = info.fileName();
        if (!PackPathGuard::isSafePackId(folderName)) continue;

        JosekiCourseParser::ParseOptions opts;
        opts.canonicalBaseDir = rootDir;
        opts.sourceKind = kind;
        opts.requireAllFourLanguages = requireAllFourLanguages;
        if (kind == JosekiCourseSourceKind::Bundled) {
            opts.expectedFolderId = folderName;
        }

        JosekiCourseParser::ParseResult parsed = JosekiCourseParser::parseDirectory(info.filePath(), opts);
        if (!parsed.ok()) {
            const QString firstReason = parsed.issues.isEmpty()
                ? QStringLiteral("unknown error")
                : parsed.issues.first().message;
            m_warnings.append(QStringLiteral("%1: %2").arg(folderName, firstReason));
            continue;
        }
        m_courses.append(std::move(parsed.course));
    }
}

const JosekiCourse* JosekiCourseCatalog::findByStorageId(const QString& storageId) const
{
    for (const JosekiCourse& course : m_courses) {
        if (course.storageId == storageId) return &course;
    }
    return nullptr;
}
