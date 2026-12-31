#include <QtTest>
#include <QApplication>
#include <QAction>
#include <QComboBox>
#include <QAbstractItemView>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QMenuBar>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTranslator>
#include <algorithm>
#include "tsumecollection.h"
#include "tsumecollectiondialog.h"
#include "tsumeprogressrepository.h"
#include "tsumegamesession.h"
#include "tsumeplaydialog.h"
#include "tsumepositionpreview.h"
#include "tsumeprogressfilterbar.h"
#include "tsumeshogisettings.h"
#include "settingscommon.h"
#include "mainwindow.h"
#include "applicationfonts.h"
#include "kifupresentation.h"

class TestTsumeCollectionGui : public QObject
{
    Q_OBJECT
    QTemporaryDir files;
    QList<TsumeProblem> problems;
    QTimer driver;
    int ticks = 0;
    bool solve = false;
    bool completed = false;
    bool timedOut = false;
    QTimer modalDriver;
    QTimer modalWatchdog;
    QPointer<TsumeCollectionDialog> modalCollection;
    QString closeAction;
    QString modalError;
    int modalStage = 0;
    QTimer navigationDriver;
    bool navigating = false;
    int navigationStage = 0;
    QString navigationError;
    QMessageBox::StandardButton resetAnswer = QMessageBox::NoButton;
    bool resetConfirmationSeen = false;
    bool resetDefaultsToCancel = false;

    QString collectionPath() const { return files.filePath(QStringLiteral("1003.txt")); }
    QList<QPushButton*> cards(TsumeCollectionDialog& window)
    { return window.findChildren<QPushButton*>(QStringLiteral("tsumeProblemCard")); }
    void drivePlay()
    {
        if (navigating) return;
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (resetAnswer != QMessageBox::NoButton) {
                resetConfirmationSeen = true;
                resetDefaultsToCancel = box->defaultButton() == box->button(QMessageBox::Cancel);
                box->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-collection-reset-confirmation.png"));
                if (auto* answer = box->button(resetAnswer)) answer->click();
                else { modalError = box->text(); box->accept(); }
            } else box->accept();
            return;
        }
        auto* play = qobject_cast<TsumePlayDialog*>(QApplication::activeModalWidget());
        if (!play) return;
        if (++ticks > 500) { timedOut = true; play->close(); return; }
        auto* session = play->findChild<TsumeGameSession*>();
        if (session->state() == TsumeGameSession::State::Solved || (!solve && session->state() == TsumeGameSession::State::Ready)) {
            completed = true;
            if (closeAction == QStringLiteral("escape")) QTest::keyClick(play, Qt::Key_Escape);
            else if (closeAction == QStringLiteral("close")) play->close();
            else QTest::mouseClick(play->findChild<QPushButton*>(QStringLiteral("tsumeBackToCollection")), Qt::LeftButton);
        } else if (solve && session->state() == TsumeGameSession::State::Ready) {
            const int remaining = session->remainingPlies();
            if (remaining == 5) play->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-play.png"));
            session->play(remaining == 5 ? QStringLiteral("3c5c+") : remaining == 3 ? QStringLiteral("1c4c") : QStringLiteral("4c4d"));
        }
    }
    void driveNavigation()
    {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) { box->accept(); return; }
        auto* play = qobject_cast<TsumePlayDialog*>(QApplication::activeModalWidget());
        if (!play) return;
        if (++ticks > 500) { timedOut = true; play->close(); return; }
        auto* session = play->findChild<TsumeGameSession*>();
        if (session->state() != TsumeGameSession::State::Ready) return;
        // 絞り込み「未挑戦」で第2問を除いた表示順に、第1問→第3問→第4問→第3問と移動する。
        static const int expected[] = {0, 2, 3, 2};
        if (navigationStage >= 4 || session->sfen() != problems[expected[navigationStage]].sfen) return;
        auto* previous = play->findChild<QPushButton*>(QStringLiteral("tsumePreviousProblem"));
        auto* next = play->findChild<QPushButton*>(QStringLiteral("tsumeNextProblem"));
        auto* timeout = play->findChild<QSpinBox*>(QStringLiteral("tsumeTimeLimit"));
        const QString header = play->findChild<QLabel*>(QStringLiteral("tsumeHeader"))->text();
        const QString title = QStringLiteral("第%1問").arg(expected[navigationStage] + 1);
        if (!header.startsWith(title)) navigationError = QStringLiteral("stage %1: header %2").arg(navigationStage).arg(header);
        switch (navigationStage++) {
        case 0:
            if (previous->isEnabled() || !next->isEnabled()) navigationError = QStringLiteral("first problem buttons");
            timeout->setValue(7); // 対局画面で変えた判定時間は次の問題にも引き継ぐ
            QTest::mouseClick(next, Qt::LeftButton);
            break;
        case 1:
            if (!previous->isEnabled() || !next->isEnabled() || timeout->value() != 7) navigationError = QStringLiteral("middle problem state");
            QTest::mouseClick(next, Qt::LeftButton);
            break;
        case 2:
            if (!previous->isEnabled() || next->isEnabled()) navigationError = QStringLiteral("last problem buttons");
            QTest::mouseClick(previous, Qt::LeftButton);
            break;
        case 3:
            completed = true;
            QTest::mouseClick(play->findChild<QPushButton*>(QStringLiteral("tsumeBackToCollection")), Qt::LeftButton);
            break;
        }
    }
    void driveModalRoundtrip()
    {
        auto* collection = qobject_cast<TsumeCollectionDialog*>(QApplication::activeModalWidget());
        if (!collection) return;
        if (modalStage == 0) {
            modalCollection = collection;
            if (!collection->loadFile(collectionPath())) { modalError = QStringLiteral("load"); collection->close(); return; }
            collection->findChild<QSpinBox*>(QStringLiteral("tsumePageNumber"))->setValue(2);
            modalStage = 1;
            QTest::mouseClick(cards(*collection).first(), Qt::LeftButton);
            // ここでテストを終えず、次のイベント処理後も一覧が生存・操作可能か確認する。
            return;
        }
        if (collection != modalCollection || !completed || timedOut || !collection->isVisible()) {
            modalError = QStringLiteral("collection did not regain input");
            collection->close();
            return;
        }
        auto* page = collection->findChild<QSpinBox*>(QStringLiteral("tsumePageNumber"));
        if (modalStage == 1) {
            if (page->value() != 2) { modalError = QStringLiteral("page was lost"); collection->close(); return; }
            QTest::mouseClick(collection->findChild<QPushButton*>(QStringLiteral("tsumeNextPage")), Qt::LeftButton);
            if (page->value() != 3) { modalError = QStringLiteral("page button did not respond"); collection->close(); return; }
            completed = solve = false;
            ticks = 0;
            modalStage = 2;
            QTest::mouseClick(cards(*collection).first(), Qt::LeftButton);
        } else if (modalStage == 2) {
            if (page->value() != 3) modalError = QStringLiteral("second return lost page");
            modalStage = 3;
            QTest::keyClick(collection, Qt::Key_Escape);
        }
    }
    void modalTimeout()
    {
        timedOut = true;
        if (auto* modal = QApplication::activeModalWidget()) modal->close();
        if (modalCollection) modalCollection->close();
    }
private slots:
    void initTestCase()
    {
        QVERIFY(files.isValid());
        QFile fixture(QStringLiteral(REPO "/tests/fixtures/tsume_positions_with_moves.sfen"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        problems = TsumeCollection::parse(QString::fromUtf8(fixture.readAll())).problems;
        QCOMPARE(problems.size(), 5);
        QFile collection(collectionPath());
        QVERIFY(collection.open(QIODevice::WriteOnly));
        for (int i = 0; i < 1003; ++i) collection.write(problems[i % 5].sfen.toUtf8() + '\n');
        connect(&driver, &QTimer::timeout, this, &TestTsumeCollectionGui::drivePlay);
        driver.start(20);
        connect(&modalDriver, &QTimer::timeout, this, &TestTsumeCollectionGui::driveModalRoundtrip);
        connect(&navigationDriver, &QTimer::timeout, this, &TestTsumeCollectionGui::driveNavigation);
        modalWatchdog.setSingleShot(true);
        connect(&modalWatchdog, &QTimer::timeout, this, &TestTsumeCollectionGui::modalTimeout);
    }
    void init()
    {
        TsumeshogiSettings::collectionPreferences.set({});
        TsumeshogiSettings::playPreferences.set({});
        TsumeshogiSettings::tsumeCollectionFontSize.set(10);
        TsumeshogiSettings::tsumePlayFontSize.set(10);
        QFile::remove(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/tsume_progress.sqlite"));
        QFile::remove(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/tsume_cache.sqlite"));
        ticks = 0;
        completed = timedOut = solve = false;
        closeAction.clear();
        modalError.clear();
        modalStage = 0;
        navigationDriver.stop();
        navigating = false;
        navigationStage = 0;
        navigationError.clear();
        resetAnswer = QMessageBox::NoButton;
        resetConfirmationSeen = resetDefaultsToCancel = false;
    }
    void menuModalRoundtrip_data()
    {
        QTest::addColumn<QString>("exitAction");
        QTest::addColumn<bool>("solveProblem");
        QTest::newRow("back") << QStringLiteral("back") << false;
        QTest::newRow("escape") << QStringLiteral("escape") << false;
        QTest::newRow("close") << QStringLiteral("close") << false;
        QTest::newRow("solved-back") << QStringLiteral("back") << true;
    }
    void menuModalRoundtrip()
    {
        QFETCH(QString, exitAction);
        QFETCH(bool, solveProblem);
        closeAction = exitAction;
        solve = solveProblem;
        MainWindow mainWindow;
        mainWindow.show();
        QVERIFY(QTest::qWaitForWindowExposed(&mainWindow));
        auto* action = mainWindow.findChild<QAction*>(QStringLiteral("actionTsumePlay"));
        QVERIFY(action);
        modalDriver.start(30);
        modalWatchdog.start(15000);
        action->trigger(); // 本番と同じ MainWindow → 一覧の exec() → 対局の exec() を通る。
        modalDriver.stop();
        modalWatchdog.stop();
        QVERIFY2(!timedOut, "Modal dialog flow timed out");
        QVERIFY2(modalError.isEmpty(), qPrintable(modalError));
        QCOMPARE(modalStage, 3); // 一覧が閉じられるのは利用者が一覧を終了した後だけ。
        QVERIFY(modalCollection.isNull());
        QTRY_VERIFY(!QApplication::activeModalWidget());
        // 一覧を終了した後、実メインウィンドウのマウス操作も復帰する。
        auto* menu = mainWindow.menuBar();
        QVERIFY(!menu->actions().isEmpty());
        QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(menu->actions().first()).center());
        QTRY_VERIFY(QApplication::activePopupWidget());
        QTest::keyClick(QApplication::activePopupWidget(), Qt::Key_Escape);
    }
    void cleanup()
    {
        NotationStyle::configure("ja_JP", "auto", false);
    }
    void paginationAndPersistence_data()
    {
        QTest::addColumn<QString>("language");
        for (const auto* language : {"ja_JP", "en", "zh_CN", "zh_TW"})
            QTest::newRow(language) << QString::fromLatin1(language);
    }
    void paginationAndPersistence()
    {
        QFETCH(QString, language);
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(APP_BUILD "/ShogiBoardQ_") + language + ".qm"));
        qApp->installTranslator(&translator);
        NotationStyle::configure(language, "auto", false);
        {
            TsumeCollectionDialog window;
            QVERIFY(window.loadFile(collectionPath()));
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            auto* page = window.findChild<QSpinBox*>(QStringLiteral("tsumePageNumber"));
            auto* size = window.findChild<QComboBox*>(QStringLiteral("tsumePageSize"));
            QCOMPARE(cards(window).size(), 10);
            QCOMPARE(window.findChildren<TsumePositionPreview*>().size(), 10);
            QTRY_VERIFY(cards(window).first()->height() >= cards(window).first()->findChild<TsumePositionPreview*>()->height() + 40);
            QCOMPARE(page->maximum(), 101);
            auto* increase = window.findChild<QToolButton*>(QStringLiteral("tsumeCollectionFontIncrease"));
            auto* decrease = window.findChild<QToolButton*>(QStringLiteral("tsumeCollectionFontDecrease"));
            QVERIFY(increase && decrease);
            QTest::mouseClick(increase, Qt::LeftButton);
            QTest::mouseClick(increase, Qt::LeftButton);
            QTest::mouseClick(decrease, Qt::LeftButton);
            QCOMPARE(cards(window).first()->findChild<QLabel*>(QStringLiteral("cardProgress"))->font().pointSize(), 11);
            QCOMPARE(size->view()->font().pointSize(), 11);
            page->setValue(100);
            QCOMPARE(cards(window).first()->findChild<QLabel*>(QStringLiteral("cardProgress"))->font().pointSize(), 11);
            QCOMPARE(cards(window).first()->property("problemIndex").toInt(), 990);
            window.findChild<QPushButton*>(QStringLiteral("tsumeNextPage"))->click();
            QCOMPARE(cards(window).size(), 3);
            QCOMPARE(cards(window).first()->property("problemIndex").toInt(), 1000);
            QVERIFY(!window.findChild<QPushButton*>(QStringLiteral("tsumeNextPage"))->isEnabled());
            for (int count : {20, 50, 100, 10}) {
                size->setCurrentIndex(size->findData(count));
                QCOMPARE(cards(window).size(), count);
                QCOMPARE(page->value(), 1);
            }
            page->setValue(2);
            // 一覧を見て解析が完了しても挑戦履歴は増えない。
            QTRY_VERIFY(cards(window).first()->findChild<QLabel*>(QStringLiteral("cardLength"))->text().contains(
                QCoreApplication::translate("TsumeCollectionDialog", "%1手詰").arg(5)));
            TsumeProgressRepository store;
            QVERIFY(store.open());
            QCOMPARE(store.progress(TsumeCollection::positionId(problems[0].sfen)).attempts, 0);
            QVERIFY(window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-collection-%1.png").arg(language)));
            window.close();
        }
        TsumeCollectionDialog restored;
        restored.show();
        QTRY_COMPARE(cards(restored).size(), 10);
        QCOMPARE(restored.findChild<QSpinBox*>(QStringLiteral("tsumePageNumber"))->value(), 2);
        QCOMPARE(cards(restored).first()->property("problemIndex").toInt(), 10);
        QCOMPARE(restored.font().pointSize(), 11);
        QCOMPARE(TsumeshogiSettings::tsumePlayFontSize(), 10);
    }
    /// カードは同じ幅の列に並び、列は一覧の幅いっぱいまで広がる（右に空きを残さない）。幅を変えると列の数が変わる
    void cardsFillTheRow()
    {
        TsumeCollectionDialog window;
        QVERIFY(window.loadFile(collectionPath()));
        window.resize(1100, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* scroll = window.findChild<QScrollArea*>();
        QVERIFY(scroll);
        // 並んだ列の数を返す。列はすべて同じ幅で、入るだけの数（カードの推奨の幅と間隔 8px から）に分ける
        const auto checkRows = [this, &window, scroll]() {
            const QList<QPushButton*> shown = cards(window);
            if (shown.size() != 10) return -1;
            const QWidget* contents = scroll->widget();
            const int top = shown.first()->y();
            int columns = 0;
            for (const QPushButton* card : shown) {
                if (card->y() == top) ++columns;
                if (card->width() != shown.first()->width()) return -2;
            }
            const int hint = shown.first()->sizeHint().width();
            if (columns != qMax(1, (contents->width() - 16 + 8) / (hint + 8))) return -3;
            // 行の右端のカードは、入れ物の右の余白（8px）の手前まで届く（割り切れない端数だけ手前になる）
            const int gap = contents->width() - 8 - (shown.at(columns - 1)->geometry().right() + 1);
            if (gap < 0 || gap >= columns) return -4;
            return columns;
        };
        QTRY_VERIFY(scroll->widget()->width() > 0);
        QCoreApplication::processEvents();
        const int narrow = checkRows();
        QVERIFY2(narrow >= 2, qPrintable(QString::number(narrow)));
        window.resize(1600, 800);
        QTRY_VERIFY(cards(window).at(narrow)->y() == cards(window).first()->y());
        const int wide = checkRows();
        QVERIFY2(wide > narrow, qPrintable(QStringLiteral("%1 -> %2").arg(narrow).arg(wide)));
    }
    void progressFilters()
    {
        TsumeProgressRepository store;
        QVERIFY(store.open());
        QVERIFY(store.recordAttempt(TsumeCollection::positionId(problems[0].sfen)));
        QVERIFY(store.recordSolved(TsumeCollection::positionId(problems[0].sfen)));
        QVERIFY(store.recordAttempt(TsumeCollection::positionId(problems[1].sfen)));
        TsumeCollectionDialog window;
        QVERIFY(window.loadFile(collectionPath()));
        auto* filter = window.findChild<TsumeProgressFilterBar*>(QStringLiteral("tsumeProgressFilter"));
        auto* summary = window.findChild<QLabel*>(QStringLiteral("tsumePageSummary"));
        filter->setCurrentIndex(1);
        QCOMPARE(summary->text(), QStringLiteral("1〜10問目（601問中）"));
        QCOMPARE(window.findChild<QPushButton*>(QStringLiteral("tsumeFilterUntried"))->text(), QStringLiteral("まだ 601"));
        QCOMPARE(cards(window).first()->property("problemIndex").toInt(), 2);
        filter->setCurrentIndex(2);
        QCOMPARE(summary->text(), QStringLiteral("1〜10問目（201問中）"));
        QCOMPARE(cards(window).first()->property("problemIndex").toInt(), 1);
        filter->setCurrentIndex(3);
        QCOMPARE(summary->text(), QStringLiteral("1〜10問目（201問中）"));
        QCOMPARE(cards(window).first()->property("problemIndex").toInt(), 0);
    }
    void resetHistory_data()
    {
        QTest::addColumn<bool>("allCollections");
        QTest::addColumn<bool>("confirm");
        QTest::newRow("current-cancel") << false << false;
        QTest::newRow("current-reset") << false << true;
        QTest::newRow("all-cancel") << true << false;
        QTest::newRow("all-reset") << true << true;
    }
    void resetHistory()
    {
        QFETCH(bool, allCollections);
        QFETCH(bool, confirm);
        QFile file(files.filePath(QStringLiteral("reset.txt")));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        for (int i = 0; i < 13; ++i) file.write(problems[i % 4].sfen.toUtf8() + '\n');
        file.close();
        TsumeProgressRepository store;
        QVERIFY(store.open());
        for (const auto& problem : std::as_const(problems)) {
            const auto id = TsumeCollection::positionId(problem.sfen);
            QVERIFY(store.recordAttempt(id));
            QVERIFY(store.recordSolved(id));
        }
        TsumeCollectionDialog window;
        QVERIFY(window.loadFile(file.fileName()));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* filter = window.findChild<TsumeProgressFilterBar*>(QStringLiteral("tsumeProgressFilter"));
        auto* page = window.findChild<QSpinBox*>(QStringLiteral("tsumePageNumber"));
        filter->setCurrentIndex(3); // 正答済みの2ページ目から全問題を初期化する。
        page->setValue(2);
        QCOMPARE(cards(window).size(), 3);
        resetAnswer = confirm ? QMessageBox::Yes : QMessageBox::Cancel;
        window.findChild<QPushButton*>(QStringLiteral("tsumeSettingsToggle"))->setChecked(true);
        auto* button = window.findChild<QPushButton*>(allCollections
            ? QStringLiteral("tsumeResetAllProgress") : QStringLiteral("tsumeResetCollectionProgress"));
        QVERIFY(button && button->isEnabled());
        QVERIFY(!button->autoDefault());
        QTest::mouseClick(button, Qt::LeftButton);
        QVERIFY2(modalError.isEmpty(), qPrintable(modalError));
        QVERIFY(resetConfirmationSeen);
        QVERIFY(resetDefaultsToCancel);
        QCOMPARE(filter->currentIndex(), 3);
        QCOMPARE(cards(window).size(), confirm ? 0 : 3);
        QCOMPARE(page->value(), confirm ? 1 : 2);
        const auto other = TsumeCollection::positionId(problems[4].sfen);
        QCOMPARE(store.progress(other).attempts, confirm && allCollections ? 0 : 1);
        QCOMPARE(store.progress(other).solves, confirm && allCollections ? 0 : 1);
        filter->setCurrentIndex(0);
        QCOMPARE(cards(window).size(), 10);
        for (auto* card : cards(window)) {
            const auto history = card->findChild<QLabel*>(QStringLiteral("cardProgress"))->text();
            if (confirm) QCOMPARE(history, QStringLiteral("まだ"));
            else QCOMPARE(history, QStringLiteral("✓ 正解"));
        }
        for (int i = 0; i < 4; ++i) {
            const auto progress = store.progress(TsumeCollection::positionId(problems[i].sfen));
            QCOMPARE(progress.attempts, confirm ? 0 : 1);
            QCOMPARE(progress.solves, confirm ? 0 : 1);
            QCOMPARE(progress.lastAttempt.isEmpty(), confirm);
            QCOMPARE(progress.lastSolved.isEmpty(), confirm);
        }
        filter->setCurrentIndex(1);
        QCOMPARE(cards(window).size(), confirm ? 10 : 0);
        if (confirm) {
            page->setValue(2);
            QCOMPARE(cards(window).size(), 3);
            page->setValue(1);
            QTRY_VERIFY(cards(window).first()->isVisible());
            QTRY_VERIFY(cards(window).first()->height() >= cards(window).first()->findChild<TsumePositionPreview*>()->height() + 40);
            QTRY_VERIFY(!cards(window).at(0)->geometry().intersects(cards(window).at(2)->geometry()));
            window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-collection-reset.png"));
        }
        window.close();
        TsumeCollectionDialog reopened;
        QVERIFY(reopened.loadFile(file.fileName()));
        reopened.findChild<TsumeProgressFilterBar*>(QStringLiteral("tsumeProgressFilter"))->setCurrentIndex(3);
        QCOMPARE(cards(reopened).size(), confirm ? 0 : 10);
    }
    void resetAllHistoryWithoutCollection()
    {
        TsumeProgressRepository store;
        QVERIFY(store.open());
        const auto id = TsumeCollection::positionId(problems.first().sfen);
        QVERIFY(store.recordAttempt(id));
        TsumeCollectionDialog window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(!window.findChild<QPushButton*>(QStringLiteral("tsumeResetCollectionProgress"))->isEnabled());
        resetAnswer = QMessageBox::Yes;
        window.findChild<QPushButton*>(QStringLiteral("tsumeSettingsToggle"))->setChecked(true);
        QTest::mouseClick(window.findChild<QPushButton*>(QStringLiteral("tsumeResetAllProgress")), Qt::LeftButton);
        QVERIFY(resetConfirmationSeen);
        QCOMPARE(store.progress(id).attempts, 0);
        QVERIFY(cards(window).isEmpty());
    }
    void selectionHistoryAndReturn()
    {
        TsumeCollectionDialog window;
        QVERIFY(window.loadFile(collectionPath()));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* page = window.findChild<QSpinBox*>(QStringLiteral("tsumePageNumber"));
        page->setValue(2);
        solve = true;
        cards(window).first()->click(); // モーダル対局はdriverで解いて一覧へ戻す
        QVERIFY(!timedOut);
        QVERIFY(completed);
        QVERIFY(window.isVisible());
        QCOMPARE(page->value(), 2);
        QCOMPARE(cards(window).first()->property("problemIndex").toInt(), 10);
        QVERIFY(cards(window).first()->findChild<QLabel*>(QStringLiteral("cardProgress"))->text().contains(QStringLiteral("正解")));
        TsumeProgressRepository store;
        QVERIFY(store.open());
        const auto id = TsumeCollection::positionId(problems[0].sfen);
        QCOMPARE(store.progress(id).attempts, 1);
        QCOMPARE(store.progress(id).solves, 1);
        solve = completed = false;
        ticks = 0;
        cards(window).first()->click(); // 再挑戦を途中でやめても正答済みを保持
        QVERIFY(completed && !timedOut);
        QCOMPARE(store.progress(id).attempts, 1); // 1手も指さずに戻れば、挑戦に数えない
        QCOMPARE(store.progress(id).solves, 1);
        QCOMPARE(page->value(), 2);
    }
    void navigateBetweenProblems()
    {
        QFile file(files.filePath(QStringLiteral("four.txt")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        for (int i = 0; i < 4; ++i) file.write(problems[i].sfen.toUtf8() + '\n');
        file.close();
        TsumeProgressRepository store;
        QVERIFY(store.open());
        QVERIFY(store.recordAttempt(TsumeCollection::positionId(problems[1].sfen)));
        SettingsCommon::openSettings().remove(QStringLiteral("TsumePlay/timeout"));
        TsumeCollectionDialog window;
        QVERIFY(window.loadFile(file.fileName()));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* collectionTimeout = window.findChild<QSpinBox*>(QStringLiteral("tsumeCollectionTimeout"));
        QCOMPARE(collectionTimeout->value(), TsumeshogiSettings::CollectionPreferences{}.timeoutSec);
        auto* filter = window.findChild<TsumeProgressFilterBar*>(QStringLiteral("tsumeProgressFilter"));
        filter->setCurrentIndex(1); // 未挑戦: 第2問を除いた3問
        QCOMPARE(cards(window).size(), 3);
        navigating = true;
        navigationDriver.start(20);
        cards(window).first()->click(); // モーダル対局はdriverで前後の問題へ移動して一覧へ戻す
        navigationDriver.stop();
        QVERIFY2(!timedOut, "navigation timed out");
        QVERIFY2(navigationError.isEmpty(), qPrintable(navigationError));
        QVERIFY(completed);
        QCOMPARE(navigationStage, 4);
        QVERIFY(window.isVisible());
        // 対局画面で変えた判定時間（7秒）は一覧の値になり、一覧を閉じると一覧の設定に保存する。
        // 対局画面は判定時間を保存しない
        QCOMPARE(collectionTimeout->value(), 7);
        QVERIFY(!SettingsCommon::openSettings().contains(QStringLiteral("TsumePlay/timeout")));
        // 見ただけの問題は挑戦に数えない（最初の1手で数える）
        for (int i : {0, 2, 3}) QCOMPARE(store.progress(TsumeCollection::positionId(problems[i].sfen)).attempts, 0);
        QCOMPARE(cards(window).size(), 3);
        filter->setCurrentIndex(0);
        QCOMPARE(cards(window).size(), 4);
        window.close();
        QCOMPARE(TsumeshogiSettings::collectionPreferences().timeoutSec, 7);
    }
    void verifiedCollectionSkipsInitialSearch()
    {
        TsumeCollectionDialog window;
        const auto original = QStringLiteral(REPO "/data/tsumeshogi/tsume_13ply_1000_20261001.txt");
        const auto renamed = files.filePath(QStringLiteral("renamed-verified.sfen"));
        QVERIFY(QFile::copy(original, renamed));
        QVERIFY(window.loadFile(renamed));
        QCOMPARE(cards(window).size(), 10);
        // イベントループを進める前に、探索せず確定した手数を表示できる。
        for (auto* card : cards(window)) {
            QCOMPARE(card->findChild<QLabel*>(QStringLiteral("cardLength"))->text(), QStringLiteral("13手詰"));
            QCOMPARE(card->findChild<QLabel*>(QStringLiteral("cardProgress"))->text(), QStringLiteral("まだ"));
        }
        window.findChild<QSpinBox*>(QStringLiteral("tsumePageNumber"))->setValue(100);
        QCOMPARE(cards(window).last()->property("problemIndex").toInt(), 999);
        for (auto* card : cards(window))
            QCOMPARE(card->findChild<QLabel*>(QStringLiteral("cardLength"))->text(), QStringLiteral("13手詰"));
        window.findChild<QPushButton*>(QStringLiteral("tsumeReanalyzePage"))->click();
        for (auto* card : cards(window))
            QVERIFY(card->findChild<QLabel*>(QStringLiteral("cardLength"))->text().contains(QStringLiteral("未検証")));
        QFile changed(renamed);
        QVERIFY(changed.open(QIODevice::Append));
        changed.write("\n# edited\n");
        changed.close();
        QVERIFY(window.loadFile(renamed));
        for (auto* card : cards(window))
            QVERIFY(card->findChild<QLabel*>(QStringLiteral("cardLength"))->text().contains(QStringLiteral("未検証")));
    }
    /// 検証済みの記録に無い長手数の問題集（同梱の31手詰の先頭10問を局面だけにしたもの）も、内蔵の判定で手数が決まる。
    /// 以前は反復深化の探索だけで、長手数の問題の多くが判定時間（5秒）に収まらず「判定不能」になった
    void longCollectionWithoutRecordIsJudged()
    {
        QFile bundled(QStringLiteral(REPO "/data/tsumeshogi/tsume_31ply_1000_20261127.txt"));
        QVERIFY(bundled.open(QIODevice::ReadOnly));
        const auto longProblems = TsumeCollection::parse(QString::fromUtf8(bundled.readAll())).problems;
        QVERIFY(longProblems.size() >= 10);
        QFile file(files.filePath(QStringLiteral("long-positions.txt")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        for (int i = 0; i < 10; ++i) file.write(longProblems[i].sfen.toUtf8() + '\n');
        file.close();

        TsumeCollectionDialog window;
        window.show();
        QVERIFY(window.loadFile(file.fileName()));
        QCOMPARE(cards(window).size(), 10);
        // 局面だけなので、参考手順も検証済みの手数も無い
        QVERIFY(cards(window).last()->findChild<QLabel*>(QStringLiteral("cardLength"))->text()
                != QStringLiteral("31手詰"));
        const auto allJudged = [&]() {
            const auto shown = cards(window);
            return shown.size() == 10 && std::all_of(shown.begin(), shown.end(), [](QPushButton* card) {
                return card->findChild<QLabel*>(QStringLiteral("cardLength"))->text() == QStringLiteral("31手詰");
            });
        };
        QTRY_VERIFY_WITH_TIMEOUT(allJudged(), 60000);
        for (auto* card : cards(window)) QVERIFY(card->isEnabled());
    }
    /// 内蔵の判定に手数の上限は無い。31手より長い問題（33・41・51・59手詰。局面だけのファイル）にも手数が出て、
    /// 対局を始められる。以前は内蔵の判定が31手までで、判定エンジンの名前と案内にもそう書いていた
    void collectionBeyond31PliesIsJudged()
    {
        QFile fixture(QStringLiteral(REPO "/tests/fixtures/tsume_long_positions.sfen"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        const auto longProblems = TsumeCollection::parse(QString::fromUtf8(fixture.readAll())).problems;
        QCOMPARE(longProblems.size(), 4);
        QFile file(files.filePath(QStringLiteral("beyond-31-plies.txt")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        for (const auto& problem : longProblems) file.write(problem.sfen.toUtf8() + '\n');
        file.close();

        TsumeCollectionDialog window;
        window.show();
        auto* engine = window.findChild<QComboBox*>(QStringLiteral("tsumeMateEngine"));
        QVERIFY(engine);
        QCOMPARE(engine->currentText(), QStringLiteral("内蔵の判定"));
        QVERIFY(window.loadFile(file.fileName()));
        QCOMPARE(cards(window).size(), 4);
        const QStringList expected{QStringLiteral("33手詰"), QStringLiteral("41手詰"), QStringLiteral("51手詰"),
                                   QStringLiteral("59手詰")};
        const auto lengths = [&]() {
            QStringList shown;
            for (auto* card : cards(window)) shown.append(card->findChild<QLabel*>(QStringLiteral("cardLength"))->text());
            return shown;
        };
        QTRY_COMPARE_WITH_TIMEOUT(lengths(), expected, 60000);
        for (auto* card : cards(window)) QVERIFY(card->isEnabled());
    }
    void emptyFilterAndNonMate()
    {
        TsumeCollectionDialog window;
        window.show();
        QVERIFY(window.loadFile(collectionPath()));
        window.findChild<TsumeProgressFilterBar*>(QStringLiteral("tsumeProgressFilter"))->setCurrentIndex(3);
        QVERIFY(cards(window).isEmpty());
        QVERIFY(!window.findChild<QSpinBox*>(QStringLiteral("tsumePageNumber"))->isEnabled());
        window.findChild<TsumeProgressFilterBar*>(QStringLiteral("tsumeProgressFilter"))->setCurrentIndex(0);
        QFile file(files.filePath(QStringLiteral("nomate.txt")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("k8/9/9/9/9/9/9/9/9 b - 1\n");
        file.close();
        QVERIFY(window.loadFile(file.fileName()));
        QTRY_VERIFY(!cards(window).first()->isEnabled());
        QVERIFY(cards(window).first()->findChild<QLabel*>(QStringLiteral("cardLength"))->text().contains(QStringLiteral("不詰")));
    }
};

int main(int argc, char** argv)
{
    QTemporaryDir data;
    qputenv("XDG_CONFIG_HOME", data.path().toUtf8());
    qputenv("XDG_DATA_HOME", data.path().toUtf8());
    // 自動保存の棋譜（書類のフォルダ）も隔離する
    qputenv("SHOGIBOARDQ_DATA_HOME", data.path().toUtf8());
    qputenv("XDG_CACHE_HOME", data.path().toUtf8());
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("TsumeCollectionGuiTest"));
    ApplicationFonts::initialize();
    TestTsumeCollectionGui test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_tsume_collection_gui.moc"
