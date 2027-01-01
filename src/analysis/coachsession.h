#ifndef COACHSESSION_H
#define COACHSESSION_H

/// @file coachsession.h
/// @brief 指導盤で1つの局面を考える進行（ヒントの段階・試した手・エンジンの解析）

#include "coachsnapshot.h"
#include "josekideviationanalyzer.h"
#include "movelesson.h"
#include "usiscore.h"

#include <QObject>
#include <QString>
#include <optional>

/**
 * @brief 指導盤のうち、画面の部品によらない進行
 *
 * 使い方は2つ。follow() は表示中の局面での練習で、ヒント → 答えの順に見せ、試した手をエンジンの候補手と比べる。
 * explain() は検討・棋譜解析の手の解説で、エンジンを使わずに始めから答えを見せる。
 * 状態が変わるたびに changed() を出す。画面に出す文は作らない（CoachStatusPresenter）。
 */
class CoachSession : public QObject
{
    Q_OBJECT

public:
    explicit CoachSession(QObject* parent = nullptr);

    /// sfen の局面での練習を始める（出していたヒントや解説は消える）。waiting は相手の手を待っている間
    void follow(const QString& sfen, bool playing, bool waiting);
    /// いまこの局面・この状態の練習をしているか（解説の表示中は false）
    bool isFollowing(const QString& sfen, bool playing, bool waiting) const;
    /// 解析済みの手の解説を始める。other は比べる手（実戦の手）
    void explain(const MoveLesson& candidate, const std::optional<MoveLesson>& other);
    /// 解析をやめ、局面も解説も空にする
    void reset();

    /// 次のヒントを見せる。答えを見せていたら、隠して始めに戻る
    void nextHint();
    void showAnswer();
    /// move を試し、候補手と比べる
    void tryMove(const QString& move);
    void selectCandidate();
    void selectAlternative();
    /// 選んでいる手の、飛車先の受けの例を見せる。例を作れなければ false
    bool showExample();

    QString position() const { return m_sfen; }
    bool isReview() const { return m_review; }
    bool isPlaying() const { return m_playing; }
    bool isWaiting() const { return m_waiting; }
    bool isSearching() const { return m_progress.searching; }
    /// ヒントと答えを求められるか
    bool canAsk() const { return !m_progress.searching && !m_waiting; }
    /// 盤で手を試せるか
    bool canTry() const { return canAsk() && !m_review && !m_sfen.isEmpty(); }

    /// 見せている段階（0 は何も見せていない、1〜3 はヒント、CoachSnapshot::kAnswerLevel は答え）
    int level() const { return m_progress.level; }
    /// 候補手（無ければ nullptr）。ヒントの段階でも答えを持つので、見せてよいかは level で決める
    const MoveLesson* candidate() const;
    /// 候補手と比べる手（試した手・実戦の手。無ければ nullptr）
    const MoveLesson* alternative() const;
    bool isAlternativeSelected() const { return m_progress.alternativeSelected; }
    /// 答えの段階で見せている解説（選んだ手か、その受けの例。ほかの段階では nullptr）
    const MoveLesson* shownLesson() const;
    bool isShowingExample() const { return m_progress.example.has_value(); }

    /// 試した手が候補手と同じだったか
    bool trialMatches() const { return m_progress.trialMatches; }
    /// 候補手と試した手の評価値（指した側から見た値。比べていなければ none）
    UsiScore candidateScore() const { return m_progress.candidateScore; }
    UsiScore trialScore() const { return m_progress.trialScore; }
    /// 解析できなかった理由（失敗していなければ空）
    QString failure() const { return m_progress.failure; }

    /// 現在の状態。文（scoreNote・evidence）は入れない
    CoachSnapshot snapshot() const;

signals:
    /// 練習・解説を始めからやり直した（続けて changed() を出す）
    void restarted();
    void changed();

private:
    /// 1つの局面を始めてからの進み具合。始めるたびに初期値へ戻す
    struct Progress {
        int level = 0;
        bool searching = false;
        QString trial;
        std::optional<MoveLesson> candidate;
        std::optional<MoveLesson> alternative;
        std::optional<MoveLesson> example;
        bool alternativeSelected = false;
        bool trialMatches = false;
        UsiScore candidateScore;
        UsiScore trialScore;
        QString failure;
    };

    void restart(const QString& sfen, bool review, bool playing, bool waiting);
    void showLevel(int level);
    void search(int level, const QString& trial = {});
    void select(bool alternative);
    const MoveLesson* selectedLesson() const;
    void onResult(const JosekiDeviationAnalyzer::Result& result);
    void onFailure(const QString& message);

    JosekiDeviationAnalyzer* m_analyzer;
    QString m_sfen;
    bool m_review = false;
    bool m_playing = false;
    bool m_waiting = false;
    Progress m_progress;
};

#endif // COACHSESSION_H
