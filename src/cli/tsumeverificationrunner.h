#ifndef TSUMEVERIFICATIONRUNNER_H
#define TSUMEVERIFICATIONRUNNER_H

/// @file tsumeverificationrunner.h
/// @brief 登録エンジンを使って 1 局面の余詰検査を行う実行器（CLI 用）

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>

#include "tsumeshogiverifier.h"

class AsyncMateQueryDriver;
class MateEngineClientBackend;
class TsumeMateEngineClient;
class TsumeVerificationJob;

/**
 * @brief 1局面の唯一解の検査（TsumeVerificationJob）を内蔵 Shidare または外部 USI エンジンで進める
 *
 * enginePath が空のときは内蔵 Shidare（インプロセス df-pn）、指定時は外部 USI エンジンを使う。
 * 手順（1回の問い合わせ上限・総予算）は詰将棋生成の検査と同じ部品（TsumeVerificationJob）で決まる。生成と違い、
 * 上限までに答えの出ない問い合わせが残ったら、総予算（timeoutMs）を使い切るまで上限を延ばして調べ直す。
 */
class TsumeVerificationRunner : public QObject
{
    Q_OBJECT

public:
    struct Request {
        QString enginePath;
        QString engineName;
        QString sfen;
        int targetMoves = 3;
        int timeoutMs = 15000;
        bool allowFinalMoveAlternatives = true;
        bool requireNoSurplus = false;
        int queryMaxMs = 0; ///< 1回の問い合わせの最初の上限（0 は TsumeVerificationJob::kQueryMaxMs）
    };

    explicit TsumeVerificationRunner(QObject* parent = nullptr);
    ~TsumeVerificationRunner() override;

    /// SFEN が詰将棋の局面でなければ（結果は TsumeshogiVerifier::Status::Invalid）エンジンを起動せずに false。
    /// エンジンの起動の失敗は戻った後に errorOccurred で届く
    [[nodiscard]] bool start(const Request& request);
    void abort();

    static QString statusName(TsumeshogiVerifier::Status status);

signals:
    void finished(TsumeshogiVerifier::Status status, const QStringList& pv, int queries, qint64 elapsedMs);
    void errorOccurred(const QString& message);

private slots:
    void onReady();
    void onFinished();
    void onUnsupported();
    void onNoResponse();
    void onEngineError(const QString& message, bool duringStartup);

private:
    void fail(const QString& message);

    TsumeMateEngineClient* m_client = nullptr;     ///< QObject parent 所有
    MateEngineClientBackend* m_backend = nullptr;  ///< QObject parent 所有
    AsyncMateQueryDriver* m_driver = nullptr;      ///< QObject parent 所有
    std::unique_ptr<TsumeVerificationJob> m_job;
    QElapsedTimer m_elapsed;
    bool m_useBuiltin = false;
    bool m_done = false;
    bool m_aborted = false;
};

#endif // TSUMEVERIFICATIONRUNNER_H
