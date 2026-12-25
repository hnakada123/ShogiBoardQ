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
        QVERIFY2(entries.size() >= 21, "Expected all 21 official bundled courses");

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
                               "furibisha_shiken", "furibisha_nakabisha", "furibisha_hayaishida", "furibisha_mukaibisha",
                               "gote_nakabisha", "gote_shiken", "gote_bogin_uke", "gote_yokofudori"}) {
            QVERIFY2(catalog.findByStorageId(QString::fromLatin1(id)) != nullptr, id);
        }

        QVERIFY(catalog.courses().size() >= 21);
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

        // 2. カタログから同梱 21 + カスタム 2 = 23 コースが認識されること
        JosekiCourseCatalog catalog;
        catalog.reload();
        QCOMPARE(catalog.courses().size(), 23);
        const JosekiCourse* customCourse = catalog.findByStorageId(id1);
        QVERIFY(customCourse != nullptr);
        QCOMPARE(customCourse->sourceKind, JosekiCourseSourceKind::Custom);

        // 利用者が足したコースは同梱のコースの後に並ぶ
        QCOMPARE(catalog.courses().at(21).storageId, id1);
        QCOMPARE(catalog.courses().at(22).storageId, id2);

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
        QCOMPARE(catalog.courses().size(), 21);

        // 6. 不正なディレクトリは取り込み拒否されること
        QTemporaryDir badDir;
        QVERIFY(badDir.isValid());
        QStringList issues;
        QVERIFY(JosekiCoursePackStorage::importFromDirectory(badDir.path(), &err, &issues).isEmpty());
        QVERIFY(!issues.isEmpty());
    }

    void catalogSortsCustomCoursesByDifficultyAcrossCategories()
    {
        QTemporaryDir customRoot;
        QVERIFY(customRoot.isValid());
        const QDir courses(QStringLiteral(SOURCE_DIR "/data/courses"));
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(courses.path());
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride(customRoot.path());
        const auto cleanup = qScopeGuard([] {
            JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QString());
            JosekiCourseCatalog::setCustomCoursesDirectoryOverride(QString());
        });
        // 囲い・難易度2、居飛車・難易度1
        for (const char* id : {"castle_yagura", "ibisha_bogin"}) {
            QString error;
            QVERIFY2(!JosekiCoursePackStorage::importFromDirectory(courses.filePath(QString::fromLatin1(id)), &error).isEmpty(),
                     qPrintable(error));
        }
        JosekiCourseCatalog catalog;
        catalog.reload();
        const qsizetype count = catalog.courses().size();
        QCOMPARE(catalog.courses().at(count - 2).storageId, QStringLiteral("custom:ibisha_bogin"));
        QCOMPARE(catalog.courses().at(count - 1).storageId, QStringLiteral("custom:castle_yagura"));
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
        QCOMPARE(allJson.value(QStringLiteral("course_count")).toInt(), 21);
        QCOMPARE(allJson.value(QStringLiteral("valid_count")).toInt(), 21);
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
        // 後手番コースは判定に使わない（後手の戦型は、先手のコースを先後反転して判定する）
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
        QVERIFY(shikenRes.black.opening.has_value());
        QCOMPARE(shikenRes.black.opening->storageId, QStringLiteral("furibisha_shiken"));
        QCOMPARE(shikenRes.black.opening->title, QStringLiteral("四間飛車"));
        QVERIFY(!shikenRes.black.opening->mirrored);

        // 3. 四間飛車から美濃囲い（片美濃〜本美濃）へ組むと、戦法と囲いの両方を検出すること
        const QStringList shikenMino = replaySfens(
            SfenUtils::hirateSfen(),
            {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("6g6f"), QStringLiteral("8c8d"),
             QStringLiteral("2h6h"), QStringLiteral("7a6b"), QStringLiteral("5i4h"), QStringLiteral("5a4b"),
             QStringLiteral("4h3h"), QStringLiteral("4b3b"), QStringLiteral("3h2h"), QStringLiteral("6a5b"),
             QStringLiteral("3i3h"), QStringLiteral("5c5d"), QStringLiteral("6i5h")});
        const auto bothRes = detector.detect(shikenMino, QStringLiteral("ja"));
        QVERIFY(bothRes.black.opening.has_value());
        QCOMPARE(bothRes.black.opening->storageId, QStringLiteral("furibisha_shiken"));
        QVERIFY(bothRes.black.castle.has_value());
        QCOMPARE(bothRes.black.castle->storageId, QStringLiteral("castle_mino"));

        // 4. 四間飛車の局面を先後反転した局面（後手番の局面から始まる棋譜）も、後手の四間飛車として検出すること
        const QString flippedShikenKey = JosekiOpeningDetector::flipNormalizedPositionKey(shikenValid.last());
        QVERIFY(!flippedShikenKey.isEmpty());
        const auto mirrorRes = detector.detect({flippedShikenKey + QStringLiteral(" 7")}, QStringLiteral("en"));
        QVERIFY(mirrorRes.white.opening.has_value());
        QCOMPARE(mirrorRes.white.opening->storageId, QStringLiteral("furibisha_shiken"));
        QVERIFY(mirrorRes.white.opening->mirrored);
    }

    // 手順がコースを外れたら、外れる前に一致した局面で判定し続けないこと
    void openingDetectorDropsCourseAfterLeavingIt()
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

        const auto play = [](const QString& moves) {
            const QStringList usi = moves.split(QLatin1Char(' '));
            const QStringList sfens = replaySfens(SfenUtils::hirateSfen(), usi);
            return sfens.size() == usi.size() + 1 ? sfens : QStringList();
        };
        const QString ja = QStringLiteral("ja");

        // 1. 横歩取りの手順から 7 手目に先手が角を換えた角換わりは、外れた後に横歩取りと判定しない
        const QStringList kakugawari = play(QStringLiteral(
            "7g7f 3c3d 2g2f 8c8d 2f2e 8d8e 8h2b+ 3a2b 7i8h 9c9d 8h7g 4a4b 9g9f 4b3b 1g1f 1c1d 6i7h 2b3c"));
        QVERIFY(!kakugawari.isEmpty());
        const auto onCourse = detector.detect(kakugawari.mid(0, 7), ja);
        QVERIFY(onCourse.black.opening.has_value());
        QCOMPARE(onCourse.black.opening->storageId, QStringLiteral("ibisha_yokofudori"));
        // コースには相手が角を換える変化があるので、後手（先後反転）の側は、後手が次の手を指したところで外れる
        QVERIFY(detector.detect(kakugawari.mid(0, 8), ja).black.isEmpty());
        QVERIFY(detector.detect(kakugawari.mid(0, 9), ja).isEmpty());
        QVERIFY(detector.detect(kakugawari, ja).isEmpty());

        // 2. 後手が角を換えて外れたときも、横歩取りの形（横歩を取る）になる前なら判定しない
        const QStringList goteKakugawari = play(QStringLiteral(
            "7g7f 3c3d 2g2f 8c8d 2f2e 8d8e 6i7h 2b8h+ 7i8h 3a2b 3i3h 7a7b"));
        QVERIFY(!goteKakugawari.isEmpty());
        QVERIFY(detector.detect(goteKakugawari.mid(0, 8), ja).black.opening.has_value());
        QVERIFY(detector.detect(goteKakugawari, ja).isEmpty());

        // 3. 横歩を取った（ゴールに着いた）後は、コースにない手が続いても横歩取りのまま
        const QStringList yokofudori = play(QStringLiteral(
            "7g7f 3c3d 2g2f 8c8d 2f2e 8d8e 6i7h 4a3b 2e2d 2c2d 2h2d 8e8f 8g8f 8b8f 2d3d 9c9d 9g9f"));
        QVERIFY(!yokofudori.isEmpty());
        const auto afterGoal = detector.detect(yokofudori, ja);
        QVERIFY(afterGoal.black.opening.has_value());
        QCOMPARE(afterGoal.black.opening->storageId, QStringLiteral("ibisha_yokofudori"));
        QVERIFY(afterGoal.black.opening->isGoal);

        // 4. 飛車を振った後は先手がコースと違う手を指しても四間飛車のまま。玉を動かす前に外れた美濃囲いは出さない
        const QStringList shiken = play(QStringLiteral(
            "7g7f 3c3d 6g6f 8c8d 2h6h 7a6b 7i7h 5a4b 5i4h 4b3b 4h3h 6a5b 3h2h 5c5d"));
        QVERIFY(!shiken.isEmpty());
        const auto shikenRes = detector.detect(shiken, ja);
        QVERIFY(shikenRes.black.opening.has_value());
        QCOMPARE(shikenRes.black.opening->storageId, QStringLiteral("furibisha_shiken"));
        QVERIFY(!shikenRes.black.castle.has_value());

        // 5. 雁木囲いのコースの開始局面から飛車を振った四間飛車に、雁木囲いを出さない
        const QStringList shikenNotGangi = play(QStringLiteral("7g7f 3c3d 6g6f 8c8d 2h6h 5a4b 5i4h"));
        QVERIFY(!shikenNotGangi.isEmpty());
        const auto notGangiRes = detector.detect(shikenNotGangi, ja);
        QVERIFY(notGangiRes.black.opening.has_value());
        QCOMPARE(notGangiRes.black.opening->storageId, QStringLiteral("furibisha_shiken"));
        QVERIFY(!notGangiRes.black.castle.has_value());

        // 6. コースの分岐の局面も実際の手数で扱う（2・3 手目の「７六歩 ８四歩（６六歩）」を四間飛車と判定しない）
        QVERIFY(detector.detect(play(QStringLiteral("7g7f 8c8d")), ja).isEmpty());
        QVERIFY(detector.detect(play(QStringLiteral("7g7f 8c8d 6g6f")), ja).isEmpty());
    }

    // 後手が組んだ戦法・囲いも判定し、先手のものと分ける（平手では後手が 1 手遅れる）
    void openingDetectorRecognizesGoteOpenings()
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

        const auto play = [](const QString& moves) {
            const QStringList usi = moves.split(QLatin1Char(' '));
            const QStringList sfens = replaySfens(SfenUtils::hirateSfen(), usi);
            return sfens.size() == usi.size() + 1 ? sfens : QStringList();
        };
        const auto id = [](const std::optional<JosekiOpeningDetector::Match>& match) {
            return match ? match->storageId : QString();
        };
        const QString ja = QStringLiteral("ja");

        // 1. 後手四間飛車（四間飛車のコースの手順を後手が指す）
        const QStringList goteShiken = play(QStringLiteral("7g7f 3c3d 2g2f 4c4d 3i4h 8b4b 2f2e 5a6b 5i6h 2b3c 6h7h 6b7b"));
        QVERIFY(!goteShiken.isEmpty());
        const auto shikenRes = detector.detect(goteShiken, ja);
        QCOMPARE(id(shikenRes.white.opening), QStringLiteral("furibisha_shiken"));
        QCOMPARE(shikenRes.white.opening->side, Turn::White);
        QVERIFY(shikenRes.white.opening->mirrored);
        // 先手は４八銀・６八玉・７八玉と、舟囲いのコースの形に組んでいる
        QVERIFY(!shikenRes.black.opening.has_value());
        QCOMPARE(id(shikenRes.black.castle), QStringLiteral("castle_funa"));

        // 2. 後手四間飛車から美濃囲い
        const QStringList goteMino = play(QStringLiteral(
            "7g7f 3c3d 2g2f 4c4d 3i4h 8b4b 5i6h 5a6b 6h7h 6b7b 6i5h 7b8b 5g5f 7a7b"));
        QVERIFY(!goteMino.isEmpty());
        const auto minoRes = detector.detect(goteMino, ja);
        QCOMPARE(id(minoRes.white.opening), QStringLiteral("furibisha_shiken"));
        QCOMPARE(id(minoRes.white.castle), QStringLiteral("castle_mino"));

        // 3. 後手のゴキゲン中飛車・後手の雁木囲い
        const QStringList goteNakabisha = play(QStringLiteral("7g7f 3c3d 2g2f 5c5d 2f2e 8b5b 5i6h 5d5e 6h7h 5a6b 4i5h 6b7b"));
        QVERIFY(!goteNakabisha.isEmpty());
        QCOMPARE(id(detector.detect(goteNakabisha, ja).white.opening), QStringLiteral("furibisha_nakabisha"));
        const QStringList goteGangi = play(QStringLiteral("7g7f 3c3d 2g2f 4c4d 3i4h 3a4b 5g5f 4b4c 6g6f 6a5b 6i7h 4a3b"));
        QVERIFY(!goteGangi.isEmpty());
        QCOMPARE(id(detector.detect(goteGangi, ja).white.castle), QStringLiteral("castle_gangi"));

        // 4. 先手の囲いと、後手の戦法・囲いの両方（先手の舟囲いと、後手四間飛車・美濃囲い）
        const QStringList both = play(QStringLiteral(
            "7g7f 3c3d 2g2f 4c4d 2f2e 2b3c 5i6h 8b4b 6h7h 5a6b 3i4h 6b7b 5g5f 7b8b 4i5h 7a7b"));
        QVERIFY(!both.isEmpty());
        const auto bothRes = detector.detect(both, ja);
        QCOMPARE(id(bothRes.black.castle), QStringLiteral("castle_funa"));
        QCOMPARE(bothRes.black.castle->side, Turn::Black);
        QVERIFY(!bothRes.black.opening.has_value());
        QCOMPARE(id(bothRes.white.opening), QStringLiteral("furibisha_shiken"));
        // 後手は８二玉・７二銀まで組んでいるので、美濃囲いのコース（相手は舟囲い）の途中の局面にも一致する
        QCOMPARE(id(bothRes.white.castle), QStringLiteral("castle_mino"));

        // 5. 後手が飛車を振る前にコースを外れたら判定しない（向かい飛車の手順から四間飛車に振る）
        const QStringList goteLeaves = play(QStringLiteral("7g7f 3c3d 2g2f 4c4d 2f2e 2b3c 5i6h 8b4b"));
        QVERIFY(!goteLeaves.isEmpty());
        QCOMPARE(id(detector.detect(goteLeaves.mid(0, 8), ja).white.opening), QStringLiteral("furibisha_mukaibisha"));
        QVERIFY(!detector.detect(goteLeaves, ja).white.opening.has_value());

        // 6. 相手（先手）の手でコースを外れたら、後手の次の手を待たずに判定しない
        const QStringList senteLeaves = play(QStringLiteral("7g7f 3c3d 2g2f 4c4d 2f2e 2b3c 4i5h"));
        QVERIFY(!senteLeaves.isEmpty());
        QCOMPARE(id(detector.detect(senteLeaves.mid(0, 7), ja).white.opening), QStringLiteral("furibisha_mukaibisha"));
        QVERIFY(detector.detect(senteLeaves, ja).isEmpty());

        // 7. 相掛かりの対称な局面は、先手・後手の両方が同じコース
        const auto aigakari = detector.detect(play(QStringLiteral("2g2f 8c8d 2f2e 8d8e")), ja);
        QCOMPARE(id(aigakari.black.opening), QStringLiteral("ibisha_aigakari"));
        QCOMPARE(id(aigakari.white.opening), QStringLiteral("ibisha_aigakari"));
    }
};

QTEST_MAIN(TestJosekiCourses)
#include "tst_joseki_courses.moc"
