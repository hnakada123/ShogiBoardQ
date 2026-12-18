#ifndef P2PENGINECONTROLLER_H
#define P2PENGINECONTROLLER_H

/// @file p2penginecontroller.h
/// @brief P2P対局の単一エンジン席（枠 E1）の起動・持ち時間算出・応答制御コントローラ

#include <QObject>
#include <QString>

#include <functional>
#include <optional>

#include "networkengineplayer.h"
#include "p2pmatch.h"
#include "usimatchhandler.h"
#include "usiposition.h"

class EngineSlots;

/**
 * @brief P2P対局における自分の手を指すエンジン（NetworkEnginePlayer）の制御を担うコントローラ
 *
 * 交渉中のエンジン起動（1交渉につき1回）、双方署名済み手順からの USI 持ち時間スナップショット算出、
 * 手番の思考依頼・即指し・終局通知・枠解放、および NetworkEnginePlayer からの 5 シグナル
 * （initialized / errorOccurred / moveReady / resigned / declaredWin）に対する応答制御を一元化する。
 */
class P2pEngineController : public QObject
{
    Q_OBJECT
public:
    enum class NoticeKind {
        StartFailed,
        TurnTimedOut,
        StoppedInGame,
        IllegalMove,
        DeclaredWin,
    };

    struct Hooks {
        std::function<bool()> isNegotiating;
        std::function<bool()> isPlaying;
        std::function<bool()> hasNegotiation;
        std::function<bool()> isPlayingWithEngine;
        std::function<bool()> isRecordFinished;
        std::function<bool()> isMyMoveExpected;
        std::function<P2p::Match*()> match;
        std::function<std::optional<UsiPosition>()> usiPosition;
        std::function<void()> cancelNegotiation;
        std::function<void()> flushMatch;
        std::function<void(bool notifySound)> onMoveSent;
    };

    P2pEngineController(EngineSlots* engines, Hooks hooks, QObject* parent = nullptr);
    ~P2pEngineController() override;

    bool hasEngineSlots() const { return m_engine.hasEngineSlots(); }
    bool isReady() const { return m_engine.isReady(); }
    const MatchTimeSource* timeSource() const { return m_engine.timeSource(); }

    void resetForNegotiation();
    void resetForMatch();
    /// 相手の HELLO を受け入れたら、自分の手を指すエンジンを起動する（1回だけ）
    void launch(bool isEngine, const QString& engineName, const QString& enginePath);
    /// 自分の手番ならエンジンに指し手を頼む（同じ局面では1回だけ）
    void requestMove();
    /// 自分のエンジンが手番で思考中なら、すぐ指させる
    void moveNow();
    /// 思考中の結果待ちを取りやめる
    void cancelThinking();
    /// 終局をエンジンに知らせて枠を空ける（result が無ければ勝ち負けのない終局）
    void finishMatch(const P2p::FinalResult* result);
    /// エンジンを手放して枠を空ける
    void release();

    static MatchSearchTiming timingSnapshot(const P2p::Match* match, Turn side, bool pondering);

signals:
    void engineStarting();
    void negotiationChanged();
    void engineMovePlayed(Turn side, int ply, const UsiScore& score);
    void statusChanged();
    void engineNotice(P2pEngineController::NoticeKind kind, const QString& detail);

private slots:
    void onEngineInitialized();
    void onEngineError(const QString& message);
    void onEngineMoveReady(const UsiMatchMove& move);
    void onEngineResigned(Turn side);
    void onEngineDeclaredWin(Turn side);

private:
    MatchSearchTiming currentTimingSnapshot(Turn side, bool pondering) const;
    bool isEngineMoveExpected() const;

    NetworkEnginePlayer m_engine;
    Hooks m_hooks;
    bool m_launched = false;
};

#endif // P2PENGINECONTROLLER_H
