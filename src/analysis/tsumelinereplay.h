#ifndef TSUMELINEREPLAY_H
#define TSUMELINEREPLAY_H

/// @file tsumelinereplay.h
/// @brief 詰将棋対局の手順の再生（正解手順・対局で指した手順）と、玉方の別の応手（変化）の確認

#include "tsumeevaluation.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <optional>
#include <variant>

class TsumeAnalysisService;
class TsumePositionAnalyzer;
class TsumeProgressStore;

/**
 * @brief 対局状態・挑戦履歴を変えずに、手順を任意の手数で表示する
 *
 * 元の手順は、検証済みの正解手順（showSolution）か、対局で指した手順（showGame）。
 * 表示中の局面が玉方の手番なら、玉方の別の応手（変化）を指せる（playReply）: 応手の後の局面（攻め方の手番）の
 * 詰みまでの手順を判定器（TsumePositionAnalyzer。対局と同じ判定エンジン）で求め、表示中の手順を
 * 「分かれるまでの手＋応手＋詰みまでの手順」に入れ替える。変化の中の玉方の手番でも、また別の応手を指せる。
 * 確かめられなかった応手（時間切れ・中止）では手順を変えず、応手を指す前の局面に戻す（retry でやり直せる）。
 */
class TsumeLineReplay : public QObject
{
    Q_OBJECT
public:
    /// 元の手順（変化に入る前の手順）
    enum class Base {
        Solution,  ///< 正解手順
        Game,      ///< 対局で指した手順
    };
    /// 判定器に頼んでいること
    enum class Pending {
        None,
        Solution,  ///< 正解手順の取得
        Reply,     ///< 別の応手の後の詰みの確認
    };
    /// 盤で指した玉方の応手の扱い
    enum class Reply {
        Rejected,  ///< 指せない（玉方の手番でない・合法手でない・判定器に頼んでいる間）
        Shown,     ///< 手順の応手だったので、探索せずに1手進めた
        Checking,  ///< 別の応手。応手の後の局面を出し、詰みを確かめ始めた
        Branched,  ///< 別の応手。応手の後の結果が分かっていたので、すぐに変化を出した
    };
    /// 表示中の手順が元の手順と分かれているときの、分かれた所と、最後に指した別の応手
    struct Variation {
        int firstPly = 0;   ///< 元の手順と同じ手の数（この手数の局面で、別の応手を指した）
        int replyPly = 0;   ///< 最後に指した別の応手の前の手数（応手は replyPly + 1 手目）
        bool mate = false;  ///< 応手の後に詰む（false は詰まない。手順は応手で終わる）
        int plies = 0;      ///< mate: 応手の後の、詰みまでの手数
    };
    /// 表示した変化（「棋譜をコピー」で変化として書き出す）
    struct ExaminedLine {
        QStringList moves;     ///< 開始局面からの手順（分かれるまでの手＋応手＋詰みまでの手順。詰まなければ応手まで）
        Variation variation;   ///< 表示したときの変化（最後の応手の手数と、詰むか・詰みまでの手数）
    };
    /// 最後に指した別の応手の後の、詰みまでの手順
    struct ReplyMate {
        QString sfen;        ///< 応手の後の局面（攻め方の手番）
        QString reply;       ///< 応手（USI）
        QStringList moves;   ///< sfen からの詰みまでの手順
    };

    explicit TsumeLineReplay(QObject* parent = nullptr);
    TsumeLineReplay(TsumeAnalysisService* sharedService, QObject* parent = nullptr);

    void setSharedService(TsumeAnalysisService* sharedService);
    void configure(const QString& sfen, const QString& enginePath, TsumeProgressStore* store);

    /// 正解手順の ply 手目を指した局面を出す（取得していなければ、取得してから出す）
    void showSolution(int ply, int milliseconds);
    /// 対局で指した手順 moves を出す。局面は、玉方が応手を選べる最後の局面（無ければ最後の局面）
    void showGame(const QStringList& moves);
    /// 表示中の手順の ply 手目を指した局面を出す（正解手順の取得中は、取得した後に出す手数を替える）
    void seek(int ply);
    /// 表示中の局面で玉方が指す（盤で指した手）。known は応手の後の結果が分かっているとき（「応手の一覧」で確かめた
    /// 結果）で、確かめずにそれを使う
    Reply playReply(const QString& move, int milliseconds, const std::optional<TsumeEvaluation>& known = std::nullopt);
    /// 表示中の手順の ply 手目の局面で玉方が指す（「応手の一覧」で選んだ手。表示中の手順の応手なら、その後の局面へ移る）
    Reply playReplyAt(int ply, const QString& move, int milliseconds,
                      const std::optional<TsumeEvaluation>& known = std::nullopt);
    /// 変化をやめ、元の手順の分かれた局面へ戻る
    void leaveVariation();
    /// 取得できなかった正解手順・確かめられなかった応手をやり直す
    void retry(int milliseconds);
    void cancel();

    Base base() const { return m_base; }
    Pending pending() const;
    bool loading() const { return pending() != Pending::None; }
    bool available() const { return !m_moves.isEmpty(); }
    bool canRetry() const;
    /// 表示中の局面で、玉方の応手を盤で指せる
    bool canBranch() const { return !loading() && available() && defenderCanReplyAt(m_ply); }
    /// 表示中の局面までで、玉方が最後に応手を選ぶ（選んだ）局面の手数。表示中の局面が玉方の手番ならその手数、
    /// 攻め方の手番・詰みの局面なら、その前の玉方の手番の局面（無ければ -1）
    int choicePly() const;
    /// 表示中の手順の ply 手目を指した局面（0 は開始局面。手順が無い・範囲外なら空）
    QString positionAt(int ply) const;
    /// 表示中の手順の、ply 手目の局面で指した玉方の応手の後の結果（詰みまでの手順）が手順から分かれば返す
    /// （正解手順の上の応手と、変化の応手とその後の応手。対局の手順の応手は分からない）
    std::optional<TsumeEvaluation> lineResult(int ply) const;
    int currentPly() const { return m_ply; }
    int totalPlies() const { return static_cast<int>(m_moves.size()); }
    QString detail() const;
    /// 表示中の手順（変化を表示しているときは、分かれるまでの手＋応手＋その後の手順）
    const QStringList& moves() const { return m_moves; }
    const QStringList& baseMoves() const { return m_baseMoves; }
    const std::optional<Variation>& variation() const { return m_variation; }
    /// 表示中の変化の、最後の応手の後の詰みまでの手順（詰まない変化・別の応手を確かめている間は nullopt）
    std::optional<ReplyMate> replyMate() const;
    /// 現在の元手順（Solution / Game）で表示した変化（表示した順。同じ手順は1つ。問題を替える configure で忘れる）
    const QList<ExaminedLine>& examinedLines() const;
    /// 表示中の手順を入れ替えるたびに変わる番号（手順を写して表示する側が、作り直すかを決める）
    int lineRevision() const { return m_lineRevision; }

signals:
    void stateChanged();
    void positionChanged(const QString& sfen, const QString& move);

private slots:
    void evaluationFinished(const TsumeEvaluation& result);

private:
    /// 確かめている別の応手
    struct ReplyCheck {
        int ply = 0;       ///< 応手の前の手数
        QString move;
        QString sfen;      ///< 応手の後の局面（攻め方の手番）
    };
    struct Step {
        QString sfen;
        bool hasReplies = false; ///< 奇数手目で玉方に合法手があるか（setLine 時に算出）
    };

    struct AsyncIdle {};
    struct AsyncLoadingSolution {};
    struct AsyncCheckingReply {
        ReplyCheck reply;
    };
    struct AsyncFailedSolution {
        QString detail;
    };
    struct AsyncFailedReply {
        ReplyCheck reply;
        QString detail;
    };
    using AsyncState = std::variant<AsyncIdle, AsyncLoadingSolution, AsyncCheckingReply,
                                    AsyncFailedSolution, AsyncFailedReply>;

    void attachAnalyzer(TsumePositionAnalyzer* analyzer);
    void setLine(const QStringList& moves);
    void display(int ply);
    bool defenderCanReplyAt(int ply) const;
    void startReplyCheck(const ReplyCheck& reply, int milliseconds);
    void solutionLoaded(const TsumeEvaluation& result);
    void replyChecked(const ReplyCheck& reply, const TsumeEvaluation& result);
    void commitVariation(const ReplyCheck& reply, bool mate, int plies, const QStringList& pv);
    void forgetFailure();

    TsumePositionAnalyzer* m_analyzer = nullptr;
    QString m_enginePath;
    TsumeProgressStore* m_store = nullptr;
    QString m_sfen;
    Base m_base = Base::Solution;
    AsyncState m_async = AsyncIdle{};
    QStringList m_solution;     ///< 取得した正解手順（問題を替えるまで覚える）
    QStringList m_baseMoves;
    QStringList m_moves;        ///< 表示中の手順
    QList<Step> m_steps;        ///< 表示中の手順の局面・応手有無（[0] が開始局面）
    std::optional<Variation> m_variation;
    QList<ExaminedLine> m_examinedSolution;
    QList<ExaminedLine> m_examinedGame;
    int m_ply = 0;
    int m_requested = 0;
    int m_lineRevision = 0;
};

#endif
