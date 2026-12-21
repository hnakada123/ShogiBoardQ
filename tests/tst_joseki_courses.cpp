/// @file tst_joseki_courses.cpp
/// @brief 同梱定跡学習コース検証・カスタムパック取り込み/書き出し/削除・CLI validate-courses・戦型自動判定のテスト

#include <QtTest>

#include "enginemovevalidator.h"
#include "josekicoursecatalog.h"
#include "josekicoursepackstorage.h"
#include "josekicourseparser.h"
#include "josekiopeningdetector.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>

#ifndef SOURCE_DIR
#error "SOURCE_DIR must be defined by CMake"
#endif

#ifndef SHOGIBOARDQ_CLI_PATH
#error "SHOGIBOARDQ_CLI_PATH must be defined by CMake"
#endif

namespace {

QStringList replaySfens(const QString& startSfen, const QStringList& usiMoves)
{
    QStringList out;
    auto posOpt = Position::fromSfen(startSfen);
    if (!posOpt) return out;
    Position pos = *posOpt;
    int ply = 1;
    out.append(pos.toSfen(pos.sideToMove(), ply));
    for (const QString& mvStr : usiMoves) {
        const auto mv = UsiMove::parse(mvStr);
        if (!mv || !EngineMoveValidator::applyIfLegal(pos, *mv)) break;
        ++ply;
        out.append(pos.toSfen(pos.sideToMove(), ply));
    }
    return out;
}

} // namespace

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
        QVERIFY2(entries.size() >= 17, "Expected all 17 official bundled courses");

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
        const auto cleanup = qScopeGuard([] {
            JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QString());
            JosekiCourseCatalog::setCustomCoursesDirectoryOverride(QString());
        });

        JosekiCourseCatalog catalog;
        catalog.reload();

        QVERIFY(catalog.hasBundledDirectory());
        QVERIFY2(catalog.warnings().isEmpty(), qPrintable(catalog.warnings().join(QLatin1Char('\n'))));
        for (const char* id : {"castle_mino", "castle_funa", "castle_yagura", "castle_anaguma",
                               "castle_elmo", "castle_gangi",
                               "ibisha_bogin", "ibisha_yagura", "ibisha_kakugawari", "ibisha_aigakari",
                               "ibisha_migishiken", "ibisha_yokofudori", "ibisha_ureshino",
                               "furibisha_shiken", "furibisha_nakabisha", "furibisha_hayaishida", "furibisha_mukaibisha"}) {
            QVERIFY2(catalog.findByStorageId(QString::fromLatin1(id)) != nullptr, id);
        }

        QVERIFY(catalog.courses().size() >= 17);
        QCOMPARE(catalog.courses().at(0).category, JosekiCourseCategory::Castle);
    }

    void customCourseImportExportAndRemove()
    {
        QTemporaryDir customRoot;
        QTemporaryDir exportRoot;
        QVERIFY(customRoot.isValid() && exportRoot.isValid());

        const QString coursesRoot = QDir(QStringLiteral(SOURCE_DIR)).filePath(QStringLiteral("data/courses"));
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(coursesRoot);
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride(customRoot.path());
        const auto cleanup = qScopeGuard([] {
            JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QString());
            JosekiCourseCatalog::setCustomCoursesDirectoryOverride(QString());
        });

        // 1. 同梱コース（castle_mino）をカスタムコースとして 2 回取り込む（重複時は自動連番）
        const QString minoDir = QDir(coursesRoot).filePath(QStringLiteral("castle_mino"));
        QString err;
        const QString id1 = JosekiCoursePackStorage::importFromDirectory(minoDir, &err);
        QVERIFY2(!id1.isEmpty(), qPrintable(err));
        QCOMPARE(id1, QStringLiteral("custom:castle_mino"));

        const QString id2 = JosekiCoursePackStorage::importFromDirectory(minoDir, &err);
        QVERIFY2(!id2.isEmpty(), qPrintable(err));
        QCOMPARE(id2, QStringLiteral("custom:castle_mino-2"));

        // 2. カタログから同梱 17 + カスタム 2 = 19 コースが認識されること
        JosekiCourseCatalog catalog;
        catalog.reload();
        QCOMPARE(catalog.courses().size(), 19);
        const JosekiCourse* customCourse = catalog.findByStorageId(id1);
        QVERIFY(customCourse != nullptr);
        QCOMPARE(customCourse->sourceKind, JosekiCourseSourceKind::Custom);

        // 3. カスタムコースおよび同梱コースを書き出し、書き出し先が strict validation を通ること
        QString exportedDir;
        QVERIFY2(JosekiCoursePackStorage::exportCourse(*customCourse, exportRoot.path(), &exportedDir, &err),
                 qPrintable(err));
        QVERIFY(QFileInfo(exportedDir).isDir());
        const auto exportedCheck = JosekiCourseParser::validateDirectoryOrCollection(exportedDir, true);
        QVERIFY(exportedCheck.valid);
        QCOMPARE(exportedCheck.courses.size(), 1);

        // 4. 同梱コースの削除は必ず拒否されること
        QVERIFY(!JosekiCoursePackStorage::removeCustomCourse(QStringLiteral("castle_mino"), &err));
        QVERIFY(!err.isEmpty());

        // 5. カスタムコースを削除するとカタログから消えること
        QVERIFY2(JosekiCoursePackStorage::removeCustomCourse(id1, &err), qPrintable(err));
        QVERIFY2(JosekiCoursePackStorage::removeCustomCourse(id2, &err), qPrintable(err));
        catalog.reload();
        QCOMPARE(catalog.courses().size(), 17);

        // 6. 不正なディレクトリは取り込み拒否されること
        QTemporaryDir badDir;
        QVERIFY(badDir.isValid());
        QStringList issues;
        QVERIFY(JosekiCoursePackStorage::importFromDirectory(badDir.path(), &err, &issues).isEmpty());
        QVERIFY(!issues.isEmpty());
    }

    void cliValidateCoursesCommand()
    {
        const QString coursesRoot = QDir(QStringLiteral(SOURCE_DIR)).filePath(QStringLiteral("data/courses"));

        const auto runCli = [](const QStringList& args) {
            QProcess proc;
            proc.start(QStringLiteral(SHOGIBOARDQ_CLI_PATH), args);
            proc.waitForFinished(15000);
            return QPair<int, QByteArray>{proc.exitCode(), proc.readAllStandardOutput()};
        };

        // 1. 同梱 12 コースの親ディレクトリを 4 言語厳密モードで検証
        const auto [allCode, allOut] = runCli({
            QStringLiteral("validate-courses"),
            QStringLiteral("--directory"), coursesRoot,
            QStringLiteral("--require-all-languages"),
        });
        QCOMPARE(allCode, 0);
        const QJsonObject allJson = QJsonDocument::fromJson(allOut).object();
        QCOMPARE(allJson.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(allJson.value(QStringLiteral("valid")).toBool(), true);
        QCOMPARE(allJson.value(QStringLiteral("course_count")).toInt(), 17);
        QCOMPARE(allJson.value(QStringLiteral("valid_count")).toInt(), 17);
        QCOMPARE(allJson.value(QStringLiteral("invalid_count")).toInt(), 0);

        // 2. 単一コースディレクトリを検証
        const QString singleDir = QDir(coursesRoot).filePath(QStringLiteral("furibisha_shiken"));
        const auto [oneCode, oneOut] = runCli({
            QStringLiteral("validate-courses"),
            QStringLiteral("--directory"), singleDir,
        });
        QCOMPARE(oneCode, 0);
        const QJsonObject oneJson = QJsonDocument::fromJson(oneOut).object();
        QCOMPARE(oneJson.value(QStringLiteral("valid")).toBool(), true);
        QCOMPARE(oneJson.value(QStringLiteral("course_count")).toInt(), 1);

        // 3. 壊れたコースは exit=0, ok=true, valid=false で issues を返すこと
        QTemporaryDir brokenDir;
        QVERIFY(brokenDir.isValid());
        QFile f(QDir(brokenDir.path()).filePath(QStringLiteral("course.json")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{broken json");
        f.close();

        const auto [badCode, badOut] = runCli({
            QStringLiteral("validate-courses"),
            QStringLiteral("--directory"), brokenDir.path(),
        });
        QCOMPARE(badCode, 0);
        const QJsonObject badJson = QJsonDocument::fromJson(badOut).object();
        QCOMPARE(badJson.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(badJson.value(QStringLiteral("valid")).toBool(), false);
        QCOMPARE(badJson.value(QStringLiteral("invalid_count")).toInt(), 1);
        const QJsonArray courses = badJson.value(QStringLiteral("courses")).toArray();
        QCOMPARE(courses.size(), 1);
        QVERIFY(!courses.at(0).toObject().value(QStringLiteral("issues")).toArray().isEmpty());
    }

    void openingDetectorRecognizesOpeningsAndCastles()
    {
        const QString coursesRoot = QDir(QStringLiteral(SOURCE_DIR)).filePath(QStringLiteral("data/courses"));
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(coursesRoot);
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride(QString());
        const auto cleanup = qScopeGuard([] {
            JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QString());
            JosekiCourseCatalog::setCustomCoursesDirectoryOverride(QString());
        });

        JosekiCourseCatalog catalog;
        catalog.reload();

        JosekiOpeningDetector detector;
        detector.buildFromCatalog(catalog);
        QCOMPARE(detector.indexedCourseCount(), 17);
        QVERIFY(detector.indexedPositionCount() > 80);

        // 1. 平手初期局面および浅い 2 手目では誤検出しないこと
        const QStringList shallow = replaySfens(SfenUtils::hirateSfen(), {QStringLiteral("7g7f"), QStringLiteral("3c3d")});
        QVERIFY(detector.detect(shallow, QStringLiteral("ja")).isEmpty());

        // 2. 四間飛車の手順を進めると「四間飛車」を検出すること
        const QStringList shiken = replaySfens(
            SfenUtils::hirateSfen(),
            {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("6g6f"),
             QStringLiteral("8c8d"), QStringLiteral("6h6h")});
        // 6h6h は無効なので 2h6h を使う
        const QStringList shikenValid = replaySfens(
            SfenUtils::hirateSfen(),
            {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("6g6f"),
             QStringLiteral("8c8d"), QStringLiteral("2h6h"), QStringLiteral("7a6b")});
        Q_UNUSED(shiken);
        const auto shikenRes = detector.detect(shikenValid, QStringLiteral("ja"));
        QVERIFY(shikenRes.opening.has_value());
        QCOMPARE(shikenRes.opening->storageId, QStringLiteral("furibisha_shiken"));
        QCOMPARE(shikenRes.opening->title, QStringLiteral("四間飛車"));
        QVERIFY(!shikenRes.opening->mirrored);

        // 3. 四間飛車から美濃囲い（片美濃〜本美濃）へ組むと、戦法と囲いの両方を検出すること
        const QStringList shikenMino = replaySfens(
            SfenUtils::hirateSfen(),
            {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("6g6f"), QStringLiteral("8c8d"),
             QStringLiteral("2h6h"), QStringLiteral("7a6b"), QStringLiteral("5i4h"), QStringLiteral("5a4b"),
             QStringLiteral("4h3h"), QStringLiteral("4b3b"), QStringLiteral("3h2h"), QStringLiteral("6a5b"),
             QStringLiteral("3i3h"), QStringLiteral("5c5d"), QStringLiteral("6i5h")});
        const auto bothRes = detector.detect(shikenMino, QStringLiteral("ja"));
        QVERIFY(bothRes.opening.has_value());
        QCOMPARE(bothRes.opening->storageId, QStringLiteral("furibisha_shiken"));
        QVERIFY(bothRes.castle.has_value());
        QCOMPARE(bothRes.castle->storageId, QStringLiteral("castle_mino"));

        // 4. 先後反転（後手が四間飛車を指した場合）でもミラー一致で検出すること
        const QString flippedShikenKey = JosekiOpeningDetector::flipNormalizedPositionKey(shikenValid.last());
        QVERIFY(!flippedShikenKey.isEmpty());
        const auto mirrorRes = detector.detect({flippedShikenKey + QStringLiteral(" 7")}, QStringLiteral("en"));
        QVERIFY(mirrorRes.opening.has_value());
        QCOMPARE(mirrorRes.opening->storageId, QStringLiteral("furibisha_shiken"));
        QVERIFY(mirrorRes.opening->mirrored);
    }
};

QTEST_MAIN(TestJosekiCourses)
#include "tst_joseki_courses.moc"
