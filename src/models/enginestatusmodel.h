#ifndef ENGINESTATUSMODEL_H
#define ENGINESTATUSMODEL_H

/// @file enginestatusmodel.h
/// @brief エンジン1台の情報欄（エンジン名・探索状況）と通信ログの行

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <deque>

#include "enginesearchstatus.h"

/**
 * @brief エンジン1台の情報欄の値と、通信ログの行の知らせ
 *
 * - 情報欄: エンジン名（engineNameChanged）と、探索状況・予想手（statusChanged）。探索状況は数値で持ち、
 *   書式は表示する側（EngineInfoWidget）が決める
 * - 通信ログ: 行を溜めずに logLinesAppended で知らせる（UsiLogPanel が表示する）
 */
class EngineStatusModel : public QObject
{
    Q_OBJECT

public:
    explicit EngineStatusModel(QObject* parent = nullptr);

    QString engineName() const { return m_engineName; }
    /// 探索状況（info に含まれた項目を重ねたもの）
    const EngineSearchStatus& status() const { return m_status; }
    /// 予想手（相手の手の予想。表記済み）
    QString predictedMove() const { return m_predictedMove; }

    void setEngineName(const QString& engineName);
    /// info の探索状況を 40ms 間隔でまとめて反映する
    void enqueueStatusUpdate(const EngineSearchStatus& status);
    /// 探索状況を置き換える
    void setStatus(const EngineSearchStatus& status);
    void setPredictedMove(const QString& move);
    /// 通信ログの行を 40ms 間隔でまとめて知らせる
    void enqueueLogLine(const QString& line);
    /// キューに溜まった探索状況・通信ログを即時反映する
    void flushPending();
    /// 探索状況・予想手を消す（エンジン名は残す。エンジンを結んだまま前の探索の表示だけを消す）
    void clearStatus();
    /// エンジン名・探索状況・予想手を消す（エンジンを結んでいないとき）
    void clear();

signals:
    void engineNameChanged();
    /// 探索状況・予想手が変わった
    void statusChanged();
    /// 通信ログの複数行がバッチで届いた（→ UsiLogPanel）
    void logLinesAppended(const QStringList& lines);

private slots:
    void onFlushTimeout();

private:
    static constexpr int kBatchIntervalMs = 40;
    static constexpr std::size_t kMaxPendingLogLines = 5000;

    void scheduleFlush();

    QString m_engineName;
    EngineSearchStatus m_status;
    QString m_predictedMove;
    QTimer m_flushTimer;
    EngineSearchStatus m_pendingStatus;
    bool m_statusPending = false;
    std::deque<QString> m_pendingLogLines;
};

#endif // ENGINESTATUSMODEL_H
