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

/// Gives the settings the colors, the interface font and the look of the
/// chrome (its radius, density, animations and text size) that the shell of the
/// session publishes (SettingsStore::setShell), and each change of them.
///
/// The colors come from a Theme of Phosphor.Design that follows the desktop.
/// The window chrome and the Phosphor compositor read the same Theme, so the
/// terminal, the tab bar and the title bar get one set of colors.
///
/// It follows the shell from its constructor until the end, also with a theme
/// of the user: the window chrome has the font and the look of the shell in
/// each case.
///
/// The first values come before the constructor returns: a program asks for
/// the background once, at its start, and the constructor of a window starts
/// its program.
class ShellAppearance : public QObject
{
    Q_OBJECT

public:
    /// Make it after the Qt Quick Controls style is chosen. @p settings is a
    /// base store that lives longer. When a shell listens on its socket, the
    /// constructor waits at most @p patience for its values.
    explicit ShellAppearance(SettingsStore& settings,
                             std::chrono::milliseconds patience = std::chrono::milliseconds(100),
                             QObject* parent = nullptr);
    ~ShellAppearance() override;

private:
    void follow();
    /// Waits until the shell tells its values, or that it has none. The
    /// process can still have the last values of an earlier connection: they
    /// count only when no answer comes in time. True when read() can run now:
    /// after an answer, or with such last values.
    bool awaitShell();
    void read();

    SettingsStore& m_settings;
    const std::chrono::milliseconds m_patience;
    std::unique_ptr<QQmlEngine> m_engine;
    QPointer<QObject> m_theme; ///< the Theme of m_engine
    QTimer m_read; ///< one change of the shell changes many roles in one turn
};

} // namespace Afterglow
