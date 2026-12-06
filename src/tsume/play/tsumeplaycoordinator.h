#ifndef TSUMEPLAYCOORDINATOR_H
#define TSUMEPLAYCOORDINATOR_H

/// @file tsumeplaycoordinator.h
/// @brief 詰将棋対局画面の 4 ドメインサービス（対局・手順再生・応手一覧調査・ヒント）を統括するコーディネータ

#include "tsumecollection.h"
#include "tsumegamesession.h"
#include "tsumehint.h"
#include "tsumelinereplay.h"
#include "tsumereplysurvey.h"

#include <QList>
#include <QObject>
#include <QPoint>
#include <QString>

class TsumeAnalysisService;
class TsumeEvaluationCache;
class TsumeProgressRepository;

/**
 * @brief TsumeGameSession / TsumeLineReplay / TsumeReplySurvey / TsumeHint を子 QObject として統括する
 *
 * TsumePlayDialog の子 QObject として配置されるため、GUI テストの findChild<TsumeGameSession*>() 等は
 * そのまま互換。4 サービスの単一 cancelAll()、モード遷移、ヒントのハイライト座標計算、構造化状態からの
 * ステータステキスト導出を集約する。
 */
class TsumePlayCoordinator : public QObject
{
    Q_OBJECT
public:
    enum class Mode { Playing, Reviewing };

    struct ControlStates {
        bool restart = false;
        bool undo = false;
        bool stop = false;
        bool retry = false;
        bool showSolution = false;
        bool examine = false;
        bool replayBack = false;
        bool replayForward = false;
        bool leaveVariation = false;
        bool replyList = false;
        bool copyKifu = false;
        bool mateLine = false;
        bool returnToGame = false;
        bool hint = false;
    };

    explicit TsumePlayCoordinator(TsumeAnalysisService* sharedService, QObject* parent = nullptr);
    ~TsumePlayCoordinator() override;

    TsumeGameSession* session() const { return m_session; }
    TsumeLineReplay* replay() const { return m_replay; }
    TsumeReplySurvey* survey() const { return m_survey; }
    TsumeHint* hint() const { return m_hint; }

    void configureProblem(const TsumeProblem& problem, int number, const QString& enginePath,
                          TsumeEvaluationCache* cache, TsumeProgressRepository* repository, int timeoutMs);
    void restartProblem();
    void setTimeLimitMs(int timeoutMs);
    int timeLimitMs() const { return m_timeLimitMs; }

    void cancelAll();
    bool enterSolutionReview();
    bool enterGameReview();
    void returnToGame();
    void seekReplay(int ply);
    void leaveVariation();
    void chooseReply(int ply, const QString& move);
    bool submitMove(const QString& usiMove);
    void stopSearch();
    void retrySearch();
    void requestHint();
    void clearHint();
    void surveyCurrentReplies(bool listWindowOpen);

    Mode mode() const { return m_mode; }
    bool reviewing() const { return m_mode == Mode::Reviewing; }
    bool canReview() const;
    bool acceptsBoardInput() const;
    const TsumeProblem& problem() const { return m_problem; }
    int problemNumber() const { return m_number; }
    int totalPlies() const { return m_totalPlies; }
    TsumeProgressRepository* repository() const { return m_repository; }

    ControlStates controlStates() const;
    QList<QPoint> hintHighlightSquares() const;
    bool hintShowingClear() const;
    QString gameStatusText() const;
    QString headerText() const;
    QString historyText() const;
    QString formatOutcomeMessage(TsumeGameSession::Outcome outcome, int remaining) const;

signals:
    void stateChanged();
    void boardPositionChanged(const QString& sfen, const QString& move, bool playSound);
    void hintHighlightsChanged(const QList<QPoint>& squares);
    void outcomeReady(TsumeGameSession::Outcome outcome, int remaining, const QString& message);
    void reviewWindowsShouldClose();

private slots:
    void onSessionPositionChanged(const QString& sfen, const QString& move);
    void onSessionStateChanged();
    void onSessionFinished(TsumeGameSession::Outcome outcome, int remaining);
    void onSessionMoveRejected();
    void onReplayPositionChanged(const QString& sfen, const QString& move);
    void onReplayStateChanged();
    void onHintChanged();

private:
    QString hintStatusText() const;
    void beginReviewMode();

    TsumeGameSession* m_session = nullptr;
    TsumeLineReplay* m_replay = nullptr;
    TsumeReplySurvey* m_survey = nullptr;
    TsumeHint* m_hint = nullptr;

    Mode m_mode = Mode::Playing;
    TsumeProblem m_problem;
    int m_number = 0;
    int m_totalPlies = 0;
    int m_timeLimitMs = 5000;
    TsumeProgressRepository* m_repository = nullptr;
    QString m_lastOutcomeMessage;
    bool m_moveRejected = false;
};

#endif // TSUMEPLAYCOORDINATOR_H
