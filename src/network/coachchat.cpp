/// @file coachchat.cpp
/// @brief ローカルのチャット補完 API。局面が変わるたびに通信と履歴を破棄する。

#include "coachchat.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QTimer>
#include <utility>

namespace {
constexpr qint64 kMaxReply = 256 * 1024;

QJsonObject message(const QString& role, const QString& content)
{
    return {{QStringLiteral("role"), role}, {QStringLiteral("content"), content}};
}
} // namespace

CoachChat::CoachChat(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_deadline(new QTimer(this))
{
    m_network->setProxy(QNetworkProxy::NoProxy);
    m_deadline->setSingleShot(true);
    connect(m_deadline, &QTimer::timeout, this, &CoachChat::timedOut);
}

CoachChat::~CoachChat()
{
    abort();
}

bool CoachChat::ask(quint16 port, const QString& model, const QString& evidence, const QString& question)
{
    if (m_reply || !port || model.trimmed().isEmpty() || question.trimmed().isEmpty() || evidence.isEmpty())
        return false;
    QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:%1/v1/chat/completions").arg(port)));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QString prompt = QStringLiteral(
        "You teach shogi to beginners. Reply briefly in the language of the question. "
        "Use only the supplied verified board effects and legal example lines. "
        "Example moves are not forced. Never invent moves, guaranteed gains, or an engine's motives. "
        "If the evidence does not answer the question, say so.\n") + evidence;
    QJsonArray messages{message(QStringLiteral("system"), prompt)};
    for (const auto& entry : std::as_const(m_history)) messages.append(entry);
    m_question = question;
    messages.append(message(QStringLiteral("user"), question));
    const QJsonObject input{{QStringLiteral("model"), model.trimmed()}, {QStringLiteral("messages"), messages},
                            {QStringLiteral("stream"), false}, {QStringLiteral("max_tokens"), 512}};
    m_reply = m_network->post(request, QJsonDocument(input).toJson(QJsonDocument::Compact));
    m_reply->setReadBufferSize(kMaxReply + 1);
    connect(m_reply, &QNetworkReply::readyRead, this, &CoachChat::checkSize);
    connect(m_reply, &QNetworkReply::finished, this, &CoachChat::finish);
    m_deadline->start(90000);
    return true;
}

void CoachChat::abort()
{
    m_deadline->stop();
    if (!m_reply) return;
    disconnect(m_reply, nullptr, this, nullptr);
    m_reply->abort();
    m_reply->deleteLater();
    m_reply.clear();
}

void CoachChat::reset()
{
    abort();
    m_history = {};
    m_question.clear();
}

void CoachChat::checkSize()
{
    if (m_reply && m_reply->bytesAvailable() > kMaxReply) timedOut();
}

void CoachChat::timedOut()
{
    abort();
    emit failed();
}

void CoachChat::finish()
{
    m_deadline->stop();
    if (!m_reply) return;
    auto* reply = m_reply.data();
    m_reply.clear();
    reply->deleteLater();
    QString text;
    if (reply->error() == QNetworkReply::NoError && reply->bytesAvailable() <= kMaxReply
        && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        const auto choices = obj.value(QStringLiteral("choices")).toArray();
        if (!choices.isEmpty())
            text = choices.first().toObject().value(QStringLiteral("message")).toObject()
                .value(QStringLiteral("content")).toString().trimmed().left(4096);
    }
    if (text.isEmpty()) {
        emit failed();
        return;
    }
    m_history.append(message(QStringLiteral("user"), m_question));
    m_history.append(message(QStringLiteral("assistant"), text));
    while (m_history.size() > 8) m_history.removeFirst();
    emit answered(text);
}
