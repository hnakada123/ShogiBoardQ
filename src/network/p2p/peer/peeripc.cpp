/// @file peeripc.cpp
/// @brief 通信プロセスとの IPC フレーミング・外枠検証・基本フィールドパーサの実装
/// （メソッド表・要求ビルダー・応答/通知デコーダは peeripc_generated.cpp へ自動生成）

#include "peeripc.h"
#include "peeripc_detail.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

#include <utility>
#include <vector>

namespace PeerIpc {

namespace Detail {

bool isPrintableAscii(const QString& text)
{
    for (const QChar c : text) {
        if (c.unicode() < 0x20 || c.unicode() > 0x7E) return false;
    }
    return true;
}

bool isPeerIdText(const QString& text)
{
    static const QString alphabet = QStringLiteral("123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz");
    if (text.isEmpty() || text.size() > 128) return false;
    for (const QChar c : text) {
        if (!alphabet.contains(c)) return false;
    }
    return true;
}

Fields::Fields(QJsonObject object)
    : m_object(std::move(object))
{
}

QString Fields::text(const char* name, int maxLength)
{
    const QJsonValue v = take(name);
    if (!v.isString() || v.toString().size() > maxLength || !isPrintableAscii(v.toString())) return failed<QString>();
    return v.toString();
}

QString Fields::peerIdText(const char* name)
{
    const QJsonValue v = take(name);
    if (!v.isString() || !isPeerIdText(v.toString())) return failed<QString>();
    return v.toString();
}

void Fields::oneOf(const char* name, std::initializer_list<const char*> words)
{
    const QJsonValue v = take(name);
    if (v.isString()) {
        const QString s = v.toString();
        for (const char* w : words) {
            if (s == QLatin1String(w)) return;
        }
    }
    m_ok = false;
}

QByteArray Fields::hex32(const char* name)
{
    const QJsonValue v = take(name);
    const QString s = v.toString();
    if (!v.isString() || s.size() != 64) return failed<QByteArray>();
    for (const QChar c : s) {
        if (!((c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f')))) {
            return failed<QByteArray>();
        }
    }
    return QByteArray::fromHex(s.toLatin1());
}

QByteArray Fields::base64(const char* name, int maxLength)
{
    const std::optional<QByteArray> bytes = decodeBase64(take(name), maxLength);
    return bytes ? *bytes : failed<QByteArray>();
}

QList<QByteArray> Fields::base64List(const char* name, int maxCount, int maxLength)
{
    const QJsonValue v = take(name);
    if (!v.isArray() || v.toArray().size() > maxCount) return failed<QList<QByteArray>>();
    QList<QByteArray> list;
    const QJsonArray array = v.toArray();
    for (const auto& item : array) {
        const std::optional<QByteArray> bytes = decodeBase64(item, maxLength);
        if (!bytes) return failed<QList<QByteArray>>();
        list.append(*bytes);
    }
    return list;
}

quint64 Fields::u64(const char* name)
{
    const std::optional<quint64> n = parseU64(take(name));
    return n ? *n : failed<quint64>();
}

int Fields::integer(const char* name, int minimum, int maximum)
{
    const QJsonValue v = take(name);
    if (!v.isDouble()) return failed<int>();
    const double d = v.toDouble();
    // 範囲を先に確かめる（範囲外の値を int にすると未定義動作）。NaN は比べると偽になる
    if (!(d >= minimum && d <= maximum)) return failed<int>();
    const int n = static_cast<int>(d);
    return d == static_cast<double>(n) ? n : failed<int>();
}

bool Fields::boolean(const char* name)
{
    const QJsonValue v = take(name);
    return v.isBool() ? v.toBool() : failed<bool>();
}

QStringList Fields::texts(const char* name, int maxCount, int maxLength)
{
    const QJsonValue v = take(name);
    if (!v.isArray() || v.toArray().size() > maxCount) return failed<QStringList>();
    QStringList list;
    const QJsonArray array = v.toArray();
    for (const auto& item : array) {
        if (!item.isString() || item.toString().size() > maxLength || !isPrintableAscii(item.toString())) {
            return failed<QStringList>();
        }
        list.append(item.toString());
    }
    return list;
}

QJsonObject Fields::object(const char* name)
{
    const QJsonValue v = take(name);
    return v.isObject() ? v.toObject() : failed<QJsonObject>();
}

QJsonValue Fields::take(const char* name)
{
    const auto it = m_object.constFind(QLatin1String(name));
    if (it == m_object.constEnd()) {
        m_ok = false;
        return QJsonValue(QJsonValue::Undefined);
    }
    ++m_taken;
    return it.value();
}

std::optional<QByteArray> Fields::decodeBase64(const QJsonValue& v, int maxLength)
{
    if (!v.isString() || v.toString().size() > maxLength) return std::nullopt;
    const auto decoded = QByteArray::fromBase64Encoding(v.toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded) return std::nullopt;
    return decoded.decoded;
}

} // namespace Detail

namespace {

namespace S = P2p::Schema::Ipc;
using Detail::Word;

/// 招待の要求が断られた理由（表にない code は Unreadable）
constexpr Word<InviteRejection> kInviteRejections[] = {
    {S::ErrorCodes::kInviteExpired, InviteRejection::Expired},
    {S::ErrorCodes::kInviteWrongNetwork, InviteRejection::WrongNetwork},
    {S::ErrorCodes::kInviteOwn, InviteRejection::Own},
    {S::ErrorCodes::kInviteNotFound, InviteRejection::NotFound},
    {S::ErrorCodes::kInviteNoNode, InviteRejection::NoNode},
};

std::optional<quint16> parseHex4(QByteArrayView json, qsizetype pos)
{
    if (pos + 4 > json.size()) return std::nullopt;
    quint16 value = 0;
    for (qsizetype k = 0; k < 4; ++k) {
        const char c = json.at(pos + k);
        quint16 digit = 0;
        if (c >= '0' && c <= '9') digit = static_cast<quint16>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<quint16>(10 + (c - 'a'));
        else if (c >= 'A' && c <= 'F') digit = static_cast<quint16>(10 + (c - 'A'));
        else return std::nullopt;
        value = static_cast<quint16>((value << 4) | digit);
    }
    return value;
}

bool skipJsonString(QByteArrayView json, qsizetype& pos)
{
    const qsizetype n = json.size();
    ++pos;
    while (pos < n) {
        const char c = json.at(pos);
        if (c == '\\') {
            pos += 2;
            continue;
        }
        if (c == '"') return true;
        ++pos;
    }
    return false;
}

/// 開始 '"' の位置 pos からキー文字列を単一パスでデコードし、終了 '"' の位置へ進める
std::optional<QString> decodeJsonKey(QByteArrayView json, qsizetype& pos)
{
    const qsizetype n = json.size();
    ++pos;
    qsizetype segStart = pos;
    QString out;
    bool hasEscape = false;
    while (pos < n) {
        const char c = json.at(pos);
        if (c == '"') {
            const QByteArrayView tail = json.sliced(segStart, pos - segStart);
            if (!hasEscape) return QString::fromUtf8(tail);
            if (!tail.isEmpty()) out.append(QString::fromUtf8(tail));
            return out;
        }
        if (c != '\\') {
            ++pos;
            continue;
        }
        hasEscape = true;
        if (pos > segStart) out.append(QString::fromUtf8(json.sliced(segStart, pos - segStart)));
        if (++pos >= n) return std::nullopt;
        const char esc = json.at(pos++);
        switch (esc) {
        case '"': out.append(QLatin1Char('"')); break;
        case '\\': out.append(QLatin1Char('\\')); break;
        case '/': out.append(QLatin1Char('/')); break;
        case 'b': out.append(QLatin1Char('\b')); break;
        case 'f': out.append(QLatin1Char('\f')); break;
        case 'n': out.append(QLatin1Char('\n')); break;
        case 'r': out.append(QLatin1Char('\r')); break;
        case 't': out.append(QLatin1Char('\t')); break;
        case 'u': {
            const std::optional<quint16> u1 = parseHex4(json, pos);
            if (!u1) return std::nullopt;
            pos += 4;
            if (*u1 >= 0xD800u && *u1 <= 0xDBFFu) {
                if (pos + 6 <= n && json.at(pos) == '\\' && json.at(pos + 1) == 'u') {
                    if (const std::optional<quint16> u2 = parseHex4(json, pos + 2);
                        u2 && *u2 >= 0xDC00u && *u2 <= 0xDFFFu) {
                        out.append(QChar(*u1));
                        out.append(QChar(*u2));
                        pos += 6;
                        break;
                    }
                }
                out.append(QChar(QChar::ReplacementCharacter));
            } else if (*u1 >= 0xDC00u && *u1 <= 0xDFFFu) {
                out.append(QChar(QChar::ReplacementCharacter));
            } else {
                out.append(QChar(*u1));
            }
            break;
        }
        default:
            return std::nullopt;
        }
        segStart = pos;
    }
    return std::nullopt;
}

/// 構文検証済み JSON バイト列に重複キーを含むオブジェクトが存在するか（単一パス走査・QJsonDocument 無音上書き防止）
bool hasDuplicateJsonKeys(QByteArrayView json)
{
    constexpr std::size_t kMaxDepth = 128;
    struct Scope {
        bool isObject = false;
        bool expectKey = false;
        QSet<QString> keys;
    };
    std::vector<Scope> stack;
    const qsizetype n = json.size();
    for (qsizetype i = 0; i < n; ++i) {
        const char ch = json.at(i);
        if (ch == '"') {
            if (!stack.empty() && stack.back().isObject && stack.back().expectKey) {
                const std::optional<QString> key = decodeJsonKey(json, i);
                if (!key || stack.back().keys.contains(*key)) return true;
                stack.back().keys.insert(*key);
                stack.back().expectKey = false;
            } else if (!skipJsonString(json, i)) {
                return true;
            }
        } else if (ch == '{') {
            if (stack.size() >= kMaxDepth) return true;
            stack.push_back(Scope{true, true, {}});
        } else if (ch == '[') {
            if (stack.size() >= kMaxDepth) return true;
            stack.push_back(Scope{false, false, {}});
        } else if (ch == '}' || ch == ']') {
            if (stack.empty() || stack.back().isObject != (ch == '}')) return true;
            stack.pop_back();
        } else if (ch == ',') {
            if (!stack.empty() && stack.back().isObject) stack.back().expectKey = true;
        }
    }
    return !stack.empty();
}

} // namespace

// ---------------------------------------------------------------- フレーミング・外枠

QByteArray encodeRequest(quint64 generation, quint64 requestId, const Request& request)
{
    QJsonObject message;
    message[QStringLiteral("protocolVersion")] = kProtocolVersion;
    message[QStringLiteral("processGeneration")] = QString::number(generation);
    message[QStringLiteral("requestId")] = QString::number(requestId);
    message[QStringLiteral("method")] = methodName(request.method);
    message[QStringLiteral("params")] = request.params;
    const QByteArray json = QJsonDocument(message).toJson(QJsonDocument::Compact);
    if (json.size() > kMaxMessageBytes) return {};
    QByteArray out;
    out.reserve(json.size() + 4);
    const auto length = static_cast<quint32>(json.size());
    out.append(static_cast<char>((length >> 24) & 0xFFu));
    out.append(static_cast<char>((length >> 16) & 0xFFu));
    out.append(static_cast<char>((length >> 8) & 0xFFu));
    out.append(static_cast<char>(length & 0xFFu));
    out.append(json);
    return out;
}

Framing takeMessage(const QByteArray& buffer, qsizetype& offset, QByteArray* json)
{
    const qsizetype remaining = buffer.size() - offset;
    if (remaining < 4) return Framing::Incomplete;
    const quint32 length = (static_cast<quint32>(static_cast<quint8>(buffer.at(offset))) << 24)
        | (static_cast<quint32>(static_cast<quint8>(buffer.at(offset + 1))) << 16)
        | (static_cast<quint32>(static_cast<quint8>(buffer.at(offset + 2))) << 8)
        | static_cast<quint32>(static_cast<quint8>(buffer.at(offset + 3)));
    if (length < 2 || length > static_cast<quint32>(kMaxMessageBytes)) return Framing::Violation;
    const auto size = static_cast<qsizetype>(length);
    if (remaining < size + 4) return Framing::Incomplete;
    *json = buffer.mid(offset + 4, size);
    offset += size + 4;
    return Framing::Message;
}

Framing takeMessage(QByteArray& buffer, QByteArray* json)
{
    qsizetype offset = 0;
    const Framing framing = takeMessage(buffer, offset, json);
    if (framing == Framing::Message) {
        buffer.remove(0, offset);
    }
    return framing;
}

std::optional<quint64> parseU64(const QJsonValue& value)
{
    if (!value.isString()) return std::nullopt;
    const QString s = value.toString();
    if (s.isEmpty() || s.size() > 20 || (s.size() > 1 && s.startsWith(QLatin1Char('0')))) return std::nullopt;
    for (const QChar c : s) {
        if (c < QLatin1Char('0') || c > QLatin1Char('9')) return std::nullopt;
    }
    bool ok = false;
    const quint64 n = s.toULongLong(&ok);
    if (!ok) return std::nullopt;
    return n;
}

std::optional<Incoming> parse(const QByteArray& json, QString* error)
{
    const auto fail = [error](const QString& reason) {
        if (error) *error = reason;
        return std::nullopt;
    };
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) return fail(QStringLiteral("not a JSON object"));
    if (hasDuplicateJsonKeys(json)) return fail(QStringLiteral("duplicate JSON key"));
    const QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("protocolVersion")) != QJsonValue(kProtocolVersion)) {
        return fail(QStringLiteral("unsupported protocolVersion"));
    }
    const std::optional<quint64> generation = parseU64(obj.value(QStringLiteral("processGeneration")));
    if (!generation) return fail(QStringLiteral("invalid processGeneration"));

    Incoming in;
    in.generation = *generation;
    if (obj.contains(QStringLiteral("notification"))) {
        if (obj.size() != 4 || !obj.value(QStringLiteral("notification")).isString()
            || !obj.value(QStringLiteral("params")).isObject()) {
            return fail(QStringLiteral("malformed notification"));
        }
        in.kind = Incoming::Kind::Notification;
        in.notification = obj.value(QStringLiteral("notification")).toString();
        in.body = obj.value(QStringLiteral("params")).toObject();
        return in;
    }
    const std::optional<quint64> requestId = parseU64(obj.value(QStringLiteral("requestId")));
    if (!requestId || obj.size() != 4) return fail(QStringLiteral("malformed response"));
    in.requestId = *requestId;
    if (obj.value(QStringLiteral("result")).isObject()) {
        in.kind = Incoming::Kind::Response;
        in.body = obj.value(QStringLiteral("result")).toObject();
        return in;
    }
    Detail::Fields err(obj.value(QStringLiteral("error")).toObject());
    in.kind = Incoming::Kind::Error;
    in.errorCode = err.text("code", 32);
    err.text("message", 512);
    if (!err.ok()) return fail(QStringLiteral("malformed error"));
    return in;
}

std::optional<InviteRejection> inviteRejection(Method method, const QString& errorCode)
{
    if (method != Method::InspectInvite && method != Method::ConnectInvite && method != Method::ConnectPresence) {
        return std::nullopt;
    }
    for (const Word<InviteRejection>& word : kInviteRejections) {
        if (errorCode == QLatin1String(word.text)) return word.value;
    }
    return InviteRejection::Unreadable;
}

} // namespace PeerIpc
