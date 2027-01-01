/// @file tst_joseki_study_dialog.cpp
/// @brief 定跡学習ダイアログ（JosekiStudyDialog / JosekiCourseDialog）のレイアウト・盤面収容回帰テスト

#include <QtTest>

#include "appactivitystate.h"
#include "applicationfonts.h"
#include "applicationtranslations.h"
#include "appsettings.h"
#include "apptheme.h"
#include "boardsquaresize.h"
#include "boardviewerwidget.h"
#include "enginemovevalidator.h"
#include "josekibookdrillsetupdialog.h"
#include "josekibooksession.h"
#include "josekibookstudysource.h"
#include "josekicoursecatalog.h"
#include "josekicoursedialog.h"
#include "josekicoursepackcontroller.h"
#include "notificationpresenter.h"
#include "josekicoursepackstorage.h"
#include "josekicourseparser.h"
#include "josekisettings.h"
#include "josekistudydialog.h"
#include "josekistudypanels.h"
#include "josekistudyprogressrepository.h"
#include "josekistudystatuspresenter.h"
#include "josekiopeningpresenter.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunavigationstate.h"
#include "operationpolicy.h"
#include "plaintooltip.h"
#include "scaledboardpreviewwidget.h"
#include "settingscommon.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "usimove.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QLabel>
#include <QLayout>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QToolButton>

namespace {

JosekiCourse loadCourse(const QString& folderName)
{
    const QString courseDir = QStringLiteral(SOURCE_DIR "/data/courses/") + folderName;
    const auto loaded = JosekiCourseParser::parseDirectory(courseDir);
    return loaded.course;
}

JosekiCourse loadMinoCourse()
{
    return loadCourse(QStringLiteral("castle_mino"));
}

void saveSnapshotIfRequested(QWidget* widget, const QString& fileStem)
{
    const QString outDir = qEnvironmentVariable("SHOGIBOARDQ_STUDY_SCREENSHOT_DIR");
    if (outDir.isEmpty()) return;
    QDir().mkpath(outDir);
    widget->repaint();
    QCoreApplication::processEvents();
    QVERIFY(widget->grab().save(outDir + QLatin1Char('/') + fileStem + QStringLiteral(".png")));
}

} // namespace

/// コース一覧の、見出しを除いた行（コース）の数
int courseRowCount(const QListWidget* list)
{
    int count = 0;
    for (int row = 0; row < list->count(); ++row) {
        if (!list->item(row)->data(Qt::UserRole).toString().isEmpty()) ++count;
    }
    return count;
}

class TestJosekiStudyDialog : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(SettingsCommon::resetAllSettings());
        ApplicationFonts::initialize();
    }

    /// 取り込んだコースのレッスン名を、「次のレッスン」のツールチップが HTML として読まないこと
    /// （読むと <img src="file://…"> で外のファイル・サーバーを開く。監査 2026-12-26）
    void nextLessonToolTipShowsCourseTextLiterally()
    {
        JosekiStudyNextStepPanel panel;
        JosekiStudyCoordinator::ControlStates states;
        states.nextLesson = true;
        const QString title = QStringLiteral("<img src=\"file://server/share/a.png\"><b>美濃 & 矢倉</b>");
        panel.setControls(states, title);
        const auto* button = panel.findChild<QPushButton*>(QStringLiteral("josekiStudyNextLessonBtn"));
        QVERIFY(button);
        QVERIFY2(!button->toolTip().contains(QStringLiteral("<img")), qPrintable(button->toolTip()));
        QCOMPARE(shownToolTipText(button->toolTip()), title);

        panel.setControls(states, QString());
        QVERIFY(button->toolTip().isEmpty());
    }

    /// 詰みの絡む解析は、点数の差でなく、詰みの手数で比べること（以前は「評価値差: -31523 cp」と出た）
    void analysisShowsMateAsWords()
    {
        JosekiDeviationAnalyzer::Result result;
        result.beforeSfen = SfenUtils::hirateSfen();
        result.afterSfen = Position::sfenAfter(result.beforeSfen, u"7g7f");
        result.playedMoveUsi = QStringLiteral("7g7f");
        result.engineDisplayName = QStringLiteral("Shidare");
        result.beforeScore = UsiScore::cp(120);
        result.afterScore = UsiScore::mate(-3);
        result.comparableChange = -30090;
        const QString mate = JosekiStudyStatusPresenter::analysis(result);
        QVERIFY2(mate.contains(QStringLiteral("最善手 +120 → 指した手 負け・3手詰 （大きく悪化）")), qPrintable(mate));
        QVERIFY2(!mate.contains(QStringLiteral("cp")), qPrintable(mate));

        result.afterScore = UsiScore::cp(20);
        result.comparableChange = result.scoreDiffCp = -100;
        const QString cp = JosekiStudyStatusPresenter::analysis(result);
        QVERIFY2(cp.contains(QStringLiteral("評価値差: -100 cp （やや疑問）")), qPrintable(cp));
    }

    /// 解説・ドリル初期表示で目標テキストがノート欄に重複しないこと
    void initialNoteDoesNotDuplicateGoalText()
    {
        const JosekiCourse mino = loadMinoCourse();
        QVERIFY(!mino.lessons.isEmpty());

        QTemporaryDir dbDir;
        QVERIFY(dbDir.isValid());
        JosekiStudyProgressRepository repo(dbDir.filePath(QStringLiteral("study.sqlite")));
        QVERIFY(repo.open());

        JosekiStudyDialog dialog;
        dialog.setCourse(mino, QStringLiteral("mino_katamino"), &repo, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(80);

        auto* goalLabel = dialog.findChild<QLabel*>(QStringLiteral("josekiStudyGoalLabel"));
        auto* noteLabel = dialog.findChild<QLabel*>(QStringLiteral("josekiStudyNoteLabel"));
        auto* drillBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"));
        QVERIFY(goalLabel && noteLabel && drillBtn);

        const QString goalBody = mino.translate(mino.lessons.first().goalKey, QStringLiteral("ja"));
        QVERIFY(goalLabel->text().contains(goalBody));
        QVERIFY(goalLabel->isVisible());
        QVERIFY2(!noteLabel->text().contains(goalBody),
                 qPrintable(QStringLiteral("Guided note duplicated goal: %1").arg(noteLabel->text())));
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_guided_default"));

        drillBtn->click();
        QTest::qWait(80);
        QVERIFY2(!noteLabel->text().contains(goalBody),
                 qPrintable(QStringLiteral("Drill note duplicated goal: %1").arg(noteLabel->text())));
        // 目標には答えの手が書かれているので、ドリルでは出さない
        QVERIFY(!goalLabel->isVisible());
        dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyGuidedBtn"))->click();
        QVERIFY(goalLabel->isVisible());
        drillBtn->click();
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_drill_default"));

        dialog.reject();
    }

    /// 盤全体がスクロール領域に収まり、旧設定（小さい studyDialogSize・54px マス）が残っていても見切れないこと
    void boardFitsWithoutClippingEvenWithLegacySmallSizeSetting()
    {
        const JosekiCourse mino = loadMinoCourse();
        QVERIFY(!mino.lessons.isEmpty());

        // 旧バージョンが書き込んだ小さいウィンドウサイズと大きめマスサイズを再現
        QSettings& settings = SettingsCommon::openSettings();
        settings.setValue(QStringLiteral("JosekiStudy/studyDialogSize"), QSize(980, 720));
        settings.sync();

        const QSize screenAvail = QApplication::primaryScreen()->availableGeometry().size();
        const bool spaciousScreen = (screenAvail.width() >= 1280 && screenAvail.height() >= 820);
        const int testSquareSize = spaciousScreen ? 54 : BoardSquareSize::kMin;
        JosekiSettings::josekiStudyBoardSquareSize.set(testSquareSize);

        QTemporaryDir dbDir;
        QVERIFY(dbDir.isValid());
        JosekiStudyProgressRepository repo(dbDir.filePath(QStringLiteral("study.sqlite")));
        QVERIFY(repo.open());

        JosekiStudyDialog dialog;
        dialog.setCourse(mino, QStringLiteral("mino_katamino"), &repo, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        auto* scroll = dialog.findChild<QScrollArea*>(QStringLiteral("boardScrollArea"));
        auto* view = dialog.findChild<ShogiView*>(QStringLiteral("josekiStudyBoardView"));
        auto* drillBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"));
        QVERIFY(scroll && view && drillBtn);

        // fitToBoardLater() と DialogFontScale の非同期レイアウト完了を待つ
        QTRY_VERIFY_WITH_TIMEOUT(scroll->maximumViewportSize().width() >= view->sizeHint().width(), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(scroll->maximumViewportSize().height() >= view->sizeHint().height(), 1500);
        QTRY_VERIFY(!scroll->horizontalScrollBar()->isVisible());
        QTRY_VERIFY(!scroll->verticalScrollBar()->isVisible());
        QCOMPARE(view->size(), view->sizeHint());

        drillBtn->click();
        QTest::qWait(80);
        QTRY_VERIFY(!scroll->horizontalScrollBar()->isVisible());
        QTRY_VERIFY(!scroll->verticalScrollBar()->isVisible());
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_drill_54_legacy_size"));

        // 閉じて手動で小さくリサイズされた後に再利用されても、再表示時に盤全体が収まること
        dialog.reject();
        dialog.resize(640, 480);
        dialog.setCourse(mino, QStringLiteral("mino_honmino"), &repo, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTRY_VERIFY_WITH_TIMEOUT(scroll->maximumViewportSize().width() >= view->sizeHint().width(), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(scroll->maximumViewportSize().height() >= view->sizeHint().height(), 1500);
        QTRY_VERIFY(!scroll->horizontalScrollBar()->isVisible());
        QTRY_VERIFY(!scroll->verticalScrollBar()->isVisible());

        dialog.reject();
    }

    /// ズーム（縮小・拡大）に追従してウィンドウが広がり、盤がスクロール領域で見切れないこと
    void boardZoomResizesWindowWithoutClipping()
    {
        const JosekiCourse mino = loadMinoCourse();
        QVERIFY(!mino.lessons.isEmpty());

        QTemporaryDir dbDir;
        QVERIFY(dbDir.isValid());
        JosekiStudyProgressRepository repo(dbDir.filePath(QStringLiteral("study.sqlite")));
        QVERIFY(repo.open());

        JosekiStudyDialog dialog;
        dialog.setCourse(mino, QStringLiteral("mino_katamino"), &repo, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(60);

        auto* scroll = dialog.findChild<QScrollArea*>(QStringLiteral("boardScrollArea"));
        auto* view = dialog.findChild<ShogiView*>(QStringLiteral("josekiStudyBoardView"));
        QVERIFY(scroll && view);

        QAbstractButton* reduce = nullptr;
        QAbstractButton* enlarge = nullptr;
        for (auto* button : dialog.findChildren<QAbstractButton*>()) {
            if (button->toolTip() == QStringLiteral("将棋盤を縮小する")) reduce = button;
            if (button->toolTip() == QStringLiteral("将棋盤を拡大する")) enlarge = button;
        }
        QVERIFY(reduce && enlarge);

        // 最小サイズまで縮めてから拡大しても画面内に収まる範囲でウィンドウが追従し、スクロールバーが出ないこと
        for (int i = 0; i < 40; ++i) reduce->click();
        QTest::qWait(60);
        const QSize reduced = dialog.size();
        for (int i = 0; i < 6; ++i) enlarge->click();
        QTRY_COMPARE(view->size(), view->sizeHint());
        QVERIFY(dialog.width() > reduced.width());
        QTRY_VERIFY(!scroll->horizontalScrollBar()->isVisible());
        QTRY_VERIFY(!scroll->verticalScrollBar()->isVisible());
        dialog.reject();
    }

    /// 解説モードで手を進めたり変化へ入ってもナビボタンの位置が動かず、モード切替ボタンに十分な左右余白があること
    void guidedNavigationButtonsStayStationaryAndModeButtonsHavePadding()
    {
        const JosekiCourse shiken = loadCourse(QStringLiteral("furibisha_shiken"));
        QVERIFY(!shiken.lessons.isEmpty());

        QTemporaryDir dbDir;
        QVERIFY(dbDir.isValid());
        JosekiStudyProgressRepository repo(dbDir.filePath(QStringLiteral("study.sqlite")));
        QVERIFY(repo.open());

        JosekiStudyDialog dialog;
        dialog.setCourse(shiken, QStringLiteral("shiken_basic"), &repo, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(80);

        auto* guidedBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyGuidedBtn"));
        auto* drillBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"));
        auto* firstBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyFirstBtn"));
        auto* prevBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyPrevBtn"));
        auto* nextBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyNextBtn"));
        auto* lastBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyLastBtn"));
        auto* detourList = dialog.findChild<QListWidget*>(QStringLiteral("josekiStudyDetourList"));
        auto* leaveDetourBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyLeaveDetourBtn"));
        QVERIFY(guidedBtn && drillBtn && firstBtn && prevBtn && nextBtn && lastBtn && detourList && leaveDetourBtn);

        // 「解説モード」「ドリルモード」ボタンに左右パディングが確保されていること
        for (QPushButton* modeBtn : {guidedBtn, drillBtn}) {
            const int textW = modeBtn->fontMetrics().horizontalAdvance(modeBtn->text());
            QVERIFY2(modeBtn->width() >= textW + 16,
                     qPrintable(QStringLiteral("Mode button %1 too tight: width=%2 textW=%3")
                                    .arg(modeBtn->text()).arg(modeBtn->width()).arg(textW)));
        }

        const QPoint baseFirst = firstBtn->mapTo(&dialog, QPoint());
        const QPoint basePrev = prevBtn->mapTo(&dialog, QPoint());
        const QPoint baseNext = nextBtn->mapTo(&dialog, QPoint());
        const QPoint baseLast = lastBtn->mapTo(&dialog, QPoint());
        saveSnapshotIfRequested(&dialog, QStringLiteral("shiken_ply0"));

        // 変化欄が出現する 1 手目以降も含め、最後まで「次へ」を押してもボタン位置が 1px も動かないこと
        for (int step = 1; step <= 13; ++step) {
            nextBtn->click();
            QTest::qWait(20);
            QCOMPARE(firstBtn->mapTo(&dialog, QPoint()), baseFirst);
            QCOMPARE(prevBtn->mapTo(&dialog, QPoint()), basePrev);
            QCOMPARE(nextBtn->mapTo(&dialog, QPoint()), baseNext);
            QCOMPARE(lastBtn->mapTo(&dialog, QPoint()), baseLast);
            if (step == 1) {
                QVERIFY(detourList->isVisible() && detourList->count() > 0);
                saveSnapshotIfRequested(&dialog, QStringLiteral("shiken_ply1_detour"));
            }
        }

        // 1 手目に戻って変化へ入り、本筋へ戻ってもナビボタン位置が不変であること
        firstBtn->click();
        nextBtn->click();
        QTest::qWait(20);
        QVERIFY(detourList->count() > 0);
        emit detourList->itemClicked(detourList->item(0));
        QTest::qWait(20);
        QCOMPARE(nextBtn->mapTo(&dialog, QPoint()), baseNext);
        QVERIFY(leaveDetourBtn->isVisible());
        leaveDetourBtn->click();
        QTest::qWait(20);
        QCOMPARE(nextBtn->mapTo(&dialog, QPoint()), baseNext);

        dialog.reject();
    }

    /// 矢印キーで手順を送れて（レッスンは替わらない）、終わると次のレッスンへ進め、開き直すと解説モードに戻ること
    void keysStepMovesAndNextLessonStartsGuided()
    {
        const JosekiCourse mino = loadMinoCourse();
        JosekiStudyDialog dialog;
        dialog.setCourse(mino, QStringLiteral("hon_mino"), nullptr, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowActive(&dialog));

        auto* lessonCombo = dialog.findChild<QComboBox*>(QStringLiteral("josekiStudyLessonCombo"));
        auto* guidedBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyGuidedBtn"));
        auto* drillBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"));
        auto* prevBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyPrevBtn"));
        auto* nextBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyNextBtn"));
        auto* nextLessonBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyNextLessonBtn"));
        auto* banner = dialog.findChild<QFrame*>(QStringLiteral("josekiStudyBanner"));
        QVERIFY(banner);
        const QLabel* status = banner->findChild<QLabel*>();
        QVERIFY(lessonCombo && guidedBtn && drillBtn && prevBtn && nextBtn && nextLessonBtn && status);
        QCOMPARE(lessonCombo->currentIndex(), 0);
        QCOMPARE(dialog.focusWidget(), nextBtn);

        QTest::keyClick(dialog.focusWidget(), Qt::Key_Down);
        QCOMPARE(lessonCombo->currentIndex(), 0);
        nextBtn->setFocus();
        QTest::keyClick(dialog.focusWidget(), Qt::Key_Right);
        QTest::keyClick(dialog.focusWidget(), Qt::Key_Right);
        QVERIFY2(status->text().contains(QStringLiteral(": 2 /")), qPrintable(status->text()));
        lessonCombo->setFocus();
        QTest::keyClick(lessonCombo, Qt::Key_Left);
        QVERIFY2(status->text().contains(QStringLiteral(": 1 /")), qPrintable(status->text()));
        QVERIFY(!nextLessonBtn->isVisible());
        QTest::keyClick(lessonCombo, Qt::Key_End);
        QCOMPARE(lessonCombo->currentIndex(), 0);
        QVERIFY(!nextBtn->isEnabled());
        QVERIFY(nextLessonBtn->isVisible());
        // 主ボタンは同じレッスンの練習で、次のレッスンはその下
        auto* startDrillBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyStartDrillBtn"));
        QVERIFY(startDrillBtn && startDrillBtn->isVisible());
        QVERIFY(startDrillBtn->y() < nextLessonBtn->y());
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_guided_end"));
        startDrillBtn->click();
        QVERIFY(drillBtn->isChecked());
        QVERIFY(!startDrillBtn->isVisible() && !nextLessonBtn->isVisible());
        guidedBtn->click();
        QVERIFY(!startDrillBtn->isVisible());

        // 「次へ」で最後まで進むと、フォーカスは練習のボタンへ移る
        nextBtn->setFocus();
        for (int i = 0; i < 40 && nextBtn->isEnabled(); ++i) nextBtn->click();
        QVERIFY(!nextBtn->isEnabled());
        QCOMPARE(dialog.focusWidget(), startDrillBtn);
        QTest::keyClick(lessonCombo, Qt::Key_Home);
        QVERIFY(!prevBtn->isEnabled());

        // 終えたレッスンから次のレッスンへ。最後のレッスンでは出さない
        QTest::keyClick(lessonCombo, Qt::Key_End);
        nextLessonBtn->click();
        QCOMPARE(lessonCombo->currentIndex(), 1);
        QVERIFY2(status->text().contains(QStringLiteral(": 0 /")), qPrintable(status->text()));
        QVERIFY(!nextLessonBtn->isVisible());
        QTest::keyClick(dialog.focusWidget(), Qt::Key_End);
        QVERIFY(!nextBtn->isEnabled());
        QCOMPARE(nextLessonBtn->isVisible(), lessonCombo->count() > 2);

        // ドリルのまま閉じて開き直しても解説から始まる
        drillBtn->click();
        QVERIFY(drillBtn->isChecked());
        dialog.reject();
        dialog.setCourse(mino, QStringLiteral("hon_mino"), nullptr, QStringLiteral("ja"));
        QVERIFY(guidedBtn->isChecked());
        QVERIFY(!drillBtn->isChecked());
    }

    /// ドリルの後に間違えた手だけを解き直し、レッスンに戻れること
    void retryMissedMovesAndReturnToLesson()
    {
        const JosekiCourse shiken = loadCourse(QStringLiteral("furibisha_shiken"));
        const JosekiLesson& lesson = shiken.lessons.first();
        QTemporaryDir dbDir;
        JosekiStudyProgressRepository repo(dbDir.path());
        QVERIFY(repo.open());

        JosekiStudyDialog dialog;
        dialog.setCourse(shiken, lesson.id, &repo, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* session = dialog.findChild<JosekiStudySession*>();
        const auto button = [&dialog](const char* name) {
            return dialog.findChild<QPushButton*>(QLatin1String(name));
        };
        auto* goal = dialog.findChild<QLabel*>(QStringLiteral("josekiStudyGoalLabel"));
        QVERIFY(session && goal);

        button("josekiStudyDrillBtn")->click();
        for (int i = 0; i < 2; ++i) session->requestHint();
        for (int ply = 0; ply < lesson.mainLine.size() && !session->isCompleted(); ++ply) {
            if (session->acceptsLearnerMove()) session->submitMove(*UsiMove::parse(lesson.mainLine.at(ply)));
            else QVERIFY(session->applyOpponentReply());
        }
        QVERIFY(session->isCompleted());
        QVERIFY(button("josekiStudyRetryMissedBtn")->isVisible());
        QVERIFY(button("josekiStudyNextLessonBtn")->isVisible());
        QTest::qWait(80);
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_drill_missed"));
        // 正誤の帯の分だけの高さで、行の間が空かない
        auto* strip = dialog.findChild<QWidget*>(QStringLiteral("josekiStudyDrillStrip"));
        QCOMPARE(strip->height(), strip->heightForWidth(strip->width()));
        QCOMPARE(strip->parentWidget()->height(), strip->parentWidget()->layout()->heightForWidth(strip->parentWidget()->width()));

        button("josekiStudyRetryMissedBtn")->click();
        QVERIFY(session->acceptsLearnerMove());
        QVERIFY(!goal->text().contains(shiken.translate(lesson.goalKey, QStringLiteral("ja"))));
        QVERIFY(!button("josekiStudyDrillBtn")->isVisible());
        QVERIFY(button("josekiStudyLeaveReviewBtn")->isVisible());
        session->submitMove(*UsiMove::parse(lesson.mainLine.first()));
        QVERIFY(session->isCompleted());
        QVERIFY(!button("josekiStudyNextQuestionBtn")->isVisible());
        QVERIFY(!button("josekiStudyRetryMissedBtn")->isVisible());
        QVERIFY(button("josekiStudyNextLessonBtn")->isVisible());

        button("josekiStudyLeaveReviewBtn")->click();
        QVERIFY(button("josekiStudyDrillBtn")->isVisible());
        QVERIFY(!button("josekiStudyLeaveReviewBtn")->isVisible());
        QVERIFY(goal->text().contains(shiken.translate(lesson.goalKey, QStringLiteral("ja"))));
        QCOMPARE(session->currentPly(), 0);
        QCOMPARE(repo.lessonProgress(shiken.storageId, lesson.id).drillClears, 1);
    }

    /// 悪手・定跡外の手は、手の名前と戻してあることを出し、おすすめの手は押すまで出さないこと
    void wrongMovesAreNamedAndBestMoveIsHiddenUntilAsked()
    {
        JosekiSettings::josekiStudyReplyMode.set(0); // 相手の応手を本筋に決める（既定は乱数で変わりうる）
        const JosekiCourse funa = loadCourse(QStringLiteral("castle_funa"));
        JosekiStudyDialog dialog;
        dialog.setDeviationEngineOverrideForTesting(QStringLiteral(SHIDARE_EXECUTABLE), 300);
        dialog.setCourse(funa, funa.lessons.first().id, nullptr, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* session = dialog.findChild<JosekiStudySession*>();
        auto* view = dialog.findChild<ShogiView*>(QStringLiteral("josekiStudyBoardView"));
        auto* banner = dialog.findChild<QFrame*>(QStringLiteral("josekiStudyBanner"));
        auto* note = dialog.findChild<QLabel*>(QStringLiteral("josekiStudyNoteLabel"));
        auto* reveal = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyRevealBestBtn"));
        auto* analyze = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyAnalyzeBtn"));
        QVERIFY(session && view && banner && note && reveal && analyze);
        const QLabel* status = banner->findChild<QLabel*>();
        dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"))->click();

        // 悪手の登録がある局面まで正解を指し進める
        auto node = session->source()->positionNode(session->currentPositionKey());
        while (node && (!session->acceptsLearnerMove() || node->commonMistakes.isEmpty())) {
            if (session->acceptsLearnerMove()) session->submitMove(*UsiMove::parse(node->acceptedMoves.first().move));
            else QVERIFY(session->applyOpponentReply());
            QVERIFY(!session->isCompleted());
            node = session->source()->positionNode(session->currentPositionKey());
        }
        QVERIFY(node.has_value());
        // 相手が応じた後は、正解の知らせではなく自分の番であることを出す
        QVERIFY2(status->text().contains(QStringLiteral("あなたの番です")), qPrintable(status->text()));
        auto* strip = dialog.findChild<QWidget*>(QStringLiteral("josekiStudyDrillStrip"));
        QVERIFY(strip && strip->isVisible());
        QVERIFY2(strip->toolTip().contains(QStringLiteral("一度で正解: 2 手")), qPrintable(strip->toolTip()));
        const QString before = session->currentSfen();
        session->submitMove(*UsiMove::parse(node->commonMistakes.first().move));
        QVERIFY2(status->text().contains(QStringLiteral("悪手です")) && status->text().contains(QStringLiteral("戻してあります")),
                 qPrintable(status->text()));
        QCOMPARE(session->currentSfen(), before);
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_drill_mistake"));

        // 盤で定跡にない手（▲９六歩）を指し、Shidare で調べる
        emit view->clicked(BoardLocation::board(9, 7));
        emit view->clicked(BoardLocation::board(9, 6));
        QVERIFY2(status->text().contains(QStringLiteral("９六歩")) && status->text().contains(QStringLiteral("戻してあります")),
                 qPrintable(status->text()));
        QCOMPARE(session->currentSfen(), before);
        QTRY_VERIFY(analyze->isEnabled());
        analyze->click();
        QTRY_VERIFY_WITH_TIMEOUT(reveal->isVisible(), 20000);
        QVERIFY2(!note->text().contains(QStringLiteral("おすすめの手")), qPrintable(note->text()));
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_drill_analyzed"));
        reveal->click();
        QVERIFY(note->text().contains(QStringLiteral("おすすめの手")));
        QVERIFY(!reveal->isVisible());

        // 正解を指したら、調べた結果の案内は残らない
        session->submitMove(*UsiMove::parse(node->acceptedMoves.first().move));
        QVERIFY(!reveal->isVisible());
    }

    /// 今日の復習: 期限の来た局面がボタンに数えられ、間違えた問題が最後にもう一度出ること
    void dailyReviewRepeatsMissedQuestions()
    {
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QStringLiteral(SOURCE_DIR "/data/courses"));
        const auto resetOverride = qScopeGuard([] { JosekiCourseCatalog::setBundledCoursesDirectoryOverride({}); });
        const JosekiCourse mino = loadMinoCourse();
        const auto positions = JosekiReview::CoursePositions::of(mino);
        QVERIFY(positions.all.size() >= 2);
        JosekiStudyProgressRepository repo;
        QVERIFY(repo.open());
        QVERIFY(repo.resetAllProgress());
        const auto cleanup = qScopeGuard([&repo] { repo.resetAllProgress(); });

        {
            JosekiCourseDialog courses;
            QVERIFY(!courses.findChild<QPushButton*>(QStringLiteral("josekiCourseReviewBtn"))->isEnabled());
            saveSnapshotIfRequested(&courses, QStringLiteral("course_dialog_no_review"));
        }
        for (int i = 0; i < 2; ++i) QVERIFY(repo.recordPositionAttempt(mino.storageId, positions.all.at(i).key, false));
        JosekiCourseDialog courses;
        auto* reviewBtn = courses.findChild<QPushButton*>(QStringLiteral("josekiCourseReviewBtn"));
        QVERIFY(reviewBtn->isEnabled());
        QVERIFY2(reviewBtn->text().contains(QLatin1Char('2')), qPrintable(reviewBtn->text()));
        QVERIFY(courses.selectCourseByStorageId(mino.storageId));
        courses.show();
        QVERIFY(QTest::qWaitForWindowExposed(&courses));
        saveSnapshotIfRequested(&courses, QStringLiteral("course_dialog_review"));

        JosekiStudyDialog dialog;
        dialog.setReview(JosekiReview::items(mino, positions.all.mid(0, 2), QStringLiteral("ja")), &repo);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowActive(&dialog));
        auto* session = dialog.findChild<JosekiStudySession*>();
        auto* next = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyNextQuestionBtn"));
        QVERIFY(session && next);
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_review_question"));
        const auto answer = [&]() {
            const auto node = mino.positions.value(session->currentPositionKey());
            session->submitMove(*UsiMove::parse(node.acceptedMoves.first().move));
        };
        const QString firstKey = session->currentPositionKey();
        session->requestHint();
        answer();
        QVERIFY(next->isVisible());
        QCOMPARE(dialog.focusWidget(), next);
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_review_answered"));
        QTest::keyClick(&dialog, Qt::Key_Right);
        QCOMPARE(session->currentPositionKey(), positions.all.at(1).key);
        QVERIFY(!next->isVisible());
        answer();
        next->click();
        QCOMPARE(session->currentPositionKey(), firstKey);
        answer();
        QVERIFY(session->isCompleted());
        QVERIFY(!next->isVisible());
        saveSnapshotIfRequested(&dialog, QStringLiteral("study_review_finished"));
        QVERIFY(!repo.isDue(repo.positionMastery(mino.storageId, firstKey)));

        // 復習の後に同じ画面でレッスンを開くと、元の操作に戻る
        dialog.setCourse(mino, mino.lessons.first().id, &repo, QStringLiteral("ja"));
        QVERIFY(dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"))->isVisible());
        QVERIFY(dialog.findChild<QComboBox*>(QStringLiteral("josekiStudyLessonCombo"))->isEnabled());
    }

    /// 状態の帯（QFrame）が、案内・悪手の色で塗られること
    void statusBannerIsPainted()
    {
        QFrame frame;
        frame.resize(80, 40);
        AppTheme::setRole(&frame, AppTheme::Role::InfoBanner);
        const QColor info = frame.grab().toImage().pixelColor(40, 20);
        AppTheme::setRole(&frame, AppTheme::Role::ErrorBanner);
        const QColor error = frame.grab().toImage().pixelColor(40, 20);
        AppTheme::setRole(&frame, AppTheme::Role::WarningBanner);
        const QColor warning = frame.grab().toImage().pixelColor(40, 20);
        QFrame plainFrame;
        plainFrame.resize(80, 40);
        const QColor plain = plainFrame.grab().toImage().pixelColor(40, 20);
        QVERIFY(info != plain && error != plain && warning != plain);
        QVERIFY(info != error && error != warning && info != warning);
    }

    /// 解説矢印に候補手順位バッジ（priority >= 1）が付かず、▲５八金(69)で紛らわしい4九→5八矢印が出ないこと
    void studyArrowsHaveNoPriorityBadgeAndMinoFinalHasOnlyMoveArrow()
    {
        const JosekiCourse mino = loadMinoCourse();
        QVERIFY(!mino.lessons.isEmpty());

        QTemporaryDir dbDir;
        QVERIFY(dbDir.isValid());
        JosekiStudyProgressRepository repo(dbDir.filePath(QStringLiteral("study.sqlite")));
        QVERIFY(repo.open());

        JosekiStudyDialog dialog;
        dialog.setCourse(mino, QStringLiteral("hon_mino"), &repo, QStringLiteral("ja"));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(60);

        auto* lastBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyLastBtn"));
        auto* view = dialog.findChild<ShogiView*>(QStringLiteral("josekiStudyBoardView"));
        QVERIFY(lastBtn && view && view->highlighting());

        lastBtn->click();
        QTest::qWait(40);

        const QList<BoardArrow> arrows = view->highlighting()->arrows();
        QCOMPARE(arrows.size(), 1);
        QCOMPARE(arrows.first().fromFile, 6);
        QCOMPARE(arrows.first().fromRank, 9);
        QCOMPARE(arrows.first().toFile, 5);
        QCOMPARE(arrows.first().toRank, 8);
        QCOMPARE(arrows.first().priority, 0);
        saveSnapshotIfRequested(&dialog, QStringLiteral("mino_ply9_clean"));

        // 2本矢印のある原始棒銀（▲１五銀）でもすべての矢印が priority == 0 であること
        const JosekiCourse bogin = loadCourse(QStringLiteral("ibisha_bogin"));
        dialog.setCourse(bogin, QStringLiteral("bogin_breakthrough"), &repo, QStringLiteral("ja"));
        auto* nextBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiStudyNextBtn"));
        QVERIFY(nextBtn);
        for (int i = 0; i < 7; ++i) nextBtn->click();
        QTest::qWait(40);
        const QList<BoardArrow> boginArrows = view->highlighting()->arrows();
        QCOMPARE(boginArrows.size(), 2);
        for (const BoardArrow& a : boginArrows) QCOMPARE(a.priority, 0);
        saveSnapshotIfRequested(&dialog, QStringLiteral("bogin_ply7_two_arrows"));

        dialog.reject();
    }

    /// コース一覧ダイアログで同梱12コース・定跡ファイル練習ボタン・プレビュー盤面が表示されること
    void courseDialogDisplaysCleanly()
    {
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QStringLiteral(SOURCE_DIR "/data/courses"));
        const auto resetOverride = qScopeGuard([] { JosekiCourseCatalog::setBundledCoursesDirectoryOverride({}); });

        JosekiBookSession bookSession;
        JosekiCourseDialog dialog;
        dialog.setBookDrillContext(&bookSession);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(80);

        auto* list = dialog.findChild<QListWidget*>(QStringLiteral("josekiCourseList"));
        auto* preview = dialog.findChild<ScaledBoardPreviewWidget*>(QStringLiteral("josekiCoursePreview"));
        auto* bookDrillBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiCourseBookDrillBtn"));
        QVERIFY(list && preview && bookDrillBtn);
        QCOMPARE(courseRowCount(list), 21);
        // 分類の見出しは選べず、最初はコースの行が選ばれている
        QCOMPARE(list->count(), 24);
        QVERIFY(!(list->item(0)->flags() & Qt::ItemIsSelectable));
        QVERIFY(!list->currentItem()->data(Qt::UserRole).toString().isEmpty());
        QTest::keyClick(list, Qt::Key_Home);
        QTest::keyClick(list, Qt::Key_Up);
        QCOMPARE(list->currentRow(), 1);
        for (int i = 0; i < 6; ++i) QTest::keyClick(list, Qt::Key_Down);
        QCOMPARE(list->currentRow(), 8); // 囲い6コースの次は、見出しを飛ばして居飛車の先頭
        // すべての進捗のリセットは、いつも見えるボタンではなくメニューにある
        QVERIFY(dialog.findChild<QAction*>(QStringLiteral("josekiCourseResetAllAction")));
        QVERIFY(!dialog.findChild<QPushButton*>(QStringLiteral("josekiCourseResetAllBtn")));
        QVERIFY(!bookDrillBtn->isEnabled());

        // 定跡を開くと「開いている定跡から練習…」が自動で有効化されること
        QVERIFY(bookSession.addMove(SfenUtils::hirateSfen(),
                                    {QStringLiteral("7g7f"), QStringLiteral("3c3d"), 20, 20, 50, QString()}));
        QTRY_VERIFY(bookDrillBtn->isEnabled());

        saveSnapshotIfRequested(&dialog, QStringLiteral("course_dialog_default"));

        // ウィンドウを大きく広げてもプレビュー盤面が幅固定で小さくならず、上下の過大な余白が出ないこと
        dialog.resize(1400, 920);
        QTest::qWait(80);
        const QImage& img = preview->image();
        QVERIFY(!img.isNull());
        const QSize fitted = img.size().scaled(preview->size() - QSize(8, 8), Qt::KeepAspectRatio);
        QVERIFY2(fitted.width() >= 500 && fitted.height() >= 400,
                 qPrintable(QStringLiteral("Preview board too small: %1x%2 in %3x%4")
                                .arg(fitted.width()).arg(fitted.height())
                                .arg(preview->width()).arg(preview->height())));
        // 上下に大きな畳余白ができていないこと（描画高さがプレビュー領域高さの85%以上を占める）
        QVERIFY2(fitted.height() * 100 >= preview->height() * 85,
                 qPrintable(QStringLiteral("Excess vertical margin: fitted=%1, widget=%2")
                                .arg(fitted.height()).arg(preview->height())));
        saveSnapshotIfRequested(&dialog, QStringLiteral("course_dialog_large"));
        dialog.reject();
    }

    /// 定跡ファイル暗記条件ダイアログのプレビュー・無効化、および学習画面のハンドオフ連携
    void bookDrillSetupAndMainWindowHandoff()
    {
        const QString s0 = SfenUtils::hirateSfen();
        JosekiBook book;
        book.putMove(s0, {QStringLiteral("7g7f"), QStringLiteral("none"), 10, 15, 20, QStringLiteral("基本初手")});

        JosekiBookDrillSetupDialog setup(book, QStringLiteral("test.db"), s0);
        setup.show();
        QVERIFY(QTest::qWaitForWindowExposed(&setup));
        auto* startBtn = setup.findChild<QPushButton*>(QStringLiteral("bookDrillStartButton"));
        auto* minRatioSpin = setup.findChild<QDoubleSpinBox*>(QStringLiteral("bookDrillMinRatioSpin"));
        auto* minValueCheck = setup.findChild<QCheckBox*>(QStringLiteral("bookDrillUseMinValue"));
        QVERIFY(startBtn && minRatioSpin && minValueCheck);
        QVERIFY(startBtn->isEnabled());
        saveSnapshotIfRequested(&setup, QStringLiteral("book_drill_setup"));

        // 条件を厳しくして候補0件にすると開始ボタンが無効化されること
        minValueCheck->setChecked(true);
        auto* minValSpin = setup.findChild<QSpinBox*>(QStringLiteral("bookDrillMinValueSpin"));
        QVERIFY(minValSpin);
        minValSpin->setValue(500);
        QVERIFY(!startBtn->isEnabled());
        minValueCheck->setChecked(false);
        QVERIFY(startBtn->isEnabled());
        setup.reject();

        // JosekiStudyDialog のカスタムソース読み込みとメイン画面ハンドオフ（キャンセル時閉じず、成立時閉じる）
        JosekiStudyDialog study;
        bool acceptHandoff = false;
        QString handedOffSfen;
        Turn handedOffSide = Turn::Black;
        JosekiStudyDialog::MainWindowHandoff handoff;
        handoff.playFromPosition = [&](const QString& sfen, Turn side) {
            handedOffSfen = sfen;
            handedOffSide = side;
            return acceptHandoff;
        };
        handoff.considerPosition = [&](const QString& sfen) {
            handedOffSfen = sfen;
            return acceptHandoff;
        };
        study.setMainWindowHandoff(handoff);
        study.setDeviationEngineOverrideForTesting(QStringLiteral(SHIDARE_EXECUTABLE), 300);

        JosekiBookStudySource::Options opts;
        opts.startSfen = s0;
        opts.bookTitle = QStringLiteral("test.db");
        opts.learnerSide = Turn::Black;
        study.setCustomSource(std::make_unique<JosekiBookStudySource>(book, opts), nullptr,
                              JosekiStudySession::Mode::Drill, 0);
        study.show();
        QVERIFY(QTest::qWaitForWindowExposed(&study));
        QTest::qWait(40);

        auto* playBtn = study.findChild<QPushButton*>(QStringLiteral("josekiStudyPlayFromHereBtn"));
        auto* considerBtn = study.findChild<QPushButton*>(QStringLiteral("josekiStudyConsiderFromHereBtn"));
        auto* analyzeBtn = study.findChild<QPushButton*>(QStringLiteral("josekiStudyAnalyzeBtn"));
        auto* autoCheck = study.findChild<QCheckBox*>(QStringLiteral("josekiStudyAutoAnalyzeCheck"));
        QVERIFY(playBtn && considerBtn && analyzeBtn && autoCheck);
        QVERIFY(playBtn->isVisible() && considerBtn->isVisible());
        QVERIFY(analyzeBtn->isVisible() && autoCheck->isVisible());
        QVERIFY(!analyzeBtn->isEnabled());
        saveSnapshotIfRequested(&study, QStringLiteral("study_book_drill_handoff"));

        // ハンドオフが拒否（未保存確認キャンセル等）されたら閉じない
        QSignalSpy doneSpy(&study, &JosekiStudyDialog::mainWindowHandoffCompleted);
        playBtn->click();
        QCOMPARE(doneSpy.count(), 0);
        QVERIFY(study.isVisible());

        // ハンドオフが成立したらシグナルを出して閉じる
        acceptHandoff = true;
        considerBtn->click();
        QCOMPARE(doneSpy.count(), 1);
        QCOMPARE(handedOffSfen, s0);
        QCOMPARE(handedOffSide, Turn::Black);
        QCOMPARE(study.result(), static_cast<int>(QDialog::Accepted));
    }

    /// コース管理メニューの活性状態・カスタム絞り込み・selectCourseByStorageId、
    /// およびメイン画面ステータスバー戦型自動判定インジケータの動作検証
    void coursePackControllerImportsExportsAndRemoves()
    {
        QTemporaryDir customRoot;
        QTemporaryDir exportRoot;
        QVERIFY(customRoot.isValid() && exportRoot.isValid());
        const QString coursesRoot = QStringLiteral(SOURCE_DIR "/data/courses");
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(coursesRoot);
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride(customRoot.path());
        const auto resetOverrides = qScopeGuard([] {
            JosekiCourseCatalog::setBundledCoursesDirectoryOverride({});
            JosekiCourseCatalog::setCustomCoursesDirectoryOverride({});
        });
        const QString customId = QStringLiteral("custom:castle_mino");

        JosekiCourseDialog dialog;
        JosekiCoursePackController packs(&dialog);
        QSignalSpy catalogChanged(&dialog, &JosekiCourseDialog::catalogChanged);
        NotificationPresenter::ScopedCapture notices;

        // コースでないフォルダは断り、一覧は変わらない
        packs.importFrom(exportRoot.path());
        QCOMPARE(catalogChanged.size(), 0);
        QVERIFY(!dialog.library().find(customId));

        // 取り込んだコースは、絞り込みで隠れていても一覧で選ばれる
        auto* status = dialog.findChild<QComboBox*>(QStringLiteral("josekiCourseStatusCombo"));
        status->setCurrentIndex(status->count() - 1);
        packs.importFrom(QDir(coursesRoot).filePath(QStringLiteral("castle_mino")));
        QCOMPARE(catalogChanged.size(), 1);
        auto* list = dialog.findChild<QListWidget*>(QStringLiteral("josekiCourseList"));
        QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(), customId);

        // メニューの操作は、選んだコースを添えて頼む
        QSignalSpy deleteRequested(&dialog, &JosekiCourseDialog::deleteRequested);
        dialog.disconnect(&packs); // 確認のダイアログを開かせない
        dialog.findChild<QAction*>(QStringLiteral("josekiCourseDeleteAction"))->trigger();
        QCOMPARE(deleteRequested.size(), 1);
        QCOMPARE(deleteRequested.first().first().toString(), customId);

        packs.exportTo(customId, exportRoot.path());
        QVERIFY(QFile::exists(exportRoot.filePath(QStringLiteral("castle_mino/course.json"))));

        // 削除すると学習履歴も消え、同じコースを取り込み直しても未挑戦から始まる
        const QString lessonId = dialog.library().find(customId)->lessons.first().id;
        QVERIFY(dialog.progress().recordGuidedView(customId, lessonId));
        packs.remove(customId);
        QVERIFY(!dialog.library().find(customId));
        QCOMPARE(dialog.progress().lessonProgress(customId, lessonId).guidedViews, 0);
        QVERIFY(!QFile::exists(customRoot.filePath(QStringLiteral("castle_mino"))));
    }

    void customCourseUiAndOpeningStatusIndicator()
    {
        QTemporaryDir customRoot;
        QVERIFY(customRoot.isValid());
        const QString coursesRoot = QDir(QStringLiteral(SOURCE_DIR)).filePath(QStringLiteral("data/courses"));
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(coursesRoot);
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride(customRoot.path());
        const auto resetOverrides = qScopeGuard([] {
            JosekiCourseCatalog::setBundledCoursesDirectoryOverride({});
            JosekiCourseCatalog::setCustomCoursesDirectoryOverride({});
        });

        // カスタムコースを 1 本取り込んだ状態でダイアログを確認
        const QString customId = JosekiCoursePackStorage::importFromDirectory(
            QDir(coursesRoot).filePath(QStringLiteral("castle_mino")));
        QCOMPARE(customId, QStringLiteral("custom:castle_mino"));

        JosekiCourseDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(60);

        auto* list = dialog.findChild<QListWidget*>(QStringLiteral("josekiCourseList"));
        auto* catCombo = dialog.findChild<QComboBox*>(QStringLiteral("josekiCourseCategoryCombo"));
        auto* manageBtn = dialog.findChild<QPushButton*>(QStringLiteral("josekiCourseManageBtn"));
        auto* exportAct = dialog.findChild<QAction*>(QStringLiteral("josekiCourseExportAction"));
        auto* deleteAct = dialog.findChild<QAction*>(QStringLiteral("josekiCourseDeleteAction"));
        QVERIFY(list && catCombo && manageBtn && exportAct && deleteAct);
        QCOMPARE(courseRowCount(list), 22);

        // 同梱コース選択中は「削除」が無効、「書き出し」が有効
        QVERIFY(dialog.selectCourseByStorageId(QStringLiteral("castle_mino")));
        QVERIFY(exportAct->isEnabled());
        QVERIFY(!deleteAct->isEnabled());

        // カスタムフィルタへ絞り込むと 1 件のみ表示され、「削除」が有効になる
        const int customIdx = catCombo->findData(QStringLiteral("custom"));
        QVERIFY(customIdx >= 0);
        catCombo->setCurrentIndex(customIdx);
        QCOMPARE(courseRowCount(list), 1);
        QVERIFY(deleteAct->isEnabled());
        saveSnapshotIfRequested(&dialog, QStringLiteral("course_dialog_phase3_custom"));

        // フィルタ中に対象外の同梱コースを selectCourseByStorageId すると絞り込みを解除して選択すること
        QVERIFY(dialog.selectCourseByStorageId(QStringLiteral("furibisha_shiken")));
        QCOMPARE(courseRowCount(list), 22);
        QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(), QStringLiteral("furibisha_shiken"));
        dialog.reject();

        // ステータスバーの戦型・囲いインジケータ動作を検証
        QMainWindow mainWin;
        KifuBranchTree tree;
        KifuNavigationState navState(&tree);
        AppActivityState activity;
        OperationPolicy policy(OperationPolicy::Deps{&activity, nullptr, nullptr, nullptr});

        JosekiOpeningPresenter::Deps deps;
        deps.operationPolicy = &policy;
        deps.activity = &activity;
        deps.navState = &navState;
        deps.statusBar = mainWin.statusBar();
        JosekiOpeningPresenter presenter(deps);
        QSignalSpy courseSpy(&presenter, &JosekiOpeningPresenter::courseRequested);
        mainWin.show();
        QVERIFY(QTest::qWaitForWindowExposed(&mainWin));

        QToolButton* indicator = presenter.indicatorButton();
        QVERIFY(indicator != nullptr);

        // 平手初期局面では非表示
        tree.setRootSfen(SfenUtils::hirateSfen());
        navState.goToRoot();
        QVERIFY(!indicator->isVisible());

        // 平手から手順を指して最終手へ移動する
        const auto showLine = [&tree, &navState](const QString& line) {
            tree.setRootSfen(SfenUtils::hirateSfen());
            navState.goToRoot();
            Position pos = Position::hirate();
            KifuBranchNode* cur = tree.root();
            int ply = 0;
            for (const QString& mvStr : line.split(QLatin1Char(' '))) {
                const auto mv = UsiMove::parse(mvStr);
                if (!mv) return false;
                const Piece moving = pos.pieceAt(mv->from);
                const Piece captured = pos.pieceAt(mv->to);
                if (!EngineMoveValidator::applyIfLegal(pos, *mv)) return false;
                ++ply;
                const ShogiMove sm(*mv, moving, captured);
                cur = tree.addRecord(cur, RecordEntry::played(sm, mvStr, pos.toSfen(pos.sideToMove(), ply + 1)));
                if (!cur) return false;
            }
            navState.setCurrentNode(cur);
            return true;
        };

        // 四間飛車の手順を分岐ツリーへ追加し最終手へ移動すると、先手の戦型として ▲ を付けて表示されること
        QVERIFY(showLine(QStringLiteral("7g7f 3c3d 6g6f 8c8d 2h6h 7a6b")));
        QVERIFY(indicator->isVisible());
        QVERIFY(indicator->isEnabled());
        QVERIFY2(indicator->text().contains(QStringLiteral("四間飛車"))
                     || indicator->text().contains(QStringLiteral("Fourth File Rook")),
                 qPrintable(indicator->text()));
        QVERIFY2(indicator->text().contains(QStringLiteral("▲")) && !indicator->text().contains(QStringLiteral("△")),
                 qPrintable(indicator->text()));

        // 押すと、そのコースを知らせること
        indicator->click();
        QCOMPARE(courseSpy.count(), 1);
        QCOMPARE(courseSpy.takeFirst().at(0).toString(), QStringLiteral("furibisha_shiken"));

        // 先手の舟囲いと後手四間飛車は、▲ と △ を付けて両方を表示すること
        QVERIFY(showLine(QStringLiteral("7g7f 3c3d 2g2f 4c4d 2f2e 2b3c 5i6h 8b4b 6h7h 5a6b 3i4h 6b7b 5g5f 7b8b 4i5h 7a7b")));
        QVERIFY(indicator->isVisible());
        {
            const QString text = indicator->text();
            const qsizetype black = text.indexOf(QStringLiteral("▲"));
            const qsizetype white = text.indexOf(QStringLiteral("△"));
            QVERIFY2(black >= 0 && white > black, qPrintable(text));
        }

        // 相掛かりの対称な局面は、両者が同じなので印を付けずに 1 つだけ表示すること
        QVERIFY(showLine(QStringLiteral("2g2f 8c8d 2f2e 8d8e")));
        QVERIFY(indicator->isVisible());
        QVERIFY2(!indicator->text().contains(QStringLiteral("▲")) && !indicator->text().contains(QStringLiteral("△")),
                 qPrintable(indicator->text()));

        QVERIFY(showLine(QStringLiteral("7g7f 3c3d 6g6f 8c8d 2h6h 7a6b")));

        // ローカル対局中は戦型名は表示しつつクリック（定跡学習起動）は無効化される
        {
            const auto gameLease = activity.begin(AppActivityState::Activity::DuringGame, &mainWin);
            QVERIFY(indicator->isVisible());
            QVERIFY(!indicator->isEnabled());
        }
        QVERIFY(indicator->isVisible());
        QVERIFY(indicator->isEnabled());

        // P2P 対局（助言禁止モード）では完全に非表示になること
        {
            const auto p2pLease = activity.begin(AppActivityState::Activity::DuringP2pGame, &mainWin);
            QVERIFY(!indicator->isVisible());
        }
        QVERIFY(indicator->isVisible());
    }

    /// 環境変数 SHOGIBOARDQ_GUIDE_SHOTS_OUT 指定時のみ、公開ガイド用 4 言語スクリーンショットを撮影する
    void captureGuideScreenshotsIfRequested()
    {
        const QString outDir = qEnvironmentVariable("SHOGIBOARDQ_GUIDE_SHOTS_OUT");
        if (outDir.isEmpty()) return;

        const QString lang = qEnvironmentVariable("SHOGIBOARDQ_GUIDE_SHOTS_LANG", QStringLiteral("ja_JP"));
        const QString localeCode = (lang == QLatin1String("ja_JP")) ? QStringLiteral("ja")
            : (lang == QLatin1String("zh_CN")) ? QStringLiteral("zh-CN")
            : (lang == QLatin1String("zh_TW")) ? QStringLiteral("zh-TW")
            : QStringLiteral("en");

        AppSettings::language.set(lang);
        QLocale::setDefault(QLocale(lang));
        ApplicationTranslations translations(QStringLiteral(TRANSLATION_DIR));
        ApplicationFonts::initialize(AppSettings::uiFontFamily(), translations.language());
        JosekiSettings::josekiStudyCourseFontSize.set(10);
        JosekiSettings::josekiStudyFontSize.set(10);
        JosekiSettings::josekiStudyBoardSquareSize.set(52);
        JosekiSettings::josekiStudyBookDrillDialogFontSize.set(10);

        const QString coursesRoot = QDir(QStringLiteral(SOURCE_DIR)).filePath(QStringLiteral("data/courses"));
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(coursesRoot);
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride({});
        const auto resetOverrides = qScopeGuard([] {
            JosekiCourseCatalog::setBundledCoursesDirectoryOverride({});
            JosekiCourseCatalog::setCustomCoursesDirectoryOverride({});
        });

        QVERIFY(QDir().mkpath(outDir));
        const auto grabTo = [&](QWidget* w, const QString& fileName) {
            QApplication::processEvents();
            QTest::qWait(80);
            QVERIFY(w->grab().save(QDir(outDir).filePath(fileName)));
        };

        // 学習中の人の画面にする: 四間飛車は 1 レッスン完了、美濃囲いと合わせて復習の時期が来た局面がある
        QList<JosekiReview::Item> reviewItems;
        {
            JosekiCourseCatalog courses;
            courses.reload();
            JosekiStudyProgressRepository repo;
            QVERIFY(repo.open() && repo.resetAllProgress());
            const auto practice = [&](const QString& courseId, const QList<int>& daysAgo) {
                const JosekiCourse* course = courses.findByStorageId(courseId);
                const auto positions = JosekiReview::CoursePositions::of(*course);
                for (const int days : daysAgo) {
                    repo.setClockForTesting([days]() { return QDateTime::currentDateTimeUtc().addDays(-days); });
                    for (qsizetype i = days == 2 ? 2 : 0; i < positions.mainLineKeys.first().size(); ++i) {
                        repo.recordPositionAttempt(courseId, positions.mainLineKeys.first().at(i), true);
                    }
                    repo.recordDrillResult(courseId, course->lessons.first().id, true, 100);
                }
                const auto status = JosekiReview::CourseStatus::of(*course, positions, repo);
                reviewItems.append(JosekiReview::items(*course, status.duePositions, localeCode));
            };
            practice(QStringLiteral("castle_mino"), {1});
            practice(QStringLiteral("furibisha_shiken"), {3, 2});
        }

        // 1. コース一覧ダイアログ（21 コース＋開いている定跡あり）
        JosekiBookSession bookSession;
        QVERIFY(bookSession.addMove(SfenUtils::hirateSfen(),
                                    {QStringLiteral("7g7f"), QStringLiteral("3c3d"), 20, 20, 120, QString()}));
        QVERIFY(bookSession.addMove(SfenUtils::hirateSfen(),
                                    {QStringLiteral("2g2f"), QStringLiteral("8c8d"), 15, 20, 80, QString()}));
        {
            JosekiCourseDialog courseDlg;
            courseDlg.setBookDrillContext(&bookSession);
            courseDlg.resize(1040, 700);
            courseDlg.show();
            QVERIFY(QTest::qWaitForWindowExposed(&courseDlg));
            QVERIFY(courseDlg.selectCourseByStorageId(QStringLiteral("furibisha_shiken")));
            grabTo(&courseDlg, QStringLiteral("course-dialog.png"));
            courseDlg.reject();
        }

        JosekiStudyDialog::MainWindowHandoff handoff;
        handoff.playFromPosition = [](const QString&, Turn) { return false; };
        handoff.considerPosition = [](const QString&) { return false; };

        JosekiCourseCatalog catalog;
        catalog.reload();

        // 2. 学習画面（解説モード：原始棒銀 7 手目・2 本矢印付き）
        {
            const JosekiCourse* bogin = catalog.findByStorageId(QStringLiteral("ibisha_bogin"));
            QVERIFY(bogin != nullptr);
            JosekiStudyProgressRepository repo;
            repo.open();
            JosekiStudyDialog studyDlg;
            studyDlg.setMainWindowHandoff(handoff);
            studyDlg.setDeviationEngineOverrideForTesting(QStringLiteral(SHIDARE_EXECUTABLE), 300);
            studyDlg.setCourse(*bogin, QStringLiteral("bogin_basic"), &repo, localeCode);
            studyDlg.show();
            QVERIFY(QTest::qWaitForWindowExposed(&studyDlg));
            auto* nextBtn = studyDlg.findChild<QPushButton*>(QStringLiteral("josekiStudyNextBtn"));
            QVERIFY(nextBtn != nullptr);
            for (int i = 0; i < 7; ++i) nextBtn->click();
            grabTo(&studyDlg, QStringLiteral("study-guided.png"));
            studyDlg.reject();
        }

        // 3. 学習画面（ドリルモード：美濃囲い・ヒント矢印＋Shidare 解析コントロール表示）
        {
            const JosekiCourse* mino = catalog.findByStorageId(QStringLiteral("castle_mino"));
            QVERIFY(mino != nullptr);
            JosekiStudyProgressRepository repo;
            repo.open();
            JosekiStudyDialog studyDlg;
            studyDlg.setMainWindowHandoff(handoff);
            studyDlg.setDeviationEngineOverrideForTesting(QStringLiteral(SHIDARE_EXECUTABLE), 300);
            studyDlg.setCourse(*mino, QStringLiteral("kata_to_hon_mino"), &repo, localeCode);
            studyDlg.show();
            QVERIFY(QTest::qWaitForWindowExposed(&studyDlg));
            auto* drillBtn = studyDlg.findChild<QPushButton*>(QStringLiteral("josekiStudyDrillBtn"));
            auto* hintBtn = studyDlg.findChild<QPushButton*>(QStringLiteral("josekiStudyHintBtn"));
            QVERIFY(drillBtn && hintBtn);
            drillBtn->click();
            QTest::qWait(40);
            hintBtn->click();
            hintBtn->click();
            grabTo(&studyDlg, QStringLiteral("study-drill.png"));
            studyDlg.reject();
        }

        // 復習（1 問に答えた直後）
        {
            QVERIFY(!reviewItems.isEmpty());
            JosekiStudyDialog studyDlg;
            studyDlg.setMainWindowHandoff(handoff);
            studyDlg.setDeviationEngineOverrideForTesting(QStringLiteral(SHIDARE_EXECUTABLE), 300);
            std::reverse(reviewItems.begin(), reviewItems.end());
            studyDlg.setReview(reviewItems, nullptr);
            studyDlg.show();
            QVERIFY(QTest::qWaitForWindowExposed(&studyDlg));
            auto* session = studyDlg.findChild<JosekiStudySession*>();
            const auto node = session->source()->positionNode(session->currentPositionKey());
            QVERIFY(node.has_value());
            session->submitMove(*UsiMove::parse(node->acceptedMoves.first().move));
            grabTo(&studyDlg, QStringLiteral("study-review.png"));
            studyDlg.reject();
        }

        // 4. 定跡ファイル暗記条件ダイアログ
        {
            JosekiBook sampleBook;
            Position p = Position::hirate();
            const QString s0 = p.toSfen(p.sideToMove(), 1);
            sampleBook.putMove(s0, {QStringLiteral("7g7f"), QStringLiteral("3c3d"), 20, 20, 120, QString()});
            sampleBook.putMove(s0, {QStringLiteral("2g2f"), QStringLiteral("8c8d"), 15, 20, 80, QString()});
            sampleBook.putMove(s0, {QStringLiteral("5g5f"), QStringLiteral("3c3d"), 5, 20, 40, QString()});
            const QStringList seq = {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f"),
                                     QStringLiteral("4c4d")};
            for (int i = 0; i < seq.size(); ++i) {
                const auto mv = UsiMove::parse(seq.at(i));
                QVERIFY(mv.has_value());
                const QString curSfen = p.toSfen(p.sideToMove(), i + 1);
                if (i > 0) {
                    sampleBook.putMove(curSfen, {seq.at(i), QStringLiteral("none"), 18, 20, 90, QString()});
                }
                QVERIFY(EngineMoveValidator::applyIfLegal(p, *mv));
            }
            JosekiBookDrillSetupDialog setupDlg(sampleBook, QStringLiteral("shidare_book.db"), s0);
            setupDlg.show();
            QVERIFY(QTest::qWaitForWindowExposed(&setupDlg));
            grabTo(&setupDlg, QStringLiteral("book-drill-setup.png"));
            setupDlg.reject();
        }
    }
};

int main(int argc, char** argv)
{
    QTemporaryDir data;
    qputenv("XDG_CONFIG_HOME", data.path().toUtf8());
    qputenv("SHOGIBOARDQ_CONFIG_HOME", data.path().toUtf8());
    qputenv("XDG_DATA_HOME", data.path().toUtf8());
    qputenv("SHOGIBOARDQ_DATA_HOME", data.path().toUtf8());
    qputenv("XDG_CACHE_HOME", data.path().toUtf8());
    qputenv("SHOGIBOARDQ_CACHE_HOME", data.path().toUtf8());
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("JosekiStudyDialogTest"));
    ApplicationFonts::initialize();
    TestJosekiStudyDialog test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_joseki_study_dialog.moc"
