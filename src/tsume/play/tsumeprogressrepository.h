#ifndef TSUMEPROGRESSREPOSITORY_H
#define TSUMEPROGRESSREPOSITORY_H

/// @file tsumeprogressrepository.h
/// @brief 詰将棋の挑戦・正答履歴リポジトリ（tsume_progress.sqlite 専用）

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

        /// 挑戦状況の表記（「正答済み ／ 挑戦N回・正答M回」「挑戦済み・未正答 ／ 挑戦N回」「未挑戦」）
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
    bool recordSolved(const QString& id);
    bool resetProgress(const QStringList& ids);
    bool resetAllProgress();

signals:
    void progressChanged(const QString& id);
    void progressReset();

private:
    bool record(const QString& id, bool solved);

    QSqlDatabase m_db;
    QString m_dataDirectory;
    QString m_error;
};

#endif // TSUMEPROGRESSREPOSITORY_H
