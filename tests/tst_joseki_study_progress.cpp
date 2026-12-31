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
            QVERIFY(repo.recordPositionAttempt(cid, pkey, true)); // 期限の前なので間隔は延びない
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
        QCOMPARE(pm.streak, 1);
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

    /// 期限の来た復習で正解したときだけ間隔が延び、日をあけて 2 回正解すると習得になること
    void intervalGrowsOnlyOnDueReviews()
    {
        QTemporaryDir tmp;
        JosekiStudyProgressRepository repo(tmp.path());
        QVERIFY(repo.open());
        const QString cid = QStringLiteral("c1");
        const QString key = QStringLiteral("k1");
        QDateTime now(QDate(2026, 12, 1), QTime(20, 0));
        repo.setClockForTesting([&now]() { return now; });
        const auto mastery = [&]() { return repo.positionMastery(cid, key); };
        const auto nextDate = [&]() {
            return QDateTime::fromString(mastery().nextReviewAt, Qt::ISODate).toLocalTime().date();
        };

        for (int i = 0; i < 5; ++i) QVERIFY(repo.recordPositionAttempt(cid, key, true));
        QCOMPARE(mastery().attempts, 5);
        QCOMPARE(mastery().streak, 1);
        QCOMPARE(nextDate(), QDate(2026, 12, 2));
        QVERIFY(!repo.isDue(mastery()));
        QVERIFY(!repo.isMastered(mastery()));

        // 前の日より早い時刻でも、予定の日になれば復習できる
        now = QDateTime(QDate(2026, 12, 2), QTime(8, 0));
        QVERIFY(repo.isDue(mastery()));
        QVERIFY(repo.recordPositionAttempt(cid, key, true));
        QCOMPARE(mastery().streak, 2);
        QCOMPARE(nextDate(), QDate(2026, 12, 5));
        QVERIFY(repo.isMastered(mastery()));

        // 期限の前でも、間違えたらすぐ復習の対象に戻り、正解すれば 1 日後からやり直す
        now = QDateTime(QDate(2026, 12, 3), QTime(8, 0));
        QVERIFY(repo.recordPositionAttempt(cid, key, false));
        QVERIFY(repo.isDue(mastery()));
        QVERIFY(!repo.isMastered(mastery()));
        QVERIFY(repo.recordPositionAttempt(cid, key, true));
        QCOMPARE(mastery().streak, 1);
        QCOMPARE(nextDate(), QDate(2026, 12, 4));
        QCOMPARE(repo.coursePositionMastery(cid).value(key).attempts, 8);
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
        QCOMPARE(repo.courseLessonProgress(QStringLiteral("c1")).size(), 0);
        QCOMPARE(repo.courseLessonProgress(QStringLiteral("c2")).size(), 0);
    }

    // 「すべての進捗をリセット」で消すのは定跡のコースだけで、過去の悪手の復習帳の解いた記録は残す
    void resetAllKeepsPracticalCourses()
    {
        QTemporaryDir tmp;
        JosekiStudyProgressRepository repo(tmp.path());
        const QString review =
            QLatin1String(JosekiStudyProgressRepository::kPracticalCoursePrefix) + QStringLiteral("review");
        const QString key = QStringLiteral("k1");
        const QStringList joseki{QStringLiteral("c1"), QStringLiteral("custom:practical")};
        for (const QString& course : joseki + QStringList{review}) {
            QVERIFY(repo.recordPositionAttempt(course, key, true));
        }
        QVERIFY(repo.resetAllProgress());
        for (const QString& course : joseki) QVERIFY(repo.coursePositionMastery(course).isEmpty());
        QCOMPARE(repo.coursePositionMastery(review).value(key).attempts, 1);
    }

    void forgetPositionsLeavesTheOthers()
    {
        QTemporaryDir tmp;
        JosekiStudyProgressRepository repo(tmp.path());
        const QString c1 = QStringLiteral("c1");
        const QString c2 = QStringLiteral("c2");
        for (const QString& key : {QStringLiteral("k1"), QStringLiteral("k2"), QStringLiteral("k3")}) {
            QVERIFY(repo.recordPositionAttempt(c1, key, true));
            QVERIFY(repo.recordPositionAttempt(c2, key, true));
        }
        QVERIFY(repo.forgetPositions(c1, {QStringLiteral("k1"), QStringLiteral("k3"), QStringLiteral("no such key")}));
        QCOMPARE(repo.coursePositionMastery(c1).keys(), QStringList{QStringLiteral("k2")});
        QCOMPARE(repo.coursePositionMastery(c2).size(), 3);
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
