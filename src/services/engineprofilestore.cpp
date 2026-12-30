/// @file engineprofilestore.cpp
/// @brief 登録エンジンの設定の保存形式の実装

#include "engineprofilestore.h"

#include "builtinengines.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSettings>

#include "settingscommon.h"
#include "settingsstore.h"

namespace {

// 保存形式のキー（設定ファイルを読み書きするのはこのファイルだけ）

constexpr char EnginesGroupName[] = "Engines";    ///< 登録エンジンの一覧の配列
constexpr char EngineNameKey[] = "name";          ///< エンジン名
constexpr char EnginePathKey[] = "path";          ///< 実行ファイルのパス
constexpr char EngineAuthorKey[] = "author";      ///< 作者

/// エンジンごとの設定（USI オプションの配列と GUI の設定）を置く親グループ
constexpr char EngineOptionsGroupName[] = "EngineOptions";
// エンジンごとのグループ内に保存する GUI の設定（USI オプションの配列とは別）
constexpr char EngineGuiPonderEnabledKey[] = "gui/ponderEnabled";
constexpr char EngineSendUnreportedPonderKey[] = "gui/sendUnreportedPonderOption";

// オプションの項目
constexpr char EngineOptionNameKey[] = "name";
constexpr char EngineOptionTypeKey[] = "type";
constexpr char EngineOptionDefaultKey[] = "default";
constexpr char EngineOptionMinKey[] = "min";
constexpr char EngineOptionMaxKey[] = "max";
constexpr char EngineOptionValueKey[] = "value";
constexpr char EngineOptionValueListKey[] = "valueList";   ///< combo の選択肢

/**
 * @brief エンジンごとの設定を置くグループ（"EngineOptions/<エスケープした名前>"）
 *
 * エンジンの id name をそのままグループ名にすると、ほかの設定のグループ（General など）と衝突し、
 * "/" を含む名前は入れ子のグループになる。名前をエスケープして親グループの下に置く。
 */
QString engineOptionsGroup(const QString& engineName)
{
    return QLatin1String(EngineOptionsGroupName) + QLatin1Char('/') + SettingsCommon::escapeKey(engineName);
}

/// combo の選択肢は JSON の配列で保存する（選択肢に空白を含められる）
QString serializeValueList(const QStringList& values)
{
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(values)).toJson(QJsonDocument::Compact));
}

/// JSON の配列を優先し、以前の版の空白区切りも読む
QStringList parseValueList(const QString& text)
{
    if (text.isEmpty() || text == QLatin1String("[]")) return {};
    const QJsonDocument json = QJsonDocument::fromJson(text.toUtf8());
    if (!json.isArray()) return text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QStringList values;
    const QJsonArray array = json.array();
    values.reserve(array.size());
    for (const QJsonValue& value : array) values.append(value.toString());
    return values;
}

EngineProfileStore::PonderPreferences loadPonderWithOptions(const QString& engineName,
                                                            const QList<EngineOption>& options)
{
    EngineProfileStore::PonderPreferences prefs;
    for (const EngineOption& option : options) {
        if (!EngineProfileStore::isPonderOption(option.name)) continue;
        prefs.defaultEnabled = QVariant(option.defaultValue).toBool();
        prefs.enabled = option.currentValue.isEmpty() ? prefs.defaultEnabled : QVariant(option.currentValue).toBool();
        break;
    }
    // GUI の設定が無ければ、以前の版が保存した USI_Ponder の値を引き継ぐ
    SettingsStore::withReadAccess([&](QSettings& settings) {
        settings.beginGroup(engineOptionsGroup(engineName));
        prefs.enabled = settings.value(EngineGuiPonderEnabledKey, prefs.enabled).toBool();
        prefs.sendUnreportedOption = settings.value(EngineSendUnreportedPonderKey, true).toBool();
        settings.endGroup();
    });
    return prefs;
}

} // namespace

namespace EngineProfileStore {

// ============================================================
// エンジン一覧
// ============================================================

QList<EngineEntry> loadEngines()
{
    return SettingsStore::withReadAccess([](QSettings& settings) {
        settings.sync();
        const int size = settings.beginReadArray(EnginesGroupName);
        QList<EngineEntry> engines;
        engines.reserve(size);
        for (int i = 0; i < size; ++i) {
            settings.setArrayIndex(i);
            engines.append({settings.value(EngineNameKey).toString(), settings.value(EnginePathKey).toString(),
                            settings.value(EngineAuthorKey).toString()});
        }
        settings.endArray();
        return engines;
    });
}

void saveEngines(const QList<EngineEntry>& engines)
{
    SettingsStore::withWriteAccess([&](QSettings& settings) {
        // 前の一覧の要素を残さない（内蔵エンジンは設定ファイルに保存しない）
        settings.remove(QLatin1String(EnginesGroupName));
        settings.beginWriteArray(EnginesGroupName);
        int written = 0;
        for (const EngineEntry& engine : engines) {
            if (engine.builtin) continue;
            settings.setArrayIndex(written++);
            settings.setValue(EngineNameKey, engine.name);
            settings.setValue(EnginePathKey, engine.path);
            settings.setValue(EngineAuthorKey, engine.author);
        }
        settings.endArray();
    });
    SettingsStore::sync();
}

// ============================================================
// エンジンごとの設定
// ============================================================

QList<EngineOption> loadOptions(const QString& engineName)
{
    QList<EngineOption> options = SettingsStore::withReadAccess([&](QSettings& settings) {
        settings.sync();
        const int size = settings.beginReadArray(engineOptionsGroup(engineName));
        QList<EngineOption> loaded;
        loaded.reserve(size);
        for (int i = 0; i < size; ++i) {
            settings.setArrayIndex(i);
            EngineOption option;
            option.name = settings.value(EngineOptionNameKey).toString();
            option.type = settings.value(EngineOptionTypeKey).toString();
            option.defaultValue = settings.value(EngineOptionDefaultKey).toString();
            option.min = settings.value(EngineOptionMinKey).toString();
            option.max = settings.value(EngineOptionMaxKey).toString();
            option.currentValue = settings.value(EngineOptionValueKey).toString();
            option.valueList = parseValueList(settings.value(EngineOptionValueListKey).toString());
            loaded.append(option);
        }
        settings.endArray();
        return loaded;
    });
    if (BuiltinEngines::isBuiltinName(engineName)) {
        return BuiltinEngines::mergeSavedOptions(engineName, options);
    }
    return options;
}

bool hasSavedOptions(const QString& engineName)
{
    return SettingsStore::withReadAccess([&](QSettings& settings) {
        settings.sync();
        const int size = settings.beginReadArray(engineOptionsGroup(engineName));
        settings.endArray();
        return size > 0;
    });
}

void saveOptions(const QString& engineName, const QList<EngineOption>& options)
{
    SettingsStore::withWriteAccess([&](QSettings& settings) {
        const QString group = engineOptionsGroup(engineName);
        // 前の配列の要素は消す（GUI の設定 gui/... は残す）
        settings.beginGroup(group);
        const QStringList keys = settings.childGroups();
        for (const QString& key : keys) {
            if (key != QLatin1String("gui")) settings.remove(key);
        }
        settings.remove(QStringLiteral("size"));
        settings.endGroup();

        settings.beginWriteArray(group);
        for (qsizetype i = 0; i < options.size(); ++i) {
            const EngineOption& option = options.at(i);
            settings.setArrayIndex(static_cast<int>(i));
            settings.setValue(EngineOptionNameKey, option.name);
            settings.setValue(EngineOptionTypeKey, option.type);
            settings.setValue(EngineOptionDefaultKey, option.defaultValue);
            settings.setValue(EngineOptionMinKey, option.min);
            settings.setValue(EngineOptionMaxKey, option.max);
            settings.setValue(EngineOptionValueKey, option.currentValue);
            settings.setValue(EngineOptionValueListKey, serializeValueList(option.valueList));
        }
        settings.endArray();
    });
    SettingsStore::sync();
}

void removeEngine(const QString& engineName)
{
    SettingsStore::withWriteAccess([&](QSettings& settings) {
        settings.remove(engineOptionsGroup(engineName));
    });
    SettingsStore::sync();
}

PonderPreferences loadPonder(const QString& engineName)
{
    return loadPonderWithOptions(engineName, loadOptions(engineName));
}

void savePonder(const QString& engineName, bool enabled, bool sendUnreportedOption)
{
    SettingsStore::withWriteAccess([&](QSettings& settings) {
        const QString group = engineOptionsGroup(engineName);
        settings.beginGroup(group);
        settings.setValue(EngineGuiPonderEnabledKey, enabled);
        settings.setValue(EngineSendUnreportedPonderKey, sendUnreportedOption);
        settings.endGroup();

        // 保存したオプションに USI_Ponder があれば値を合わせる。報告のないオプションの行は作らない
        const int count = settings.beginReadArray(group);
        for (int i = 0; i < count; ++i) {
            settings.setArrayIndex(i);
            if (isPonderOption(settings.value(EngineOptionNameKey).toString()))
                settings.setValue(EngineOptionValueKey, enabled ? QStringLiteral("true") : QStringLiteral("false"));
        }
        settings.endArray();
    });
    SettingsStore::sync();
}

LaunchOptions launchOptions(const QString& engineName)
{
    LaunchOptions launch;
    const QList<EngineOption> options = loadOptions(engineName);
    const PonderPreferences ponder = loadPonderWithOptions(engineName, options);
    launch.ponderEnabled = ponder.enabled;
    launch.sendUnreportedPonder = ponder.sendUnreportedOption;
    for (const EngineOption& option : options) {
        // 先読みの可否は GUI の設定から送る
        if (isPonderOption(option.name)) continue;
        if (option.type == QLatin1String(EngineOption::kTypeButton)) {
            // button 型は "on" のときだけ値なしで送る
            if (option.currentValue == QLatin1String("on")) launch.options.append({option.name, QString(), true});
        } else {
            launch.options.append({option.name, option.currentValue, false});
        }
    }
    return launch;
}

int migrateLegacyOptionGroups()
{
    // 以前の版の配列の要素は "1/name" の形、GUI の設定は "gui/..." の形で置かれていた
    static const QRegularExpression kArrayElement(QStringLiteral("^\\d+/"));
    int migrated = 0;
    const QList<EngineEntry> engines = loadEngines();
    for (const EngineEntry& engine : engines) {
        // エンジン一覧と同じ名前のグループは、以前の版でも一覧と混ざって読めない
        if (engine.name.isEmpty() || engine.name == QLatin1String(EnginesGroupName)) continue;
        const QString target = engineOptionsGroup(engine.name);
        if (SettingsStore::readView().contains(target + QStringLiteral("/size"))) continue;

        const QList<QPair<QString, QVariant>> values = SettingsStore::withReadAccess([&](QSettings& settings) {
            settings.beginGroup(engine.name);
            const QStringList keys = settings.allKeys();
            QList<QPair<QString, QVariant>> collected;
            for (const QString& key : keys) {
                if (key == QLatin1String("size") || kArrayElement.match(key).hasMatch()
                    || key.startsWith(QLatin1String("gui/"))) {
                    collected.append({key, settings.value(key)});
                }
            }
            settings.endGroup();
            return collected;
        });
        if (values.isEmpty()) continue;

        SettingsStore::withWriteAccess([&](QSettings& settings) {
            for (const auto& value : std::as_const(values)) {
                settings.setValue(target + QLatin1Char('/') + value.first, value.second);
                settings.remove(engine.name + QLatin1Char('/') + value.first);
            }
        });
        ++migrated;
    }
    if (migrated > 0) SettingsStore::sync();
    return migrated;
}

} // namespace EngineProfileStore
