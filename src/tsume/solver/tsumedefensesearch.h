#ifndef TSUMEDEFENSESEARCH_H
#define TSUMEDEFENSESEARCH_H

/// @file tsumedefensesearch.h
/// @brief 詰将棋対局の内蔵の判定（攻め方が指した後の局面の、玉方の応手と詰みまでの手数）

#include "threadtypes.h"

#include <tsume.h>
#include <tsume_solver.h>

#include <QFutureWatcher>
#include <QObject>

/**
 * @brief 攻め方が指した後の局面を内蔵の探索（Shidare の反復深化＋並列 df-pn）で非同期判定する
 */
class TsumeDefenseSearch : public QObject
{
    Q_OBJECT
public:
    /// 証明数探索の結論が出てから、反復深化の探索の結論を待つ時間（開始からのミリ秒）
    static constexpr int kExactSearchGraceMs = shogi::kTsumeSolverGraceMs;

    explicit TsumeDefenseSearch(QObject* parent = nullptr);
    ~TsumeDefenseSearch() override;

    /// position（玉方の手番）から remainingPlies 手以内に詰むかを調べ始める。動いている探索は捨てる
    void start(const shogi::Position& position, shogi::Color attacker, int remainingPlies, int timeLimitMs);
    /// 探索を止める（finished は出さない）
    void cancel();
    bool isRunning() const { return m_watcher != nullptr; }

signals:
    /// 判定が終わった。Timeout はどちらの探索も判定時間内に結論を出せなかった
    void finished(const shogi::TsumeResult& result);

private slots:
    void onSearchFinished();

private:
    CancelFlag m_stop;
    QFutureWatcher<shogi::TsumeResult>* m_watcher = nullptr;
};

#endif // TSUMEDEFENSESEARCH_H
