/// @file tst_joseki_course_parser.cpp
/// @brief 定跡コースパックパーサー（スキーマ・合法手・到達性・セキュリティ・翻訳検証）の単体テスト

#include <QtTest>

#include "josekicourseparser.h"
#include "shogiposition.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace {

bool writeJsonFile(const QString& path, const QJsonObject& obj)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented)) >= 0;
}

QJsonObject makeMinimalValidCourse(const QString& id = QStringLiteral("sample_course"))
{
    // 平手から 7g7f -> 3c3d -> 6g6f の 3 手レッスン
    const Position p0 = Position::hirate();
    Position p1 = p0;
    p1.assignSfen(Position::sfenAfter(p0.toSfen(), QStringLiteral("7g7f")));
    Position p2 = p1;
    p2.assignSfen(Position::sfenAfter(p1.toSfen(), QStringLiteral("3c3d")));
    Position p3 = p2;
    p3.assignSfen(Position::sfenAfter(p2.toSfen(), QStringLiteral("6g6f")));

    QJsonObject pos0;
    pos0[QStringLiteral("acceptedMoves")] = QJsonArray{
        QJsonObject{{QStringLiteral("move"), QStringLiteral("7g7f")},
                    {QStringLiteral("primary"), true},
                    {QStringLiteral("noteKey"), QStringLiteral("m1")}},
    };
    pos0[QStringLiteral("commonMistakes")] = QJsonArray{
        QJsonObject{{QStringLiteral("move"), QStringLiteral("1g1f")},
                    {QStringLiteral("reasonKey"), QStringLiteral("ng1")},
                    {QStringLiteral("refutationPv"), QJsonArray{QStringLiteral("8c8d")}}},
    };

    QJsonObject pos1;
    pos1[QStringLiteral("opponentReplies")] = QJsonArray{
        QJsonObject{{QStringLiteral("move"), QStringLiteral("3c3d")},
                    {QStringLiteral("weight"), 100},
                    {QStringLiteral("noteKey"), QStringLiteral("m2")}},
    };

    QJsonObject pos2;
    pos2[QStringLiteral("acceptedMoves")] = QJsonArray{
        QJsonObject{{QStringLiteral("move"), QStringLiteral("6g6f")},
                    {QStringLiteral("primary"), true},
                    {QStringLiteral("noteKey"), QStringLiteral("m3")}},
    };

    QJsonObject positions;
    positions[p0.positionKey()] = pos0;
    positions[p1.positionKey()] = pos1;
    positions[p2.positionKey()] = pos2;

    QJsonObject lesson;
    lesson[QStringLiteral("id")] = QStringLiteral("l1");
    lesson[QStringLiteral("titleKey")] = QStringLiteral("l1.title");
    lesson[QStringLiteral("goalKey")] = QStringLiteral("l1.goal");
    lesson[QStringLiteral("learnerSide")] = QStringLiteral("black");
    lesson[QStringLiteral("startSfen")] = p0.toSfen();
    lesson[QStringLiteral("mainLine")] = QJsonArray{
        QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("6g6f")};
    lesson[QStringLiteral("goalPositionKeys")] = QJsonArray{p3.positionKey()};

    QJsonObject root;
    root[QStringLiteral("schemaVersion")] = 1;
    root[QStringLiteral("id")] = id;
    root[QStringLiteral("category")] = QStringLiteral("furibisha");
    root[QStringLiteral("difficulty")] = 1;
    root[QStringLiteral("side")] = QStringLiteral("black");
    root[QStringLiteral("titleKey")] = QStringLiteral("title");
    root[QStringLiteral("summaryKey")] = QStringLiteral("summary");
    root[QStringLiteral("lessons")] = QJsonArray{lesson};
    root[QStringLiteral("positions")] = positions;
    return root;
}

QJsonObject makeMinimalI18n(const QString& suffix)
{
    return QJsonObject{
        {QStringLiteral("title"), QStringLiteral("Title ") + suffix},
        {QStringLiteral("summary"), QStringLiteral("Summary ") + suffix},
        {QStringLiteral("l1.title"), QStringLiteral("Lesson ") + suffix},
        {QStringLiteral("l1.goal"), QStringLiteral("Goal ") + suffix},
        {QStringLiteral("m1"), QStringLiteral("Note 1 ") + suffix},
        {QStringLiteral("m2"), QStringLiteral("Note 2 ") + suffix},
        {QStringLiteral("m3"), QStringLiteral("Note 3 ") + suffix},
        {QStringLiteral("ng1"), QStringLiteral("Mistake ") + suffix},
    };
}

QString createPackDir(const QTemporaryDir& tmp, const QString& folder, const QJsonObject& courseObj,
                      const QStringList& langs = {QStringLiteral("ja"), QStringLiteral("en"),
                                                  QStringLiteral("zh-CN"), QStringLiteral("zh-TW")})
{
    const QString packDir = QDir(tmp.path()).filePath(folder);
    QDir().mkpath(QDir(packDir).filePath(QStringLiteral("i18n")));
    writeJsonFile(QDir(packDir).filePath(QStringLiteral("course.json")), courseObj);
    for (const QString& lang : langs) {
        writeJsonFile(QDir(packDir).filePath(QStringLiteral("i18n/%1.json").arg(lang)), makeMinimalI18n(lang));
    }
    return packDir;
}

} // namespace

class TestJosekiCourseParser : public QObject
{
    Q_OBJECT

private slots:
    void parsesValidCourseWithAllFourLanguages()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString packDir = createPackDir(tmp, QStringLiteral("sample_course"), makeMinimalValidCourse());

        JosekiCourseParser::ParseOptions opts;
        opts.requireAllFourLanguages = true;
        opts.expectedFolderId = QStringLiteral("sample_course");
        opts.canonicalBaseDir = QFileInfo(tmp.path()).canonicalFilePath();

        const auto res = JosekiCourseParser::parseDirectory(packDir, opts);
        QVERIFY2(res.ok(), qPrintable(res.issues.isEmpty() ? QString() : res.issues.first().message));
        QCOMPARE(res.course.id, QStringLiteral("sample_course"));
        QCOMPARE(res.course.storageId, QStringLiteral("sample_course"));
        QCOMPARE(res.course.lessons.size(), 1);
        QCOMPARE(res.course.positions.size(), 3);
        QCOMPARE(res.course.translate(QStringLiteral("title"), QStringLiteral("ja")), QStringLiteral("Title ja"));
        QCOMPARE(res.course.translate(QStringLiteral("title"), QStringLiteral("en")), QStringLiteral("Title en"));
    }

    void translationFallsBackThroughEnglishAndJapanese()
    {
        const QString key = QStringLiteral("k");
        JosekiCourseText::Translations texts;
        QVERIFY(JosekiCourseText::translate(texts, key, QStringLiteral("en")).isEmpty());
        texts[QStringLiteral("zh-TW")][key] = QStringLiteral("tw");
        QCOMPARE(JosekiCourseText::translate(texts, key, QStringLiteral("ja")), QStringLiteral("tw"));
        texts[QStringLiteral("ja")][key] = QStringLiteral("ja");
        QCOMPARE(JosekiCourseText::translate(texts, key, QStringLiteral("zh-CN")), QStringLiteral("ja"));
        texts[QStringLiteral("en")][key] = QStringLiteral("en");
        QCOMPARE(JosekiCourseText::translate(texts, key, QStringLiteral("zh-CN")), QStringLiteral("en"));
        QCOMPARE(JosekiCourseText::translate(texts, key, QStringLiteral("ja")), QStringLiteral("ja"));
        QCOMPARE(JosekiCourseText::translate(texts, key, QStringLiteral("zh-TW")), QStringLiteral("tw"));
        QVERIFY(JosekiCourseText::translate(texts, {}, QStringLiteral("en")).isEmpty());
    }

    void rejectsUnsupportedSchemaVersion()
    {
        QTemporaryDir tmp;
        QJsonObject obj = makeMinimalValidCourse();
        obj[QStringLiteral("schemaVersion")] = 2;
        const QString packDir = createPackDir(tmp, QStringLiteral("sample_course"), obj);
        const auto res = JosekiCourseParser::parseDirectory(packDir);
        QVERIFY(!res.ok());
    }

    void rejectsIllegalMoveInAcceptedMoves()
    {
        QTemporaryDir tmp;
        QJsonObject obj = makeMinimalValidCourse();
        QJsonObject positions = obj.value(QStringLiteral("positions")).toObject();
        const QString k0 = Position::hirate().positionKey();
        QJsonObject p0 = positions.value(k0).toObject();
        QJsonArray accepted = p0.value(QStringLiteral("acceptedMoves")).toArray();
        accepted.append(QJsonObject{{QStringLiteral("move"), QStringLiteral("7g7a")}, {QStringLiteral("primary"), false}});
        p0[QStringLiteral("acceptedMoves")] = accepted;
        positions[k0] = p0;
        obj[QStringLiteral("positions")] = positions;

        const QString packDir = createPackDir(tmp, QStringLiteral("sample_course"), obj);
        const auto res = JosekiCourseParser::parseDirectory(packDir);
        QVERIFY(!res.ok());
        bool foundIllegal = false;
        for (const auto& issue : res.issues) {
            if (issue.code == QLatin1String("illegal_move")) foundIllegal = true;
        }
        QVERIFY(foundIllegal);
    }

    void rejectsDeadLinkBranch()
    {
        QTemporaryDir tmp;
        QJsonObject obj = makeMinimalValidCourse();
        QJsonObject positions = obj.value(QStringLiteral("positions")).toObject();
        const QString k0 = Position::hirate().positionKey();
        QJsonObject p0 = positions.value(k0).toObject();
        QJsonArray accepted = p0.value(QStringLiteral("acceptedMoves")).toArray();
        // 2g2f は合法だが遷移先局面が positions に登録されていない
        accepted.append(QJsonObject{{QStringLiteral("move"), QStringLiteral("2g2f")}, {QStringLiteral("primary"), false}});
        p0[QStringLiteral("acceptedMoves")] = accepted;
        positions[k0] = p0;
        obj[QStringLiteral("positions")] = positions;

        const QString packDir = createPackDir(tmp, QStringLiteral("sample_course"), obj);
        const auto res = JosekiCourseParser::parseDirectory(packDir);
        QVERIFY(!res.ok());
        bool foundDeadLink = false;
        for (const auto& issue : res.issues) {
            if (issue.code == QLatin1String("dead_link")) foundDeadLink = true;
        }
        QVERIFY(foundDeadLink);
    }

    /// 手順前後の印と、戦型の判定に使うかの指定を読むこと（書かなければ、手順前後でない・判定に使う）
    void readsTranspositionAndOpeningDetectionFlags()
    {
        QTemporaryDir plainDir;
        const auto plain = JosekiCourseParser::parseDirectory(
            createPackDir(plainDir, QStringLiteral("sample_course"), makeMinimalValidCourse()));
        QVERIFY(plain.ok());
        const QString startKey = Position::hirate().positionKey();
        QVERIFY(plain.course.openingDetection);
        QVERIFY(!plain.course.positions.value(startKey).transposed);
        QVERIFY(!plain.course.positions.value(startKey).acceptedMoves.first().transposition);

        QJsonObject json = makeMinimalValidCourse();
        json[QStringLiteral("openingDetection")] = false;
        QJsonObject positions = json.value(QStringLiteral("positions")).toObject();
        QJsonObject start = positions.value(startKey).toObject();
        QJsonArray accepted = start.value(QStringLiteral("acceptedMoves")).toArray();
        QJsonObject move = accepted.first().toObject();
        move[QStringLiteral("transposition")] = true;
        accepted[0] = move;
        start[QStringLiteral("acceptedMoves")] = accepted;
        start[QStringLiteral("transposed")] = true;
        positions[startKey] = start;
        json[QStringLiteral("positions")] = positions;
        QTemporaryDir flaggedDir;
        const auto flagged = JosekiCourseParser::parseDirectory(createPackDir(flaggedDir, QStringLiteral("sample_course"), json));
        QVERIFY(flagged.ok());
        QVERIFY(!flagged.course.openingDetection);
        QVERIFY(flagged.course.positions.value(startKey).transposed);
        QVERIFY(flagged.course.positions.value(startKey).acceptedMoves.first().transposition);
    }

    void rejectsMissingLanguageWhenAllFourRequired()
    {
        QTemporaryDir tmp;
        const QString packDir = createPackDir(tmp, QStringLiteral("sample_course"), makeMinimalValidCourse(),
                                              {QStringLiteral("ja"), QStringLiteral("en")});
        JosekiCourseParser::ParseOptions opts;
        opts.requireAllFourLanguages = true;
        const auto res = JosekiCourseParser::parseDirectory(packDir, opts);
        QVERIFY(!res.ok());

        // カスタムパック（requireAllFourLanguages=false）なら 2 言語でも通る
        opts.requireAllFourLanguages = false;
        opts.sourceKind = JosekiCourseSourceKind::Custom;
        const auto customRes = JosekiCourseParser::parseDirectory(packDir, opts);
        QVERIFY(customRes.ok());
        QCOMPARE(customRes.course.storageId, QStringLiteral("custom:sample_course"));
    }

    void rejectsSymlinkAndEscapingBaseDirectory()
    {
        QTemporaryDir tmp;
        const QString packDir = createPackDir(tmp, QStringLiteral("sample_course"), makeMinimalValidCourse());
#ifndef Q_OS_WIN
        const QString symlinkDir = QDir(tmp.path()).filePath(QStringLiteral("linked_course"));
        QVERIFY(QFile::link(packDir, symlinkDir));
        const auto symRes = JosekiCourseParser::parseDirectory(symlinkDir);
        QVERIFY(!symRes.ok());
#endif
        QTemporaryDir otherBase;
        JosekiCourseParser::ParseOptions opts;
        opts.canonicalBaseDir = QFileInfo(otherBase.path()).canonicalFilePath();
        const auto escRes = JosekiCourseParser::parseDirectory(packDir, opts);
        QVERIFY(!escRes.ok());
    }

    void validatesCourseIdentifierRules()
    {
        QVERIFY(JosekiCourseParser::isValidCourseIdentifier(QStringLiteral("castle_mino-1")));
        QVERIFY(!JosekiCourseParser::isValidCourseIdentifier(QStringLiteral("../escape")));
        QVERIFY(!JosekiCourseParser::isValidCourseIdentifier(QStringLiteral(".hidden")));
        QVERIFY(!JosekiCourseParser::isValidCourseIdentifier(QStringLiteral("UpperCase")));
        QVERIFY(!JosekiCourseParser::isValidCourseIdentifier(QStringLiteral("CON")));
    }
};

QTEST_MAIN(TestJosekiCourseParser)
#include "tst_joseki_course_parser.moc"
