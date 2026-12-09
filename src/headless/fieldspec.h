#ifndef FIELDSPEC_H
#define FIELDSPEC_H

/// @file fieldspec.h
/// @brief 設定構造体メンバと ParamSpec・JSON アンパック・started イベント出力を単一表で結ぶ記述子（GUI 非依存）

#include "paramspec.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <utility>

/**
 * @brief 設定構造体 Config の 1 項目について、ParamSpec・型安全アンパック・started JSON 出力を束ねる記述子
 *
 * 1 つの表から以下を一貫生成することで、CLI 仕様・コマンド引数アンパック・started イベント出力の
 * 文字列キーおよび既定値の重複・乖離を防ぐ。
 */
template <typename Config>
struct FieldSpec {
    ParamSpec param;
    std::function<void(Config&, const QJsonValue&)> apply;
    std::function<QJsonValue(const Config&)> extract;
    bool includeInStarted = true;

    FieldSpec& omitFromStarted()
    {
        includeInStarted = false;
        return *this;
    }

    FieldSpec& value(const QString& cliValueName)
    {
        param.value(cliValueName);
        return *this;
    }

    FieldSpec& alias(const QString& option, double scale = 1.0)
    {
        param.alias(option, scale);
        return *this;
    }

    FieldSpec& aliasFlag(const QString& option, bool flag)
    {
        param.aliasFlag(option, flag);
        return *this;
    }

    FieldSpec& require()
    {
        param.require();
        return *this;
    }

    FieldSpec& withDefault(const QJsonValue& val)
    {
        param.withDefault(val);
        return *this;
    }
};

namespace FieldSpecs {

/// int メンバを直結する FieldSpec（既定値は defaults.*member から自動設定）
template <typename Config>
FieldSpec<Config> intField(const QString& name, const QString& description, qint64 minimum, qint64 maximum,
                           int Config::* member, const Config& defaults = {})
{
    FieldSpec<Config> spec;
    spec.param = ParamSpecs::integer(name, description, minimum, maximum).withDefault(defaults.*member);
    spec.apply = [member](Config& cfg, const QJsonValue& val) { cfg.*member = val.toInt(); };
    spec.extract = [member](const Config& cfg) { return QJsonValue(cfg.*member); };
    return spec;
}

/// bool メンバを直結する FieldSpec（既定値は defaults.*member から自動設定）
template <typename Config>
FieldSpec<Config> boolField(const QString& name, const QString& description,
                            bool Config::* member, const Config& defaults = {})
{
    FieldSpec<Config> spec;
    spec.param = ParamSpecs::boolean(name, description, defaults.*member);
    spec.apply = [member](Config& cfg, const QJsonValue& val) { cfg.*member = val.toBool(); };
    spec.extract = [member](const Config& cfg) { return QJsonValue(cfg.*member); };
    return spec;
}

/// 単位換算（例: 秒 <-> ミリ秒）付きの qint64 メンバを直結する FieldSpec
template <typename Config>
FieldSpec<Config> scaledInt64Field(const QString& name, const QString& description, qint64 minimum, qint64 maximum,
                                   qint64 Config::* member, qint64 factor, const Config& defaults = {})
{
    FieldSpec<Config> spec;
    const qint64 defaultUnits = factor > 0 ? (defaults.*member) / factor : 0;
    spec.param = ParamSpecs::integer(name, description, minimum, maximum).withDefault(defaultUnits);
    spec.apply = [member, factor](Config& cfg, const QJsonValue& val) {
        cfg.*member = val.toInteger() * factor;
    };
    spec.extract = [member, factor](const Config& cfg) {
        return QJsonValue(factor > 0 ? (cfg.*member) / factor : qint64(0));
    };
    return spec;
}

/// 非負 uint64_t メンバ（乱数シード等）を直結する FieldSpec
template <typename Config>
FieldSpec<Config> uint64Field(const QString& name, const QString& description, qint64 minimum, qint64 maximum,
                              std::uint64_t Config::* member, const Config& defaults = {})
{
    FieldSpec<Config> spec;
    spec.param = ParamSpecs::integer(name, description, minimum, maximum)
                     .withDefault(static_cast<qint64>(defaults.*member));
    spec.apply = [member](Config& cfg, const QJsonValue& val) {
        cfg.*member = static_cast<std::uint64_t>(std::max<qint64>(0, val.toInteger()));
    };
    spec.extract = [member](const Config& cfg) { return QJsonValue(static_cast<qint64>(cfg.*member)); };
    return spec;
}

/// 入れ子構造体やカスタム変換を伴うメンバ用の汎用 FieldSpec
template <typename Config, typename ApplyFn, typename ExtractFn>
FieldSpec<Config> customField(ParamSpec param, ApplyFn&& applyFn, ExtractFn&& extractFn)
{
    FieldSpec<Config> spec;
    spec.param = std::move(param);
    spec.apply = std::forward<ApplyFn>(applyFn);
    spec.extract = std::forward<ExtractFn>(extractFn);
    return spec;
}

/// FieldSpec 表から ParamSpec 一覧を抽出して target へ追記する
template <typename Config>
void appendParamSpecs(const QList<FieldSpec<Config>>& fields, QList<ParamSpec>& target)
{
    for (const FieldSpec<Config>& field : fields) {
        target.append(field.param);
    }
}

/// 検証済み QJsonObject から Config へ全フィールドを一括アンパックする
template <typename Config>
void unpack(const QList<FieldSpec<Config>>& fields, const QJsonObject& params, Config& out)
{
    for (const FieldSpec<Config>& field : fields) {
        if (!field.apply) continue;
        const QJsonValue val = params.value(field.param.name);
        if (!val.isUndefined() && !val.isNull()) {
            field.apply(out, val);
        }
    }
}

/// Config から started イベント用 QJsonObject へ対象フィールドを一括出力する
template <typename Config>
void writeStarted(const QList<FieldSpec<Config>>& fields, const Config& cfg, QJsonObject& target)
{
    for (const FieldSpec<Config>& field : fields) {
        if (!field.includeInStarted || !field.extract) continue;
        target[field.param.name] = field.extract(cfg);
    }
}

} // namespace FieldSpecs

#endif // FIELDSPEC_H
