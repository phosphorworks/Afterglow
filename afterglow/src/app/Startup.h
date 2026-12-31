// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "config/AppPaths.h"

#include <PhosphorWayland/LayerShellPluginLoader.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQuickStyle>
#include <QString>

namespace Afterglow {

/// What the process sets up before QApplication exists, for afterglow and
/// for the native window tests alike: the folder of its files, the plugin
/// path, the layer-shell integration (the quick terminal is a layer surface;
/// ordinary windows keep their xdg-shell role through it), and the names
/// Wayland and D-Bus see.
inline void prepareApplication()
{
    setAppDirectory();
    // registerLayerShellPlugin() also points Qt at the plugin beside the
    // embedded phosphor libraries, installed and in the build tree alike. It
    // sets QT_WAYLAND_SHELL_INTEGRATION for Qt in this process, and puts the
    // earlier value back when Qt has read it. So the programs of the panes,
    // the sessions and the scripts get the environment that afterglow got.
    PhosphorWayland::registerLayerShellPlugin();
    QCoreApplication::setApplicationName(QStringLiteral("afterglow"));
    QCoreApplication::setApplicationVersion(QStringLiteral(AFTERGLOW_VERSION));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Afterglow"));
    QGuiApplication::setDesktopFileName(QStringLiteral(AFTERGLOW_APP_ID));
    // The window chrome draws with Phosphor.Style, linked statically into this
    // binary. Setting it once before QML loads keeps external desktop styles
    // and portal lookups out of the QML scene.
    QQuickStyle::setStyle(QStringLiteral("Phosphor.Style"));
}

} // namespace Afterglow
