#ifndef PEERIPC_DETAIL_H
#define PEERIPC_DETAIL_H

/// @file peeripc_detail.h
/// @brief peeripc.cpp と生成ファイル peeripc_generated.cpp の間で共有する内部パーサ部品

#include "p2pframes.h"
#include "p2pschema_generated.h"

#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

#include <cstddef>
#include <initializer_list>
#include <optional>

namespace PeerIpc::Detail {

/// IPC に書く語と、その値
template <typename T>
struct Word {
    const char* text;
    T value;
};

/// フレームの上限（P2p::kMaxFrameBytes）の base64 の長さ
inline constexpr int kMaxFrameBase64 = static_cast<int>(((P2p::kMaxFrameBytes + 2) / 3) * 4);
/// 在席の知らせ・預けるものの上限（protocol/schema.json）の base64 の長さ
inline constexpr int kMaxBlobBase64 = ((P2p::Schema::Meet::kMaxBlobBytes + 2) / 3) * 4;

bool isPrintableAscii(const QString& text);
bool isPeerIdText(const QString& text);

/**
 * @brief 受けたオブジェクトのフィールドを、形を確かめながら1つずつ読む
 *
 * 足りないフィールド・型や範囲の合わない値を読むと失敗を記録する。
 * 読み終えたら ok() で、全フィールドが形に合い未読フィールドが残っていないことを確かめる。
 */
class Fields
{
public:
    explicit Fields(QJsonObject object);

    bool ok() const { return m_ok && m_taken == m_object.size(); }
    void reject() { m_ok = false; }

    QString text(const char* name, int maxLength);
    QString peerIdText(const char* name);

    template <typename T, std::size_t N>
    T word(const char* name, const Word<T> (&words)[N])
    {
        const QJsonValue v = take(name);
        if (v.isString()) {
            const QString s = v.toString();
            for (const Word<T>& w : words) {
                if (s == QLatin1String(w.text)) return w.value;
            }
        }
        return failed<T>();
    }

    void oneOf(const char* name, std::initializer_list<const char*> words);
    QByteArray hex32(const char* name);
    QByteArray base64(const char* name, int maxLength);
    QList<QByteArray> base64List(const char* name, int maxCount, int maxLength);
    quint64 u64(const char* name);
    int integer(const char* name, int minimum, int maximum);
    bool boolean(const char* name);
    QStringList texts(const char* name, int maxCount, int maxLength);
    QJsonObject object(const char* name);

private:
    QJsonValue take(const char* name);

    template <typename T>
    T failed()
    {
        m_ok = false;
        return T{};
    }

    static std::optional<QByteArray> decodeBase64(const QJsonValue& v, int maxLength);

    QJsonObject m_object;
    qsizetype m_taken = 0;
    bool m_ok = true;
};

} // namespace PeerIpc::Detail

#endif // PEERIPC_DETAIL_H
