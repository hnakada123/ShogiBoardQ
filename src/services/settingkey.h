#ifndef SETTINGKEY_H
#define SETTINGKEY_H

/// @file settingkey.h
/// @brief 静的初期化コストゼロ（constexpr）な設定キー記述子

#include "settingsstore.h"

#include <QByteArray>
#include <QLatin1StringView>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QtGlobal>

#include <type_traits>

namespace detail {

/// SettingKey / Setting 共通の読み書き操作（CRTP・空基底により trivially destructible を維持）
template <typename Derived, typename T>
class SettingOps
{
public:
    T value() const { return valueOr(derived().defaultValue()); }
    T operator()() const { return value(); }

    T valueOr(const T& fallback) const
    {
        return SettingsStore::readVariant(derived().keyView(), QVariant::fromValue(fallback)).template value<T>();
    }

    void set(const T& v) const
    {
        SettingsStore::writeVariant(derived().keyView(), QVariant::fromValue(v));
    }

    bool isSaved() const { return SettingsStore::contains(derived().keyView()); }
    void remove() const { SettingsStore::remove(derived().keyView()); }

private:
    const Derived& derived() const noexcept { return static_cast<const Derived&>(*this); }
};

/// BoundedSettingKey / BoundedSetting 共通の範囲制約付き操作（コンポジション・空基底）
template <typename Derived, typename T>
class BoundedSettingOps
{
public:
    T value() const { return qBound(derived().minimum(), derived().inner().value(), derived().maximum()); }
    T operator()() const { return value(); }

    T valueOr(const T& fallback) const
    {
        return qBound(derived().minimum(), derived().inner().valueOr(fallback), derived().maximum());
    }

    void set(const T& v) const { derived().inner().set(qBound(derived().minimum(), v, derived().maximum())); }
    bool isSaved() const { return derived().inner().isSaved(); }
    void remove() const { derived().inner().remove(); }

private:
    const Derived& derived() const noexcept { return static_cast<const Derived&>(*this); }
};

} // namespace detail

/**
 * @brief コンパイル時定数（constexpr）として宣言できる設定キー（int / bool / double / QSize 等）
 *
 * 静的コンストラクタ・静的デストラクタを生成せず、Setting<T> と同一の読み書き API を提供する。
 */
template <typename T>
class SettingKey : public detail::SettingOps<SettingKey<T>, T>
{
public:
    constexpr SettingKey(const char* key, T defaultValue) noexcept
        : m_key(key), m_default(defaultValue)
    {
    }

    constexpr const char* key() const noexcept { return m_key; }
    constexpr QLatin1StringView keyView() const noexcept { return QLatin1StringView(m_key); }
    constexpr const T& defaultValue() const noexcept { return m_default; }

private:
    const char* m_key;
    T m_default;
};

/// QString 向け特殊化（UTF-8 リテラルを保持し、静的初期化をゼロに保つ）
template <>
class SettingKey<QString> : public detail::SettingOps<SettingKey<QString>, QString>
{
public:
    constexpr explicit SettingKey(const char* key, const char* defaultUtf8 = "") noexcept
        : m_key(key), m_defaultUtf8(defaultUtf8)
    {
    }

    constexpr const char* key() const noexcept { return m_key; }
    constexpr QLatin1StringView keyView() const noexcept { return QLatin1StringView(m_key); }
    QString defaultValue() const
    {
        return (m_defaultUtf8 && m_defaultUtf8[0] != '\0') ? QString::fromUtf8(m_defaultUtf8) : QString();
    }

private:
    const char* m_key;
    const char* m_defaultUtf8;
};

/// QStringList 向け特殊化（既定値は空リスト、静的初期化ゼロ）
template <>
class SettingKey<QStringList> : public detail::SettingOps<SettingKey<QStringList>, QStringList>
{
public:
    constexpr explicit SettingKey(const char* key) noexcept : m_key(key) {}

    constexpr const char* key() const noexcept { return m_key; }
    constexpr QLatin1StringView keyView() const noexcept { return QLatin1StringView(m_key); }
    QStringList defaultValue() const { return {}; }

private:
    const char* m_key;
};

/// QByteArray 向け特殊化（既定値は空バイト列、静的初期化ゼロ）
template <>
class SettingKey<QByteArray> : public detail::SettingOps<SettingKey<QByteArray>, QByteArray>
{
public:
    constexpr explicit SettingKey(const char* key) noexcept : m_key(key) {}

    constexpr const char* key() const noexcept { return m_key; }
    constexpr QLatin1StringView keyView() const noexcept { return QLatin1StringView(m_key); }
    QByteArray defaultValue() const { return {}; }

private:
    const char* m_key;
};

/**
 * @brief 範囲付き constexpr 設定キー（読み書き時に qBound で範囲へ収める）
 */
template <typename T>
class BoundedSettingKey final : public detail::BoundedSettingOps<BoundedSettingKey<T>, T>
{
public:
    constexpr BoundedSettingKey(const char* key, T defaultValue, T minimum, T maximum) noexcept
        : m_inner(key, defaultValue), m_min(minimum), m_max(maximum)
    {
    }

    constexpr const char* key() const noexcept { return m_inner.key(); }
    constexpr const T& defaultValue() const noexcept { return m_inner.defaultValue(); }
    constexpr const T& minimum() const noexcept { return m_min; }
    constexpr const T& maximum() const noexcept { return m_max; }

private:
    friend class detail::BoundedSettingOps<BoundedSettingKey<T>, T>;
    const SettingKey<T>& inner() const noexcept { return m_inner; }

    SettingKey<T> m_inner;
    T m_min;
    T m_max;
};

static_assert(std::is_trivially_destructible_v<SettingKey<int>>);
static_assert(std::is_trivially_destructible_v<SettingKey<bool>>);
static_assert(std::is_trivially_destructible_v<SettingKey<double>>);
static_assert(std::is_trivially_destructible_v<SettingKey<QSize>>);
static_assert(std::is_trivially_destructible_v<SettingKey<QString>>);
static_assert(std::is_trivially_destructible_v<SettingKey<QStringList>>);
static_assert(std::is_trivially_destructible_v<SettingKey<QByteArray>>);
static_assert(std::is_trivially_destructible_v<BoundedSettingKey<int>>);
static_assert(std::is_trivially_destructible_v<BoundedSettingKey<double>>);

#endif // SETTINGKEY_H
