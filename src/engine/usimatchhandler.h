#ifndef USIMATCHHANDLER_H
#define USIMATCHHANDLER_H

/// @file usimatchhandler.h
/// @brief 対局での position/go/bestmove のやり取り（先読みを含む）

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <optional>

#include "enginemovedelay.h"
#include "matchtimesource.h"
#include "usigotime.h"
#include "usimessages.h"
#include "usimove.h"
#include "usiposition.h"

class UsiEngineSession;

/// 対局でエンジンが指した手
struct UsiMatchMove {
    Turn side = Turn::Black;   ///< 指した側
    UsiMove move;              ///< 指し手（成り・不成を含む）
    qint64 elapsedMs = 0;      ///< 考えた時間（go または ponderhit から bestmove まで）
    UsiScore score;            ///< 最善の読み筋の最後の評価値（指した側から見た値）
};

Q_DECLARE_METATYPE(UsiMatchMove)

/**
 * @brief 対局での position/go/bestmove のやり取り（先読みを含む）
 *
 * 手番のたびに時間の出どころ（MatchTimeSource。ローカル対局は対局時計、通信対局はサーバーの残り時間）から
 * 持ち時間を読んで go を送り、持ち時間の間に bestmove が届かなければ知らせる。
 * エンジン初期化中に頼まれた着手・定跡手・即指し要求は型付きの保留状態として持ち、ready 時に実行する。
 * 指した後は、予想した相手の手で先読みを始める。予想が当たれば ponderhit で続け、外れれば次の探索を頼む
 * （UsiEngineSession が stop で先読みを回収し、結果を捨ててから go を送る）。
 * 定跡手（requestBookMove）はエンジンに探索させず、待つ時間の後で同じ moveReady で知らせる。
 * 指すまでの間（setMoveDelay）を決めていれば、早く届いた bestmove はその間が過ぎるまで持っておく。
 */
class UsiMatchHandler : public QObject
{
    Q_OBJECT

public:
    using SearchTiming = MatchSearchTiming;

    explicit UsiMatchHandler(UsiEngineSession* session, QObject* parent = nullptr);

    /// 持ち時間を読む出どころ（非所有。無ければ時間の決まりのない対局として扱う）
    void setTimeSource(MatchTimeSource* source) { m_timeSource = source; }

    /// 手番になってから指すまでに置く間（既定は置かない。定跡手は requestBookMove の delayMs で決まる）
    void setMoveDelay(const EngineMoveDelay& delay) { m_moveDelay = delay; }

    /// 手番の探索を頼む。初期化中なら完了後に開始し、先読み中なら当たり・外れを判断する
    void requestMove(const UsiPosition& position);
    /**
     * @brief 手番で定跡手を指す（エンジンには探索させない）
     *
     * 初期化中なら完了後に開始する。先読み中なら止め、delayMs 待ってから手番の時間を
     * 精算し、moveReady で知らせる（評価値は無し）。持ち時間が待つ時間より短ければ縮める。
     */
    void requestBookMove(const UsiPosition& position, const UsiMove& move, int delayMs,
                         std::optional<double> bookRatio = std::nullopt);
    /// 定跡手か、間を置いて持っている手があれば、すぐ指す（「すぐ指させる」）。無ければ false
    bool playBookMoveNow();
    /// 対局中の「すぐ指させる」。指すのを待っている手があればすぐ指し、初期化待ち・探索中なら開始直後または直ちに stop を送る
    void requestImmediateMove();
    void cancelAsync();
    /// 先読みの局面を捨てる（待った・中断の後など。次の手番の探索は先読みを外れとして扱う）
    void forgetPonder() { m_ponder = {}; }
    /// 先読みしている局面（予想した相手の手まで。先読みしていなければ空）
    const UsiPosition& ponderPosition() const { return m_ponder; }

signals:
    void moveReady(const UsiMatchMove& move);
    void bookMovePresented(const UsiPosition& position, const UsiMove& move, std::optional<double> bookRatio);
    void resigned(Turn side);
    void declaredWin(Turn side);
    /// 持ち時間の間に bestmove が届かなかった
    void timedOut();
    void errorOccurred(const QString& message);

private slots:
    void onSessionReady();
    void onBestMoveReceived(const UsiBestMove& result);
    void onSearchTimeout();
    /// 定跡手・間を置いて持っている手の、待つ時間が過ぎた
    void onBookMoveTimer();

private:
    struct DeferredBookMove {
        UsiPosition position;
        UsiMove move;
        int delayMs = 0;
        std::optional<double> bookRatio;
        bool immediate = false;
    };

    void startBookMove(const UsiPosition& position, const UsiMove& move, int delayMs,
                       std::optional<double> bookRatio);
    /// 届いた手を指すまでに、あと待つ時間（間を置かない・過ぎていれば 0）
    int remainingDelayMs() const;
    /// 探索で決めた手を指す（時間を精算して知らせ、先読みを始める）
    void playSearchedMove(const UsiBestMove& result);
    void startPondering(const UsiBestMove& result);
    /// side の持ち時間で探索の時間を決める（先読みは自分の持ち時間を読む）
    SearchTiming searchTiming(Turn side, bool pondering = false) const;
    /// 手番の時間を精算する。時間切れなら false
    bool finishTurn();

    enum class Pending { None, Move, BookMove, HeldMove };

    Pending m_pending = Pending::None;
    UsiPosition m_position;
    UsiPosition m_ponder;
    UsiMove m_bookMove;            ///< 待っている定跡手
    QTimer m_bookTimer;            ///< 定跡手・持っている手を指すまでの待ち
    QElapsedTimer m_bookElapsed;   ///< 定跡手を頼まれてからの時間（考えた時間として知らせる）
    std::optional<DeferredBookMove> m_deferredBook; ///< 初期化完了待ちの定跡手
    EngineMoveDelay m_moveDelay;
    int m_moveDelayMs = 0;         ///< 今の手番で置く間
    QElapsedTimer m_turnElapsed;   ///< 手番の探索を頼んでからの時間
    UsiBestMove m_heldMove;        ///< 間を置くために持っている手（Pending::HeldMove）

    UsiEngineSession* m_session = nullptr; ///< 非所有（探索の依頼と切り替え）
    MatchTimeSource* m_timeSource = nullptr;
    FixedTimeSource m_noTime;   ///< 出どころが無いとき（時間の決まりなし）
};

#endif // USIMATCHHANDLER_H
