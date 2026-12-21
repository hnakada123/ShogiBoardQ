/// @file tst_joseki_courses.cpp
/// @brief 同梱定跡学習コース（data/courses/ およびビルド配置先）の全手順合法性・合流・到達性・4 言語翻訳の自動検証

#include <QtTest>

#include "josekicoursecatalog.h"
#include "josekicourseparser.h"

#include <QDir>
#include <QFileInfo>

#ifndef SOURCE_DIR
#error "SOURCE_DIR must be defined by CMake"
#endif

class TestJosekiCourses : public QObject
{
    Q_OBJECT

private slots:
    void allBundledCoursesPassStrictValidation()
    {
        const QString coursesRoot = QDir(QStringLiteral(SOURCE_DIR)).filePath(QStringLiteral("data/courses"));
        QVERIFY2(QFileInfo(coursesRoot).isDir(), qPrintable(coursesRoot));

        const QDir dir(coursesRoot);
        const QFileInfoList entries = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        QVERIFY2(entries.size() >= 12, "Expected all 12 official bundled courses");

        for (const QFileInfo& entry : entries) {
            JosekiCourseParser::ParseOptions opts;
            opts.requireAllFourLanguages = true;
            opts.expectedFolderId = entry.fileName();
            opts.canonicalBaseDir = QFileInfo(coursesRoot).canonicalFilePath();
            opts.sourceKind = JosekiCourseSourceKind::Bundled;

            const auto res = JosekiCourseParser::parseDirectory(entry.filePath(), opts);
            QStringList messages;
            for (const auto& issue : res.issues) {
                messages.append(QStringLiteral("[%1] %2").arg(issue.code, issue.message));
            }
            QVERIFY2(res.ok(), qPrintable(QStringLiteral("Course %1 failed:\n%2")
                                              .arg(entry.fileName(), messages.join(QLatin1Char('\n')))));
            QVERIFY(!res.course.lessons.isEmpty());
        }
    }

    void catalogDiscoversAndSortsBundledCourses()
    {
        const QString coursesRoot = QDir(QStringLiteral(SOURCE_DIR)).filePath(QStringLiteral("data/courses"));
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(coursesRoot);
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride(QString());

        JosekiCourseCatalog catalog;
        catalog.reload();
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QString());

        QVERIFY(catalog.hasBundledDirectory());
        QVERIFY2(catalog.warnings().isEmpty(), qPrintable(catalog.warnings().join(QLatin1Char('\n'))));
        for (const char* id : {"castle_mino", "castle_funa", "castle_yagura", "castle_anaguma",
                               "ibisha_bogin", "ibisha_yagura", "ibisha_kakugawari", "ibisha_aigakari",
                               "furibisha_shiken", "furibisha_nakabisha", "furibisha_hayaishida", "furibisha_mukaibisha"}) {
            QVERIFY2(catalog.findByStorageId(QString::fromLatin1(id)) != nullptr, id);
        }

        // 囲い → 居飛車 → 振り飛車 のカテゴリ順で並んでいること
        QVERIFY(catalog.courses().size() >= 12);
        QCOMPARE(catalog.courses().at(0).category, JosekiCourseCategory::Castle);
    }
};

QTEST_MAIN(TestJosekiCourses)
#include "tst_joseki_courses.moc"
