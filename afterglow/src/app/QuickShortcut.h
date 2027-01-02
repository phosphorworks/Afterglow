// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

#include <functional>
#include <memory>

namespace PhosphorShortcuts {
class IBackend;
class Registry;
} // namespace PhosphorShortcuts

namespace Afterglow {

/// The global shortcut of the quick terminal (QuickTerminal.shortcut).
class QuickShortcut
{
public:
    /// @p toggle runs at each press of the shortcut. @p backend is not null.
    QuickShortcut(std::unique_ptr<PhosphorShortcuts::IBackend> backend, std::function<void()> toggle);
    ~QuickShortcut();
    QuickShortcut(const QuickShortcut&) = delete;
    QuickShortcut& operator=(const QuickShortcut&) = delete;

    /// Takes @p shortcut, a key sequence in portable text, as the key from now on. Empty is no shortcut. The first call
    /// of a run keeps the key that the user set in the settings of the desktop. A later call is a change of the
    /// setting, which wins over that key.
    void apply(const QString& shortcut);

private:
    std::unique_ptr<PhosphorShortcuts::IBackend> m_backend;
    std::unique_ptr<PhosphorShortcuts::Registry> m_registry;
    std::function<void()> m_toggle;
    QString m_applied;
    bool m_started = false; ///< apply() gave the first value of this run
};

} // namespace Afterglow
