// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "SplitTree.h"

#include <PhosphorIpc/IpcClient.h>

#include <QObject>
#include <QString>

#include <optional>

namespace Afterglow {

/// Hands directional focus past the outer boundary of Afterglow's split tree
/// to the Phosphor compositor over `PHOSPHOR_SOCKET` (`windows.focusDirection`).
/// Non-blocking: returns immediately and stays completely inert when
/// `PHOSPHOR_SOCKET` is unset or invalid.
class PhosphorFocusHandoff final : public QObject
{
    Q_OBJECT

public:
    static constexpr int DefaultConnectTimeoutMs = 250;

    explicit PhosphorFocusHandoff(QObject* parent = nullptr);
    ~PhosphorFocusHandoff() override;

    /// Overrides `PHOSPHOR_SOCKET` for tests. Pass an empty string to disable
    /// handoff explicitly, or `std::nullopt` to read the environment variable.
    void setSocketPathOverride(std::optional<QString> path);

    /// Effective Phosphor IPC socket path, or empty when unavailable.
    [[nodiscard]] QString effectiveSocketPath() const;

    /// Returns the wire direction string (`left`, `right`, `up`, `down`).
    [[nodiscard]] static QString directionName(SplitTree::Neighbor direction);

    /// Sends `windows.focusDirection(dir)` asynchronously to Phosphor.
    /// Returns true if the request was queued on a valid socket, false when
    /// no Phosphor socket is configured or connecting immediately failed.
    bool handoff(SplitTree::Neighbor direction);

    /// Closes any active IPC socket connection.
    void close();

    /// True while the IPC socket is connected to Phosphor.
    [[nodiscard]] bool isConnected() const noexcept;

Q_SIGNALS:
    /// Emitted when Phosphor answers a handoff call (`moved` is true when the
    /// compositor focused a neighboring window, false at a compositor edge or
    /// on transport error).
    void handoffCompleted(Afterglow::SplitTree::Neighbor direction, bool moved);

private:
    PhosphorIpc::IpcClient m_client;
    std::optional<QString> m_socketOverride;
};

} // namespace Afterglow
