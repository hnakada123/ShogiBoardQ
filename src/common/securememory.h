#ifndef SECUREMEMORY_H
#define SECUREMEMORY_H

/// @file securememory.h
/// @brief 認証情報など機密メモリの安全なゼロ消去および非CoW保持クラス（libsodium非依存）

#include <QByteArray>
#include <QString>

#include <cstddef>
#include <vector>

namespace SecureMemory {

/// 最適化で消去されない方法でメモリ領域をゼロクリアする
void wipeBytes(void* data, std::size_t size) noexcept;

/// 単独所有中の QString バッファを in-place でゼロクリアして解放する
/// （共有中やリテラル文字列では CoW 複製を誘発せずに参照のみ解除する）
void wipe(QString& text) noexcept;

/// 単独所有中の QByteArray バッファを in-place でゼロクリアして解放する
void wipe(QByteArray& bytes) noexcept;

/**
 * @brief Qt の暗黙共有（CoW）を避けて UTF-8 秘密バイト列を保持し、破棄時に自動ゼロ消去する値型
 */
class SecureBytes
{
public:
    SecureBytes() = default;
    ~SecureBytes() { clear(); }

    SecureBytes(const SecureBytes&) = delete;
    SecureBytes& operator=(const SecureBytes&) = delete;

    SecureBytes(SecureBytes&& other) noexcept
        : m_bytes(std::move(other.m_bytes))
    {
        other.clear();
    }

    SecureBytes& operator=(SecureBytes&& other) noexcept
    {
        if (this != &other) {
            clear();
            m_bytes = std::move(other.m_bytes);
            other.clear();
        }
        return *this;
    }

    static SecureBytes fromUtf8(const QString& text);
    QString toUtf8String() const;

    bool isEmpty() const noexcept { return m_bytes.empty(); }
    std::size_t size() const noexcept { return m_bytes.size(); }
    void clear() noexcept;

private:
    std::vector<unsigned char> m_bytes;
};

} // namespace SecureMemory

#endif // SECUREMEMORY_H
