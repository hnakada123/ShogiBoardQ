#ifndef SHOGIENGINETHINKINGMODEL_H
#define SHOGIENGINETHINKINGMODEL_H

/// @file shogienginethinkingmodel.h
/// @brief エンジン思考結果の表示用リストモデルの定義

#include <QAbstractTableModel>
#include <QHash>
#include <QList>
#include <QTimer>
#include <QVariant>
#include <optional>
#include "shogiinforecord.h"

/**
 * @brief エンジンの思考結果（読み筋・評価値等）をテーブル表示するためのモデル
 *
 * 行は ShogiInfoRecord の値で持つ。時間・深さ・ノード数・評価値・上下限・盤面・読み筋の7列を出す。
 * 思考の表は新しい行を先頭に足し、検討の表は multipv の行を更新・挿入する。
 */
class ShogiEngineThinkingModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    /// 列（「盤面」はその行の読み筋の局面を開くボタン）
    enum Column { TimeColumn, DepthColumn, NodesColumn, ScoreColumn, BoundColumn, BoardColumn, PvColumn, ColumnCount };

    explicit ShogiEngineThinkingModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// 評価値の表示（cp は QVariant の数、詰みは ScoreText の「3手詰」）。上下限の記号は別列に出す
    static QVariant scoreDisplay(const UsiScore& score);
    /// 「盤面」列のボタンの文字（列幅の見積もりにも使う）
    static QString boardButtonText();

    /// 指定行のShogiInfoRecordを取得する（読み取り専用）
    const ShogiInfoRecord* recordAt(int row) const;

    /// 指定multipv値を持つ行のインデックスを返す（見つからなければstd::nullopt）
    std::optional<int> findRowByMultipv(int multipv) const;

    /// 思考の表: 先頭に行を足す（先頭と同じ内容なら足さない）。maxRows を超えた古い行は消す
    void prependRow(const ThinkingInfoRow& row, int maxRows);

    /// 思考の表（バッチ更新）: 40ms 間隔でまとめて先頭挿入する（高頻度 info 受信時の UI 再描画負荷を抑える）
    void enqueuePrependRow(const ThinkingInfoRow& row, int maxRows);

    /**
     * @brief 検討の表: multipv の行を更新するか、multipv 順の位置に足す
     * @param maxMultiPV 表示する最大行数（1〜10）。超えた行は末尾から消す
     *
     * 同じ内容なら何もしない。
     */
    void updateByMultipv(const ThinkingInfoRow& row, int maxMultiPV);

    /// 検討の表（バッチ更新）: 40ms 間隔で multipv ごとに最新状態へまとめて反映する
    void enqueueMultipvUpdate(const ThinkingInfoRow& row, int maxMultiPV);

    /// キューに溜まったバッチ更新を即時反映する
    void flushPending();

    /// 指定行数を超えた古い行（末尾）を削除する
    void trimToMaxRows(int maxRows);

    /// すべての行を消す
    void clear();

private slots:
    void onFlushTimeout();

private:
    static constexpr int kBatchIntervalMs = 40;

    void scheduleFlush();

    QList<ShogiInfoRecord> m_rows;
    QTimer m_flushTimer;
    QList<ThinkingInfoRow> m_pendingPrepends;
    int m_pendingPrependMaxRows = 0;
    QHash<int, ThinkingInfoRow> m_pendingMultipv;
    int m_pendingMaxMultiPV = 0;
};

#endif // SHOGIENGINETHINKINGMODEL_H
