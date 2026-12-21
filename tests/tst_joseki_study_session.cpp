/// @file tst_joseki_study_session.cpp
/// @brief 定跡学習セッション（解説モード・ドリルモード・合流・誤答・ヒント・Undo・SRS 優先応手）の単体テスト

#include <QtTest>

#include "josekicourseparser.h"
#include "josekistudyprogressrepository.h"
#include "josekistudysession.h"
#include "shogiposition.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace {

bool writeJson(const QString& path, const QJsonObject& obj)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented)) >= 0;
}

/// 手順前後合流・分岐・ワナを含むテストコースを作成する
/// 本筋: 7g7f -> 3c3d -> 6g6f
/// 相手分岐: 7g7f -> 8c8d -> 6g6f -> 3c3d (別ゴール)
/// 別解合流: 6g6f -> 3c3d -> 7g7f (同じゴールへ合流!)
JosekiCourse buildRichTestCourse(const QTemporaryDir& tmp)
{
    const Position p0 = Position::hirate();
    const auto after = [](const Position& base, const char* mv) {
        Position p;
        p.assignSfen(Position::sfenAfter(base.toSfen(), QString::fromLatin1(mv)));
        return p;
    };

    const Position p_76 = after(p0, "7g7f");
    const Position p_76_34 = after(p_76, "3c3d");
    const Position p_goal = after(p_76_34, "6g6f");

    const Position p_66 = after(p0, "6g6f");
    const Position p_66_34 = after(p_66, "3c3d");
    // p_66_34 + 7g7f == p_goal!

    const Position p_76_84 = after(p_76, "8c8d");
    const Position p_76_84_66 = after(p_76_84, "6g6f");

    QJsonObject positions;
    positions[p0.positionKey()] = QJsonObject{
        {QStringLiteral("acceptedMoves"), QJsonArray{
            QJsonObject{{QStringLiteral("move"), QStringLiteral("7g7f")}, {QStringLiteral("primary"), true}, {QStringLiteral("noteKey"), QStringLiteral("n76")}},
            QJsonObject{{QStringLiteral("move"), QStringLiteral("6g6f")}, {QStringLiteral("primary"), false}, {QStringLiteral("noteKey"), QStringLiteral("n66_alt")}},
        }},
        {QStringLiteral("commonMistakes"), QJsonArray{
            QJsonObject{{QStringLiteral("move"), QStringLiteral("1g1f")}, {QStringLiteral("reasonKey"), QStringLiteral("ng16")},
                        {QStringLiteral("refutationPv"), QJsonArray{QStringLiteral("8c8d")}}},
        }},
    };
    positions[p_76.positionKey()] = QJsonObject{
        {QStringLiteral("opponentReplies"), QJsonArray{
            QJsonObject{{QStringLiteral("move"), QStringLiteral("3c3d")}, {QStringLiteral("weight"), 70}, {QStringLiteral("noteKey"), QStringLiteral("n34")}},
            QJsonObject{{QStringLiteral("move"), QStringLiteral("8c8d")}, {QStringLiteral("weight"), 30}, {QStringLiteral("noteKey"), QStringLiteral("n84")}},
        }},
    };
    positions[p_76_34.positionKey()] = QJsonObject{
        {QStringLiteral("acceptedMoves"), QJsonArray{
            QJsonObject{{QStringLiteral("move"), QStringLiteral("6g6f")}, {QStringLiteral("primary"), true}, {QStringLiteral("noteKey"), QStringLiteral("n66")}},
        }},
    };
    positions[p_66.positionKey()] = QJsonObject{
        {QStringLiteral("opponentReplies"), QJsonArray{
            QJsonObject{{QStringLiteral("move"), QStringLiteral("3c3d")}, {QStringLiteral("weight"), 100}},
        }},
    };
    positions[p_66_34.positionKey()] = QJsonObject{
        {QStringLiteral("acceptedMoves"), QJsonArray{
            QJsonObject{{QStringLiteral("move"), QStringLiteral("7g7f")}, {QStringLiteral("primary"), true}, {QStringLiteral("noteKey"), QStringLiteral("n76")}},
        }},
    };
    positions[p_76_84.positionKey()] = QJsonObject{
        {QStringLiteral("acceptedMoves"), QJsonArray{
            QJsonObject{{QStringLiteral("move"), QStringLiteral("6g6f")}, {QStringLiteral("primary"), true}, {QStringLiteral("noteKey"), QStringLiteral("n66")}},
        }},
    };

    QJsonObject lesson;
    lesson[QStringLiteral("id")] = QStringLiteral("main");
    lesson[QStringLiteral("titleKey")] = QStringLiteral("lt");
    lesson[QStringLiteral("goalKey")] = QStringLiteral("lg");
    lesson[QStringLiteral("learnerSide")] = QStringLiteral("black");
    lesson[QStringLiteral("startSfen")] = p0.toSfen();
    lesson[QStringLiteral("mainLine")] = QJsonArray{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("6g6f")};
    lesson[QStringLiteral("goalPositionKeys")] = QJsonArray{p_goal.positionKey(), p_76_84_66.positionKey()};

    QJsonObject courseObj{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("id"), QStringLiteral("rich_test")},
        {QStringLiteral("category"), QStringLiteral("furibisha")},
        {QStringLiteral("difficulty"), 1},
        {QStringLiteral("side"), QStringLiteral("black")},
        {QStringLiteral("titleKey"), QStringLiteral("ct")},
        {QStringLiteral("summaryKey"), QStringLiteral("cs")},
        {QStringLiteral("lessons"), QJsonArray{lesson}},
        {QStringLiteral("positions"), positions},
    };

    const QString packDir = QDir(tmp.path()).filePath(QStringLiteral("rich_test"));
    QDir().mkpath(QDir(packDir).filePath(QStringLiteral("i18n")));
    writeJson(QDir(packDir).filePath(QStringLiteral("course.json")), courseObj);
    writeJson(QDir(packDir).filePath(QStringLiteral("i18n/ja.json")), QJsonObject{
        {QStringLiteral("ct"), QStringLiteral("テスト定跡")},
        {QStringLiteral("cs"), QStringLiteral("概要")},
        {QStringLiteral("lt"), QStringLiteral("基本")},
        {QStringLiteral("lg"), QStringLiteral("目標")},
        {QStringLiteral("n76"), QStringLiteral("角道を開ける")},
        {QStringLiteral("n66_alt"), QStringLiteral("先に角道を止める別解")},
        {QStringLiteral("n34"), QStringLiteral("相手も角道")},
        {QStringLiteral("n84"), QStringLiteral("相手が飛車先")},
        {QStringLiteral("n66"), QStringLiteral("角道を止める")},
        {QStringLiteral("ng16"), QStringLiteral("端歩は緩手")},
    });
    const auto res = JosekiCourseParser::parseDirectory(packDir);
    Q_ASSERT(res.ok());
    return res.course;
}

} // namespace

class TestJosekiStudySession : public QObject
{
    Q_OBJECT

private slots:
    void guidedModeNavigatesDetoursAndRecordsView()
    {
        QTemporaryDir tmp;
        const JosekiCourse course = buildRichTestCourse(tmp);
        JosekiStudyProgressRepository repo(tmp.path());
        QVERIFY(repo.open());

        JosekiStudySession session;
        session.setSource(std::make_unique<CoursePackStudySource>(course, QStringLiteral("main"), QStringLiteral("ja")), &repo);
        QCOMPARE(session.mode(), JosekiStudySession::Mode::Guided);
        QCOMPARE(session.currentPly(), 0);
        QCOMPARE(session.mainLineLength(), 3);

        // 初期局面には別解(6g6f)とワナ(1g1f)の 2 件が選択肢に出る
        const auto detours = session.detourOptions();
        QCOMPARE(detours.size(), 2);
        QVERIFY(session.enterDetour(QStringLiteral("1g1f")));
        QVERIFY(session.isInDetour());
        QCOMPARE(session.currentFeedback().outcome, JosekiStudySession::MoveOutcome::CommonMistake);
        QCOMPARE(session.currentFeedback().refutationPv, QStringList{QStringLiteral("8c8d")});

        session.leaveDetour();
        QVERIFY(!session.isInDetour());
        QCOMPARE(session.currentPly(), 0);

        session.goLast();
        QCOMPARE(session.currentPly(), 3);
        QCOMPARE(repo.lessonProgress(course.storageId, QStringLiteral("main")).guidedViews, 1);
    }

    void drillModeHandlesMistakesHintsTranspositionAndUndo()
    {
        QTemporaryDir tmp;
        const JosekiCourse course = buildRichTestCourse(tmp);
        JosekiStudyProgressRepository repo(tmp.path());
        QVERIFY(repo.open());

        JosekiStudySession session;
        session.setSource(std::make_unique<CoursePackStudySource>(course, QStringLiteral("main"), QStringLiteral("ja")), &repo);
        session.setMode(JosekiStudySession::Mode::Drill);
        QVERIFY(session.acceptsLearnerMove());

        // 1. よくある悪手
        const auto ng = session.submitMove(UsiMove::fromString(QStringLiteral("1g1f")));
        QCOMPARE(ng.outcome, JosekiStudySession::MoveOutcome::CommonMistake);
        QCOMPARE(ng.refutationPv, QStringList{QStringLiteral("8c8d")});
        QCOMPARE(session.currentPly(), 0);

        // 2. 登録外の合法手
        const auto off = session.submitMove(UsiMove::fromString(QStringLiteral("9g9f")));
        QCOMPARE(off.outcome, JosekiStudySession::MoveOutcome::OffBook);
        QCOMPARE(session.currentPly(), 0);

        // 3. 2 段階ヒント
        session.requestHint();
        QCOMPARE(session.hintLevel(), 1);
        QCOMPARE(session.hintLocations().size(), 1);
        QVERIFY(session.hintArrows().isEmpty());
        session.requestHint();
        QCOMPARE(session.hintLevel(), 2);
        QCOMPARE(session.hintArrows().size(), 1);

        // 4. 別解（手順前後）からゴールへ合流
        const auto alt = session.submitMove(UsiMove::fromString(QStringLiteral("6g6f")));
        QCOMPARE(alt.outcome, JosekiStudySession::MoveOutcome::CorrectAlternative);
        QVERIFY(session.needsOpponentReply());
        QVERIFY(session.applyOpponentReply());
        QCOMPARE(session.currentPly(), 2);

        // Undo で学習者着手前（ply 0）へ戻る
        QVERIFY(session.canUndoDrill());
        QVERIFY(session.undoDrillMove());
        QCOMPARE(session.currentPly(), 0);

        // 本筋で完走
        QCOMPARE(session.submitMove(UsiMove::fromString(QStringLiteral("7g7f"))).outcome,
                 JosekiStudySession::MoveOutcome::Correct);
        QVERIFY(session.applyOpponentReply());
        QCOMPARE(session.submitMove(UsiMove::fromString(QStringLiteral("6g6f"))).outcome,
                 JosekiStudySession::MoveOutcome::Correct);
        QVERIFY(session.isCompleted());
        QCOMPARE(repo.lessonProgress(course.storageId, QStringLiteral("main")).drillClears, 1);
    }

    void drillModePrioritizesUnpracticedBranchInReviewMode()
    {
        QTemporaryDir tmp;
        const JosekiCourse course = buildRichTestCourse(tmp);
        JosekiStudyProgressRepository repo(tmp.path());
        QVERIFY(repo.open());

        // 3c3d の遷移先局面だけ既に連続正答済みにしておく
        Position p_76_34;
        p_76_34.assignSfen(Position::sfenAfter(
            Position::sfenAfter(Position::hirateSfen(), QStringLiteral("7g7f")),
            QStringLiteral("3c3d")));
        QVERIFY(repo.recordPositionAttempt(course.storageId, p_76_34.positionKey(), true));
        QVERIFY(repo.recordPositionAttempt(course.storageId, p_76_34.positionKey(), true));

        JosekiStudySession session;
        session.setSource(std::make_unique<CoursePackStudySource>(course, QStringLiteral("main"), QStringLiteral("ja")), &repo);
        session.setMode(JosekiStudySession::Mode::Drill);
        session.setReplySelectionMode(JosekiStudySession::ReplySelectionMode::ReviewPriority);

        QCOMPARE(session.submitMove(UsiMove::fromString(QStringLiteral("7g7f"))).outcome,
                 JosekiStudySession::MoveOutcome::Correct);
        QVERIFY(session.applyOpponentReply());
        // 未挑戦の 8c8d 分岐が優先して選ばれること
        QCOMPARE(session.lastMoveUsi(), QStringLiteral("8c8d"));
    }
};

QTEST_MAIN(TestJosekiStudySession)
#include "tst_joseki_study_session.moc"
