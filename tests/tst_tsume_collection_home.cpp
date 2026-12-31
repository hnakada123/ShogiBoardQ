/// @file tst_tsume_collection_home.cpp
/// @brief 付属の詰将棋問題集と、問題一覧の上段（続きから解く・手数の選択）のテスト

#include <QtTest>

#include <QAction>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>

#include "gamesettings.h"
#include "settingscommon.h"
#include "shogiview.h"
#include "tsumebundledcollections.h"
#include "tsumecollection.h"
#include "tsumecollectiondialog.h"
#include "tsumecollectionsession.h"
#include "tsumegamesession.h"
#include "tsumeplaydialog.h"
#include "tsumeprogressfilterbar.h"
#include "tsumeprogressrepository.h"
#include "tsumeshogisettings.h"

class TestTsumeCollectionHome : public QObject
{
    Q_OBJECT

    template <typename T>
    static T* child(const QWidget& window, const char* name)
    {
        return window.findChild<T*>(QLatin1String(name));
    }

    static QStringList problemIds(int plies)
    {
        const auto read = TsumeCollectionSession::readFile(TsumeBundledCollections::pathFor(plies));
        return read.parsed.positionIds;
    }

    /// 開いた解く画面の問題の番号の文を読んで閉じる
    struct PlayProbe {
        QString header;
        QTimer timer;
        PlayProbe()
        {
            QObject::connect(&timer, &QTimer::timeout, &timer, [this]() {
                auto* play = qobject_cast<TsumePlayDialog*>(QApplication::activeModalWidget());
                if (!play) return;
                header = play->findChild<QLabel*>(QStringLiteral("tsumeHeader"))->text();
                play->close();
            });
            timer.start(20);
        }
    };

private slots:
    void init()
    {
        QVERIFY(SettingsCommon::resetAllSettings());
        TsumeBundledCollections::setDirectoryOverride(QStringLiteral(SOURCE_DIR "/data/tsumeshogi"));
        TsumeProgressRepository store;
        QVERIFY(store.open() && store.resetAllProgress());
    }

    /// 付属の問題集は手数の順に並び、設定には場所によらない名前で覚える
    void bundledCollections()
    {
        const QList<TsumeBundledCollections::Entry> entries = TsumeBundledCollections::list();
        QCOMPARE(entries.size(), 34);
        QCOMPARE(entries.constFirst().plies, 3);
        QCOMPARE(entries.constLast().plies, 69);
        for (const auto& entry : entries) QCOMPARE(entry.count, 1000);
        const QString path = TsumeBundledCollections::pathFor(5);
        QCOMPARE(TsumeBundledCollections::pliesOf(path), 5);
        QCOMPARE(TsumeBundledCollections::storedName(path), QStringLiteral("bundled:5"));
        QCOMPARE(TsumeBundledCollections::resolve(QStringLiteral("bundled:5")), path);
        QVERIFY(TsumeBundledCollections::resolve(QStringLiteral("bundled:4")).isEmpty());

        // 付属のフォルダの外の同じ名前のファイルは、利用者のファイルとして扱う
        QTemporaryDir directory;
        const QString copy = directory.filePath(QFileInfo(path).fileName());
        QVERIFY(QFile::copy(path, copy));
        QCOMPARE(TsumeBundledCollections::pliesOf(copy), 0);
        QCOMPARE(TsumeBundledCollections::storedName(copy), copy);
        QCOMPARE(TsumeBundledCollections::resolve(copy), copy);

        TsumeBundledCollections::setDirectoryOverride(directory.filePath(QStringLiteral("none")));
        QVERIFY(TsumeBundledCollections::list().isEmpty());
        QVERIFY(TsumeBundledCollections::pathFor(3).isEmpty());
    }

    /// 初めて開くと、ファイルを選ばなくても付属の3手詰が並ぶ。手数を選ぶと替わり、次に開くと同じ問題集に戻る
    void opensBundledCollectionFirst()
    {
        {
            TsumeCollectionDialog window;
            window.show();
            auto* name = child<QLabel>(window, "tsumeCollectionName");
            QTRY_COMPARE(name->text(), QStringLiteral("3手詰"));
            QCOMPARE(child<QLabel>(window, "tsumeResumeTarget")->text(), QStringLiteral("3手詰 第1問"));
            QCOMPARE(child<QPushButton>(window, "tsumeResumeProblem")->text(), QStringLiteral("解き始める"));
            QVERIFY(child<QPushButton>(window, "tsumePlies3")->isChecked());

            child<QPushButton>(window, "tsumePlies7")->click();
            QTRY_COMPARE(name->text(), QStringLiteral("7手詰"));
            QVERIFY(child<QPushButton>(window, "tsumePlies7")->isChecked());
            QVERIFY(!child<QPushButton>(window, "tsumePlies3")->isChecked());

            // 長い手数は1つのボタンにまとめ、メニューから選ぶ。選んだ後は、開いている手数をボタンに出す
            auto* group = child<QPushButton>(window, "tsumePlies13");
            QCOMPARE(group->text(), QStringLiteral("13〜19手詰"));
            QCOMPARE(group->menu()->actions().size(), 4);
            group->menu()->actions().at(1)->trigger();
            QTRY_COMPARE(name->text(), QStringLiteral("15手詰"));
            QCOMPARE(group->text(), QStringLiteral("15手詰"));
            QVERIFY(group->isChecked());
            window.close();
        }
        QCOMPARE(TsumeshogiSettings::collectionPreferences().lastFile, QStringLiteral("bundled:15"));
        TsumeCollectionDialog reopened;
        reopened.show();
        QTRY_COMPARE(child<QLabel>(reopened, "tsumeCollectionName")->text(), QStringLiteral("15手詰"));
    }

    /// 続きから解く: 最後に挑戦した問題が解けていなければその問題、解けていれば次のまだ解けていない問題
    void resumeFollowsProgress()
    {
        const QStringList ids = problemIds(3);
        TsumeProgressRepository store;
        QVERIFY(store.open());
        TsumeCollectionSession session;
        QString error;
        QList<int> invalid;
        QVERIFY(session.load(TsumeBundledCollections::pathFor(3), &error, &invalid));
        QCOMPARE(session.lastAttempted(), -1);
        QCOMPARE(session.resumeIndex(), 0);

        QVERIFY(store.recordAttempt(ids.at(4)));
        session.refreshProgress();
        QCOMPARE(session.lastAttempted(), 4);
        QCOMPARE(session.resumeIndex(), 4);

        QTest::qWait(5);   // 記録の時刻はミリ秒の単位
        QVERIFY(store.recordSolved(ids.at(4)) && store.recordAttempt(ids.at(5)) && store.recordSolved(ids.at(5)));
        QTest::qWait(5);
        QVERIFY(store.recordAttempt(ids.at(4)) && store.recordSolved(ids.at(4)));
        session.refreshProgress();
        QCOMPARE(session.resumeIndex(), 6);
        const std::array<int, 4> counts = session.filterCounts();
        QCOMPARE(counts.at(0), 1000);
        QCOMPARE(counts.at(1), 998);
        QCOMPARE(counts.at(2), 0);
        QCOMPARE(counts.at(3), 2);
    }

    /// 今日の詰将棋: 日付で決まり、解いても入れ替わらず、前の日までに正答した問題は選ばない
    void dailyProblemsAreStable()
    {
        const QStringList ids = problemIds(3);
        TsumeProgressRepository store;
        QVERIFY(store.open());
        TsumeCollectionSession session;
        QString error;
        QList<int> invalid;
        QVERIFY(session.load(TsumeBundledCollections::pathFor(3), &error, &invalid));
        const QDate today = QDate::currentDate();
        const TsumeCollectionSession::Daily first = session.daily(today);
        QCOMPARE(first.problems.size(), TsumeCollectionSession::kDailyProblems);
        QCOMPARE(first.remaining, first.problems);
        QCOMPARE(first.streakDays, 0);
        QCOMPARE(session.daily(today).problems, first.problems);
        QVERIFY(session.daily(today.addDays(1)).problems != first.problems);

        QVERIFY(store.recordAttempt(ids.at(first.problems.at(1))));
        QVERIFY(store.recordSolved(ids.at(first.problems.at(1)), 42000));
        QVERIFY(store.recordSolved(ids.at(first.problems.at(1)), 1000));   // その日の2回目は時間を変えない
        QVERIFY(store.recordSolved(ids.at(first.problems.at(3)), 20000));
        session.refreshProgress();
        const TsumeCollectionSession::Daily solved = session.daily(today);
        QCOMPARE(solved.problems, first.problems);
        QCOMPARE(solved.remaining, (QList<int>{first.problems.at(0), first.problems.at(2), first.problems.at(4)}));
        QCOMPARE(solved.averageSec, 31);
        QCOMPARE(solved.streakDays, 1);
        // 翌日はまだ解いていなくても続いている。1日あけると途切れる
        QCOMPARE(store.solveStreak(today.addDays(1)), 1);
        QCOMPARE(store.solveStreak(today.addDays(2)), 0);
        const TsumeCollectionSession::Daily tomorrow = session.daily(today.addDays(1));
        QVERIFY(!tomorrow.problems.contains(first.problems.at(1)));

        QVERIFY(store.resetAllProgress());
        QCOMPARE(store.solveStreak(today), 0);
    }

    /// 「今日の5問を解く」は、まだ解いていない問題から順に出す
    void dailyButtonPlaysRemaining()
    {
        const QStringList ids = problemIds(3);
        TsumeProgressRepository store;
        QVERIFY(store.open());
        TsumeCollectionDialog window;
        QVERIFY(window.loadFile(TsumeBundledCollections::pathFor(3)));
        window.show();
        auto* daily = child<QPushButton>(window, "tsumeDailyProblems");
        QCOMPARE(daily->text(), QStringLiteral("今日の5問を解く"));
        TsumeCollectionSession session;
        QString error;
        QList<int> invalid;
        QVERIFY(session.load(TsumeBundledCollections::pathFor(3), &error, &invalid));
        const QList<int> problems = session.daily(QDate::currentDate()).problems;
        PlayProbe probe;
        daily->click();
        QVERIFY2(probe.header.startsWith(QStringLiteral("第%1問").arg(problems.constFirst() + 1)), qPrintable(probe.header));
        window.close();

        QVERIFY(store.recordSolved(ids.at(problems.constFirst()), 65000));
        TsumeCollectionDialog reopened;
        QVERIFY(reopened.loadFile(TsumeBundledCollections::pathFor(3)));
        QCOMPARE(child<QPushButton>(reopened, "tsumeDailyProblems")->text(), QStringLiteral("残り4問を解く"));
        const QString status = child<QLabel>(reopened, "tsumeDailyStatus")->text();
        QVERIFY2(status.contains(QStringLiteral("1/5問 正解")) && status.contains(QStringLiteral("平均 1分5秒"))
                     && status.contains(QStringLiteral("1日連続")), qPrintable(status));
        probe.header.clear();
        child<QPushButton>(reopened, "tsumeDailyProblems")->click();
        QVERIFY2(probe.header.startsWith(QStringLiteral("第%1問").arg(problems.at(1) + 1)), qPrintable(probe.header));
    }

    /// 「続きから解く」は、絞り込みで隠れている問題でも開く。ランダムは、まだ正解していない問題から選ぶ
    void resumeAndRandomOpenProblem()
    {
        const QStringList ids = problemIds(3);
        TsumeProgressRepository store;
        QVERIFY(store.open());
        for (int i = 0; i < 30; ++i) QVERIFY(store.recordAttempt(ids.at(i)) && store.recordSolved(ids.at(i)));
        TsumeCollectionDialog window;
        QVERIFY(window.loadFile(TsumeBundledCollections::pathFor(3)));
        window.show();
        auto* filter = child<TsumeProgressFilterBar>(window, "tsumeProgressFilter");
        filter->setCurrentIndex(3);
        auto* resume = child<QPushButton>(window, "tsumeResumeProblem");
        QCOMPARE(resume->text(), QStringLiteral("続きから解く"));
        QVERIFY(child<QLabel>(window, "tsumeResumeTarget")->text().endsWith(QStringLiteral("第31問")));

        PlayProbe probe;
        resume->click();
        QVERIFY2(probe.header.startsWith(QStringLiteral("第31問")), qPrintable(probe.header));
        QCOMPARE(filter->currentIndex(), 0);

        probe.header.clear();
        child<QPushButton>(window, "tsumeRandomProblem")->click();
        const int number = probe.header.section(QStringLiteral("問"), 0, 0).mid(1).toInt();
        QVERIFY2(number > 30 && number <= 1000, qPrintable(probe.header));
        // 1手も指していないので、挑戦に数えない
        TsumeProgressRepository after;
        QVERIFY(after.open());
        QCOMPARE(after.progress(ids.at(30)).attempts, 0);
    }

    /// 解く画面で保存した棋譜のファイルは、問題一覧を開いた側に知らせる（「最近開いた棋譜」・棋譜ライブラリ）
    void savedKifuIsAnnounced()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        GameSettings::lastKifuSaveDirectory.set(dir.path());
        TsumeCollectionDialog window;
        QVERIFY(window.loadFile(TsumeBundledCollections::pathFor(3)));
        window.show();
        QSignalSpy saved(&window, &TsumeCollectionDialog::kifuSaved);
        QTimer timer;
        bool clicked = false;
        connect(&timer, &QTimer::timeout, &timer, [&]() {
            QWidget* modal = QApplication::activeModalWidget();
            if (auto* file = qobject_cast<QFileDialog*>(modal)) {
                QMetaObject::invokeMethod(file, "accept");
                return;
            }
            auto* play = qobject_cast<TsumePlayDialog*>(modal);
            if (!play) return;
            if (!saved.isEmpty()) {
                play->close();
                return;
            }
            auto* save = play->findChild<QPushButton*>(QStringLiteral("tsumeSaveKifu"));
            auto* solution = play->findChild<QPushButton*>(QStringLiteral("tsumeShowSolution"));
            // ダイアログの間もこのタイマーが動くように、押すのは別の回にする
            if (save->isVisible() && save->isEnabled()) {
                if (!clicked) QTimer::singleShot(0, save, &QPushButton::click);
                clicked = true;
            } else if (solution->isVisible() && solution->isEnabled()) {
                solution->click();
            }
        });
        QTimer::singleShot(20000, &window, []() {
            if (QWidget* modal = QApplication::activeModalWidget()) modal->close();
        });
        timer.start(20);
        child<QPushButton>(window, "tsumeResumeProblem")->click();
        QCOMPARE(saved.count(), 1);
        const QString path = saved.constFirst().constFirst().toString();
        QCOMPARE(QFileInfo(path).absolutePath(), QFileInfo(dir.path()).absoluteFilePath());
        QVERIFY(QFile::exists(path));
    }

    void cleanupTestCase()
    {
        TsumeBundledCollections::setDirectoryOverride({});
    }
};

QTEST_MAIN(TestTsumeCollectionHome)
#include "tst_tsume_collection_home.moc"
