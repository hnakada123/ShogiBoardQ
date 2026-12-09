/// @file automationinteractions.cpp
/// @brief 自動化 API の、応答の後に行う UI 操作の実装

#include "automationinteractions.h"

#include "automationdispatcher.h"

#include <QTimer>
#include <exception>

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

AutomationInteractionTracker::AutomationInteractionTracker(QObject* parent)
    : QObject(parent)
{
}

AutomationInteractionTracker& AutomationInteractionTracker::defaultInstance()
{
    static AutomationInteractionTracker instance;
    return instance;
}

QString AutomationInteractionTracker::stateName(State state)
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

QJsonObject AutomationInteractionTracker::errorJson(int kindInt, const QString& message, const QString& hint)
{
    return AutomationDispatcher::makeError(QJsonValue(), static_cast<ErrorKind>(kindInt), message, hint)
        .value(QStringLiteral("error")).toObject();
}

void AutomationInteractionTracker::setState(int id, State state, const QJsonObject& error)
{
    const auto found = m_records.find(id);
    if (found == m_records.end()) return;
    found->second.state = state;
    found->second.error = error;
}

void AutomationInteractionTracker::execute(int id, const QueuedInteraction& interaction)
{
    if (!interaction.target) {
        setState(id, State::Cancelled,
                 errorJson(static_cast<int>(ErrorKind::InvalidState),
                           QStringLiteral("The target was closed before the operation ran")));
        return;
    }
    try {
        if (interaction.check) interaction.check();
        setState(id, State::Running);
        interaction.perform();
        setState(id, State::Done);
    } catch (const AutomationError& error) {
        setState(id, State::Failed, errorJson(static_cast<int>(error.kind()), error.message(), error.hint()));
    } catch (const std::exception& error) {
        setState(id, State::Failed,
                 errorJson(static_cast<int>(ErrorKind::InternalError), QString::fromUtf8(error.what())));
    }
}

QJsonObject AutomationInteractionTracker::queue(QueuedInteraction interaction, QJsonObject response)
{
    // 予約の時点の検査（失敗すれば予約しない）。実行の直前にも execute() でもう一度確かめる
    if (interaction.check) interaction.check();
    const int id = ++m_nextId;
    m_records[id].target = interaction.target;
    while (m_records.size() > static_cast<std::size_t>(kHistoryLimit)) {
        m_records.erase(m_records.begin());
    }

    QObject* parent = interaction.target.data();
    const QPointer<AutomationInteractionTracker> guard(this);
    // 対象が消えると予約も消える（実行しない）。その場合の状態は status() が cancelled にする
    AutomationDeferredCall::schedule(
        [guard, id, interaction = std::move(interaction)]() {
            if (guard) guard->execute(id, interaction);
        },
        parent);
    response[QStringLiteral("queued")] = true;
    response[QStringLiteral("interaction")] = id;
    return response;
}

QJsonObject AutomationInteractionTracker::status(int id)
{
    const auto found = m_records.find(id);
    if (found == m_records.end()) {
        throw AutomationError(ErrorKind::NotFound, QStringLiteral("No queued operation %1").arg(id),
                              QStringLiteral("Only the latest %1 operations are kept").arg(kHistoryLimit));
    }
    Record& record = found->second;
    if (record.state == State::Pending && !record.target) {
        record.state = State::Cancelled;
        record.error = errorJson(static_cast<int>(ErrorKind::InvalidState),
                                 QStringLiteral("The target was closed before the operation ran"));
    }
    QJsonObject result{{QStringLiteral("interaction"), id}, {QStringLiteral("state"), stateName(record.state)}};
    if (!record.error.isEmpty()) result[QStringLiteral("error")] = record.error;
    return result;
}

QJsonObject AutomationInteractions::queue(AutomationInteractionTracker* tracker,
                                          QueuedInteraction interaction, QJsonObject response)
{
    auto& target = tracker ? *tracker : AutomationInteractionTracker::defaultInstance();
    return target.queue(std::move(interaction), std::move(response));
}

QJsonObject AutomationInteractions::status(AutomationInteractionTracker* tracker, int id)
{
    auto& target = tracker ? *tracker : AutomationInteractionTracker::defaultInstance();
    return target.status(id);
}

QJsonObject AutomationInteractions::queue(QueuedInteraction interaction, QJsonObject response)
{
    return AutomationInteractionTracker::defaultInstance().queue(std::move(interaction), std::move(response));
}

QJsonObject AutomationInteractions::status(int id)
{
    return AutomationInteractionTracker::defaultInstance().status(id);
}
