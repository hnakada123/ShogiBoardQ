#ifndef MISTAKEDECK_H
#define MISTAKEDECK_H

/// @file mistakedeck.h
/// @brief 過去の悪手の復習帳（mistake_review.sqlite）

#include <QDateTime>
#include <QList>
#include <QSqlDatabase>
#include <QString>

#include "josekistudyprogressrepository.h"
#include "mistakequestion.h"

/**
 * @brief 対局をまたいで覚えておく、自分の悪手の問題集
 *
 * 問題はこのファイルに、解いた記録と次に復習する日（定跡学習と同じ間隔）は JosekiStudyProgressRepository に、
 * コース kCourseId の局面として置く。同じ局面は1問にまとめる（後から入れた解析で中身を書き換える）。
 * 問題は kMaxQuestions 問までで、超えたら古いものから消す。問題を消すときは、解いた記録も消す。
 */
class MistakeDeck
{
public:
    /// 解いた記録を置くコースの番号（JosekiStudyProgressRepository::kPracticalCoursePrefix で始める。定跡学習の
    /// 「すべての進捗をリセット」で消えない）
    static constexpr char kCourseId[] = "practical:mistake_review";
    static constexpr int kMaxQuestions = 1000;

    /// 復習帳の1問
    struct Entry {
        QString key;          ///< 局面のキー（手数なしの SFEN）
        MistakeQuestion question;
        QDateTime addedAt;    ///< 入れた日時（UTC）
        QDateTime nextReview; ///< 次に復習する日時（UTC。まだ解いていなければ無効）
        int attempts = 0;
        bool due = true;      ///< 今日解く問題か（まだ解いていないか、復習の日が来た）
    };

    explicit MistakeDeck(const QString& dataDirectory = {});
    ~MistakeDeck();
    Q_DISABLE_COPY_MOVE(MistakeDeck)

    bool open();
    const QString& error() const { return m_error; }

    /// 問題を入れる。新しく増えた数を返す（すでにある局面は中身を書き換えるだけで数えない。失敗は -1）
    int add(const QList<MistakeQuestion>& questions);
    /// 問題と、その解いた記録を消す
    bool remove(const QStringList& keys);
    int count();

    /// すべての問題。今日解く問題が先（復習の日が来た問題を古い順、まだ解いていない問題を新しい順）で、
    /// その後に、復習の日の近い順
    QList<Entry> entries();

    /// 解いた記録の置き場所（出題する画面に渡す）
    JosekiStudyProgressRepository* progress() { return &m_progress; }

private:
    bool createTables();
    bool trim();

    QSqlDatabase m_db;
    QString m_dataDirectory;
    QString m_error;
    JosekiStudyProgressRepository m_progress;
};

#endif // MISTAKEDECK_H
