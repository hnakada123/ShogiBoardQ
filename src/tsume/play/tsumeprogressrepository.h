#ifndef TSUMEPROGRESSREPOSITORY_H
#define TSUMEPROGRESSREPOSITORY_H

/// @file tsumeprogressrepository.h
/// @brief 詰将棋の挑戦・正答履歴リポジトリ（tsume_progress.sqlite 専用）

#include <QDate>
#include <QHash>
#include <QObject>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

/**
 * @brief 詰将棋の挑戦・正答履歴を SQLite（tsume_progress.sqlite）へ永続化するリポジトリ
 *
 * - WAL モード・busy_timeout=5000ms・PRAGMA user_version によるスキーマ版管理
 * - 明示的カラム指定 SQL のみを使用
 * - 履歴が更新・リセットされたときに progressChanged / progressReset シグナルを発火する
 */
class TsumeProgressRepository : public QObject
{
    Q_OBJECT

public:
    struct Progress {
        int attempts = 0;
        int solves = 0;
        QString lastAttempt;
        QString lastSolved;

        /// 挑戦状況の表記（問題一覧の絞り込みと同じ語。「正解 ／ 挑戦N回・正解M回」「未正解 ／ 挑戦N回」「まだ」）
        QString text() const;
    };

    explicit TsumeProgressRepository(const QString& dataDirectory = {}, QObject* parent = nullptr);
    ~TsumeProgressRepository() override;

    bool open();
    bool isOpen() const { return m_db.isOpen(); }
    QString error() const { return m_error; }

    Progress progress(const QString& id);
    QHash<QString, Progress> progress(const QStringList& ids);
    bool recordAttempt(const QString& id);
    /// 正答を記録する。elapsedMs は問題を出してから詰ませるまでの時間（kMaxElapsedMs で頭打ち）
    bool recordSolved(const QString& id, qint64 elapsedMs = 0);
    bool resetProgress(const QStringList& ids);
    bool resetAllProgress();

    // --- 日ごとの記録（その日に最初に正答したときだけを1件残す） ---

    static constexpr qint64 kMaxElapsedMs = 60 * 60 * 1000;
    struct DaySolve {
        qint64 elapsedMs = 0;
        bool first = false; ///< その問題を初めて正答した
    };
    /// day（利用者の日付）に正答した問題
    QHash<QString, DaySolve> solvedOn(QDate day);
    /// 1題でも正答した日が today まで（今日まだなら昨日まで）続いている日数
    int solveStreak(QDate today);

signals:
    void progressChanged(const QString& id);
    void progressReset();

private:
    bool record(const QString& id, bool solved);
    bool recordDay(const QString& id, qint64 elapsedMs);

    QSqlDatabase m_db;
    QString m_dataDirectory;
    QString m_error;
};

#endif // TSUMEPROGRESSREPOSITORY_H
