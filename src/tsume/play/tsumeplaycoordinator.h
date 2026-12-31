#ifndef TSUMEPLAYCOORDINATOR_H
#define TSUMEPLAYCOORDINATOR_H

/// @file tsumeplaycoordinator.h
/// @brief 詰将棋対局画面のドメインサービス（対局・手順再生・応手一覧調査・ヒント・駒の働き）を統括するコーディネータ

#include "boardlocation.h"
#include "tsumecollection.h"
#include "tsumegamesession.h"
#include "tsumehint.h"
#include "tsumelinereplay.h"
#include "tsumepiecerole.h"
#include "tsumereplysurvey.h"

#include <QList>
#include <QObject>
#include <QString>

class TsumeAnalysisService;
class TsumeEvaluationCache;
class TsumeProgressRepository;

/**
 * @brief TsumeGameSession / TsumeLineReplay / TsumeReplySurvey / TsumeHint / TsumePieceRole を子 QObject として統括する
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
    /// 表示中の局面の駒の働きを調べられるか（「この駒の働きを調べる」）
    enum class PieceRoleCheck {
        Available,     ///< 調べられる
        NoPiece,       ///< 駒の無いマス
        NotOnSolution, ///< 正解手順を再生していない（対局中・対局の手順の再生中）
        Loading,       ///< 正解手順を取得している・応手を確かめている
        NotInStart,    ///< 開始局面に無い駒（打った駒）
        DefenderKing,  ///< 玉方の玉
    };

    explicit TsumePlayCoordinator(TsumeAnalysisService* sharedService, QObject* parent = nullptr);
    ~TsumePlayCoordinator() override;

    TsumeGameSession* session() const { return m_session; }
    TsumeLineReplay* replay() const { return m_replay; }
    TsumeReplySurvey* survey() const { return m_survey; }
    TsumeHint* hint() const { return m_hint; }
    TsumePieceRole* pieceRole() const { return m_pieceRole; }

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
    /// 対局の手を1手（攻め方の手まで）戻す
    void undo();
    /// 応手の一覧に並べる局面の応手を調べる。調べる局面（玉方の手番）が無ければ、調査をやめて false
    bool surveyCurrentReplies();
    void cancelSurvey();
    /// 表示中の局面の square（盤のマス）の駒を調べられるか。調べられるなら origin に開始局面のマスを入れる
    PieceRoleCheck pieceRoleCheck(BoardSquare square, BoardSquare* origin = nullptr) const;
    /// 表示中の局面の square の駒の働きを、正解手順に沿って調べ始める
    bool examinePiece(BoardSquare square);
    void cancelPieceRole();
    /// 「この駒の働きを調べる」で見つけた変化（正解手順の ply 手目の局面で玉方が move を指す）を盤に出す
    bool choosePieceRoleFinding(int ply, const QString& move);

    Mode mode() const { return m_mode; }
    bool reviewing() const { return m_mode == Mode::Reviewing; }
    bool canReview() const;
    bool acceptsBoardInput() const;
    const TsumeProblem& problem() const { return m_problem; }
    int problemNumber() const { return m_number; }
    int totalPlies() const { return m_totalPlies; }
    TsumeProgressRepository* repository() const { return m_repository; }

    ControlStates controlStates() const;
    QList<BoardLocation> hintHighlightLocations() const;
    bool hintShowingClear() const;
    bool moveRejected() const { return m_moveRejected; }
    std::optional<TsumeGameSession::Outcome> lastOutcome() const { return m_lastOutcome; }
    int lastOutcomeRemaining() const { return m_lastOutcomeRemaining; }

signals:
    void stateChanged();
    void boardPositionChanged(const QString& sfen, const QString& move);
    /// 対局の指し手と、手順の再生中に盤で指した玉方の応手を盤に出した（駒音を鳴らす。局面送りでは出さない）
    void movePlayed();
    void hintHighlightsChanged(const QList<BoardLocation>& locations);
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
    void beginReviewMode();

    TsumeAnalysisService* m_ownedService = nullptr; ///< sharedService 未注入時のみ生成（QObject parent 所有）
    TsumeAnalysisService* m_service = nullptr;      ///< 5 子で共有する単一解析サービス
    TsumeGameSession* m_session = nullptr;
    TsumeLineReplay* m_replay = nullptr;
    TsumeReplySurvey* m_survey = nullptr;
    TsumeHint* m_hint = nullptr;
    TsumePieceRole* m_pieceRole = nullptr;

    Mode m_mode = Mode::Playing;
    TsumeProblem m_problem;
    int m_number = 0;
    int m_totalPlies = 0;
    int m_timeLimitMs = 5000;
    TsumeProgressRepository* m_repository = nullptr;
    std::optional<TsumeGameSession::Outcome> m_lastOutcome;
    int m_lastOutcomeRemaining = 0;
    bool m_moveRejected = false;
};

#endif // TSUMEPLAYCOORDINATOR_H
