#ifndef TSUMEMATEQUERYLINK_H
#define TSUMEMATEQUERYLINK_H

/// @file tsumematequerylink.h
/// @brief 逆算生成が詰将棋エンジンへ問い合わせる窓口（TsumeMateEngineClient の薄いファサード）

#include "mateoracle.h"
#include "tsumemateengineclient.h"

#include <QObject>
#include <QString>

/**
 * @brief 詰将棋エンジン1台との接続と、1件ずつの詰みの問い合わせ
 *
 * 実体は TsumeMateEngineClient へ委譲し、逆算生成向けの既定設定（30 秒起動タイムアウト・
 * 5 回連続無応答時の 1 手詰プローブ・ソフト復旧優先）を提供する。
 */
class TsumeMateQueryLink : public QObject
{
    Q_OBJECT

public:
    struct Options {
        QString enginePath;
        QString engineName;
        int hashMb = 0;                 ///< USI_Hash の上書き（0 は登録設定のまま）
        int threads = 0;                ///< Threads の上書き（0 は登録設定のまま）
        bool requireShortestMate = false; ///< 最短手数確認オプション必須チェックを行うか
    };

    using AskResult = TsumeMateEngineClient::AskResult;

    explicit TsumeMateQueryLink(QObject* parent = nullptr);
    ~TsumeMateQueryLink() override;

    void start(const Options& options);
    void shutdown();
    void restartForRecovery(int restartCount);

    bool isReady() const;
    bool isAwaitingAnswer() const;

    AskResult ask(const QString& sfen, int limitMs, bool strictInfinite);
    const QString& lastQuerySfen() const;
    bool lastQueryWasStrict() const;
    qint64 lastQueryElapsedMs() const;

    void resetHashIfDirty();

signals:
    void ready();
    void aboutToAsk();
    void answered(const MateAnswer& answer, qint64 elapsedMs);
    void unsupported();
    void timedOut();
    void unresponsive();
    void errorOccurred(const QString& message);

private slots:
    void onClientShortestMateUnsupported();
    void onClientError(const QString& message, bool duringStartup);

private:
    TsumeMateEngineClient* m_client = nullptr;  ///< QObject parent 所有
};

#endif // TSUMEMATEQUERYLINK_H
