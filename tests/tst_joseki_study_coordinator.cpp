/// @file tst_joseki_study_coordinator.cpp
/// @brief 定跡学習の進行（JosekiStudyCoordinator）と反撃手順の再生（JosekiRefutationReplay）のテスト

#include <QtTest>

#include "josekicoursecatalog.h"
#include "josekirefutationreplay.h"
#include "josekistudycoordinator.h"
#include "sfenutils.h"

#include <QDir>
#include <QSignalSpy>

#ifndef SOURCE_DIR
#error "SOURCE_DIR must be defined by CMake"
#endif

using Mode = JosekiStudySession::Mode;

class TestJosekiStudyCoordinator : public QObject
{
    Q_OBJECT

    JosekiCourseCatalog m_catalog;

    /// 今の局面の推奨手を指す
    static bool playPrimary(JosekiStudyCoordinator& study)
    {
        const auto node = study.session()->source()->positionNode(study.session()->currentPositionKey());
        if (!node) return false;
        for (const JosekiAcceptedMove& move : node->acceptedMoves) {
            if (move.primary) return study.submitMove(UsiMove::fromString(move.move));
        }
        return false;
    }

    /// ドリルを始め、反撃手順のある悪手を指す（見つからなければ false）
    bool playMistakeWithRefutation(JosekiStudyCoordinator& study) const
    {
        for (const JosekiCourse& course : m_catalog.courses()) {
            for (const JosekiLesson& lesson : course.lessons) {
                study.startCourse(course, lesson.id, nullptr, QStringLiteral("ja"));
                study.setMode(Mode::Drill);
                while (!study.session()->isCompleted()) {
                    if (study.session()->needsOpponentReply() && !study.session()->applyOpponentReply()) break;
                    const auto node = study.session()->source()->positionNode(study.session()->currentPositionKey());
                    if (!node) break;
                    for (const JosekiCommonMistake& mistake : node->commonMistakes) {
                        if (mistake.refutationPv.size() < 2) continue;
                        study.submitMove(UsiMove::fromString(mistake.move));
                        return study.refutation().hasLine();
                    }
                    if (!playPrimary(study)) break;
                }
            }
        }
        return false;
    }

private slots:
    void initTestCase()
    {
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QStringLiteral(SOURCE_DIR "/data/courses"));
        m_catalog.reload();
        QVERIFY(!m_catalog.courses().isEmpty());
    }

    void cleanupTestCase() { JosekiCourseCatalog::setBundledCoursesDirectoryOverride({}); }

    void refutationReplayMovesWithinLegalLine()
    {
        JosekiRefutationReplay replay;
        QVERIFY(!replay.start());
        // 3手目は合法でないので捨てる
        replay.setLine(SfenUtils::hirateSfen(),
                       {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("5i5e")},
                       JosekiRefutationReplay::Origin::Engine);
        QCOMPARE(replay.length(), 2);
        QVERIFY(!replay.isActive() && !replay.canGoForward());
        QVERIFY(replay.start());
        QCOMPARE(replay.ply(), 1);
        QCOMPARE(replay.lastMoveUsi(), QStringLiteral("7g7f"));
        QVERIFY(replay.goForward());
        QVERIFY(!replay.goForward());
        QVERIFY(replay.goBack() && replay.goBack());
        QVERIFY(!replay.goBack());
        QVERIFY(replay.lastMoveUsi().isEmpty());
        replay.setLine({}, {}, JosekiRefutationReplay::Origin::Lesson);
        QVERIFY(!replay.hasLine() && !replay.isActive());
    }

    void refutationShowsOnBoardAndReturnsToQuestion()
    {
        JosekiStudyCoordinator study;
        QVERIFY(playMistakeWithRefutation(study));
        const QString question = study.session()->currentSfen();
        QSignalSpy board(&study, &JosekiStudyCoordinator::boardChanged);

        QVERIFY(study.acceptsBoardInput());
        study.playRefutation();
        QVERIFY(!study.acceptsBoardInput());
        QVERIFY(!study.controlStates().hint);
        QVERIFY(study.controlStates().stepForwardKey);
        QVERIFY(board.last().at(0).toString() != question);
        study.stepForward();
        QCOMPARE(study.refutation().ply(), 2);

        study.leaveRefutation();
        QCOMPARE(board.last().at(0).toString(), question);
        QVERIFY(study.acceptsBoardInput());
        QVERIFY(study.refutation().hasLine()); // もう一度見られる
    }

    /// 選んであるモードのボタンをもう一度押しても、反撃手順の局面が盤に残らない
    void selectingCurrentModeRestoresQuestionBoard()
    {
        JosekiStudyCoordinator study;
        QVERIFY(playMistakeWithRefutation(study));
        const QString question = study.session()->currentSfen();
        study.playRefutation();
        QSignalSpy board(&study, &JosekiStudyCoordinator::boardChanged);
        study.setMode(Mode::Drill);
        QVERIFY(!study.refutation().isActive());
        QCOMPARE(board.last().at(0).toString(), question);
    }

    /// 相手の応手を待つ間に、選んであるモードのボタンを押しても、相手は応じる
    void selectingCurrentModeKeepsPendingReply()
    {
        const JosekiCourse* course = m_catalog.findByStorageId(QStringLiteral("ibisha_bogin"));
        QVERIFY(course);
        JosekiStudyCoordinator study;
        study.startCourse(*course, {}, nullptr, QStringLiteral("ja"));
        study.setMode(Mode::Drill);
        QTRY_VERIFY(study.acceptsBoardInput());
        QVERIFY(playPrimary(study));
        QVERIFY(study.session()->needsOpponentReply());
        study.setMode(Mode::Drill);
        QTRY_VERIFY(study.acceptsBoardInput());
    }

    void retryMissedReturnsToLesson()
    {
        const JosekiCourse* course = m_catalog.findByStorageId(QStringLiteral("castle_mino"));
        QVERIFY(course && course->lessons.size() > 1);
        JosekiStudyCoordinator study;
        study.startCourse(*course, course->lessons.first().id, nullptr, QStringLiteral("ja"));
        QCOMPARE(study.session()->mode(), Mode::Guided);
        study.goLast();
        QVERIFY(study.controlStates().startDrill && study.controlStates().nextLesson);

        study.setMode(Mode::Drill);
        study.session()->requestHint(); // 1問目は間違えた扱いになる
        while (!study.session()->isCompleted()) {
            if (study.session()->needsOpponentReply()) QVERIFY(study.session()->applyOpponentReply());
            else QVERIFY(playPrimary(study));
        }
        QCOMPARE(study.controlStates().retryMissed, 1);

        study.retryMissed();
        QVERIFY(study.review());
        QCOMPARE(study.review()->total(), 1);
        QVERIFY(study.controlStates().leaveReview);
        QVERIFY(playPrimary(study));
        QVERIFY(study.review()->isFinished());
        QVERIFY(study.controlStates().nextLesson);
        QVERIFY(!study.controlStates().nextQuestion);

        study.leaveReview();
        QVERIFY(!study.review());
        QCOMPARE(study.session()->source()->lessonId(), course->lessons.first().id);
        QVERIFY(!study.controlStates().leaveReview);

        study.goToNextLesson();
        QCOMPARE(study.lessonIndex(), 1);
        QCOMPARE(study.session()->mode(), Mode::Guided);
    }

    /// 手持ちの定跡・復習では、レッスンの一覧の操作で教材が替わらない
    void dueReviewIgnoresLessonSelection()
    {
        const JosekiCourse* course = m_catalog.findByStorageId(QStringLiteral("castle_mino"));
        QVERIFY(course);
        const auto positions = JosekiReview::CoursePositions::of(*course).all.mid(0, 2);
        JosekiStudyCoordinator study;
        study.startCourse(*course, {}, nullptr, QStringLiteral("ja"));
        study.startDueReview(JosekiReview::items(*course, positions, QStringLiteral("ja")), nullptr);
        study.selectLesson(1);
        QVERIFY(study.review());
        QVERIFY(!study.hasNextLesson());
        QVERIFY(playPrimary(study));
        QVERIFY(study.controlStates().nextQuestion);
        study.stepForward();
        QCOMPARE(study.review()->remaining(), 1);
        QVERIFY(!study.controlStates().nextQuestion);
    }
};

QTEST_MAIN(TestJosekiStudyCoordinator)

#include "tst_joseki_study_coordinator.moc"
