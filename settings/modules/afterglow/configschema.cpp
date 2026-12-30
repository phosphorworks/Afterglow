// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "configschema.h"

#include "config/SettingRules.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace Afterglow::ControlModule {

using PhosphorConfig::KeyDef;

namespace {

[[nodiscard]] QMetaType::Type typeNamed(const QString& name)
{
    static constexpr std::pair<QLatin1StringView, QMetaType::Type> Types[] = {
        {QLatin1StringView("boolean"), QMetaType::Bool},       {QLatin1StringView("integer"), QMetaType::Int},
        {QLatin1StringView("number"), QMetaType::Double},      {QLatin1StringView("string"), QMetaType::QString},
        {QLatin1StringView("array"), QMetaType::QVariantList}, {QLatin1StringView("object"), QMetaType::QVariantMap},
    };
    const auto it = std::ranges::find(Types, name, &std::pair<QLatin1StringView, QMetaType::Type>::first);
    return it == std::end(Types) ? QMetaType::UnknownType : it->second;
}

/// Keeps a number in its range. The value @p special, and each one below it, has a meaning of its own.
[[nodiscard]] PhosphorConfig::RangeValidator rangeValidator(const KeyDef& def, double minimum, double maximum,
                                                            std::optional<double> special)
{
    const auto typed = [isInt = def.expectedType == QMetaType::Int](double value) {
        return isInt ? QVariant(int(value)) : QVariant(value);
    };
    return {{typed(minimum), typed(maximum)}, [=, fallback = def.defaultValue](const QVariant& input) {
                const double value = input.toDouble();
                if (!std::isfinite(value)) {
                    return fallback;
                }
                if (special && value <= *special) {
                    return typed(*special);
                }
                return typed(std::clamp(value, minimum, maximum));
            }};
}

[[nodiscard]] std::expected<KeyDef, QString> keyFrom(const QString& name, const QString& key, const QJsonObject& entry)
{
    KeyDef def{key, entry.value(QLatin1String("default")).toVariant(),
               typeNamed(entry.value(QLatin1String("type")).toString()),
               entry.value(QLatin1String("description")).toString()};
    if (def.expectedType == QMetaType::UnknownType || !def.defaultValue.convert(QMetaType(def.expectedType))) {
        return std::unexpected(QStringLiteral("%1 has no type that this module knows").arg(name));
    }
    if (def.expectedType == QMetaType::Int || def.expectedType == QMetaType::Double) {
        const QJsonValue minimum = entry.value(QLatin1String("minimum"));
        const QJsonValue maximum = entry.value(QLatin1String("maximum"));
        const QJsonValue special = entry.value(QLatin1String("special"));
        if (!minimum.isDouble() || !maximum.isDouble() || minimum.toDouble() > maximum.toDouble()) {
            return std::unexpected(QStringLiteral("%1 has no range").arg(name));
        }
        def.validator = rangeValidator(def, minimum.toDouble(), maximum.toDouble(),
                                       special.isDouble() ? std::optional(special.toDouble()) : std::nullopt);
    }
    const QJsonArray choices = entry.value(QLatin1String("choices")).toArray();
    for (const QJsonValue& choice : choices) {
        def.choices.append({choice.toString(), choice.toString()});
    }
    if (!def.choices.isEmpty()) {
        def.validator = [choices, fallback = def.defaultValue](const QVariant& input) {
            const QString choice = input.toString().trimmed().toLower();
            return choices.contains(choice) ? QVariant(choice) : fallback;
        };
    }
    return def;
}

} // namespace

std::expected<PhosphorConfig::Schema, QString> configSchema(const QJsonObject& reference)
{
    const QJsonObject groups = reference.value(QLatin1String("groups")).toObject();
    if (groups.isEmpty()) {
        return std::unexpected(QStringLiteral("the schema has no settings"));
    }
    PhosphorConfig::Schema schema;
    schema.version = reference.value(QLatin1String("schema_version")).toInt(schema.version);
    for (auto group = groups.begin(); group != groups.end(); ++group) {
        const QJsonObject keys = group.value().toObject();
        for (auto key = keys.begin(); key != keys.end(); ++key) {
            auto def = keyFrom(group.key() + QLatin1Char('.') + key.key(), key.key(), key.value().toObject());
            if (!def) {
                return std::unexpected(std::move(def).error());
            }
            schema.groups[group.key()].append(*std::move(def));
        }
    }
    return schema;
}

std::expected<PhosphorConfig::Schema, QString> readConfigSchema(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(QStringLiteral("cannot read %1 - %2").arg(path, file.errorString()));
    }
    return configSchema(QJsonDocument::fromJson(file.readAll()).object())
        .transform_error([&path](const QString& reason) {
            return QStringLiteral("%1: %2").arg(path, reason);
        });
}

QString builtInConfigSchemaPath()
{
    return QStringLiteral(":/org/phosphor/afterglow/controlmodule/config-schema.json");
}

QVariant valueFor(const QString& group, const KeyDef& def, const QVariant& value)
{
    QVariant typed = value;
    const bool isNumber = def.expectedType == QMetaType::Int || def.expectedType == QMetaType::Double;
    if (isNumber) {
        bool ok = false;
        const double number = value.toDouble(&ok);
        if (!ok || !std::isfinite(number)) {
            return {};
        }
        // The validator makes an integer of it after the range, so a large number does not wrap.
        return def.validator(def.expectedType == QMetaType::Int ? std::round(number) : number);
    }
    // Qt makes true of the text "off".
    if (def.expectedType == QMetaType::Bool && value.typeId() != QMetaType::Bool) {
        return {};
    }
    if (!typed.convert(QMetaType(def.expectedType))) {
        return {};
    }
    const QJsonValue raw = QJsonValue::fromVariant(typed);
    if (!SettingRules::wrongValueReason(group, def, raw).isEmpty()) {
        return {};
    }
    // The numbers in a list or a map have the types of the JSON reader.
    typed = raw.toVariant();
    return def.validator ? def.validator(typed) : typed;
}

} // namespace Afterglow::ControlModule
