#ifndef EVALUATIONSERIES_H
#define EVALUATIONSERIES_H

/// @file evaluationseries.h
/// @brief 評価値グラフの点（手数ごとの、先手から見た評価値の列が2本）

#include <QMap>
#include <QObject>
#include <QString>
#include <array>

#include "shogitypes.h"
#include "usiscore.h"

/**
 * @brief 評価値グラフに描く評価値の列（1つ目と2つ目の系列）
 *
 * 評価値は先手から見た値で持つ。エンジンの評価値はそれを出した側から見た値なので、
 * 先手から見た値への直しは core の UsiScore::blackView で行う。グラフ（EvaluationChartWidget）はこの列を描くだけ。
 * 対局では1つ目が先手のエンジン、2つ目が後手のエンジン。検討・棋譜解析・通信対局の自分のエンジンも同じ規則で置く。
 */
class EvaluationSeries : public QObject
{
    Q_OBJECT

public:
    static constexpr int kSeriesCount = 2;

    /// 棋譜解析で疑問手・悪手と判定した手の印（点の上に描く）
    struct MoveMark {
        bool blunder = false;   ///< 悪手（false は疑問手）
        double loss = 0.0;      ///< 勝率の下がり幅（%。文字が重なるときに、大きい手の文字を残す）
        QString label;          ///< 印に添える文（「24手目 △１三角 疑問手」）
    };

    explicit EvaluationSeries(QObject* parent = nullptr);

    /// viewpoint の側から見た score を、series（0・1）の ply 手目に置く（評価値なしは置かない）
    void setScore(int series, int ply, Turn viewpoint, const UsiScore& score);
    /// series の点（手数 → 先手から見た評価値）
    const QMap<int, UsiScore>& scores(int series) const { return m_scores.at(index(series)); }
    /// ply 手目の点に、棋譜解析の判定の印を付ける
    void setMoveMark(int ply, const MoveMark& mark);
    /// 棋譜解析の判定の印（手数 → 印）
    const QMap<int, MoveMark>& moveMarks() const { return m_moveMarks; }
    int count(int series) const { return static_cast<int>(scores(series).size()); }
    bool isEmpty() const { return m_scores[0].isEmpty() && m_scores[1].isEmpty(); }

    /// 系列の名前（エンジン名。空なら表示側の既定の名前）
    QString name(int series) const { return m_names.at(index(series)); }
    void setName(int series, const QString& name);

    /// 棋譜解析の点なら、解析した手順の末尾の手のノード ID（対局・検討の点は -1）
    int analysisLineEnd() const { return m_analysisLineEnd; }
    /// 解析した手順の名前（「本譜」「分岐 2」。グラフの見出しに出す。手順が消えたら空）
    const QString& analysisLineName() const { return m_analysisLineName; }
    void setAnalysisLine(int lineEndNodeId, const QString& name);

    /// 全部の点を消す（解析した手順も無しに戻す）
    void clear();
    /// maxPly 手目より後の点を消す（待った・途中からの再開）
    void trimToPly(int maxPly);

signals:
    /// series の ply 手目に点を置いた（印を付けたときは series = 0）
    void scoreAdded(int series, int ply);
    /// 点を消した。maxPly はその手数より後を消した（全部消したときは -1）
    void scoresTrimmed(int maxPly);
    /// 系列の名前・解析した手順が変わった
    void labelsChanged();

private:
    static size_t index(int series) { return static_cast<size_t>(series == 1 ? 1 : 0); }

    std::array<QMap<int, UsiScore>, kSeriesCount> m_scores;
    std::array<QString, kSeriesCount> m_names;
    QMap<int, MoveMark> m_moveMarks;
    int m_analysisLineEnd = -1;
    QString m_analysisLineName;
};

#endif // EVALUATIONSERIES_H
