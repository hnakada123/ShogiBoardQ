#ifndef DUALTSUMESEARCHRUNNER_H
#define DUALTSUMESEARCHRUNNER_H

/// @file dualtsumesearchrunner.h
/// @brief 反復深化（shogi::TsumeSearch）と証明数探索（TsumeProofNumberSearch）の並列レース共通ランナー

#include "threadtypes.h"
#include "tsume.h"
#include "tsumeevaluation.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QObject>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <functional>
#include <optional>
#include <variant>

/**
 * @brief 反復深化探索と証明数探索を並列実行して先着・猶予ポリシーで結果を決める共通ランナー
 *
 * TsumeDefenseSearch と TsumeSolutionSearch で重複していた 2 本の QFutureWatcher 制御、
 * std::optional<steady_clock::time_point> による正確な期限計算、猶予タイマー、
 * 完了済み watcher の確実な解放、共有証明数スレッドプール（デストラクタ非ブロック）を一元化する。
 */
class DualTsumeSearchRunner : public QObject
{
    Q_OBJECT

public:
    using Payload = std::variant<shogi::TsumeResult, TsumeEvaluation>;

    struct Outcome {
        Payload value;
        bool concluded = false;           ///< 確定した結論（Mate / NoMate / 確定 Limit 等）か
        bool waitForExactGrace = false;   ///< 証明数探索が先着したとき反復深化の猶予を待つか
    };

    /// ワーカー関数（effectiveTimeLimitMs == 0 は時間無制限。stop が true になったら中断する）
    using Task = std::function<Outcome(int effectiveTimeLimitMs, const std::atomic_bool& stop)>;

    /// 証明数探索用の共有スレッドプール（各インスタンス破棄時のメインスレッドブロックを避ける）
    static QThreadPool* sharedProofPool();

    explicit DualTsumeSearchRunner(QObject* parent = nullptr);
    ~DualTsumeSearchRunner() override;

    /// 2 つの探索を並列に開始する。進行中の探索は中断して破棄する。
    void start(Task exactTask, Task proofTask, int timeLimitMs, int graceMs, Payload fallbackOnNeither);
    /// 実行中の探索を中断する（finished は出さない）
    void cancel();
    bool isRunning() const { return m_stop != nullptr; }

signals:
    void finished(const DualTsumeSearchRunner::Payload& payload);

private slots:
    void exactSearchFinished();
    void proofSearchFinished();
    void graceExpired();

private:
    void decide();
    void finish(Payload payload);

    QFutureWatcher<Outcome>* m_exactWatcher = nullptr;
    QFutureWatcher<Outcome>* m_proofWatcher = nullptr;
    CancelFlag m_stop;
    std::optional<Outcome> m_exactResult;
    std::optional<Outcome> m_proofResult;
    Payload m_fallbackOnNeither;
    int m_graceMs = 0;
    bool m_graceDone = false;
    QElapsedTimer m_elapsed;
    QTimer m_graceTimer;
};

#endif // DUALTSUMESEARCHRUNNER_H
