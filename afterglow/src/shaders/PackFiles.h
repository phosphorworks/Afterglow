// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QString>
#include <QStringList>

/// The files of the shader packs. The control module for the settings app lists them too, so nothing here depends on
/// the application, on the renderer or on the name of the process.
namespace Afterglow::Packs {

/// Where packs live, lowest priority first: the bundled ones, the ones in the XDG data directories, then `shaders` in
/// @p configDirectory. A binary of the build tree puts the packs of the checkout above the installed ones, so that an
/// installed copy does not shadow the packs that it tests.
[[nodiscard]] QStringList searchDirs(const QString& configDirectory);

/// A pack as a list shows it.
struct Pack
{
    QString ref; ///< the name of its directory, which a Shaders key holds
    QString name; ///< the name that its metadata gives, else ref
    QStringList places; ///< the Shaders keys that it is made for (packPlaces())
};

/// The packs in @p dirs, sorted by name. A pack in a later directory replaces one with the same declared id or
/// the same directory name. A pack that the terminal cannot find, or that
/// has a wrong place, is not in the list.
[[nodiscard]] QList<Pack> available(const QStringList& dirs);

} // namespace Afterglow::Packs
