/// @file josekistudyprogressrepository.cpp
/// @brief 定跡学習の進捗・簡易 SRS 履歴リポジトリ実装

#include "josekistudyprogressrepository.h"

#include "apppaths.h"
#include "privatesqlitedb.h"

#include <QDateTime>
#include <QDir>
#include <QSqlError>
#include <QSqlQuery>

namespace {

constexpr int kSchemaVersion = 1;

} // namespace

JosekiStudyProgressRepository::JosekiStudyProgressRepository(const QString& dataDirectory, QObject* parent)
    : QObject(parent)
    , m_dataDirectory(dataDirectory)
{
}

JosekiStudyProgressRepository::~JosekiStudyProgressRepository()
{
    PrivateSqliteDb::closeAndRemove(m_db);
}

QDateTime JosekiStudyProgressRepository::nowUtc() const
{
    return m_clock ? m_clock().toUTC() : QDateTime::currentDateTimeUtc();
}

QString JosekiStudyProgressRepository::nowIsoUtc() const
{
    return nowUtc().toString(Qt::ISODate);
}

bool JosekiStudyProgressRepository::isDue(const PositionMastery& mastery) const
{
    const QDateTime next = QDateTime::fromString(mastery.nextReviewAt, Qt::ISODate);
    return next.isValid() && next.toLocalTime().date() <= nowUtc().toLocalTime().date();
}

int JosekiStudyProgressRepository::srsIntervalDays(int streak)
{
    if (streak <= 0) return 0;
    switch (streak) {
    case 1:  return 1;
    case 2:  return 3;
    case 3:  return 7;
    case 4:  return 14;
    default: return 30;
    }
}

bool JosekiStudyProgressRepository::open()
{
    if (m_db.isOpen()) return true;
    m_error.clear();

    const QString dir = m_dataDirectory.isEmpty() ? AppPaths::dataDirectory() : m_dataDirectory;
    const QString dbPath = QDir(dir).filePath(QStringLiteral("joseki_study.sqlite"));
    m_db = PrivateSqliteDb::createConnection(QStringLiteral("joseki_study_"), dbPath);
    if (!PrivateSqliteDb::openPrivate(m_db, dir, &m_error)) {
        PrivateSqliteDb::closeAndRemove(m_db);
        return false;
    }
    PrivateSqliteDb::configureWal(m_db);
    if (!createTables()) {
        PrivateSqliteDb::closeAndRemove(m_db);
        return false;
    }
    PrivateSqliteDb::ensureSchemaVersion(m_db, kSchemaVersion);
    return true;
}

bool JosekiStudyProgressRepository::createTables()
{
    QSqlQuery q(m_db);
    const QStringList ddl = {
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS lesson_progress ("
            "  course_id TEXT NOT NULL,"
            "  lesson_id TEXT NOT NULL,"
            "  guided_views INTEGER NOT NULL DEFAULT 0,"
            "  drill_attempts INTEGER NOT NULL DEFAULT 0,"
            "  drill_clears INTEGER NOT NULL DEFAULT 0,"
            "  best_accuracy INTEGER NOT NULL DEFAULT 0,"
            "  last_studied TEXT NOT NULL DEFAULT '',"
            "  PRIMARY KEY (course_id, lesson_id)"
            ")"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS position_mastery ("
            "  course_id TEXT NOT NULL,"
            "  position_key TEXT NOT NULL,"
            "  attempts INTEGER NOT NULL DEFAULT 0,"
            "  first_try_correct INTEGER NOT NULL DEFAULT 0,"
            "  streak INTEGER NOT NULL DEFAULT 0,"
            "  next_review_at TEXT NOT NULL DEFAULT '',"
            "  last_attempt TEXT NOT NULL DEFAULT '',"
            "  PRIMARY KEY (course_id, position_key)"
            ")"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_position_mastery_review "
            "  ON position_mastery (course_id, next_review_at)"),
    };
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_error = q.lastError().text();
            return false;
        }
    }
    return true;
}

JosekiStudyProgressRepository::LessonProgress
JosekiStudyProgressRepository::lessonProgress(const QString& courseId, const QString& lessonId)
{
    LessonProgress out;
    if (!open()) return out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT guided_views, drill_attempts, drill_clears, best_accuracy, last_studied "
        "FROM lesson_progress WHERE course_id = ? AND lesson_id = ?"));
    q.addBindValue(courseId);
    q.addBindValue(lessonId);
    if (q.exec() && q.next()) {
        out.guidedViews = q.value(0).toInt();
        out.drillAttempts = q.value(1).toInt();
        out.drillClears = q.value(2).toInt();
        out.bestAccuracy = q.value(3).toInt();
        out.lastStudied = q.value(4).toString();
    }
    return out;
}

QHash<QString, JosekiStudyProgressRepository::LessonProgress>
JosekiStudyProgressRepository::courseLessonProgress(const QString& courseId)
{
    QHash<QString, LessonProgress> result;
    if (!open()) return result;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT lesson_id, guided_views, drill_attempts, drill_clears, best_accuracy, last_studied "
        "FROM lesson_progress WHERE course_id = ?"));
    q.addBindValue(courseId);
    if (q.exec()) {
        while (q.next()) {
            LessonProgress p;
            p.guidedViews = q.value(1).toInt();
            p.drillAttempts = q.value(2).toInt();
            p.drillClears = q.value(3).toInt();
            p.bestAccuracy = q.value(4).toInt();
            p.lastStudied = q.value(5).toString();
            result.insert(q.value(0).toString(), p);
        }
    }
    return result;
}

JosekiStudyProgressRepository::PositionMastery
JosekiStudyProgressRepository::positionMastery(const QString& courseId, const QString& positionKey)
{
    PositionMastery out;
    if (!open()) return out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT attempts, first_try_correct, streak, next_review_at, last_attempt "
        "FROM position_mastery WHERE course_id = ? AND position_key = ?"));
    q.addBindValue(courseId);
    q.addBindValue(positionKey);
    if (q.exec() && q.next()) {
        out.attempts = q.value(0).toInt();
        out.firstTryCorrect = q.value(1).toInt();
        out.streak = q.value(2).toInt();
        out.nextReviewAt = q.value(3).toString();
        out.lastAttempt = q.value(4).toString();
    }
    return out;
}

QHash<QString, JosekiStudyProgressRepository::PositionMastery>
JosekiStudyProgressRepository::coursePositionMastery(const QString& courseId)
{
    QHash<QString, PositionMastery> result;
    if (!open()) return result;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT position_key, attempts, first_try_correct, streak, next_review_at, last_attempt "
        "FROM position_mastery WHERE course_id = ?"));
    q.addBindValue(courseId);
    if (q.exec()) {
        while (q.next()) {
            PositionMastery m;
            m.attempts = q.value(1).toInt();
            m.firstTryCorrect = q.value(2).toInt();
            m.streak = q.value(3).toInt();
            m.nextReviewAt = q.value(4).toString();
            m.lastAttempt = q.value(5).toString();
            result.insert(q.value(0).toString(), m);
        }
    }
    return result;
}

bool JosekiStudyProgressRepository::recordGuidedView(const QString& courseId, const QString& lessonId)
{
    if (courseId.isEmpty() || lessonId.isEmpty() || !open()) return false;
    const QString now = nowIsoUtc();
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO lesson_progress (course_id, lesson_id, guided_views, last_studied) "
        "VALUES (?, ?, 1, ?) "
        "ON CONFLICT(course_id, lesson_id) DO UPDATE SET "
        "  guided_views = guided_views + 1,"
        "  last_studied = excluded.last_studied"));
    q.addBindValue(courseId);
    q.addBindValue(lessonId);
    q.addBindValue(now);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    emit progressChanged(courseId);
    return true;
}

bool JosekiStudyProgressRepository::recordDrillResult(const QString& courseId, const QString& lessonId,
                                                      bool cleared, int accuracyPercent)
{
    if (courseId.isEmpty() || lessonId.isEmpty() || !open()) return false;
    const int clampedAcc = qBound(0, accuracyPercent, 100);
    const int clearInc = cleared ? 1 : 0;
    const QString now = nowIsoUtc();
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO lesson_progress (course_id, lesson_id, drill_attempts, drill_clears, best_accuracy, last_studied) "
        "VALUES (?, ?, 1, ?, ?, ?) "
        "ON CONFLICT(course_id, lesson_id) DO UPDATE SET "
        "  drill_attempts = drill_attempts + 1,"
        "  drill_clears = drill_clears + excluded.drill_clears,"
        "  best_accuracy = CASE WHEN excluded.drill_clears > 0 AND excluded.best_accuracy > best_accuracy "
        "                       THEN excluded.best_accuracy ELSE best_accuracy END,"
        "  last_studied = excluded.last_studied"));
    q.addBindValue(courseId);
    q.addBindValue(lessonId);
    q.addBindValue(clearInc);
    q.addBindValue(cleared ? clampedAcc : 0);
    q.addBindValue(now);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    emit progressChanged(courseId);
    return true;
}

bool JosekiStudyProgressRepository::recordPositionAttempt(const QString& courseId, const QString& positionKey,
                                                          bool firstTryClean)
{
    if (courseId.isEmpty() || positionKey.isEmpty() || !open()) return false;
    const PositionMastery prev = positionMastery(courseId, positionKey);
    const QDateTime nowDt = nowUtc();
    const QString now = nowDt.toString(Qt::ISODate);
    int nextStreak = 0;
    QString nextReview = now;
    if (firstTryClean && prev.attempts > 0 && !isDue(prev)) {
        nextStreak = prev.streak;
        nextReview = prev.nextReviewAt;
    } else if (firstTryClean) {
        nextStreak = prev.streak + 1;
        nextReview = nowDt.addDays(srsIntervalDays(nextStreak)).toString(Qt::ISODate);
    }

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO position_mastery "
        "  (course_id, position_key, attempts, first_try_correct, streak, next_review_at, last_attempt) "
        "VALUES (?, ?, 1, ?, ?, ?, ?) "
        "ON CONFLICT(course_id, position_key) DO UPDATE SET "
        "  attempts = attempts + 1,"
        "  first_try_correct = first_try_correct + excluded.first_try_correct,"
        "  streak = excluded.streak,"
        "  next_review_at = excluded.next_review_at,"
        "  last_attempt = excluded.last_attempt"));
    q.addBindValue(courseId);
    q.addBindValue(positionKey);
    q.addBindValue(firstTryClean ? 1 : 0);
    q.addBindValue(nextStreak);
    q.addBindValue(nextReview);
    q.addBindValue(now);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    emit progressChanged(courseId);
    return true;
}

bool JosekiStudyProgressRepository::forgetPositions(const QString& courseId, const QStringList& positionKeys)
{
    if (courseId.isEmpty() || !open()) return false;
    if (positionKeys.isEmpty()) return true;
    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return false;
    }
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("DELETE FROM position_mastery WHERE course_id = ? AND position_key = ?"));
    q.bindValue(0, courseId);
    for (const QString& key : positionKeys) {
        q.bindValue(1, key);
        if (!q.exec()) {
            m_error = q.lastError().text();
            m_db.rollback();
            return false;
        }
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    emit progressChanged(courseId);
    return true;
}

bool JosekiStudyProgressRepository::resetCourseProgress(const QString& courseId)
{
    if (courseId.isEmpty() || !open()) return false;
    QSqlQuery q1(m_db);
    q1.prepare(QStringLiteral("DELETE FROM lesson_progress WHERE course_id = ?"));
    q1.addBindValue(courseId);
    QSqlQuery q2(m_db);
    q2.prepare(QStringLiteral("DELETE FROM position_mastery WHERE course_id = ?"));
    q2.addBindValue(courseId);
    if (!q1.exec() || !q2.exec()) {
        m_error = q1.lastError().isValid() ? q1.lastError().text() : q2.lastError().text();
        return false;
    }
    emit progressChanged(courseId);
    return true;
}

bool JosekiStudyProgressRepository::resetAllProgress()
{
    if (!open()) return false;
    const QString practicalCourses = QLatin1String(kPracticalCoursePrefix) + QLatin1Char('*');
    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return false;
    }
    for (const QString& sql : {QStringLiteral("DELETE FROM lesson_progress WHERE course_id NOT GLOB ?"),
                               QStringLiteral("DELETE FROM position_mastery WHERE course_id NOT GLOB ?")}) {
        QSqlQuery q(m_db);
        q.prepare(sql);
        q.addBindValue(practicalCourses);
        if (!q.exec()) {
            m_error = q.lastError().text();
            m_db.rollback();
            return false;
        }
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    emit progressReset();
    return true;
}
