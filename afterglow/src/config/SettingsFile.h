// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

#include <expected>

namespace Afterglow {

/// Makes the settings file at @p path when it is not there, with no settings and readable by the owner only. It does
/// not touch a file that is there. The error is a text for the log.
[[nodiscard]] std::expected<void, QString> ensureSettingsFile(const QString& path);

} // namespace Afterglow
