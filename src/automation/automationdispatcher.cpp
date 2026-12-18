/// @file automationdispatcher.cpp
/// @brief 自動化 API の JSON-RPC 2.0 解析とメソッド表の実装

#include "automationdispatcher.h"
#include "logcategories.h"

#include <QScopedValueRollback>

#include <QJsonDocument>
#include <QJsonParseError>

#include <exception>
#include <stdexcept>

void AutomationDispatcher::registerMethod(const OperationSpec& spec, Handler handler)
{
    if (spec.name.isEmpty()) {
        throw std::invalid_argument("AutomationDispatcher::registerMethod requires a non-empty OperationSpec name");
    }
    // 制限モードでは OperationMeta::unrestricted が true のメソッドを登録せず MethodNotFound とする
    if (m_restricted && spec.meta.unrestricted.value_or(false)) {
        return;
    }
    m_handlers.insert(spec.name, Entry{spec, std::move(handler)});
}

QStringList AutomationDispatcher::methodNames() const
{
    QStringList names = m_handlers.keys();
    names.sort();
    return names;
}

QJsonObject AutomationDispatcher::makeResult(const QJsonValue& id, const QJsonValue& result)
{
    QJsonObject response;
    response[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
    response[QStringLiteral("id")] = id;
    response[QStringLiteral("result")] = result;
    return response;
}

QJsonObject AutomationDispatcher::makeError(const QJsonValue& id, ErrorKind kind, const QString& message,
                                            const QString& hint)
{
    QJsonObject error;
    error[QStringLiteral("code")] = ErrorKinds::rpcCode(kind);
    error[QStringLiteral("message")] = message;
    QJsonObject data;
    data[QStringLiteral("slug")] = ErrorKinds::slug(kind);
    if (!hint.isEmpty()) data[QStringLiteral("hint")] = hint;
    error[QStringLiteral("data")] = data;
    QJsonObject response;
    response[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
    response[QStringLiteral("id")] = id.isUndefined() ? QJsonValue(QJsonValue::Null) : id;
    response[QStringLiteral("error")] = error;
    return response;
}

QByteArray AutomationDispatcher::handleLine(const QByteArray& line) const
{
    const QByteArray trimmed = line.trimmed();
    if (trimmed.isEmpty()) return {};

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(trimmed, &parseError);
    QJsonObject response;
    if (parseError.error != QJsonParseError::NoError) {
        response = makeError(QJsonValue::Null, ErrorKind::InvalidJson,
                             QStringLiteral("Parse error: %1").arg(parseError.errorString()));
    } else if (document.isArray()) {
        response = makeError(QJsonValue::Null, ErrorKind::InvalidRequest,
                             QStringLiteral("Batch requests are not supported; send one request per line"));
    } else if (!document.isObject()) {
        response = makeError(QJsonValue::Null, ErrorKind::InvalidRequest,
                             QStringLiteral("A JSON-RPC request must be an object"));
    } else {
        response = handleRequest(document.object());
        if (response.isEmpty()) return {};
    }
    return QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n';
}

QJsonObject AutomationDispatcher::handleRequest(const QJsonObject& request) const
{
    const QJsonValue id = request.value(QStringLiteral("id"));
    const bool isNotification = !request.contains(QStringLiteral("id"));

    if (request.value(QStringLiteral("jsonrpc")).toString() != QLatin1String("2.0")) {
        return makeError(id, ErrorKind::InvalidRequest, QStringLiteral("jsonrpc must be \"2.0\""));
    }
    const QJsonValue methodValue = request.value(QStringLiteral("method"));
    if (!methodValue.isString() || methodValue.toString().isEmpty()) {
        return makeError(id, ErrorKind::InvalidRequest, QStringLiteral("method must be a non-empty string"));
    }
    const QJsonValue paramsValue = request.value(QStringLiteral("params"));
    if (!paramsValue.isUndefined() && !paramsValue.isNull() && !paramsValue.isObject()) {
        return makeError(id, ErrorKind::InvalidArgument, QStringLiteral("params must be an object"));
    }

    const QString method = methodValue.toString();
    const auto it = m_handlers.constFind(method);
    if (it == m_handlers.constEnd()) {
        if (isNotification) return {};
        return makeError(id, ErrorKind::UnknownOperation,
                         QStringLiteral("Unknown method \"%1\"").arg(method),
                         QStringLiteral("Available methods: %1").arg(methodNames().join(QStringLiteral(", "))));
    }

    // ハンドラの実行中（入れ子のイベントループ）に届いた要求は実行しない。
    // 実行すると、途中の処理が前提にしている状態を別の要求が作り直してしまう。
    if (m_activeHandlers > 0) {
        if (isNotification) return {};
        return makeError(id, ErrorKind::InvalidState,
                         QStringLiteral("Another request is still running"),
                         QStringLiteral("Wait for the previous response before sending the next request"));
    }

    const QScopedValueRollback<int> activeGuard(m_activeHandlers, m_activeHandlers + 1);

    // すべての登録メソッドは OperationSpec を保持しており、必ず呼ぶ前に引数を検査して既定値を補う
    QJsonObject params = paramsValue.toObject();
    {
        QString error;
        const std::optional<QJsonObject> validated = ParamSpecs::validate(it.value().spec, params, &error);
        if (!validated) {
            if (isNotification) return {};
            return makeError(id, ErrorKind::InvalidArgument, error,
                             QStringLiteral("Run shogiboardq-cli describe for the parameters of %1").arg(method));
        }
        params = *validated;
    }

    QJsonObject response;
    try {
        const QJsonValue result = it.value().handler(params);
        response = makeResult(id, result);
    } catch (const AutomationError& error) {
        qCDebug(lcApp) << "automation" << method << "failed:" << error.code() << error.message();
        response = makeError(id, error.kind(), error.message(), error.hint());
    } catch (const std::exception& error) {
        qCWarning(lcApp) << "automation" << method << "threw:" << error.what();
        response = makeError(id, ErrorKind::InternalError,
                             QStringLiteral("Internal error: %1").arg(QString::fromUtf8(error.what())));
    }
    return isNotification ? QJsonObject() : response;
}
