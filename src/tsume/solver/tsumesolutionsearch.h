#ifndef TSUMESOLUTIONSEARCH_H
#define TSUMESOLUTIONSEARCH_H

/// @file tsumesolutionsearch.h
/// @brief 詰将棋の問題の内蔵の判定（開始局面の、最短の詰み手数と初手・手順）

#include "dualtsumesearchrunner.h"
#include "position.h"
#include "tsumeevaluation.h"

#include <QObject>

/**
 * @brief 問題の開始局面（攻め方の手番）を内蔵の探索（反復深化＋証明数探索）で判定する
 *
 * 並列レース制御とスレッドプール管理は DualTsumeSearchRunner へ委譲する。
 * DetailLevel::LengthOnly / FirstMove / FullLine に応じて必要な深さの PV のみを抽出する。
 */
class TsumeSolutionSearch : public QObject
{
    Q_OBJECT
public:
    /// 手順を求めるとき、証明数探索の結論が出てから反復深化の結論を待つ時間（開始からのミリ秒）
    static constexpr int kExactSearchGraceMs = 500;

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
    bool isRunning() const { return m_runner->isRunning(); }

signals:
    void finished(const TsumeEvaluation& result);

private slots:
    void onRunnerFinished(const DualTsumeSearchRunner::Payload& payload);

private:
    DualTsumeSearchRunner* m_runner = nullptr;  ///< QObject parent 所有
};

#endif // TSUMESOLUTIONSEARCH_H
