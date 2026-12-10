#ifndef P2PCLOCKMONITOR_H
#define P2PCLOCKMONITOR_H

/// @file p2pclockmonitor.h
/// @brief P2P対局の単調時計・締切タイマー・スリープ/OS時計飛び監視

#include <QElapsedTimer>
#include <QObject>
#include <QtGlobal>

#include <optional>

class QTimer;

/**
 * @brief P2P対局の単調増加時刻と締切・不連続監視を一元管理するコンポーネント
 *
 * 交渉期限・Match::nextDeadline()・再接続試行用の単発タイマーと、
 * スリープ・OS 時刻ジャンプ（許容 15秒）を検出する低頻度監視タイマーを所有する。
 */
class P2pClockMonitor : public QObject
{
    Q_OBJECT
public:
    explicit P2pClockMonitor(QObject* parent = nullptr);

    /// 単調増加時計の経過ミリ秒
    qint64 now() const { return m_elapsed.elapsed(); }

    /// 次の締切時刻（単調増加ミリ秒）に合わせて単発タイマーを再武装する（nullopt なら停止）
    void armDeadline(std::optional<qint64> nextAt);
    /// スリープ・OS 時刻飛びの定期監視を開始する
    void startDiscontinuityWatch();
    /// すべてのタイマーを停止する
    void stop();
    /// 不連続判定の基準点をリセットする（新しい対局の開始・リセット時）
    void resetWatchBaseline();

    /// 単調増加時計と壁時計の差分からスリープ・時計飛びを検出する（15秒超なら true）
    bool checkDiscontinuity();

signals:
    void deadlineReached();
    void clockDiscontinuityDetected();

private slots:
    void onClockWatchTick();

private:
    static constexpr int kClockWatchIntervalMs = 5'000;
    static constexpr qint64 kAllowedDriftMs = 15'000;

    QElapsedTimer m_elapsed;
    QTimer* m_deadlineTimer = nullptr;
    QTimer* m_clockWatchTimer = nullptr;
    qint64 m_lastTickMono = -1;
    qint64 m_lastTickWallMs = 0;
};

#endif // P2PCLOCKMONITOR_H
