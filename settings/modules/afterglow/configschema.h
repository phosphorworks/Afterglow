// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorConfig/Schema.h>

#include <QJsonObject>
#include <QString>

#include <expected>

namespace Afterglow::ControlModule {

/// The settings of config.json, from the text that `afterglow --config-reference` writes. The build of Afterglow makes
/// it as config-schema.json, so the types, the defaults, the ranges and the choices have one source.
///
/// The error is a text for the log. It names a key that this module cannot show.
[[nodiscard]] std::expected<PhosphorConfig::Schema, QString> configSchema(const QJsonObject& reference);
/// The same for the file at @p path.
[[nodiscard]] std::expected<PhosphorConfig::Schema, QString> readConfigSchema(const QString& path);

/// The schema of the Afterglow that this module was built with.
[[nodiscard]] QString builtInConfigSchemaPath();

/// @p value in the type of @p def, as the config file gives it back. Invalid when @p def cannot hold it. A number
/// outside the range becomes the nearest one in it.
[[nodiscard]] QVariant valueFor(const QString& group, const PhosphorConfig::KeyDef& def, const QVariant& value);

} // namespace Afterglow::ControlModule
