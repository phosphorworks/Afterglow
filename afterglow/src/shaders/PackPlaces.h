// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ShaderRefs.h"

#include <QJsonArray>
#include <QJsonObject>

#include <expected>

namespace Afterglow {

/// The Shaders keys that the pack with the metadata @p metadata is made for (`places`), or the reason why the value is
/// wrong. The list is empty for a pack that names no place. The places tell a settings page where to offer the pack.
/// They do not limit the keys that can name it.
inline std::expected<QStringList, QString> packPlaces(const QJsonObject& metadata)
{
    const QJsonValue value = metadata.value(QStringLiteral("places"));
    if (value.isUndefined())
        return QStringList{};
    const QStringList known = ShaderChainKeys + ShaderEventKeys;
    const auto wrong = [&known] {
        return std::unexpected(QStringLiteral("places must be a list of Shaders keys: %1").arg(known.join(u", ")));
    };
    if (!value.isArray())
        return wrong();
    QStringList places;
    for (const QJsonValue& entry : value.toArray()) {
        const QString place = entry.toString();
        if (!known.contains(place))
            return wrong();
        places << place;
    }
    return places;
}

} // namespace Afterglow
