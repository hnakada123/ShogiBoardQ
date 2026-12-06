#ifndef MATEORACLE_H
#define MATEORACLE_H

/// @file mateoracle.h
/// @brief エンジンへの詰みの問い合わせ（go mate）の共通部品

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <optional>

#include "engineoption.h"
#include "usimessages.h"
#include "usiposition.h"

class UsiEngineSession;

/// 詰みの問い合わせの答え
struct MateAnswer {
    enum class Kind {
        Mate,          ///< 詰む（pv は詰み手順）
        NoMate,        ///< 詰まない
        TooLong,       ///< 指定手数以内に詰みがない（それより長い詰みがあるかは不明。絶対不詰キャッシュには登録しない）
        Unknown,       ///< 判定できなかった（時間切れ・打ち切った探索の結果）
        Unsupported,   ///< エンジンが go mate に対応していない
    };
    Kind kind = Kind::Unknown;
    QStringList pv;

    /**
     * @brief エンジンの checkmate 応答を答えにする（変換はここだけ）
     *
     * stop を送った後の応答は、打ち切られた探索の途中の結果かもしれないので Unknown にする。
     */
    static MateAnswer fromCheckmate(const UsiCheckmate& result);
};

Q_DECLARE_METATYPE(MateAnswer)

/**
 * @brief エンジン1台に詰みを問い合わせる（詰みの問い合わせの窓口はここだけ）
 *
 * UsiEngineSession を所有する（CLI の詰み探索・詰将棋の検査と生成）か、借りる（GUI の詰み探索。思考情報・
 * 通信ログを表示するエンジンの枠の Usi::session()）。ask() に answered() で答える。打ち切りの方針（制限時間＋
 * 余裕で stop を送り、その後も答えなければ timedOut）は UsiSearchRequest::mate の1か所で決める。
 * go mate に checkmate でなく bestmove で答えたエンジンの答えは Unknown にする（待ち続けない）。
 * 起動中に頼んだ問い合わせは、初期化が終わってから送る。答えを待つ間に次を頼むと、前の問い合わせは
 * エンジンの側で止めて答えを捨て、次の問い合わせにだけ答える。
 */
class MateOracle : public QObject
{
    Q_OBJECT

public:
    /// エンジンとの接続を自分で持つ
    explicit MateOracle(QObject* parent = nullptr);
    /// 持ち主の接続 session を借りる（起動・問い合わせ・終了はこの部品が行う。接続の寿命は持ち主が決め、
    /// 壊したときにこの部品を消しても接続は止めない）
    explicit MateOracle(UsiEngineSession* session, QObject* parent = nullptr);
    ~MateOracle() override;

    /// 起動を頼む（完了は ready、失敗は戻った後に errorOccurred）
    void start(const QString& enginePath, const QString& engineName);
    /// エンジンを止める（以後の応答は知らせない）
    void quit();
    /// 問い合わせの答えを待っているか
    bool isAsking() const { return m_asking; }

    /// 詰みを問い合わせる。limitMs が 0 以下なら go mate infinite で、打ち切らない。
    /// 起動していない・局面が空なら問い合わせず false
    bool ask(const UsiPosition& position, int limitMs, bool resetHashBefore = false);
    /// go mate infinite で問い合わせ、deadlineMs までに答えなければ stop を送らずに timedOut を知らせる
    bool askWithin(const UsiPosition& position, int deadlineMs, bool resetHashBefore = false);
    /// 問い合わせを打ち切る（答えは Unknown で届く。初期化中も非同期に届ける）
    void stop();
    /// タイムアウト後にプロセスを維持したままソフト復旧を試みる（成否は recovered(bool ok)）
    void recoverAfterTimeout(int stopTimeoutMs = 3000, int readyTimeoutMs = 3000, bool sendUsiNewGame = true);

    /// セッション・ハンドラ設定のファサード（呼び出し側からの深い内部参照を避ける）
    void setInitializationTimeoutMs(int timeoutMs);
    void setSessionOptions(const QList<QPair<QString, QString>>& options);
    std::optional<EngineOption> reportedOption(const QString& name) const;
    void sendUsiNewGame();

    /// エンジンとの接続（オプションの指定・エンジンが報告した値の確認）
    UsiEngineSession* session() const;

signals:
    void ready();
    void answered(const MateAnswer& answer);
    /// stop にも期限にも答えなかった（エンジンが固まっている）
    void timedOut();
    /// recoverAfterTimeout() の完了
    void recovered(bool ok);
    void errorOccurred(const QString& message);

private slots:
    void onReady();
    void onCheckmate(const UsiCheckmate& result);
    void onBestMove(const UsiBestMove& result);
    void onTimedOut();
    void onRecovered(bool ok);
    void onError(const QString& message);
    void deliverCancelledAnswer();
    void deliverRecoveryFailure();

private:
    void connectSession();

    QPointer<UsiEngineSession> m_session;   ///< 自分で持つなら QObject parent 所有、借りたなら持ち主のもの
    bool m_ownsSession = false;
    bool m_started = false;
    bool m_asking = false;
    bool m_cancelDeliveryPending = false;
    bool m_recoveryFailurePending = false;
};

#endif // MATEORACLE_H
