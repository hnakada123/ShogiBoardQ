#ifndef TSUMESOLUTIONSEARCH_H
#define TSUMESOLUTIONSEARCH_H

/// @file tsumesolutionsearch.h
/// @brief 詰将棋の問題の内蔵の判定（開始局面の、最短の詰み手数と初手・手順）

#include "threadtypes.h"
#include "tsumeevaluation.h"

#include <position.h>
#include <tsume_solver.h>

#include <QFutureWatcher>
#include <QObject>

/**
 * @brief 問題の開始局面（攻め方の手番）を内蔵の探索（Shidare の反復深化＋並列 df-pn）で非同期判定する
 *
 * DetailLevel::LengthOnly / FirstMove / FullLine に応じて必要な深さの PV のみを抽出する。
 */
class TsumeSolutionSearch : public QObject
{
    Q_OBJECT
public:
    /// 手順を求めるとき、証明数探索の結論が出てから反復深化の結論を待つ時間（開始からのミリ秒）
    static constexpr int kExactSearchGraceMs = shogi::kTsumeSolverGraceMs;

    explicit TsumeSolutionSearch(QObject* parent = nullptr);
    ~TsumeSolutionSearch() override;

    /// position（攻め方の手番）が詰むかを調べ始める。detailLevel に応じて手数のみ / 初手のみ / 全手順を求める
    void start(const shogi::Position& position, int timeLimitMs, TsumeEvaluation::DetailLevel detailLevel);
    /// 既存互換オーバーロード（requireLine == true なら FullLine、false なら LengthOnly）
    void start(const shogi::Position& position, int timeLimitMs, bool requireLine)
    {
        start(position, timeLimitMs,
              requireLine ? TsumeEvaluation::DetailLevel::FullLine : TsumeEvaluation::DetailLevel::LengthOnly);
    }
    /// 探索を止める（finished は出さない）
    void cancel();
    bool isRunning() const { return m_watcher != nullptr; }

signals:
    void finished(const TsumeEvaluation& result);

private slots:
    void onSearchFinished();

private:
    CancelFlag m_stop;
    QFutureWatcher<TsumeEvaluation>* m_watcher = nullptr;
};

#endif // TSUMESOLUTIONSEARCH_H
