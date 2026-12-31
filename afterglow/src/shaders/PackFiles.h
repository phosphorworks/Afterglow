// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QMap>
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
    QString ref; ///< what a Shaders key holds: the name of its directory, or packagedRef()
    QString name; ///< the name that its metadata gives, else ref
    QStringList places; ///< the Shaders keys that it is made for (packPlaces())
};

/// "<package>.<pack>" for the pack in @p packDir when it is in a directory of @p packages, the shader directories of
/// the script packages by package ID. Else empty.
[[nodiscard]] QString packagedRef(const QString& packDir, const QMap<QString, QString>& packages);
/// Whether the loader of the packages takes the pack in @p packDir as @p ref (packagedRef()): by the name of its
/// directory and the ID that it declares. A pack can change after its package was read.
[[nodiscard]] bool isPackagePack(const QString& packDir, const QString& ref);

/// The packs in @p dirs and in the shader directories @p packages of the script packages, by package ID, sorted by
/// name. A pack in a later directory replaces one with the same declared id or the same directory name. A pack of a
/// package replaces none. A pack that the terminal cannot find, or that has a wrong place, is not in the list.
[[nodiscard]] QList<Pack> available(const QStringList& dirs, const QMap<QString, QString>& packages = {});

} // namespace Afterglow::Packs
