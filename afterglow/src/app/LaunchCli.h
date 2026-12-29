// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QLatin1String>
#include <QString>

#include <limits>
#include <optional>

namespace Afterglow::LaunchCli {

/// Normalizes a `--split` direction (`left`, `right`, `up`, `down`, `auto`,
/// case-insensitive). Returns nullopt for any other string.
inline std::optional<QString> parseSplitDirection(const QString& value)
{
    const QString normalized = value.trimmed().toLower();
    if (normalized == QLatin1String("left") || normalized == QLatin1String("right") || normalized == QLatin1String("up")
        || normalized == QLatin1String("down") || normalized == QLatin1String("auto")) {
        return normalized;
    }
    return std::nullopt;
}

/// Parses a strict positive decimal uint32 pane ID (`1..UINT32_MAX`).
/// Rejects whitespace, signs, non-digits, zero and overflow.
inline std::optional<quint32> parsePaneId(const QString& value)
{
    if (value.isEmpty())
        return std::nullopt;
    for (const QChar ch : value) {
        if (ch < QLatin1Char('0') || ch > QLatin1Char('9'))
            return std::nullopt;
    }
    bool ok = false;
    const qulonglong parsed = value.toULongLong(&ok, 10);
    if (!ok || parsed == 0 || parsed > std::numeric_limits<quint32>::max())
        return std::nullopt;
    return quint32(parsed);
}

/// Resolves the implicit `--split` target pane ID from the caller's environment.
/// Only inherits `AFTERGLOW_PANE_ID` when outside a mux session and tmux, and
/// when `AFTERGLOW_SOCKET` matches the shared display socket @p sharedSocket.
inline std::optional<quint32> inheritedSplitTarget(const QString& paneIdEnv, const QString& socketEnv,
                                                   const QString& sessionEnv, const QString& tmuxEnv,
                                                   const QString& sharedSocket)
{
    if (!sessionEnv.isEmpty() || !tmuxEnv.isEmpty() || sharedSocket.isEmpty() || socketEnv != sharedSocket)
        return std::nullopt;
    return parsePaneId(paneIdEnv);
}

} // namespace Afterglow::LaunchCli
