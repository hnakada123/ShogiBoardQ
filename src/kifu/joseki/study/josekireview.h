#ifndef JOSEKIREVIEW_H
#define JOSEKIREVIEW_H

/// @file josekireview.h
/// @brief 定跡学習の復習（1 局面 1 問の出題・期限の来た局面の集め方・出題の順番）

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <memory>

#include "josekicoursetypes.h"
#include "josekistudysource.h"
#include "shogiposition.h"

class JosekiStudyProgressRepository;

namespace JosekiReview {

/// 復習で問う 1 局面
struct Item {
    std::shared_ptr<const JosekiStudySource> lesson; ///< 局面の正解・解説を持つ教材
    Position position;                               ///< 学習者の手番の局面
    QString precedingMoveUsi;                        ///< この局面に至った手（開始局面なら空）
};

/**
 * @brief 1 局面だけを問う教材ソース
 *
 * 正解を 1 手指すと終わる。lessonId は空で、レッスンの達成回数には数えない（局面の習得度だけを記録する）。
 */
class QuestionSource final : public JosekiStudySource
{
public:
    explicit QuestionSource(Item item) : m_item(std::move(item)) {}

    QString courseId() const override { return m_item.lesson->courseId(); }
    QString lessonId() const override { return {}; }
    QString courseTitle() const override { return m_item.lesson->courseTitle(); }
    QString lessonTitle() const override { return m_item.lesson->lessonTitle(); }
    QString goalText() const override { return m_item.lesson->goalText(); }
    Turn learnerSide() const override { return m_item.position.sideToMove(); }
    QString startSfen() const override { return m_item.position.toSfen(); }
    QString precedingMoveUsi() const override { return m_item.precedingMoveUsi; }
    QStringList mainLine() const override { return {}; }
    int maxPlies() const override { return 1; }
    std::optional<JosekiPositionNode> positionNode(const QString& key) const override
    {
        return m_item.lesson->positionNode(key);
    }
    bool isGoal(const QString&) const override { return false; }
    QString translate(const QString& key) const override { return m_item.lesson->translate(key); }

private:
    Item m_item;
};

/// コースの中で学習者が手を問われる 1 局面
struct CoursePosition {
    QString key;              ///< 正規化 SFEN（手数なし）
    qsizetype lessonIndex = 0; ///< 最初に出てくるレッスン
    Position position;
    QString precedingMoveUsi;
};

/// コースの中で学習者が手を問われる局面
struct CoursePositions {
    QList<CoursePosition> all;          ///< 本筋と分岐の全局面（重複なし）
    QList<QStringList> mainLineKeys;    ///< レッスンごとの、本筋で手を問われる局面

    static CoursePositions of(const JosekiCourse& course);
};

/// 習得と復習の数
struct Tally {
    int positions = 0; ///< 本筋で手を問われる局面の数
    int mastered = 0;  ///< うち習得した局面の数
    int due = 0;       ///< 復習の期限が来た局面の数（分岐も含む）

    bool isMastered() const { return positions > 0 && mastered == positions; }
};

/// コース 1 つの復習の状況
struct CourseStatus {
    Tally total;
    QList<Tally> lessons;                 ///< レッスンごと（course.lessons と同じ順）
    QList<CoursePosition> duePositions;   ///< 期限の来た局面
    QDateTime nextReview;                 ///< 期限の来ていない局面のうち、いちばん早い復習の日時（なければ無効）

    static CourseStatus of(const JosekiCourse& course, const CoursePositions& positions,
                           JosekiStudyProgressRepository& repository);
};

/// 局面を出題にする
QList<Item> items(const JosekiCourse& course, const QList<CoursePosition>& positions, const QString& localeCode);

/// 出題の順番。間違えた（ヒントを使った）問題は、一度で正解するまで最後にもう一度出す
class Queue
{
public:
    explicit Queue(const QList<Item>& items);

    bool isFinished() const { return m_pending.isEmpty(); }
    /// 今の問題（答え終えて next() を呼ぶ前は、次に出す問題）
    const Item& current() const { return m_pending.first().item; }
    int remaining() const { return static_cast<int>(m_pending.size()); }
    int total() const { return m_total; }
    /// 最初の出題で、間違えずに答えた問題の数
    int firstTryCorrect() const { return m_firstTryCorrect; }
    /// 今の問題に答えて、次の問題へ進む前か
    bool isAnswered() const { return m_answered; }

    void answer(bool clean);
    void next() { m_answered = false; }

private:
    struct Entry {
        Item item;
        bool repeated = false;
    };
    QList<Entry> m_pending;
    int m_total = 0;
    int m_firstTryCorrect = 0;
    bool m_answered = false;
};

} // namespace JosekiReview

#endif // JOSEKIREVIEW_H
