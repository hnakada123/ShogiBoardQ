#ifndef JOSEKISTUDYCOORDINATOR_H
#define JOSEKISTUDYCOORDINATOR_H

/// @file josekistudycoordinator.h
/// @brief 定跡学習の進行（教材・復習の出題・相手の応手の間・反撃の再生・定跡外の手の解析）を受け持つ

#include "josekicoursetypes.h"
#include "josekideviationanalyzer.h"
#include "josekirefutationreplay.h"
#include "josekireview.h"
#include "josekistudysession.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <memory>
#include <optional>

class JosekiStudyProgressRepository;

/**
 * @brief 学習画面のうち、画面の部品によらない進行
 *
 * 1 レッスン・1 問の中の状態は JosekiStudySession（session()）が持つ。ここは、どの教材を出すか、復習の順番、
 * 相手の応手までの間、反撃手順の再生、定跡外の手の解析を持ち、それらを合わせた盤の局面と操作できるものを知らせる。
 */
class JosekiStudyCoordinator : public QObject
{
    Q_OBJECT

public:
    /// 教材の出どころ
    enum class Origin {
        Course,         ///< 定跡コースのレッスン
        Book,           ///< 手持ちの定跡ファイル
        DueReview,      ///< 今日の復習（コースをまたいで出題する）
        PracticalDrill, ///< 棋譜解析からの実戦やり直しドリル（棋譜解析の結果のドリルと、過去の悪手の復習帳。解いた記録は復習帳だけが付ける）
    };

    /// 画面の操作のうち、今できるもの
    struct ControlStates {
        // 解説モードの手順
        bool first = false;
        bool previous = false;
        bool next = false;
        bool last = false;
        // ドリルモード
        bool hint = false;
        bool restart = false;
        bool analyze = false;
        // 手順を1手ずつ送るキー（解説の手順・反撃の再生・復習の次の問題）
        bool stepBackKey = false;
        bool stepForwardKey = false;
        // レッスン・問題を終えたときの次の操作
        bool startDrill = false;
        bool nextLesson = false;
        bool nextQuestion = false;
        bool leaveReview = false;
        qsizetype retryMissed = 0; ///< 解き直せる問題の数（0 なら解き直しを勧めない）
    };

    explicit JosekiStudyCoordinator(QObject* parent = nullptr);
    ~JosekiStudyCoordinator() override;

    // --- 教材を始める ---
    /// コースの lessonId のレッスンを解説モードで始める（見つからなければ最初のレッスン）
    void startCourse(const JosekiCourse& course, const QString& lessonId,
                     JosekiStudyProgressRepository* progressRepo, const QString& localeCode);
    void startBook(std::unique_ptr<JosekiStudySource> source, JosekiStudyProgressRepository* progressRepo,
                   JosekiStudySession::Mode mode);
    /// 今日の復習を始める。1 局面 1 問で出題し、間違えた問題は最後にもう一度出す
    void startDueReview(const QList<JosekiReview::Item>& items, JosekiStudyProgressRepository* progressRepo);
    /// 実戦の悪手のやり直しドリルを始める（1 局面 1 問で出題する。解いた記録は progressRepo があるときだけ付ける）
    void startPracticalDrill(const QList<JosekiReview::Item>& items,
                             JosekiStudyProgressRepository* progressRepo = nullptr);
    /// 相手の応手の待ちと解析をやめる（画面を閉じるとき）
    void stopBackgroundWork();

    // --- 状態 ---
    JosekiStudySession* session() const { return m_session; }
    Origin origin() const { return m_origin; }
    const JosekiCourse& course() const { return m_course; }
    int lessonIndex() const { return m_lessonIndex; }
    bool hasNextLesson() const;
    /// 出題中の復習（復習していなければ nullptr）
    const JosekiReview::Queue* review() const { return m_review ? &*m_review : nullptr; }
    const JosekiRefutationReplay& refutation() const { return m_refutation; }
    /// 定跡外の手の解析の結果（なければ nullptr）
    const JosekiDeviationAnalyzer::Result* analysis() const { return m_analysis ? &*m_analysis : nullptr; }
    /// 解析で分かったおすすめの手を、まだ見せていないか（答えになることが多いので、見るかは利用者が決める）
    bool hasUnrevealedBestMove() const;
    bool isAnalyzerAvailable() const { return m_analyzer->isAvailable(); }
    /// 盤で自分の手を指せるか
    bool acceptsBoardInput() const { return !m_refutation.isActive() && m_session->acceptsLearnerMove(); }
    ControlStates controlStates() const;

    void setAutoAnalyze(bool enabled) { m_autoAnalyze = enabled; }
    /// テスト用: 解析に使うエンジンと考える時間を差し替える
    void setAnalyzerEngine(const QString& enginePath, int thinkMs);

public slots:
    void selectLesson(int index);
    void goToNextLesson();
    void setMode(JosekiStudySession::Mode mode);
    void restart();

    // 解説モード
    void goFirst();
    void goPrevious();
    void goNext();
    void goLast();
    void seekPly(int ply);
    void enterDetour(const QString& usiMove);
    void leaveDetour();
    void stepBack();
    void stepForward();

    // ドリルモード
    /// 自分の手を判定する（正解なら true）
    bool submitMove(const UsiMove& move);
    void analyzeOffBookMove();
    void revealBestMove();

    // 復習
    void retryMissed();
    void goToNextQuestion();
    void leaveReview();

    // 反撃手順の再生
    void playRefutation();
    void refutationBack();
    void refutationForward();
    /// 再生をやめて、学習の局面を盤に戻す
    void leaveRefutation();

signals:
    /// 出す教材（レッスン・復習の問題）が替わった
    void sourceChanged();
    /// 盤に出す局面が替わった（反撃の再生の局面も含む）
    void boardChanged(const QString& sfen, const QString& lastMoveUsi, bool playSound);
    void feedbackChanged(const JosekiStudySession::Feedback& feedback);
    /// 操作できるもの・成績・分岐の候補が替わった
    void stateChanged();
    /// レッスンか復習の問題を終えた
    void lessonCompleted();
    void analysisStarted();
    void analysisReady(const JosekiDeviationAnalyzer::Result& result);
    void analysisFailed(const QString& reason);

private slots:
    void onSessionBoardUpdated(const QString& sfen, const QString& lastMoveUsi, bool playSound);
    void onSessionFeedbackChanged(const JosekiStudySession::Feedback& feedback);
    void onOpponentReplyPending();
    void onReplyTimeout();
    void onSessionLessonCompleted();
    void onAnalysisStarted();
    void onAnalysisReady(const JosekiDeviationAnalyzer::Result& result);
    void onAnalysisFailed(const QString& reason);

private:
    /// 今の局面に付いた一時的なもの（応手の待ち・定跡外の手とその解析・反撃の再生）をすべてやめる。
    /// 教材・モード・問題を替える前に必ず呼ぶ
    void resetTransientState();
    void clearOffBookMove();
    void showSource(std::shared_ptr<const JosekiStudySource> source);
    void showQuestion();
    bool canGoToNextQuestion() const;
    void showRefutationPosition(bool playSound);

    JosekiStudySession* m_session = nullptr;
    JosekiDeviationAnalyzer* m_analyzer = nullptr;
    JosekiStudyProgressRepository* m_progressRepo = nullptr;
    QTimer m_replyTimer; ///< 相手がすぐに応じると自分の手が見えないので、少し間を置く

    Origin m_origin = Origin::Course;
    JosekiCourse m_course;
    QString m_localeCode;
    int m_lessonIndex = 0;

    std::optional<JosekiReview::Queue> m_review;
    /// 「間違えた手をもう一度」を終えて戻るレッスン（ほかでは空）
    std::shared_ptr<const JosekiStudySource> m_lessonToResume;

    JosekiRefutationReplay m_refutation;

    // 最後に指した定跡外の手（なければ空）と、その解析
    QString m_offBookBeforeSfen;
    QString m_offBookMoveUsi;
    std::optional<JosekiDeviationAnalyzer::Result> m_analysis;
    bool m_bestMoveRevealed = false;
    bool m_autoAnalyze = false;
};

#endif // JOSEKISTUDYCOORDINATOR_H
