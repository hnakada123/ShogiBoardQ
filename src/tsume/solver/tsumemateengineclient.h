#ifndef TSUMEMATEENGINECLIENT_H
#define TSUMEMATEENGINECLIENT_H

/// @file tsumemateengineclient.h
/// @brief 詰将棋外部エンジン1台との共通クライアント（状態機械・ソフト復旧・プローブ・最短手数検証）

#include "engineoption.h"
#include "mateoracle.h"
#include "threadtypes.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

class TsumeLocalSolver;

/**
 * @brief 外部詰将棋エンジン 1 台との接続・問い合わせ・タイムアウト復旧を統一管理するクライアント
 *
 * TsumeMateEngine（対局・一覧判定）と TsumeMateQueryLink（逆算生成）の共通基盤。
 * - 明示的状態機械（Stopped / Starting / Probing / Ready / Querying / Recovering）
 * - RegisteredEngines からの登録名自動解決・最短手数確認オプション（KomoringHeights 等。スレッド数は1）の適用と検証
 * - タイムアウト時はまず MateOracle::recoverAfterTimeout() によるソフト復旧（プロセス・ハッシュ維持）を試み、
 *   失敗したときのみプロセス再起動＋連続無応答時プローブへフォールバックする
 * - ask() が受理されたときのみ aboutToAsk / 状態 / hashDirty を更新し、拒否・エラー時の状態残留を防ぐ
 */
class TsumeMateEngineClient : public QObject
{
    Q_OBJECT

public:
    enum class State {
        Stopped,
        Starting,
        Probing,
        Ready,
        Querying,
        Recovering,
    };

    struct Config {
        QString enginePath;
        QString engineName;                       ///< 空なら RegisteredEngines から enginePath で自動解決
        bool useBuiltinSolver = false;            ///< true なら外部 USI エンジンを使わず内蔵 df-pn で問い合わせを処理する
        int initTimeoutMs = 15000;                ///< 起動〜readyok タイムアウト
        bool requireShortestMate = false;         ///< 最短手数確認オプション（PostSearchLevel=MinLength 等）を必須にする
        int hashMb = 0;                           ///< USI_Hash の上書き（0 は登録設定のまま）
        int threads = 0;                          ///< Threads の指定（0 は requiredOptions() の1スレッド）
        bool enableProbeOnRepeatedTimeouts = false; ///< 連続タイムアウト時に 1 手詰プローブで死活確認するか
        int probeAfterTimeouts = 5;               ///< 連続無応答タイムアウト何回後にプローブするか
        int softStopTimeoutMs = 1500;             ///< ソフト復旧時の stop 応答待ち上限
        int softReadyTimeoutMs = 3000;            ///< ソフト復旧時の isready/readyok 待ち上限

        /// 内蔵 df-pn 探索器向けプリセット（外部エンジン不要）
        static Config forBuiltin()
        {
            Config c;
            c.useBuiltinSolver = true;
            return c;
        }

        /// 逆算生成向けプリセット（30秒起動・5回連続タイムアウトで1手詰プローブ・ソフト復旧優先）
        static Config forRetrograde(const QString& path, const QString& name,
                                    int hash = 0, int threadCount = 0, bool shortestMate = false)
        {
            if (path.isEmpty()) return forBuiltin();
            Config c;
            c.enginePath = path;
            c.engineName = name;
            c.initTimeoutMs = 30000;
            c.requireShortestMate = shortestMate;
            c.hashMb = hash;
            c.threads = threadCount;
            c.enableProbeOnRepeatedTimeouts = true;
            c.probeAfterTimeouts = 5;
            c.softStopTimeoutMs = 1500;
            c.softReadyTimeoutMs = 3000;
            return c;
        }
    };

    /// 問い合わせを送った結果
    enum class AskResult {
        Unavailable,  ///< 起動していない・Ready でない・局面を読めない
        Sent,         ///< 送信完了（結果は answered / unsupported / timedOut / errorOccurred）
        Refused,      ///< エンジン接続が問い合わせを受理しなかった
    };

    explicit TsumeMateEngineClient(QObject* parent = nullptr);
    ~TsumeMateEngineClient() override;

    /// 最短手数の確認に必要で、この接続に限って指定するオプション（エンジンが報告したものだけを送る。
    /// CLI の verify-tsume・generate-tsume も使うので、接続を作らずに使えるようヘッダーに置く）。
    /// スレッド数は1にする: KomoringHeights 1.1.0 は、複数スレッド（既定は4）のまま同じ接続で問い合わせを
    /// 続けると、同じ局面への答えが実行のたびに変わる（不詰の局面に詰みの手順・途中で切れた手順）。
    /// 1スレッドでは起きない（docs/dev/tsume-play.md）。ハッシュなどは登録済みの設定のまま
    static QList<QPair<QString, QString>> requiredOptions()
    {
        return {{QStringLiteral("PostSearchLevel"), QStringLiteral("MinLength")},
                {QStringLiteral("GenerateAllLegalMoves"), QStringLiteral("true")},
                {QStringLiteral("RootIsAndNodeIfChecked"), QStringLiteral("false")},
                {QStringLiteral("NodesLimit"), QStringLiteral("0")},
                {QStringLiteral("MultiPV"), QStringLiteral("1")},
                {QStringLiteral("Threads"), QStringLiteral("1")}};
    }
    /// 最短手数を確認できるエンジンか（PostSearchLevel の MinLength・GenerateAllLegalMoves・RootIsAndNodeIfChecked）
    static bool canVerifyShortestMate(const std::function<std::optional<EngineOption>(const QString&)>& lookup);
    /// 登録エンジンの保存済みのオプションで判定する
    static bool canVerifyShortestMate(const QList<EngineOption>& options);

    /// 設定に従ってエンジンを起動する（起動中なら停止してから開始。完了は ready）
    void start(const Config& config);
    /// エンジンを停止し、全状態を Stopped へ戻す（以後の応答は通知しない）
    void shutdown();
    /// タイムアウト後の復旧を行う（まずソフト復旧を試み、失敗したらプロセス再起動へフォールバック。完了は ready）
    void recoverAfterTimeout(int restartCount = 0);
    /// 実行中の問い合わせをソフト中断する（プロセス・ハッシュを維持したまま stop + usinewgame + isready で復旧。完了は ready）
    void softAbortQuery();

    /// sfen の詰みを問い合わせる。strictInfinite なら go mate infinite の自然終了のみ確定。
    /// resetHashBefore が true なら直前に usinewgame を送る。maxPlies > 0 は内蔵 df-pn の手数上限。
    AskResult ask(const QString& sfen, int limitMs, bool strictInfinite, bool resetHashBefore = false,
                  int maxPlies = 0);
    /// 制限時間つき探索で置換表が汚れていれば usinewgame でリセットする
    void resetHashIfDirty();

    State state() const { return m_state; }
    bool isBuiltin() const { return m_config.useBuiltinSolver; }
    bool isReady() const { return m_state == State::Ready; }
    bool isQuerying() const { return m_state == State::Querying; }
    const Config& config() const { return m_config; }
    const QString& lastQuerySfen() const { return m_lastQuerySfen; }
    bool lastQueryWasStrict() const { return m_lastQueryWasStrict; }
    qint64 lastQueryElapsedMs() const { return m_queryTimer.isValid() ? m_queryTimer.elapsed() : 0; }

signals:
    void ready();
    /// 問い合わせ送信が受理された直後（問い合わせ回数のカウント等に使用）
    void aboutToAsk();
    /// 答え（Unsupported は unsupported() で通知）
    void answered(const MateAnswer& answer, qint64 elapsedMs);
    void unsupported();
    /// requireShortestMate == true で、エンジンが最短手数確認オプションを備えていなかった
    void shortestMateUnsupported();
    /// 期限までに答えなかった
    void timedOut();
    /// 連続無応答後の 1 手詰プローブにも応答しなかった
    void unresponsive();
    /// 起動時（duringStartup == true）または実行中のエラー
    void errorOccurred(const QString& message, bool duringStartup);

private slots:
    void onBuiltinReady();
    void onLocalQueryFinished();
    void onOracleReady();
    void onOracleAnswered(const MateAnswer& answer);
    void onOracleTimedOut();
    void onOracleRecovered(bool ok);
    void onOracleError(const QString& message);

private:
    struct LocalQueryResult {
        MateAnswer answer;
        qint64 elapsedMs = 0;
    };

    void launch(bool probeFirst);
    void destroyOracle();
    void cancelLocalQuery();
    void sendProbe();

    Config m_config;
    MateOracle* m_oracle = nullptr;  ///< 起動・再起動ごとに生成（QObject parent 所有）
    std::shared_ptr<TsumeLocalSolver> m_localSolver;
    CancelFlag m_localCancel;
    QFutureWatcher<LocalQueryResult> m_localWatcher;
    std::uint64_t m_sessionGen = 0;
    std::uint64_t m_localQueryGen = 0;
    State m_state = State::Stopped;
    bool m_lastQueryWasStrict = false;
    bool m_hashDirty = false;
    bool m_probeOnReady = false;
    int m_unansweredTimeouts = 0;
    int m_pendingRestartCount = 0;
    QString m_lastQuerySfen;
    QElapsedTimer m_queryTimer;
};

#endif // TSUMEMATEENGINECLIENT_H
