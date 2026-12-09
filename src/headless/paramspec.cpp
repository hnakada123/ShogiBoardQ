/// @file paramspec.cpp
/// @brief 操作の引数の表の実装（スキーマの生成と検査）

#include "paramspec.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <cmath>
#include <limits>

using Type = ParamSpec::Type;

const ParamSpec* OperationSpec::param(const QString& paramName) const
{
    for (const ParamSpec& spec : params)
        if (spec.name == paramName) return &spec;
    return nullptr;
}

namespace ParamSpecs {

namespace {
ParamSpec make(const QString& name, Type type, const QString& description)
{
    ParamSpec spec;
    spec.name = name;
    spec.type = type;
    spec.description = description;
    return spec;
}

QJsonObject propertySchema(const ParamSpec& spec)
{
    QJsonObject schema;
    switch (spec.type) {
    case Type::Integer:
        schema[QStringLiteral("type")] = QStringLiteral("integer");
        if (spec.minimum) schema[QStringLiteral("minimum")] = static_cast<double>(*spec.minimum);
        if (spec.maximum) schema[QStringLiteral("maximum")] = static_cast<double>(*spec.maximum);
        break;
    case Type::String:
        schema[QStringLiteral("type")] = QStringLiteral("string");
        if (!spec.choices.isEmpty()) schema[QStringLiteral("enum")] = QJsonArray::fromStringList(spec.choices);
        if (spec.minimum) schema[QStringLiteral("minLength")] = static_cast<double>(*spec.minimum);
        if (spec.maximum) schema[QStringLiteral("maxLength")] = static_cast<double>(*spec.maximum);
        if (!spec.pattern.isEmpty()) schema[QStringLiteral("pattern")] = spec.pattern;
        break;
    case Type::Boolean:
        schema[QStringLiteral("type")] = QStringLiteral("boolean");
        break;
    case Type::StringArray:
    case Type::IntegerArray: {
        schema[QStringLiteral("type")] = QStringLiteral("array");
        QJsonObject items{{QStringLiteral("type"), spec.type == Type::StringArray ? QStringLiteral("string")
                                                                                   : QStringLiteral("integer")}};
        if (spec.itemMinimum) items[QStringLiteral("minimum")] = static_cast<double>(*spec.itemMinimum);
        if (!spec.pattern.isEmpty()) items[QStringLiteral("pattern")] = spec.pattern;
        schema[QStringLiteral("items")] = items;
        if (spec.minimum) schema[QStringLiteral("minItems")] = static_cast<double>(*spec.minimum);
        if (spec.maximum) schema[QStringLiteral("maxItems")] = static_cast<double>(*spec.maximum);
        break;
    }
    case Type::Object: {
        OperationSpec nested;
        nested.params = spec.properties;
        schema = inputSchema(nested);
        break;
    }
    case Type::Any:
        schema[QStringLiteral("type")] = QJsonArray{QStringLiteral("string"), QStringLiteral("number"),
                                                    QStringLiteral("boolean")};
        break;
    }
    if (!spec.description.isEmpty()) schema[QStringLiteral("description")] = spec.description;
    if (!spec.defaultValue.isUndefined()) schema[QStringLiteral("default")] = spec.defaultValue;
    return schema;
}

bool isInteger(const QJsonValue& value)
{
    if (!value.isDouble()) return false;
    const double number = value.toDouble();
    if (!std::isfinite(number)) return false;
    if (number < static_cast<double>(std::numeric_limits<qint64>::min())
        || number >= static_cast<double>(std::numeric_limits<qint64>::max())) {
        return false;
    }
    return std::trunc(number) == number;
}

QString rangeText(const ParamSpec& spec)
{
    if (spec.minimum && spec.maximum) return QStringLiteral("between %1 and %2").arg(*spec.minimum).arg(*spec.maximum);
    if (spec.minimum) return QStringLiteral("at least %1").arg(*spec.minimum);
    return QStringLiteral("at most %1").arg(spec.maximum.value_or(0));
}

bool inRange(const ParamSpec& spec, qint64 value)
{
    return (!spec.minimum || value >= *spec.minimum) && (!spec.maximum || value <= *spec.maximum);
}

/// 正規表現の pattern に合うか（JSON Schema と同じく、文字列のどこかに合えばよい。表の pattern は ^…$ で書く）
bool matchesPattern(const ParamSpec& spec, const QString& text)
{
    if (spec.pattern.isEmpty()) return true;
    const QRegularExpression expression(spec.pattern);
    return expression.match(text).hasMatch();
}

bool check(const ParamSpec& spec, const QJsonValue& value, QString* error)
{
    const auto fail = [error, &spec](const QString& what) {
        if (error) *error = QStringLiteral("\"%1\" %2").arg(spec.name, what);
        return false;
    };
    switch (spec.type) {
    case Type::Integer:
        if (!isInteger(value)) return fail(QStringLiteral("must be an integer"));
        if (!inRange(spec, static_cast<qint64>(value.toDouble())))
            return fail(QStringLiteral("must be an integer ") + rangeText(spec));
        return true;
    case Type::String: {
        if (!value.isString()) return fail(QStringLiteral("must be a string"));
        const QString text = value.toString();
        if (text.contains(QChar(u'\0'))) return fail(QStringLiteral("must not contain NUL bytes"));
        if (!spec.choices.isEmpty() && !spec.choices.contains(text))
            return fail(QStringLiteral("must be one of ") + spec.choices.join(QStringLiteral(", ")));
        if (!inRange(spec, text.size())) return fail(QStringLiteral("length must be ") + rangeText(spec));
        if (!matchesPattern(spec, text)) return fail(QStringLiteral("must match ") + spec.pattern);
        return true;
    }
    case Type::Boolean:
        return value.isBool() || fail(QStringLiteral("must be a boolean"));
    case Type::StringArray:
    case Type::IntegerArray: {
        if (!value.isArray()) return fail(QStringLiteral("must be an array"));
        const QJsonArray array = value.toArray();
        if (!inRange(spec, array.size())) return fail(QStringLiteral("must have a number of items ") + rangeText(spec));
        for (const QJsonValue& item : array) {
            if (spec.type == Type::StringArray && !item.isString())
                return fail(QStringLiteral("must contain only strings"));
            if (spec.type == Type::StringArray && item.toString().contains(QChar(u'\0')))
                return fail(QStringLiteral("must not contain NUL bytes"));
            if (spec.type == Type::StringArray && !matchesPattern(spec, item.toString()))
                return fail(QStringLiteral("must contain only items matching ") + spec.pattern);
            if (spec.type == Type::IntegerArray
                && (!isInteger(item) || (spec.itemMinimum && item.toDouble() < static_cast<double>(*spec.itemMinimum))))
                return fail(QStringLiteral("must contain only integers of at least %1").arg(spec.itemMinimum.value_or(0)));
        }
        return true;
    }
    case Type::Object: {
        if (!value.isObject()) return fail(QStringLiteral("must be an object"));
        OperationSpec nested;
        nested.params = spec.properties;
        QString nestedError;
        if (!validate(nested, value.toObject(), &nestedError))
            return fail(QStringLiteral("is invalid: ") + nestedError);
        return true;
    }
    case Type::Any:
        if (value.isString() && value.toString().contains(QChar(u'\0')))
            return fail(QStringLiteral("must not contain NUL bytes"));
        return (value.isString() || value.isDouble() || value.isBool())
               || fail(QStringLiteral("must be a string, number or boolean"));
    }
    return true;
}
} // namespace

ParamSpec integer(const QString& name, const QString& description, qint64 minimum, qint64 maximum)
{
    ParamSpec spec = make(name, Type::Integer, description);
    spec.range(minimum, maximum);
    spec.valueName = QStringLiteral("n");
    return spec;
}

ParamSpec string(const QString& name, const QString& description)
{
    ParamSpec spec = make(name, Type::String, description);
    spec.valueName = QStringLiteral("text");
    return spec;
}

ParamSpec boolean(const QString& name, const QString& description, bool defaultValue)
{
    return make(name, Type::Boolean, description).withDefault(defaultValue);
}

ParamSpec choice(const QString& name, const QString& description, const QStringList& choices)
{
    ParamSpec spec = make(name, Type::String, description);
    spec.choices = choices;
    spec.valueName = choices.join(QLatin1Char('|'));
    return spec;
}

ParamSpec stringArray(const QString& name, const QString& description)
{
    ParamSpec spec = make(name, Type::StringArray, description);
    spec.valueName = QStringLiteral("items");
    return spec;
}

ParamSpec integerArray(const QString& name, const QString& description, qint64 itemMinimum)
{
    ParamSpec spec = make(name, Type::IntegerArray, description);
    spec.itemMinimum = itemMinimum;
    return spec;
}

ParamSpec object(const QString& name, const QString& description, const QList<ParamSpec>& properties)
{
    ParamSpec spec = make(name, Type::Object, description);
    spec.properties = properties;
    return spec;
}

ParamSpec any(const QString& name, const QString& description)
{
    return make(name, Type::Any, description);
}

QJsonObject outField(const QString& type, const QString& description)
{
    QJsonObject obj{{QStringLiteral("type"), type}};
    if (!description.isEmpty()) obj[QStringLiteral("description")] = description;
    return obj;
}

QJsonObject outEnum(const QStringList& values, const QString& description)
{
    QJsonObject obj{{QStringLiteral("type"), QStringLiteral("string")},
                    {QStringLiteral("enum"), QJsonArray::fromStringList(values)}};
    if (!description.isEmpty()) obj[QStringLiteral("description")] = description;
    return obj;
}

QJsonObject outArray(const QString& itemType)
{
    QJsonObject obj{{QStringLiteral("type"), QStringLiteral("array")}};
    if (!itemType.isEmpty()) obj[QStringLiteral("items")] = QJsonObject{{QStringLiteral("type"), itemType}};
    return obj;
}

QJsonObject outObject(const QJsonObject& properties, const QStringList& required)
{
    QJsonObject obj{{QStringLiteral("type"), QStringLiteral("object")},
                    {QStringLiteral("properties"), properties}};
    if (!required.isEmpty()) obj[QStringLiteral("required")] = QJsonArray::fromStringList(required);
    return obj;
}

QString usiMovePattern()
{
    return QStringLiteral("^(?:[1-9][a-i][1-9][a-i]\\+?|[PLNSGBR]\\*[1-9][a-i])$");
}

QJsonObject inputSchema(const OperationSpec& operation)
{
    QJsonObject properties;
    QJsonArray required;
    for (const ParamSpec& spec : operation.params) {
        properties[spec.name] = propertySchema(spec);
        if (spec.required) required.append(spec.name);
    }
    QJsonObject schema{{QStringLiteral("type"), QStringLiteral("object")},
                       {QStringLiteral("properties"), properties},
                       {QStringLiteral("additionalProperties"), false}};
    if (!required.isEmpty()) schema[QStringLiteral("required")] = required;
    return schema;
}

QJsonObject toJson(const OperationSpec& operation)
{
    QJsonObject obj{{QStringLiteral("name"), operation.name},
                    {QStringLiteral("summary"), operation.summary},
                    {QStringLiteral("input_schema"), inputSchema(operation)}};
    if (!operation.outputSchema.isEmpty()) {
        obj[QStringLiteral("output_schema")] = operation.outputSchema;
    }
    if (!operation.meta.isEmpty()) {
        QJsonObject meta;
        if (operation.meta.readOnly) meta[QStringLiteral("read_only")] = *operation.meta.readOnly;
        if (operation.meta.queued) meta[QStringLiteral("queued")] = *operation.meta.queued;
        if (operation.meta.unrestricted) meta[QStringLiteral("unrestricted")] = *operation.meta.unrestricted;
        obj[QStringLiteral("metadata")] = meta;
    }
    return obj;
}

std::optional<QJsonObject> validate(const OperationSpec& operation, const QJsonObject& params, QString* error)
{
    for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
        if (!operation.param(it.key())) {
            if (error) *error = QStringLiteral("Unknown parameter \"%1\"").arg(it.key());
            return std::nullopt;
        }
    }
    QJsonObject result = params;
    for (const ParamSpec& spec : operation.params) {
        const QJsonValue value = params.value(spec.name);
        if (value.isUndefined() || value.isNull()) {
            if (spec.required) {
                if (error) *error = QStringLiteral("\"%1\" is required").arg(spec.name);
                return std::nullopt;
            }
            result.remove(spec.name);
            if (!spec.defaultValue.isUndefined()) result[spec.name] = spec.defaultValue;
            continue;
        }
        if (!check(spec, value, error)) return std::nullopt;
    }
    return result;
}

} // namespace ParamSpecs
