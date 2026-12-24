// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <chrono>
#include <memory>

class QQmlEngine;

namespace Afterglow {

class SettingsStore;

/// Gives the settings the colors that the shell of the session publishes
/// (SettingsStore::setShellColors), and each change of them.
///
/// The colors come from a Theme of Phosphor.Design that follows the desktop.
/// The window chrome and the Phosphor compositor read the same Theme, so the
/// terminal, the tab bar and the title bar get one set of colors.
///
/// It connects to the shell when a window can use the colors for the first
/// time (SettingsStore::wantsShellColors), and then follows the shell until
/// the end: a later window would start with old colors otherwise.
///
/// When a window begins to want the colors, they come before the call that
/// tells it returns: a program asks for the background once, at its start,
/// and the constructor of a window starts its program.
class ShellAppearance : public QObject
{
    Q_OBJECT

public:
    /// Make it after the Qt Quick Controls style is chosen. @p settings is a
    /// base store that lives longer. When the settings begin to want the colors
    /// and a shell listens on its socket, a wait of at most @p patience follows,
    /// here or in the signal of the store.
    explicit ShellAppearance(SettingsStore& settings,
                             std::chrono::milliseconds patience = std::chrono::milliseconds(100),
                             QObject* parent = nullptr);
    ~ShellAppearance() override;

private:
    void follow();
    /// Waits until the shell tells its colors, or that it has none. The
    /// process can still have the last colors of an earlier connection: they
    /// count only when no answer comes in time. True when read() can run now:
    /// after an answer, or with such last colors.
    bool awaitColors();
    void read();

    SettingsStore& m_settings;
    const std::chrono::milliseconds m_patience;
    std::unique_ptr<QQmlEngine> m_engine; ///< none until a window wants the colors
    QPointer<QObject> m_theme; ///< the Theme of m_engine
    QTimer m_read; ///< one change of the shell changes many roles in one turn
};

} // namespace Afterglow
