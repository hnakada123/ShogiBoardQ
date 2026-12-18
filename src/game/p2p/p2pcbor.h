#ifndef P2PCBOR_H
#define P2PCBOR_H

/// @file p2pcbor.h
/// @brief P2P対局の決定的CBOR（符号なし整数・byte string・text string・配列だけ。protocol/README.md 1章）

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

#include <optional>
#include <variant>
#include <vector>

#include "p2pschema_generated.h"

namespace P2p {

/**
 * @brief 決定的CBORの値（4つの型だけ）
 *
 * 署名・ハッシュの対象と対局フレームは、すべてこの値の配列で表す。符号化は1通りしかないので、
 * 同じ値からは同じバイト列ができる。外から来たバイト列は Cbor::decode だけで読む。
 */
class CborValue
{
public:
    enum class Type { Unsigned, Bytes, Text, Array };

    CborValue() = default;

    static CborValue uint(quint64 value);
    static CborValue bytes(const QByteArray& value);
    /// ASCII または UTF-8 の text string（正しい UTF-8 でなければ呼ぶ側の誤り）
    static CborValue text(const QByteArray& utf8);
    static CborValue text(const QString& value) { return text(value.toUtf8()); }
    static CborValue text(const char* ascii) { return text(QByteArray(ascii)); }
    static CborValue array(std::vector<CborValue> items);

    Type type() const { return static_cast<Type>(m_storage.index()); }
    bool isUInt() const { return std::holds_alternative<quint64>(m_storage); }
    bool isBytes() const { return std::holds_alternative<Bytes>(m_storage); }
    bool isText() const { return std::holds_alternative<Text>(m_storage); }
    bool isArray() const { return std::holds_alternative<std::vector<CborValue>>(m_storage); }

    quint64 toUInt() const
    {
        const auto* v = std::get_if<quint64>(&m_storage);
        return v ? *v : 0;
    }
    /// byte string の中身、または text string の UTF-8（他型では空）
    const QByteArray& data() const;
    /// text string を QString にする（先頭の BOM は QString::fromUtf8 が取り除くので、判定には data() を使う）
    QString toText() const { return QString::fromUtf8(data()); }
    const std::vector<CborValue>& items() const;

    friend bool operator==(const CborValue& a, const CborValue& b);
    friend bool operator!=(const CborValue& a, const CborValue& b) { return !(a == b); }

private:
    struct Bytes {
        QByteArray value;
        friend bool operator==(const Bytes& a, const Bytes& b) { return a.value == b.value; }
    };
    struct Text {
        QByteArray value;
        friend bool operator==(const Text& a, const Text& b) { return a.value == b.value; }
    };
    using Storage = std::variant<quint64, Bytes, Text, std::vector<CborValue>>;

    Storage m_storage{quint64{0}};
};

namespace Cbor {

/// 入れ子の上限（最上位の値を1段目と数える）
inline constexpr int kMaxDepth = P2p::Schema::Cbor::kMaxDepth;
/// 1回の読み取りで作る値の総数の上限（配列の要素を含む）。正しい証跡（8 MiB まで）の値はこれよりずっと少ない。
/// 細工した証跡で、値の表現（1つ数十バイト）のために入力の何十倍ものメモリを使わせない（監査 2026-11-13 P16）
inline constexpr quint64 kMaxValues = P2p::Schema::Cbor::kMaxValues;

/// 決定的CBORに符号化する
QByteArray encode(const CborValue& value);

/// SHA-256(encode(value))（32バイト）
QByteArray hash(const CborValue& value);

/// 秘密を含む値の hash（値は同じ）。符号化した写しは、伸ばして作り直さない大きさで1度に作り、ハッシュの計算の
/// 途中の状態とともに、使い終えたら消す（古い領域に秘密を残さない。監査 2026-11-21 I-7）
QByteArray hashSecret(const CborValue& value);

/// SHA-256（32バイト）
QByteArray sha256(QByteArrayView bytes);

/**
 * @brief 決定的CBORのバイト列を読む
 *
 * 4つの型・最短の長さ・確定長・正しい UTF-8・入れ子の上限・余りのバイトがないことを確かめ、
 * 1つでも外れれば nullopt を返す（error に理由）。読み終えた値を符号化し直すと元のバイト列と一致する。
 */
std::optional<CborValue> decode(QByteArrayView bytes, QString* error = nullptr);

/// 正しい UTF-8 か（過長な形・サロゲート・U+10FFFF を超える値を拒否する）
bool isValidUtf8(QByteArrayView bytes);

} // namespace Cbor

/// 配列の先頭から順に消費しながら型と範囲を検証する逐次カーソル（末尾まで読み切らないと ok() が false）
class CborCursor
{
public:
    /// value が count 個の配列で、label が非 null なら先頭が [label, expectedVersion] であることを確かめる
    CborCursor(const CborValue& value, const char* label, std::size_t count, quint64 expectedVersion = 1);

    /// すべての消費が成功し、かつ配列末尾まで余りなく読み切ったか
    bool ok() const { return m_ok && m_index == m_size; }
    bool hasError() const { return !m_ok; }
    bool atEnd() const { return m_index == m_size; }
    void fail() { m_ok = false; }

    quint64 nextUInt(quint64 maximum);
    QByteArray nextBytes(int exactLength);
    QByteArray nextBytesUpTo(int maxLength);
    /// ASCII の印字できる文字だけの text（maxLength バイトまで）
    QByteArray nextAscii(int maxLength);
    /// UTF-8 の text（maxBytes バイトまで）
    QString nextUtf8(int maxBytes);
    const std::vector<CborValue>& nextArray(std::size_t maxCount);
    const CborValue& nextItem();
    bool expectText(const char* label);

private:
    const CborValue* advance();

    const std::vector<CborValue>* m_items = nullptr;
    std::size_t m_index = 0;
    std::size_t m_size = 0;
    bool m_ok = true;
};

} // namespace P2p

#endif // P2PCBOR_H
