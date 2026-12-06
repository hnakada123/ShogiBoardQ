/// @file automationinteractions.cpp
/// @brief 自動化 API の、応答の後に行う UI 操作の実装

#include "automationinteractions.h"

#include "automationdispatcher.h"

#include <QTimer>
#include <exception>
#include <map>

AutomationDeferredCall::AutomationDeferredCall(std::function<void()> callback, QObject* parent)
    : QObject(parent)
    , m_callback(std::move(callback))
{
}

void AutomationDeferredCall::schedule(std::function<void()> callback, QObject* parent)
{
    auto* call = new AutomationDeferredCall(std::move(callback), parent);
    QTimer::singleShot(0, call, &AutomationDeferredCall::run);
}

void AutomationDeferredCall::run()
{
    // ボタン操作でモーダル画面を閉じると、呼び出し元のボタンや親が破棄されることがある。
    // 実行前の親破棄では予約を取り消し、実行開始後はコールバックの終了まで自身を保つ。
    setParent(nullptr);
    if (m_callback) m_callback();
    deleteLater();
}

namespace {

enum class State { Pending, Running, Done, Failed, Cancelled };

struct Record {
    State state = State::Pending;
    QPointer<QObject> target;
    QJsonObject error;
};

// 自動化 API はメインスレッドだけで使う
std::map<int, Record>& records()
{
    static std::map<int, Record> instance;
    return instance;
}

int& nextId()
{
    static int id = 0;
    return id;
}

QString stateName(State state)
{
    switch (state) {
    case State::Pending: return QStringLiteral("pending");
    case State::Running: return QStringLiteral("running");
    case State::Done: return QStringLiteral("done");
    case State::Failed: return QStringLiteral("failed");
    case State::Cancelled: return QStringLiteral("cancelled");
    }
    return {};
}

void setState(int id, State state, const QJsonObject& error = {})
{
    const auto found = records().find(id);
    if (found == records().end()) return;
    found->second.state = state;
    found->second.error = error;
}

QJsonObject errorJson(ErrorKind kind, const QString& message, const QString& hint = QString())
{
    QJsonObject error = AutomationDispatcher::makeError(QJsonValue(), kind, message, hint)
                            .value(QStringLiteral("error")).toObject();
    return error;
}

void run(int id, const QueuedInteraction& interaction)
{
    if (!interaction.target) {
        setState(id, State::Cancelled,
                 errorJson(ErrorKind::InvalidState, QStringLiteral("The target was closed before the operation ran")));
        return;
    }
    try {
        if (interaction.check) interaction.check();
        setState(id, State::Running);
        interaction.perform();
        setState(id, State::Done);
    } catch (const AutomationError& error) {
        setState(id, State::Failed, errorJson(error.kind(), error.message(), error.hint()));
    } catch (const std::exception& error) {
        setState(id, State::Failed, errorJson(ErrorKind::InternalError, QString::fromUtf8(error.what())));
    }
}

} // namespace

QJsonObject AutomationInteractions::queue(QueuedInteraction interaction, QJsonObject response)
{
    // 予約の時点の検査（失敗すれば予約しない）。実行の直前にも run() でもう一度確かめる
    if (interaction.check) interaction.check();
    const int id = ++nextId();
    auto& all = records();
    all[id].target = interaction.target;
    while (all.size() > static_cast<std::size_t>(kHistoryLimit)) all.erase(all.begin());

    QObject* parent = interaction.target.data();
    // 対象が消えると予約も消える（実行しない）。その場合の状態は status() が cancelled にする
    AutomationDeferredCall::schedule([id, interaction = std::move(interaction)]() { run(id, interaction); }, parent);
    response[QStringLiteral("queued")] = true;
    response[QStringLiteral("interaction")] = id;
    return response;
}

QJsonObject AutomationInteractions::status(int id)
{
    const auto found = records().find(id);
    if (found == records().end())
        throw AutomationError(ErrorKind::NotFound, QStringLiteral("No queued operation %1").arg(id),
                              QStringLiteral("Only the latest %1 operations are kept").arg(kHistoryLimit));
    Record& record = found->second;
    if (record.state == State::Pending && !record.target) {
        record.state = State::Cancelled;
        record.error = errorJson(ErrorKind::InvalidState, QStringLiteral("The target was closed before the operation ran"));
    }
    QJsonObject result{{QStringLiteral("interaction"), id}, {QStringLiteral("state"), stateName(record.state)}};
    if (!record.error.isEmpty()) result[QStringLiteral("error")] = record.error;
    return result;
}
