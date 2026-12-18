#ifndef TSUMEPIECEROLE_H
#define TSUMEPIECEROLE_H

/// @file tsumepiecerole.h
/// @brief 詰将棋対局の「この駒の働きを調べる」: 開始局面の駒1枚を除いた局面と比べ、その駒が効いている変化を探す

#include "shogitypes.h"
#include "tsumeevaluation.h"
#include "tsumereplybatchevaluator.h"
#include "usimove.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <position.h>

#include <cstdint>
#include <optional>
#include <unordered_set>
#include <vector>

class TsumeAnalysisService;
class TsumeEvaluationCache;

/**
 * @brief 開始局面の駒1枚の働きを、その駒を除いた局面と正解手順に沿って比べて調べる
 *
 * 除いた駒は玉方の持駒にする（詰将棋の「余った駒は玉方の持駒」に合わせる。成駒は元の駒にする。玉は持駒に
 * できないので盤から取り除くだけ）。比べ方は次の順:
 * 1. 除いた局面（玉方の持駒にした局面と、盤から取り除くだけの局面）の詰みを確かめる。玉方の持駒にしても
 *    同じ手数で詰むなら、正解手順の手数には効いていないので、ここで終える
 * 2. 正解手順の攻め方の手番の局面を、除いた局面でも順に確かめ、除くと詰まなくなる最後の局面を探す
 * 3. 正解手順の玉方の手番の局面ごとに、正解手順以外の応手（原図で指せる手と、除いた局面で指せる手の両方）の
 *    後の詰みを原図と除いた局面で確かめ、結果の違う応手を「変化」として集める。原図での詰み手順が正解手順の
 *    局面に合流する応手は、正解手順と同じ所で効いているので集めない
 * 判定は対局と同じ判定器（TsumeReplyBatchEvaluator / TsumeAnalysisService）で、1局面ずつ判定時間を区切る。
 * 正解手順で駒を動かした後の局面は、除いた局面では指せないので、そこから先は比べない。
 */
class TsumePieceRole : public QObject
{
    Q_OBJECT
public:
    /// 1つの局面の判定の結果
    struct Outcome {
        enum class Kind {
            Pending,   ///< まだ確かめていない
            Mate,      ///< 詰む
            NoMate,    ///< 詰まない
            Unknown,   ///< 判定時間内に確かめられなかった
            Illegal,   ///< 指せない応手（その局面では合法手でない）
        };
        Kind kind = Kind::Pending;
        int plies = 0;        ///< Mate: 詰みまでの手数
        QStringList line;     ///< Mate: 詰みまでの手順
        QString detail;       ///< Unknown: 確かめられなかった理由
        bool sameAs(const Outcome& other) const
        {
            return kind == other.kind && (kind != Kind::Mate || plies == other.plies);
        }
    };
    /// 駒を除いた局面
    struct Removal {
        bool applicable = false;  ///< 作れる（玉は持駒にできないので、玉方の持駒にする局面は作らない）
        bool exposesKing = false; ///< 除くと玉方の玉に王手がかかる（攻め方の利きを遮っている）。判定しない
        QString sfen;             ///< 除いた局面（攻め方の手番）
        Outcome outcome;
    };
    /// 駒が効いている変化（正解手順の玉方の手番の局面での、正解手順以外の応手）
    struct Finding {
        int ply = 0;              ///< 応手の前の手数（応手は ply + 1 手目。TsumeLineReplay::playReplyAt の ply）
        QString move;             ///< 応手（USI）
        Outcome original;         ///< 原図での応手の後の結果（Illegal は、原図では指せない応手）
        Outcome removed;          ///< 駒を除いた局面での応手の後の結果（Illegal は、除くと指せない応手）
        QString originalAfterSfen; ///< 原図で応手を指した後の局面（指せない応手は空）
        QString removedAfterSfen;  ///< 駒を除いた局面で応手を指した後の局面（指せない応手は空）
        bool pieceMoves = false;  ///< 原図での詰み手順で、この駒が動く
        /// 原図での応手の後の結果（詰む・詰まないが分かっていれば TsumeLineReplay::playReplyAt に渡せる形）
        std::optional<TsumeEvaluation> originalEvaluation() const;
    };
    /// 調べた結果
    struct Report {
        QString startSfen;
        QStringList solution;
        BoardSquare square;            ///< 調べている駒の開始局面のマス
        Piece piece = Piece::None;
        QList<int> movedAt;            ///< 正解手順でこの駒を動かす手（何手目か）
        int capturedAt = 0;            ///< 正解手順でこの駒が取られる手（取られなければ 0）
        Removal toDefenderHand;        ///< 除いて玉方の持駒にした局面
        Removal removed;               ///< 盤から取り除くだけの局面
        bool sameLength = false;       ///< 玉方の持駒にしても、正解手順と同じ手数で詰む（比べるのは 1. まで）
        int comparablePlies = 0;       ///< 除いた局面でも正解手順を指せる手数（駒を動かす手の前まで）
        /// 2. の結果: 正解手順の攻め方の手番の局面のうち、除くと同じ手数で詰まなくなる最後の局面の手数
        /// （無ければ -1。確かめていなければ -1）
        int lastFailingPly = -1;
        bool lineChecked = false;      ///< 2. を終えた
        QList<Finding> findings;       ///< 3. で見つけた変化（手数の順）
        bool repliesChecked = false;   ///< 3. を終えた
        int unknownCount = 0;          ///< 確かめられなかった局面の数
        /// 2.・3. で比べる局面（玉方の持駒にした局面。作れなければ盤から取り除くだけの局面）
        const Removal& compared() const { return toDefenderHand.applicable ? toDefenderHand : removed; }
    };
    /// 進み具合
    enum class Stage { Idle, Removal, Line, Replies, Done, Cancelled };

    explicit TsumePieceRole(QObject* parent = nullptr);
    TsumePieceRole(TsumeAnalysisService* sharedService, QObject* parent = nullptr);

    /// 判定器を設定し、調べた結果を忘れる（問題を替えたとき）
    void configure(const QString& enginePath, TsumeEvaluationCache* cache);
    /**
     * @brief 開始局面 startSfen（攻め方の手番）の square の駒の働きを、正解手順 solution に沿って調べ始める
     * @return 調べられない駒（駒が無い・玉方の玉・局面が読めない）なら false
     */
    bool start(const QString& startSfen, const QStringList& solution, BoardSquare square, int milliseconds);
    void cancel();

    Stage stage() const { return m_stage; }
    bool running() const { return m_stage == Stage::Removal || m_stage == Stage::Line || m_stage == Stage::Replies; }
    const Report& report() const { return m_report; }
    /// 今の段階で確かめ終えた局面の数と、確かめる局面の数
    int checkedCount() const { return m_checked; }
    int totalCount() const { return static_cast<int>(m_jobs.size()); }
    /// 調査対象（start / configure）が切り替わるたびに進む番号
    quint64 reportRevision() const { return m_reportRevision; }
    /// report().findings が変わるたびに進む番号（UI の差分更新用）
    quint64 findingsRevision() const { return m_findingsRevision; }
    /// 正解手順を ply 手進めた局面の SFEN（removed=true なら駒を除いた局面）
    QString positionSfenAt(int ply, bool removed) const;

    /// 手順 moves の ply 手目まで指した局面の square の駒が、開始局面のどのマスにあった駒か
    /// （打った駒・開始局面から空いたマスは nullopt。開始局面から空いたままのマスはそのマスを返すので、駒の有無は呼び出し側が見る）
    static std::optional<BoardSquare> originOf(const QStringList& moves, int ply, BoardSquare square);

signals:
    void changed();

private slots:
    void onItemEvaluated(int index, const TsumeReplyBatchEvaluator::Item& item, const TsumeEvaluation& result,
                         int triedMs);
    void onBatchFinished(bool timedOut);
    /// 1つの段階を確かめ終えたら、次の段階へ進む（判定器の知らせの中で判定器を始め直さないよう、イベントループの次の回で）
    void advanceStage();

private:
    /// 確かめる局面1つ
    struct Job {
        enum class Target { HandRemoval, BoxRemoval, Line, Original, Removed, OriginalDetail, RemovedDetail };
        Target target = Target::HandRemoval;
        int ply = 0;          ///< Line: 攻め方の手番の手数
        int candidate = -1;   ///< Original・Removed・Detail: m_candidates の添字
    };

    /// 正解手順上の 1 局面（再パースを避けるため Position と SFEN を対で保持）
    struct CachedPosition {
        shogi::Position position;
        QString sfen;
    };

    /// 応手候補 1 件の状態（並列配列を統合し O(1) 完了追跡）
    struct CandidateState {
        Finding finding;
        int pendingDetailJobs = 0;
        bool judged = false;
    };

    void startJobs(Stage stage, const QList<Job>& jobs, const QList<TsumeReplyBatchEvaluator::Item>& items,
                   bool requireLine);
    void startLineStage();
    void finishLineStage();
    void startRepliesStage();
    bool startReplyDetailPhase();
    void finish(Stage stage);
    /// 応手 candidate の原図・除いた局面の結果がそろったら、比べて変化に加える
    void judgeCandidate(int candidate);
    static bool needsDetailLine(const Outcome& outcome);
    static Outcome outcomeOf(const TsumeEvaluation& result);
    /// 原図の応手の後の詰み手順が、正解手順の局面に合流するか
    bool joinsSolution(const QString& afterSfen, const QStringList& line) const;
    /// 原図の応手の後の詰み手順で、駒（応手の前の局面で from にある）が動くか
    static bool pieceMovesIn(BoardSquare from, const QString& reply, const QStringList& line);

    TsumeReplyBatchEvaluator* m_evaluator = nullptr;
    QTimer m_stageTimer;
    int m_milliseconds = 0;
    Stage m_stage = Stage::Idle;
    bool m_replyDetailPhase = false;
    quint64 m_reportRevision = 0;
    quint64 m_findingsRevision = 0;
    Report m_report;
    QList<Job> m_jobs;
    int m_checked = 0;
    std::vector<CachedPosition> m_originalPositions;  ///< 原図で正解手順を k 手指した局面（[0] が開始局面）
    std::vector<CachedPosition> m_removedPositions;   ///< 除いた局面で正解手順を k 手指した局面（comparablePlies まで）
    QList<BoardSquare> m_pieceSquareAtPly;            ///< 各 ply における対象駒のマス（取られた後は無効）
    QList<CandidateState> m_candidates;               ///< Replies で比べる応手候補
    std::unordered_set<std::uint64_t> m_solutionKeys; ///< 正解手順の局面の Zobrist 鍵
};

#endif // TSUMEPIECEROLE_H
