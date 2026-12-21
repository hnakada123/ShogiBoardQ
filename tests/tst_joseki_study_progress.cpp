/// @file tst_joseki_study_progress.cpp
/// @brief 定跡学習 SQLite 進捗リポジトリ（永続化・簡易 SRS・リセット・セキュリティ）の単体テスト

#include <QtTest>

#include "josekistudyprogressrepository.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

class TestJosekiStudyProgress : public QObject
{
    Q_OBJECT

private slots:
    void persistsLessonAndPositionMasteryAcrossReopen()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString cid = QStringLiteral("castle_mino");
        const QString lid = QStringLiteral("hon_mino");
        const QString pkey = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w -");

        {
            JosekiStudyProgressRepository repo(tmp.path());
            QVERIFY(repo.open());
            QVERIFY(repo.recordGuidedView(cid, lid));
            QVERIFY(repo.recordDrillResult(cid, lid, true, 85));
            QVERIFY(repo.recordDrillResult(cid, lid, true, 100));
            QVERIFY(repo.recordDrillResult(cid, lid, true, 70)); // bestAccuracy は 100 を維持
            QVERIFY(repo.recordPositionAttempt(cid, pkey, true));
            QVERIFY(repo.recordPositionAttempt(cid, pkey, true));
        }

        // 別インスタンスで再オープンしても値が維持されること
        JosekiStudyProgressRepository repo2(tmp.path());
        QVERIFY(repo2.open());
        const auto lp = repo2.lessonProgress(cid, lid);
        QCOMPARE(lp.guidedViews, 1);
        QCOMPARE(lp.drillAttempts, 3);
        QCOMPARE(lp.drillClears, 3);
        QCOMPARE(lp.bestAccuracy, 100);
        QVERIFY(!lp.lastStudied.isEmpty());

        const auto pm = repo2.positionMastery(cid, pkey);
        QCOMPARE(pm.attempts, 2);
        QCOMPARE(pm.firstTryCorrect, 2);
        QCOMPARE(pm.streak, 2);
        QVERIFY(!pm.nextReviewAt.isEmpty());

        // 誤答すると streak が 0 に戻る
        QVERIFY(repo2.recordPositionAttempt(cid, pkey, false));
        const auto pmAfterMiss = repo2.positionMastery(cid, pkey);
        QCOMPARE(pmAfterMiss.attempts, 3);
        QCOMPARE(pmAfterMiss.streak, 0);

        // コース単位リセット
        QVERIFY(repo2.resetCourseProgress(cid));
        QCOMPARE(repo2.lessonProgress(cid, lid).drillClears, 0);
        QCOMPARE(repo2.positionMastery(cid, pkey).attempts, 0);
    }

    void srsIntervalsGrowMonotonically()
    {
        QCOMPARE(JosekiStudyProgressRepository::srsIntervalDays(0), 0);
        QCOMPARE(JosekiStudyProgressRepository::srsIntervalDays(1), 1);
        QCOMPARE(JosekiStudyProgressRepository::srsIntervalDays(2), 3);
        QCOMPARE(JosekiStudyProgressRepository::srsIntervalDays(3), 7);
        QCOMPARE(JosekiStudyProgressRepository::srsIntervalDays(4), 14);
        QCOMPARE(JosekiStudyProgressRepository::srsIntervalDays(5), 30);
        QCOMPARE(JosekiStudyProgressRepository::srsIntervalDays(10), 30);
    }

    void resetAllClearsMultipleCourses()
    {
        QTemporaryDir tmp;
        JosekiStudyProgressRepository repo(tmp.path());
        QVERIFY(repo.open());
        QVERIFY(repo.recordDrillResult(QStringLiteral("c1"), QStringLiteral("l1"), true, 100));
        QVERIFY(repo.recordDrillResult(QStringLiteral("c2"), QStringLiteral("l1"), true, 90));
        QVERIFY(repo.resetAllProgress());
        QCOMPARE(repo.courseSummary(QStringLiteral("c1")).clearedLessons, 0);
        QCOMPARE(repo.courseSummary(QStringLiteral("c2")).clearedLessons, 0);
    }

#ifndef Q_OS_WIN
    void refusesSymlinkDatabaseFile()
    {
        QTemporaryDir tmp;
        const QString decoy = QDir(tmp.path()).filePath(QStringLiteral("decoy.sqlite"));
        QFile f(decoy);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        const QString linkPath = QDir(tmp.path()).filePath(QStringLiteral("joseki_study.sqlite"));
        QVERIFY(QFile::link(decoy, linkPath));

        JosekiStudyProgressRepository repo(tmp.path());
        QVERIFY(!repo.open());
    }
#endif
};

QTEST_MAIN(TestJosekiStudyProgress)
#include "tst_joseki_study_progress.moc"
