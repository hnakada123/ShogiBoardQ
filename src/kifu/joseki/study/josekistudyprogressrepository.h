#ifndef JOSEKISTUDYPROGRESSREPOSITORY_H
#define JOSEKISTUDYPROGRESSREPOSITORY_H

/// @file josekistudyprogressrepository.h
/// @brief 定跡学習の進捗・簡易 SRS 履歴リポジトリ（joseki_study.sqlite 専用）

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <functional>

/**
 * @brief 定跡学習のレッスン進捗・局面習得度（簡易 SRS）を SQLite（joseki_study.sqlite）へ永続化するリポジトリ
 *
 * - PrivateSqliteDb により WAL・busy_timeout=5000ms・PRAGMA user_version・所有者専用権限（0700/0600）を適用
 * - 明示的カラム指定 SQL＋プレースホルダバインドのみ使用
 * - 定跡のコースのほかに、実戦の局面の出題（過去の悪手の復習帳）の記録も、番号が kPracticalCoursePrefix で始まる
 *   別のコースとして置く。定跡学習の「すべての進捗をリセット」はこれを消さない
 */
class JosekiStudyProgressRepository : public QObject
{
    Q_OBJECT

public:
    /// 定跡のコースではない、実戦の局面の出題のコースの番号の先頭
    static constexpr char kPracticalCoursePrefix[] = "practical:";

    /// 1 レッスンの学習状況
    struct LessonProgress {
        int guidedViews = 0;
        int drillAttempts = 0;
        int drillClears = 0;
        int bestAccuracy = 0; ///< 0..100 (%)
        QString lastStudied;  ///< ISO-8601 UTC
    };

    /// 1 局面（正規化 SFEN）の習得度・復習予定
    struct PositionMastery {
        int attempts = 0;
        int firstTryCorrect = 0;
        int streak = 0;       ///< 復習の期限が来るたびに一度で正解した回数（間違えると 0）
        QString nextReviewAt; ///< ISO-8601 UTC
        QString lastAttempt;  ///< ISO-8601 UTC
    };

    explicit JosekiStudyProgressRepository(const QString& dataDirectory = {}, QObject* parent = nullptr);
    ~JosekiStudyProgressRepository() override;

    bool open();
    bool isOpen() const { return m_db.isOpen(); }
    QString error() const { return m_error; }

    LessonProgress lessonProgress(const QString& courseId, const QString& lessonId);
    QHash<QString, LessonProgress> courseLessonProgress(const QString& courseId);
    PositionMastery positionMastery(const QString& courseId, const QString& positionKey);
    /// コースで解いたことのある全局面の習得度（局面のキーから引く）
    QHash<QString, PositionMastery> coursePositionMastery(const QString& courseId);

    bool recordGuidedView(const QString& courseId, const QString& lessonId);
    bool recordDrillResult(const QString& courseId, const QString& lessonId, bool cleared, int accuracyPercent);
    /**
     * @brief 局面の試行を記録し、簡易 SRS の次回推奨復習日時を更新する
     *
     * 一度で正解しても、復習の期限が来る前なら回数だけを数え、間隔は延ばさない
     * （同じ日に何周しても、日をあけて思い出せたことにはならない）。間違えたらすぐ復習の対象に戻す。
     */
    bool recordPositionAttempt(const QString& courseId, const QString& positionKey, bool firstTryClean);

    /// 出題をやめた局面の習得度を消す
    bool forgetPositions(const QString& courseId, const QStringList& positionKeys);
    bool resetCourseProgress(const QString& courseId);
    /// 定跡のすべてのコースの記録を消す（実戦の局面の出題の記録は残す）
    bool resetAllProgress();

    /// 連続正答数（streak >= 1）から次回推奨復習までの日数を返す
    static int srsIntervalDays(int streak);
    /// 習得したとみなす連続正答数（初めての正解と、日をあけた復習での正解）
    static constexpr int kMasteredStreak = 2;
    static bool isMastered(const PositionMastery& mastery) { return mastery.streak >= kMasteredStreak; }
    /// 復習の期限が来ているか（この PC の日付で、予定の日になっていれば期限とする）
    bool isDue(const PositionMastery& mastery) const;

    /// テスト用: 現在時刻を差し替える
    void setClockForTesting(std::function<QDateTime()> clock) { m_clock = std::move(clock); }

signals:
    void progressChanged(const QString& courseId);
    void progressReset();

private:
    bool createTables();
    QDateTime nowUtc() const;
    QString nowIsoUtc() const;

    QSqlDatabase m_db;
    QString m_dataDirectory;
    QString m_error;
    std::function<QDateTime()> m_clock;
};

#endif // JOSEKISTUDYPROGRESSREPOSITORY_H
