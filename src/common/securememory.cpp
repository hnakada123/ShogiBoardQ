/// @file securememory.cpp
/// @brief 認証情報など機密メモリの安全なゼロ消去および非CoW保持クラスの実装

#if defined(__APPLE__)
#define __STDC_WANT_LIB_EXT1__ 1
#endif

#include "securememory.h"

#include <QtGlobal>

#include <atomic>
#include <cstring>

#if defined(Q_OS_WIN)
#include <windows.h>
#elif defined(__APPLE__)
#include <string.h>
#elif (defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 25))) \
    || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <strings.h>
#endif

namespace SecureMemory {

void wipeBytes(void* data, std::size_t size) noexcept
{
    if (!data || size == 0) return;

#if defined(Q_OS_WIN)
    SecureZeroMemory(data, size);
#elif defined(__APPLE__)
    memset_s(data, size, 0, size);
#elif (defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 25))) \
    || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    explicit_bzero(data, size);
#else
    auto* bytes = static_cast<volatile unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        bytes[i] = 0;
    }
    std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
}

void wipe(QString& text) noexcept
{
    if (!text.isEmpty() && text.isDetached()) {
        wipeBytes(text.data(), static_cast<std::size_t>(text.size()) * sizeof(QChar));
    }
    text.clear();
    text.squeeze();
}

void wipe(QByteArray& bytes) noexcept
{
    if (!bytes.isEmpty() && bytes.isDetached()) {
        wipeBytes(bytes.data(), static_cast<std::size_t>(bytes.size()));
    }
    bytes.clear();
    bytes.squeeze();
}

SecureBytes SecureBytes::fromUtf8(const QString& text)
{
    SecureBytes result;
    if (text.isEmpty()) return result;
    QByteArray utf8 = text.toUtf8();
    if (!utf8.isEmpty()) {
        result.m_bytes.resize(static_cast<std::size_t>(utf8.size()));
        std::memcpy(result.m_bytes.data(), utf8.constData(), result.m_bytes.size());
    }
    wipe(utf8);
    return result;
}

QString SecureBytes::toUtf8String() const
{
    if (m_bytes.empty()) return {};
    return QString::fromUtf8(reinterpret_cast<const char*>(m_bytes.data()),
                             static_cast<qsizetype>(m_bytes.size()));
}

void SecureBytes::clear() noexcept
{
    if (!m_bytes.empty()) {
        wipeBytes(m_bytes.data(), m_bytes.size());
        m_bytes.clear();
        m_bytes.shrink_to_fit();
    }
}

} // namespace SecureMemory
