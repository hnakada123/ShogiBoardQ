#ifndef TSUMEDEFENSESEARCH_H
#define TSUMEDEFENSESEARCH_H

/// @file tsumedefensesearch.h
/// @brief 詰将棋対局の内蔵の判定（攻め方が指した後の局面の、玉方の応手と詰みまでの手数）

#include "dualtsumesearchrunner.h"
#include "tsume.h"

#include <QObject>

/**
 * @brief 攻め方が指した後の局面を内蔵の探索（反復深化＋証明数探索）で判定する
 *
 * 並列レース制御とスレッドプール管理は DualTsumeSearchRunner へ委譲し、
 * 本クラスは攻め手後のタスク定義と結果変換ポリシーのみを担当する。
 */
class TsumeDefenseSearch : public QObject
{
    Q_OBJECT
public:
    /// 証明数探索の結論が出てから、反復深化の探索の結論を待つ時間（開始からのミリ秒）
    static constexpr int kExactSearchGraceMs = 500;

    explicit TsumeDefenseSearch(QObject* parent = nullptr);
    ~TsumeDefenseSearch() override;

    /// position（玉方の手番）から remainingPlies 手以内に詰むかを調べ始める。動いている探索は捨てる
    void start(const shogi::Position& position, shogi::Color attacker, int remainingPlies, int timeLimitMs);
    /// 探索を止める（finished は出さない）
    void cancel();
    bool isRunning() const { return m_runner->isRunning(); }

signals:
    /// 判定が終わった。Timeout はどちらの探索も判定時間内に結論を出せなかった
    void finished(const shogi::TsumeResult& result);

private slots:
    void onRunnerFinished(const DualTsumeSearchRunner::Payload& payload);

private:
    DualTsumeSearchRunner* m_runner = nullptr;  ///< QObject parent 所有
};

#endif // TSUMEDEFENSESEARCH_H
