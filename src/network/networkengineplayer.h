#ifndef NETWORKENGINEPLAYER_H
#define NETWORKENGINEPLAYER_H

/// @file networkengineplayer.h
/// @brief CSA・P2P 通信対局で共用する単一エンジン席（枠 E1）ライフサイクルアダプタ

#include <QObject>
#include <QString>

#include "matchending.h"
#include "matchtimesource.h"
#include "shogitypes.h"
#include "usimatchhandler.h"
#include "usiposition.h"

class EngineSlots;
class MatchEngineSeat;

/**
 * @brief 通信対局（CSA・P2P）向けの単一エンジン席（枠 E1）アダプタ
 *
 * MatchEngineSeat の遅延生成・5 シグナルの中継・CallbackTimeSource の所有と
 * スナップショット配線・着手依頼（同一手数の重複依頼ガード付き）・即指し・
 * 終局通知・枠解放を一元化する。
 */
class NetworkEnginePlayer : public QObject
{
    Q_OBJECT

public:
    struct LaunchConfig {
        QString enginePath;
        QString engineName;                          ///< 登録名（表示名解決とプロファイル参照に使用）
        QString role;                                ///< 通信ログ見出しの役割（"CSA" / "P2P"）
        Turn side = Turn::Black;                     ///< エンジンが指す側
        CallbackTimeSource::SnapshotFn timingSnapshot;
    };

    explicit NetworkEnginePlayer(EngineSlots* engines, QObject* parent = nullptr);
    ~NetworkEnginePlayer() override;

    /// エンジン枠が利用可能か（nullptr ならエンジン対局不可）
    bool hasEngineSlots() const { return m_engines != nullptr; }
    /// エンジンが初期化完了（readyok）して着手依頼を受けられるか
    bool isReady() const;
    /// エンジンが起動・初期化中（usi〜readyok）か
    bool isInitializing() const;
    /// 準備完了または初期化中か
    bool isActive() const { return isReady() || isInitializing(); }
    /// 持ち時間供給源（エンジン席を一度も生成していなければ nullptr）
    const MatchTimeSource* timeSource() const { return m_seat ? &m_timeSource : nullptr; }

    /// 枠 E1 でエンジンを起動する（未生成なら MatchEngineSeat を遅延生成して接続）
    void start(const LaunchConfig& config);
    /// 手番の探索を依頼する
    void requestMove(const UsiPosition& position);
    /// 指定手数につき 1 回だけ手番の探索を依頼する（同一手数への重複送信を防ぐ）
    bool requestMoveForPly(qint64 ply, const UsiPosition& position);
    /// 手数ごとの重複依頼追跡をリセットする（新局開始時）
    void resetMoveTracking() { m_lastRequestedPly = -1; }
    /// 思考中の手にすぐ指させる
    void moveNow();
    /// 思考中の結果待ちを取りやめる
    void cancelThinking();
    /// 終局をエンジンへ通知し、必要に応じて枠を解放する
    void finishMatch(const MatchGameEndInfo& info, Turn side, bool releaseSeat = true);
    /// エンジンを手放して枠を空ける
    void release();

signals:
    void initialized();
    void moveReady(const UsiMatchMove& move);
    void resigned(Turn side);
    void declaredWin(Turn side);
    void errorOccurred(const QString& message);

private:
    void ensureSeat();

    EngineSlots* m_engines = nullptr;       ///< 非所有
    MatchEngineSeat* m_seat = nullptr;      ///< 子オブジェクト（最初の起動時に生成）
    CallbackTimeSource m_timeSource;        ///< 通信対局側の残り時間を返す供給源
    qint64 m_lastRequestedPly = -1;         ///< requestMoveForPly で最後に依頼した手数
};

#endif // NETWORKENGINEPLAYER_H
