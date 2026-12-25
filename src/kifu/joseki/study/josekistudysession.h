#ifndef JOSEKISTUDYSESSION_H
#define JOSEKISTUDYSESSION_H

/// @file josekistudysession.h
/// @brief 定跡学習（解説モード・ドリルモード）の状態機械

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <memory>
#include <optional>
#include <random>

#include "boardlocation.h"
#include "josekicoursetypes.h"
#include "josekistudysource.h"
#include "shogiposition.h"
#include "usimove.h"

class JosekiStudyProgressRepository;

/**
 * @brief 定跡学習の 1 レッスン分の状態機械（GUI・エンジン非依存）
 *
 * - Guided（解説モード）: mainLine の進退・変化（別解と相手の別の応手）の手順の進退・ワナの一時閲覧・
 *   解説と盤上注釈の提供
 * - Drill（ドリルモード）: 盤上着手の判定（正解・別解・手順前後合流・よくある悪手・定跡外）、
 *   2 段階ヒント、相手応手の自動選択（本筋/重み付きランダム/未習得優先）、進捗記録
 */
class JosekiStudySession : public QObject
{
    Q_OBJECT

public:
    enum class Mode {
        Guided, ///< 解説モード
        Drill,  ///< ドリルモード
    };
    Q_ENUM(Mode)

    enum class ReplySelectionMode {
        MainLineOnly = 0,   ///< 本筋を優先
        WeightedRandom = 1, ///< 重み付きランダム
        ReviewPriority = 2, ///< 未習得・復習期限切れの分岐を優先
    };
    Q_ENUM(ReplySelectionMode)

    enum class MoveOutcome {
        NotAcceptingInput,
        Illegal,
        Correct,
        CorrectAlternative,
        Transposition,      ///< 手順前後の正解（コースでは後で指す手を先に指した）
        CommonMistake,
        OffBook,
    };
    Q_ENUM(MoveOutcome)

    /// 着手判定・表示更新のフィードバック情報
    struct Feedback {
        MoveOutcome outcome = MoveOutcome::NotAcceptingInput;
        QString message;                       ///< 解説または誤答理由（PlainText）
        QString playedMoveUsi;                 ///< 指された手（USI）
        QString playedFromSfen;                ///< playedMoveUsi を指す前の局面
        QString usualMoveUsi;                  ///< 手順前後のとき、コースではここで指す手（ほかは空）
        QString learnerMessage;                ///< ドリルで相手が応じた後の、直前の自分の手の解説（なければ空）
        QString learnerMoveUsi;                ///< learnerMessage の手（USI）
        QString learnerFromSfen;               ///< learnerMoveUsi を指す前の局面
        QString learnerUsualMoveUsi;           ///< learnerMoveUsi が手順前後のとき、コースではそこで指す手（ほかは空）
        QStringList refutationPv;              ///< 誤答時の反撃手順（USI 列）
        QString refutationStartSfen;           ///< 反撃手順の開始局面（誤答着手後の SFEN）
        QList<JosekiArrowAnnotation> arrows;   ///< 盤上矢印
        QList<BoardSquare> highlights;         ///< 強調マス
    };

    /// 解説モードで現在局面から参照できる分岐・ワナの選択肢
    struct DetourOption {
        QString usiMove;
        bool isMistake = false;
        bool isPrimary = false;
        QString note;
    };

    explicit JosekiStudySession(QObject* parent = nullptr);

    /// 教材ソースと任意の進捗リポジトリを設定し、初期局面へリセットする
    void setSource(std::shared_ptr<const JosekiStudySource> source,
                   JosekiStudyProgressRepository* progressRepo = nullptr);
    const JosekiStudySource* source() const { return m_source.get(); }
    std::shared_ptr<const JosekiStudySource> sharedSource() const { return m_source; }

    void setMode(Mode mode);
    Mode mode() const { return m_mode; }

    void setReplySelectionMode(ReplySelectionMode replyMode);
    ReplySelectionMode replySelectionMode() const { return m_replyMode; }

    /// テスト用: 相手応手のランダム選択シードを固定する
    void setRandomSeed(std::uint32_t seed);

    /// 現在のモードを開始局面からやり直す
    void restart();

    // --- 状態照会 ---
    bool hasSource() const { return m_source != nullptr; }
    const Position& currentPosition() const { return m_currentPosition; }
    QString currentSfen() const { return m_currentPosition.toSfen(); }
    QString currentPositionKey() const { return m_currentPosition.positionKey(); }
    QString lastMoveUsi() const;
    int currentPly() const;
    int mainLineLength() const;
    /// 解説モードで今たどっている手順（本筋か、選んだ変化を最後まで進めた手順）と、その長さ
    const QStringList& guidedLine() const { return m_lineMoves; }
    int guidedLineLength() const { return qMax(0, static_cast<int>(m_linePositions.size()) - 1); }
    bool isCompleted() const { return m_completed; }
    /// ワナの手を見ているか
    bool isInDetour() const { return m_inDetour; }
    /// 本筋から分かれた変化の手順を見ているか
    bool isInBranch() const { return m_branchPly >= 0; }
    /// 変化が本筋から分かれた手数（変化の手順でなければ -1）
    int branchPly() const { return m_branchPly; }
    bool acceptsLearnerMove() const;
    bool needsOpponentReply() const;
    int drillAccuracyPercent() const;

    /// ドリルの自分の手1つの状態
    enum class DrillStep {
        Clean,    ///< 一度で正解した
        Missed,   ///< 間違えたかヒントを使ってから正解した
        Current,  ///< 今指す手
        Upcoming, ///< この先の手
    };
    /// 今のドリルの自分の手（指した順）と、このまま推奨の手順で進んだときの残りの手。
    /// 残りの数は、相手が別の応手を選ぶと変わる
    QList<DrillStep> drillSteps() const;

    /// 間違えた（ヒントを使った）局面
    struct MissedPosition {
        Position position;
        QString precedingMoveUsi;
    };
    /// 今のドリルで、間違えるかヒントを使ってから正解した局面（指した順）
    QList<MissedPosition> missedPositions() const;

    /// 現在の解説テキスト・盤上矢印・強調マス・ヒント状態
    const Feedback& currentFeedback() const { return m_feedback; }
    int hintLevel() const { return m_hintLevel; }
    QList<BoardLocation> hintLocations() const { return m_hintLocations; }
    QList<JosekiArrowAnnotation> hintArrows() const { return m_hintArrows; }

    /// 解説モードで現在局面から選べる別変化・ワナの一覧
    QList<DetourOption> detourOptions() const;

    // --- 解説モード操作 ---
    void goFirst();
    void goPrevious();
    void goNext();
    void goLast();
    void seekPly(int ply);
    /// ワナならその手だけを盤に出し、変化（別解・相手の別の応手）ならその先を最後まで進める手順に切り替える
    bool enterDetour(const QString& usiMove);
    /// ワナの手の前か、変化が本筋から分かれた局面へ戻る
    void leaveDetour();

    // --- ドリルモード操作 ---
    Feedback submitMove(const UsiMove& move);
    /// 相手手番のときに応手を 1 手適用する（適用できたら true）
    bool applyOpponentReply();
    /// ヒントを 1 段階進める（0 → 1: 駒ハイライト、1 → 2: 正解矢印）
    void requestHint();
    void clearHint();

signals:
    void stateChanged();
    /// 解説モードでたどる手順が替わった（変化に入った・本筋に戻った）
    void guidedLineChanged();
    void boardUpdated(const QString& sfen, const QString& lastMoveUsi, bool playSound);
    void feedbackChanged(const JosekiStudySession::Feedback& feedback);
    void opponentReplyPending();
    void lessonCompleted(int accuracyPercent);

private:
    struct HistoryStep {
        Position position;
        QString lastMoveUsi;
        bool byLearner = false;
    };

    void rebuildMainLinePositions();
    void useMainLine();
    bool enterBranch(const QString& usiMove);
    /// positions の最後の局面から next を指し、推奨手と相手の筆頭の応手でゴールか maxMoves 手まで進める
    void extendToGoal(QStringList& moves, QList<Position>& positions, QString next, int maxMoves) const;
    void refreshGuidedPresentation(bool playSound);
    void clearHintInternal();
    /// この局面の成績を記録する（手順前後の途中の局面は、コースの局面と同じ知識を問うので記録しない）
    void recordAttempt(const JosekiPositionNode& node, const QString& posKey, bool clean);
    /// コースの推奨手（なければ空）
    static QString primaryMoveOf(const JosekiPositionNode& node);
    void checkGoalAndAdvance(bool playSound);
    std::optional<JosekiOpponentReply> pickOpponentReply(const JosekiPositionNode& node);
    void updateFeedbackForMove(const QString& noteKey, const QList<JosekiArrowAnnotation>& arrows,
                               const QList<BoardSquare>& highlights, MoveOutcome outcome,
                               const QString& moveUsi);
    QString expectedMainLineMoveAtCurrentPosition() const;

    std::shared_ptr<const JosekiStudySource> m_source;
    JosekiStudyProgressRepository* m_progressRepo = nullptr;
    Mode m_mode = Mode::Guided;
    ReplySelectionMode m_replyMode = ReplySelectionMode::MainLineOnly;

    Position m_startPosition;
    Position m_currentPosition;
    QList<Position> m_mainLinePositions; ///< ply 0..N の局面列
    QStringList m_lineMoves;             ///< 解説モードでたどる手順（本筋か変化）
    QList<Position> m_linePositions;     ///< m_lineMoves の ply 0..N の局面列
    int m_branchPly = -1;                ///< 変化が本筋から分かれた手数（本筋なら -1）
    int m_guidedPly = 0;
    bool m_inDetour = false;
    QString m_detourMoveUsi;

    QList<HistoryStep> m_drillHistory;
    QSet<QString> m_failedOrHintedInRun;
    int m_drillLearnerSteps = 0;
    int m_drillFirstTryCorrect = 0;
    bool m_completed = false;
    bool m_guidedRecordedForRun = false;

    int m_hintLevel = 0;
    QList<BoardLocation> m_hintLocations;
    QList<JosekiArrowAnnotation> m_hintArrows;
    Feedback m_feedback;
    std::mt19937 m_rng;
};

#endif // JOSEKISTUDYSESSION_H
