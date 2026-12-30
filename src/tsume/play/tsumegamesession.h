#ifndef TSUMEGAMESESSION_H
#define TSUMEGAMESESSION_H

#include "tsume.h"
#include "tsumeanalysisservice.h"
#include "tsumeevaluation.h"
#include "tsumereplybatchevaluator.h"

#include <QObject>
#include <QStringList>
#include <QElapsedTimer>
#include <QTimer>

#include <optional>
#include <variant>
#include <vector>

class TsumeEvaluationCache;
class TsumeProgressRepository;

/// Shidare で応手を生成し、TsumeAnalysisService（内蔵応手探索または外部判定器）で対局を進める。
/// 状態 State は m_phase からの純粋射影関数として導出し、状態不整合を構造的に排除する。
class TsumeGameSession : public QObject
{
    Q_OBJECT
public:
    enum class State { Empty, Thinking, Ready, Paused, Solved, Failed };
    Q_ENUM(State)
    enum class Outcome { Solved, NoMate, TooLong, Inconclusive, InvalidProblem };
    Q_ENUM(Outcome)

    explicit TsumeGameSession(QObject* parent = nullptr);
    TsumeGameSession(TsumeAnalysisService* sharedService, QObject* parent = nullptr);
    ~TsumeGameSession() override;

    /// 判定器が詰将棋の問題として読める局面か（玉方の玉があり、玉方に王手がかかっていない）。読めたら out に入れる
    static bool readProblem(const QString& sfen, shogi::Position* out = nullptr);
    /// 問題を始める。読めない局面なら、前の問題を続けずに Failed にして InvalidProblem を知らせ、false を返す
    bool start(const QString& sfen);
    bool play(const QString& move);
    void undo();
    void retry();
    void cancel();
    void setTimeLimit(int milliseconds);
    /// 外部の詰み判定器と、解析キャッシュ・挑戦履歴の保存先（いずれも省略可）
    void configureEngine(const QString& path, TsumeEvaluationCache* cache = nullptr,
                         TsumeProgressRepository* repository = nullptr);
    QString detail() const { return m_detail; }
    /// m_phase からの純粋射影（m_state 二重保持なし）
    State state() const;
    int remainingPlies() const { return m_remaining; }
    /// 問題を出してから詰ませるまでの時間（詰ませていなければ 0）
    qint64 solvedMs() const { return m_solvedMs; }
    bool canUndo() const { return !m_history.empty(); }
    QString sfen() const;
    /// 開始局面から盤に指した手（攻め方と玉方。待ったで戻した手は入らない）
    const QStringList& moves() const { return m_moves; }
    /// 攻め方の手番で、ここまでに指した手が分かっている手順（正解手順）の上にあれば、その手順の攻め方の次の手（ヒント）
    std::optional<QString> knownNextMove() const;
    bool attackerIsBlack() const { return m_attacker == shogi::Color::Black; }

signals:
    void stateChanged();
    void positionChanged(const QString& sfen, const QString& move);
    void finished(TsumeGameSession::Outcome outcome, int remainingPlies);
    void moveRejected();

private slots:
    void onDefenseEvaluated(int index, const TsumeReplyBatchEvaluator::Item& item,
                            const TsumeEvaluation& result, int triedMs);
    void onDefenseBatchFinished(bool timedOut);
    void playKnownReply();

private:
    struct PhaseIdle {};
    struct PhaseInitializing {};
    struct PhaseAwaitingMove {};
    struct PhaseEvaluatingDefense {
        std::vector<shogi::Move> defenses;
        shogi::Move bestDefense;
        QStringList bestPv;
        int longest = -1;
        bool unresolved = false;
    };
    struct PhasePaused {
        bool wasInitializing = false;
    };
    struct PhaseFinished {
        bool solved = false;
    };
    using Phase = std::variant<PhaseIdle, PhaseInitializing, PhaseAwaitingMove,
                               PhaseEvaluatingDefense, PhasePaused, PhaseFinished>;

    struct Snapshot {
        shogi::Position position;
        int remaining = 0;
        qsizetype moves = 0;
        QStringList knownLine;
    };

    void evaluationFinished(const TsumeEvaluation& result);
    void defenseSearchFinished(const shogi::TsumeResult& result);
    void search();
    void searchDefense();
    void stopWorker();
    void apply(const shogi::Move& move);
    void transitionTo(Phase nextPhase);
    void beginDefenseEvaluation();
    std::optional<shogi::Move> knownReply() const;

    shogi::Position m_position;
    shogi::Color m_attacker = shogi::Color::Black;
    Phase m_phase = PhaseIdle{};
    int m_remaining = 0;
    int m_timeLimit = 5000;
    TsumeAnalysisService* m_ownedService = nullptr; ///< 単体生成時のみ生成（QObject parent 所有）
    QPointer<TsumeAnalysisService> m_service;
    TsumeAnalysisService::AnalysisHandle m_handle;
    TsumeReplyBatchEvaluator* m_replyEvaluator = nullptr;
    QString m_enginePath;
    TsumeProgressRepository* m_repository = nullptr;
    QString m_problemId;
    bool m_attemptRecorded = false;
    bool m_solvedRecorded = false;
    QElapsedTimer m_clock;      ///< 問題を出してからの時間
    qint64 m_solvedMs = 0;
    QString m_detail;
    QStringList m_knownLine;
    QStringList m_moves;
    QTimer m_knownReplyTimer;
    std::vector<Snapshot> m_history;
};

#endif
