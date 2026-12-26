/// @file tst_joseki_study_variations.cpp
/// @brief 定跡学習の変化（手順前後の正解・相手の別の応手・後手番コース）の、同梱の教材を使った試験

#include <QtTest>

#include "applicationfonts.h"
#include "boardviewerwidget.h"
#include "enginemovevalidator.h"
#include "josekicourseparser.h"
#include "josekireview.h"
#include "josekisettings.h"
#include "josekistudydialog.h"
#include "josekistudyprogressrepository.h"
#include "josekistudysession.h"
#include "josekistudysource.h"
#include "pvmovestrip.h"
#include "settingscommon.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QApplication>
#include <QDir>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QtMath>

namespace {

using Outcome = JosekiStudySession::MoveOutcome;

/// 一覧が項目の文字を描くのと同じ並べ方（QCommonStyle）をしたときの高さ。QFontMetrics::boundingRect は
/// 行間（leading）も足すので、行間のある書体（macOS の既定の書体など）では描く高さより大きくなる
int drawnTextHeight(QString text, const QFont& font, int width)
{
    text.replace(QLatin1Char('\n'), QChar::LineSeparator);
    QTextLayout layout(text, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WordWrap);
    layout.setTextOption(option);
    qreal height = 0;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(width);
        height += line.height();
    }
    layout.endLayout();
    return qCeil(height);
}

QStringList bundledCourseIds()
{
    return QDir(QStringLiteral(SOURCE_DIR "/data/courses")).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
}

JosekiCourse loadCourse(const QString& id)
{
    return JosekiCourseParser::parseDirectory(QStringLiteral(SOURCE_DIR "/data/courses/") + id).course;
}

/// 本筋の途中で最初に見つかる手順前後（そこまでの手数と手）
struct TranspositionPoint {
    int ply = -1;
    QString move;
};

TranspositionPoint firstTransposition(const JosekiCourse& course, const JosekiLesson& lesson)
{
    Position position = *Position::fromSfen(lesson.startSfen);
    for (int ply = 0; ply < lesson.mainLine.size(); ++ply) {
        const auto moves = course.positions.value(position.positionKey()).acceptedMoves;
        for (const JosekiAcceptedMove& accepted : moves) {
            if (accepted.transposition) return {ply, accepted.move};
        }
        if (!EngineMoveValidator::applyIfLegal(position, *UsiMove::parse(lesson.mainLine.at(ply)))) break;
    }
    return {};
}

/// ドリルを本筋で ply 手目まで進める
void playMainLine(JosekiStudySession& session, const JosekiLesson& lesson, int ply)
{
    while (session.currentPly() < ply) {
        if (session.acceptsLearnerMove()) session.submitMove(*UsiMove::parse(lesson.mainLine.at(session.currentPly())));
        else QVERIFY(session.applyOpponentReply());
    }
}

/// 残りを、その局面の推奨手で最後まで指す
void playToGoal(JosekiStudySession& session)
{
    for (int i = 0; i < 200 && !session.isCompleted(); ++i) {
        if (!session.acceptsLearnerMove()) {
            QVERIFY(session.applyOpponentReply());
            continue;
        }
        const auto node = session.source()->positionNode(session.currentPositionKey());
        QVERIFY(node && !node->acceptedMoves.isEmpty());
        const auto primary = std::find_if(node->acceptedMoves.cbegin(), node->acceptedMoves.cend(),
                                          [](const JosekiAcceptedMove& m) { return m.primary; });
        QVERIFY2(primary != node->acceptedMoves.cend(), qPrintable(session.currentPositionKey()));
        QCOMPARE(session.submitMove(*UsiMove::parse(primary->move)).outcome, Outcome::Correct);
    }
}

} // namespace

class TestJosekiStudyVariations : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(SettingsCommon::resetAllSettings());
        ApplicationFonts::initialize();
    }

    /// 手順前後を正解にし、コースで先に指す手を示し、残りの手を指せば完成形に着くこと
    void transpositionIsAcceptedAndRejoinsCourse()
    {
        const JosekiCourse course = loadCourse(QStringLiteral("furibisha_shiken"));
        const JosekiLesson& lesson = course.lessons.first();
        const TranspositionPoint point = firstTransposition(course, lesson);
        QVERIFY(point.ply >= 0);

        QTemporaryDir dir;
        JosekiStudyProgressRepository repo(dir.path());
        QVERIFY(repo.open());
        JosekiStudySession session;
        session.setSource(std::make_shared<CoursePackStudySource>(course, lesson.id, QStringLiteral("ja")), &repo);
        session.setMode(JosekiStudySession::Mode::Drill);
        session.setReplySelectionMode(JosekiStudySession::ReplySelectionMode::MainLineOnly);
        playMainLine(session, lesson, point.ply);

        const auto feedback = session.submitMove(*UsiMove::parse(point.move));
        QCOMPARE(feedback.outcome, Outcome::Transposition);
        QCOMPARE(feedback.usualMoveUsi, lesson.mainLine.at(point.ply));
        QVERIFY(session.applyOpponentReply());
        QVERIFY(session.currentFeedback().usualMoveUsi.isEmpty());
        QCOMPARE(session.currentFeedback().learnerUsualMoveUsi, lesson.mainLine.at(point.ply));

        playToGoal(session);
        QVERIFY(session.isCompleted());
        QVERIFY(lesson.goalPositionKeys.contains(session.currentPositionKey()));
        QCOMPARE(session.drillAccuracyPercent(), 100);
    }

    /// 手順前後の途中の局面は、習得・復習の対象にならず、解説モードの変化にも出ないこと
    void transposedPositionsAreNotReviewed()
    {
        int transposed = 0;
        const QStringList ids = bundledCourseIds();
        for (const QString& id : ids) {
            const JosekiCourse course = loadCourse(id);
            const auto positions = JosekiReview::CoursePositions::of(course);
            for (const auto& asked : positions.all) QVERIFY2(!course.positions.value(asked.key).transposed, qPrintable(id));
            for (const JosekiPositionNode& node : course.positions) transposed += node.transposed ? 1 : 0;

            const JosekiLesson& lesson = course.lessons.first();
            JosekiStudySession session;
            session.setSource(std::make_shared<CoursePackStudySource>(course, lesson.id, QStringLiteral("ja")));
            for (int ply = 0; ply <= lesson.mainLine.size(); ++ply) {
                session.seekPly(ply);
                const auto node = course.positions.value(session.currentPositionKey());
                const auto options = session.detourOptions();
                for (const auto& option : options) {
                    const bool isTransposition =
                        std::any_of(node.acceptedMoves.cbegin(), node.acceptedMoves.cend(),
                                    [&option](const JosekiAcceptedMove& m) { return m.transposition && m.move == option.usiMove; });
                    QVERIFY2(!isTransposition, qPrintable(id + QLatin1Char(' ') + option.usiMove));
                }
            }
        }
        QVERIFY(transposed > 0);
    }

    /// どのレッスンにも相手の別の応手があり、どの応手からも完成形まで指せること
    void everyLessonHasOpponentBranchesThatReachGoal()
    {
        const QStringList ids = bundledCourseIds();
        for (const QString& id : ids) {
            const JosekiCourse course = loadCourse(id);
            int branches = 0;
            for (const JosekiLesson& lesson : course.lessons) {
                JosekiStudySession session;
                session.setSource(std::make_shared<CoursePackStudySource>(course, lesson.id, QStringLiteral("ja")));
                for (int ply = 0; ply < lesson.mainLine.size(); ++ply) {
                    session.seekPly(ply);
                    if (session.currentPosition().sideToMove() == lesson.learnerSide) continue;
                    const auto options = session.detourOptions();
                    for (const auto& option : options) {
                        ++branches;
                        QVERIFY2(!option.note.isEmpty(), qPrintable(id + QLatin1Char(' ') + option.usiMove));
                        QVERIFY(session.enterDetour(option.usiMove));
                        QVERIFY(session.isInBranch());
                        QCOMPARE(session.branchPly(), ply);
                        session.goLast();
                        QVERIFY2(lesson.goalPositionKeys.contains(session.currentPositionKey()),
                                 qPrintable(id + QLatin1Char(' ') + option.usiMove));
                        session.leaveDetour();
                        QVERIFY(!session.isInBranch());
                        QCOMPARE(session.currentPly(), ply);
                    }
                }
            }
            QVERIFY2(branches > 0, qPrintable(id));
        }
    }

    /// 変化を最後まで見ても、本筋を見終えたことにはしないこと
    void watchingBranchDoesNotCountAsGuidedView()
    {
        const JosekiCourse course = loadCourse(QStringLiteral("gote_shiken"));
        const JosekiLesson& lesson = course.lessons.first();
        QTemporaryDir dir;
        JosekiStudyProgressRepository repo(dir.path());
        QVERIFY(repo.open());
        JosekiStudySession session;
        session.setSource(std::make_shared<CoursePackStudySource>(course, lesson.id, QStringLiteral("ja")), &repo);
        QSignalSpy lineChanged(&session, &JosekiStudySession::guidedLineChanged);
        session.seekPly(6);
        QVERIFY(session.enterDetour(QStringLiteral("2e2d")));
        QCOMPARE(session.guidedLine().mid(6), QStringList({QStringLiteral("2e2d"), QStringLiteral("2c2d"),
                                                          QStringLiteral("2h2d"), QStringLiteral("3c2d")}));
        session.goLast();
        QCOMPARE(repo.lessonProgress(course.storageId, lesson.id).guidedViews, 0);
        // 分かれた局面より前へ戻ると本筋に戻る
        session.seekPly(3);
        QVERIFY(!session.isInBranch());
        QCOMPARE(lineChanged.size(), 2);
        session.goLast();
        QCOMPARE(session.guidedLine(), lesson.mainLine);
        QCOMPARE(repo.lessonProgress(course.storageId, lesson.id).guidedViews, 1);
    }

    /// 後手番コースは盤を反転し、先手の初手をアプリが指してから、後手の手を受け付けること
    void goteCourseStartsWithOpponentMoveOnFlippedBoard()
    {
        QCOMPARE(JosekiSettings::josekiStudyReplyMode(), 2);
        JosekiSettings::josekiStudyReplyMode.set(0);
        const JosekiCourse course = loadCourse(QStringLiteral("gote_nakabisha"));
        QCOMPARE(course.side, JosekiCourseSide::White);
        const JosekiLesson& lesson = course.lessons.first();
        QCOMPARE(lesson.learnerSide, Turn::White);

        JosekiStudyDialog dialog;
        dialog.setCourse(course, lesson.id, nullptr, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* viewer = dialog.findChild<BoardViewerWidget*>();
        auto* session = dialog.findChild<JosekiStudySession*>();
        auto* drill = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"));
        QVERIFY(viewer && session && drill);
        QVERIFY(viewer->isFlipped());

        drill->click();
        QTRY_VERIFY(session->acceptsLearnerMove());
        QCOMPARE(session->lastMoveUsi(), QStringLiteral("7g7f"));
        QCOMPARE(session->submitMove(*UsiMove::parse(QStringLiteral("3c3d"))).outcome, Outcome::Correct);
        QTRY_COMPARE(session->currentPly(), 3);
        dialog.reject();
    }

    /// 局面を送っても、手順の帯で今の手が見えていること（長い本筋・変化の手順）
    void moveStripKeepsCurrentMoveVisible()
    {
        const JosekiCourse course = loadCourse(QStringLiteral("gote_nakabisha"));
        const JosekiLesson& lesson = course.lessons.first();
        JosekiStudyDialog dialog;
        dialog.setCourse(course, lesson.id, nullptr, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* session = dialog.findChild<JosekiStudySession*>();
        auto* area = dialog.findChild<PvMoveStripArea*>();
        QVERIFY(session && area);
        const auto currentIsVisible = [area]() {
            const QRect word = area->strip()->currentWordRect();
            const QRect shown(area->strip()->mapTo(area->viewport(), word.topLeft()), word.size());
            return !word.isEmpty() && area->viewport()->rect().contains(shown);
        };
        // 後から届く配置のやり直しに頼らず、送った直後に見えていること
        QTRY_VERIFY(currentIsVisible());
        for (int ply = 0; ply <= lesson.mainLine.size(); ++ply) {
            session->seekPly(ply);
            QVERIFY2(currentIsVisible(), qPrintable(QString::number(ply)));
        }
        QVERIFY(area->verticalScrollBar()->value() > 0);
        session->seekPly(6);
        QVERIFY(session->enterDetour(QStringLiteral("2e2d")));
        QTRY_VERIFY(currentIsVisible());
        for (int ply = 7; ply <= session->guidedLineLength(); ++ply) {
            session->seekPly(ply);
            QVERIFY2(currentIsVisible(), qPrintable(QString::number(ply)));
        }
        dialog.reject();
    }

    /// 変化・ワナの一覧の理由が、どのコース・どの局面・どの文字の大きさでも切れないこと
    void detourReasonsAreNotCutOff()
    {
        const QStringList folders =
            QDir(QStringLiteral(SOURCE_DIR "/data/courses")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        JosekiStudyDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* session = dialog.findChild<JosekiStudySession*>();
        auto* list = dialog.findChild<QListWidget*>(QStringLiteral("josekiStudyDetourList"));
        QVERIFY(session && list);

        QStringList cut;
        const auto check = [&](const JosekiCourse& course, const QString& locale) {
            for (const JosekiLesson& lesson : course.lessons) {
                dialog.setCourse(course, lesson.id, nullptr, locale);
                for (int ply = 0; ply <= session->mainLineLength(); ++ply) {
                    session->seekPly(ply);
                    if (session->detourOptions().isEmpty()) continue;
                    for (int i = 0; i < 4; ++i) QCoreApplication::processEvents();
                    int contents = 0;
                    for (int row = 0; row < list->count(); ++row) {
                        const QRect item = list->visualItemRect(list->item(row));
                        contents = qMax(contents, item.bottom() + 1);
                        const int textWidth = item.width() - list->iconSize().width() - 16;
                        const int needed = drawnTextHeight(list->item(row)->text(), list->font(), textWidth);
                        if (item.height() < needed) {
                            cut.append(QStringLiteral("%1 %2 ply %3: item %4 < %5")
                                           .arg(course.id, locale).arg(ply).arg(item.height()).arg(needed));
                        }
                    }
                    // 側面に空きがあれば全部見え、なければスクロールで読める
                    const QWidget* side = list->parentWidget()->parentWidget();
                    const bool sideIsFull = list->mapTo(side, QPoint(0, list->height())).y() >= side->height() - 12;
                    const bool scrolls = list->verticalScrollBar()->maximum() > 0;
                    const bool mayScroll = sideIsFull || list->height() >= list->maximumHeight();
                    if (list->viewport()->height() < contents && !(mayScroll && scrolls)) {
                        cut.append(QStringLiteral("%1 %2 ply %3: list %4 < %5")
                                       .arg(course.id, locale).arg(ply).arg(list->viewport()->height()).arg(contents));
                    }
                }
            }
        };
        for (const QString& folder : folders) {
            const JosekiCourse course = loadCourse(folder);
            for (const char* locale : {"ja", "en", "zh-CN", "zh-TW"}) check(course, QLatin1String(locale));
        }
        auto* increase = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyFontIncrease"));
        QVERIFY(increase);
        for (int i = 0; i < 4; ++i) increase->click();
        check(loadCourse(QStringLiteral("ibisha_ureshino")), QStringLiteral("ja"));
        QVERIFY2(cut.isEmpty(), qPrintable(QString::number(cut.size()) + QLatin1Char('\n') + cut.mid(0, 12).join(QLatin1Char('\n'))));
    }

    /// 画面に、手順前後の知らせと、変化の手順・戻るボタンが出ること
    void dialogShowsTranspositionAndBranch()
    {
        JosekiSettings::josekiStudyReplyMode.set(0);
        const JosekiCourse course = loadCourse(QStringLiteral("furibisha_shiken"));
        const JosekiLesson& lesson = course.lessons.first();
        const TranspositionPoint point = firstTransposition(course, lesson);
        QVERIFY(point.ply >= 0);

        JosekiStudyDialog dialog;
        dialog.setCourse(course, lesson.id, nullptr, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* session = dialog.findChild<JosekiStudySession*>();
        auto* note = dialog.findChild<QLabel*>(QStringLiteral("josekiStudyNoteLabel"));
        auto* detours = dialog.findChild<QListWidget*>(QStringLiteral("josekiStudyDetourList"));
        auto* leave = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyLeaveDetourBtn"));
        QVERIFY(session && note && detours && leave);

        // 変化に入ると、「次へ」で変化の先へ進め、最後まで戻るボタンが出ている
        session->seekPly(1);
        QVERIFY(detours->count() > 0);
        // 選ぶ前に理由が読める
        QVERIFY(detours->item(0)->text().contains(session->detourOptions().first().note));
        QVERIFY(!session->detourOptions().first().note.isEmpty());
        if (const QString out = qEnvironmentVariable("SHOGIBOARDQ_STUDY_SCREENSHOT_DIR"); !out.isEmpty()) {
            QTest::qWait(80);
            QVERIFY(dialog.grab().save(out + QStringLiteral("/study_detours.png")));
        }
        emit detours->itemClicked(detours->item(0));
        QVERIFY(session->isInBranch());
        dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyNextBtn"))->click();
        QCOMPARE(session->currentPly(), 3);
        QVERIFY(leave->isVisible());
        leave->click();
        QVERIFY(!session->isInBranch());
        QCOMPARE(session->currentPly(), 1);

        dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"))->click();
        playMainLine(*session, lesson, point.ply);
        session->submitMove(*UsiMove::parse(point.move));
        QVERIFY2(note->text().contains(QStringLiteral("手順前後")), qPrintable(note->text()));
        dialog.reject();
    }
};

int main(int argc, char** argv)
{
    // 直接起動しても、普段の設定・学習の記録に触れない
    QTemporaryDir data;
    for (const char* name : {"XDG_CONFIG_HOME", "SHOGIBOARDQ_CONFIG_HOME", "XDG_DATA_HOME", "SHOGIBOARDQ_DATA_HOME",
                             "XDG_CACHE_HOME", "SHOGIBOARDQ_CACHE_HOME"}) {
        qputenv(name, data.path().toUtf8());
    }
    QApplication app(argc, argv);
    TestJosekiStudyVariations test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_joseki_study_variations.moc"
