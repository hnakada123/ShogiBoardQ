#ifndef AUTOMATIONINTERACTIONS_H
#define AUTOMATIONINTERACTIONS_H

/// @file automationinteractions.h
/// @brief 自動化 API の、応答の後に行う UI 操作（予約・実行時の再検査・結果の記録）

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <functional>
#include <map>

/**
 * @brief 応答を返した後にメインスレッドで実行する遅延呼び出し
 *
 * モーダルダイアログを開く動作や終了処理を、JSON-RPC の応答送信後に実行するために使う。
 * `run()` の後に自身を削除する。UI 操作は AutomationInteractionTracker::queue で予約し、
 * これを直接使うのは app.quit だけ。
 */
class AutomationDeferredCall : public QObject
{
    Q_OBJECT
public:
    explicit AutomationDeferredCall(std::function<void()> callback, QObject* parent = nullptr);
    /// 次のイベントループ反復で callback を実行するよう予約する
    static void schedule(std::function<void()> callback, QObject* parent);

public slots:
    void run();

private:
    std::function<void()> m_callback;
};

/**
 * @brief 応答の後に行う UI 操作1つ
 *
 * モーダルダイアログを開く操作でも応答を返せるよう、操作は応答の後のイベントループで行う。
 * check は予約の時点（失敗すればその場でエラーの応答）と、実行の直前（応答の後に対象が隠れた・
 * 別のダイアログに遮られた、など）の2回走る。メソッドは同じ検査を予約の前に書かない。
 */
struct QueuedInteraction {
    QPointer<QObject> target;     ///< 操作の対象。実行前に消えたら取り消す
    std::function<void()> check;  ///< 予約の時点と実行の直前の検査（AutomationError を投げて止める。省略可）
    std::function<void()> perform; ///< 操作。AutomationError を投げれば失敗として記録する
};

/**
 * @brief 予約した UI 操作とその結果をサーバー単位で保持するトラッカー
 *
 * AutomationServer が所有し、AutomationContext 経由でメソッドへ渡す。
 * 結果は `ui.interaction` で引ける: state は pending / running / done / failed / cancelled。
 */
class AutomationInteractionTracker : public QObject
{
    Q_OBJECT
public:
    static constexpr int kHistoryLimit = 256;

    explicit AutomationInteractionTracker(QObject* parent = nullptr);

    /// interaction の check を走らせてから予約し、response に "queued": true と "interaction"（番号）を足して返す。
    QJsonObject queue(QueuedInteraction interaction, QJsonObject response);

    /// 番号の操作の状態 {interaction, state, error?}。知らない番号・古くて消えた番号は AutomationError（NotFound）
    QJsonObject status(int id);

    /// テストやコンテキスト未指定時のフォールバック用既定インスタンス
    static AutomationInteractionTracker& defaultInstance();

private:
    enum class State { Pending, Running, Done, Failed, Cancelled };

    struct Record {
        State state = State::Pending;
        QPointer<QObject> target;
        QJsonObject error;
    };

    static QString stateName(State state);
    static QJsonObject errorJson(int kindInt, const QString& message, const QString& hint = QString());
    void setState(int id, State state, const QJsonObject& error = {});
    void execute(int id, const QueuedInteraction& interaction);

    std::map<int, Record> m_records;
    int m_nextId = 0;
};

namespace AutomationInteractions {

inline constexpr int kHistoryLimit = AutomationInteractionTracker::kHistoryLimit;

/// tracker が指定されていればそのトラッカーへ、nullptr なら既定インスタンスへ委譲する
QJsonObject queue(AutomationInteractionTracker* tracker, QueuedInteraction interaction, QJsonObject response);
QJsonObject status(AutomationInteractionTracker* tracker, int id);

/// 既定インスタンス向け簡易ラッパ
QJsonObject queue(QueuedInteraction interaction, QJsonObject response);
QJsonObject status(int id);

} // namespace AutomationInteractions

#endif // AUTOMATIONINTERACTIONS_H
