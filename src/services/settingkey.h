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

/**
 * @brief コンパイル時定数（constexpr）として宣言できる設定キー（int / bool / double / QSize 等）
 *
 * 静的コンストラクタ・静的デストラクタを生成せず、Setting<T> と同一の読み書き API を提供する。
 */
template <typename T>
class SettingKey
{
public:
    constexpr SettingKey(const char* key, T defaultValue) noexcept
        : m_key(key), m_default(defaultValue)
    {
    }

    T value() const { return valueOr(m_default); }
    T operator()() const { return value(); }

    T valueOr(const T& fallback) const
    {
        return SettingsStore::readVariant(QLatin1StringView(m_key), QVariant::fromValue(fallback)).template value<T>();
    }

    void set(const T& v) const
    {
        SettingsStore::writeVariant(QLatin1StringView(m_key), QVariant::fromValue(v));
    }

    bool isSaved() const { return SettingsStore::contains(QLatin1StringView(m_key)); }
    void remove() const { SettingsStore::remove(QLatin1StringView(m_key)); }

    constexpr const char* key() const noexcept { return m_key; }
    constexpr const T& defaultValue() const noexcept { return m_default; }

private:
    const char* m_key;
    T m_default;
};

/// QString 向け特殊化（UTF-8 リテラルを保持し、静的初期化をゼロに保つ）
template <>
class SettingKey<QString>
{
public:
    constexpr explicit SettingKey(const char* key, const char* defaultUtf8 = "") noexcept
        : m_key(key), m_defaultUtf8(defaultUtf8)
    {
    }

    QString value() const { return valueOr(defaultValue()); }
    QString operator()() const { return value(); }

    QString valueOr(const QString& fallback) const
    {
        return SettingsStore::readVariant(QLatin1StringView(m_key), QVariant::fromValue(fallback)).toString();
    }

    void set(const QString& v) const
    {
        SettingsStore::writeVariant(QLatin1StringView(m_key), QVariant::fromValue(v));
    }

    bool isSaved() const { return SettingsStore::contains(QLatin1StringView(m_key)); }
    void remove() const { SettingsStore::remove(QLatin1StringView(m_key)); }

    constexpr const char* key() const noexcept { return m_key; }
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
class SettingKey<QStringList>
{
public:
    constexpr explicit SettingKey(const char* key) noexcept : m_key(key) {}

    QStringList value() const { return valueOr(QStringList{}); }
    QStringList operator()() const { return value(); }

    QStringList valueOr(const QStringList& fallback) const
    {
        return SettingsStore::readVariant(QLatin1StringView(m_key), QVariant::fromValue(fallback)).toStringList();
    }

    void set(const QStringList& v) const
    {
        SettingsStore::writeVariant(QLatin1StringView(m_key), QVariant::fromValue(v));
    }

    bool isSaved() const { return SettingsStore::contains(QLatin1StringView(m_key)); }
    void remove() const { SettingsStore::remove(QLatin1StringView(m_key)); }

    constexpr const char* key() const noexcept { return m_key; }
    QStringList defaultValue() const { return {}; }

private:
    const char* m_key;
};

/// QByteArray 向け特殊化（既定値は空バイト列、静的初期化ゼロ）
template <>
class SettingKey<QByteArray>
{
public:
    constexpr explicit SettingKey(const char* key) noexcept : m_key(key) {}

    QByteArray value() const { return valueOr(QByteArray{}); }
    QByteArray operator()() const { return value(); }

    QByteArray valueOr(const QByteArray& fallback) const
    {
        return SettingsStore::readVariant(QLatin1StringView(m_key), QVariant::fromValue(fallback)).toByteArray();
    }

    void set(const QByteArray& v) const
    {
        SettingsStore::writeVariant(QLatin1StringView(m_key), QVariant::fromValue(v));
    }

    bool isSaved() const { return SettingsStore::contains(QLatin1StringView(m_key)); }
    void remove() const { SettingsStore::remove(QLatin1StringView(m_key)); }

    constexpr const char* key() const noexcept { return m_key; }
    QByteArray defaultValue() const { return {}; }

private:
    const char* m_key;
};

/**
 * @brief 範囲付き constexpr 設定キー（読み書き時に qBound で範囲へ収める）
 */
template <typename T>
class BoundedSettingKey final
{
public:
    constexpr BoundedSettingKey(const char* key, T defaultValue, T minimum, T maximum) noexcept
        : m_inner(key, defaultValue), m_min(minimum), m_max(maximum)
    {
    }

    T value() const { return qBound(m_min, m_inner.value(), m_max); }
    T operator()() const { return value(); }
    T valueOr(const T& fallback) const { return qBound(m_min, m_inner.valueOr(fallback), m_max); }
    void set(const T& v) const { m_inner.set(qBound(m_min, v, m_max)); }
    bool isSaved() const { return m_inner.isSaved(); }
    void remove() const { m_inner.remove(); }

    constexpr const char* key() const noexcept { return m_inner.key(); }
    constexpr const T& defaultValue() const noexcept { return m_inner.defaultValue(); }
    constexpr const T& minimum() const noexcept { return m_min; }
    constexpr const T& maximum() const noexcept { return m_max; }

private:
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
