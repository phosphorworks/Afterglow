// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <PhosphorPackages/AppProfile.h>
#include <PhosphorPackages/LockFile.h>
#include <QList>
#include <QPair>
#include <QString>

namespace Afterglow {

/// The folders of the installed packages. The caller gives them, because
/// another program than Afterglow can read the packages too: its own name
/// must not choose the folders. Afterglow's own are appPackageFolders().
struct PackageFolders
{
    QString store; ///< the store, which holds the files of each package
    QString links; ///< the package library of the user, with a link for each package
    QString lockFile;
    QString cache; ///< the copies of the package indexes, for offline use
};

/// Afterglow's profile for the package installer (phosphor-packages): the
/// script API version, the permission names, Luau and GLSL as the only code,
/// and the paths of @p folders.
/// @p indexes are the package indexes of Scripts.packageIndexes, each a
/// name and a URL, in order.
PhosphorPackages::AppProfile packageProfile(const PackageFolders& folders,
                                            const QList<QPair<QString, QString>>& indexes = {});

/// The packages that `afterglow pkg add` installed, for the checks of each
/// load (workspace#148, D15): an installed package loads only while its files
/// hash to the pin of the lock file, and a library loads from the store.
struct InstalledPackages
{
    PhosphorPackages::AppProfile profile;
    PhosphorPackages::Lock lock;
    /// Why the lock file cannot be read, else empty. Then no installed
    /// package loads.
    QString error;
    /// The store directory with every link resolved, else empty.
    QString store;

    /// Whether the resolved path @p canonical is in the store: an installed
    /// package or library, also when a link from elsewhere leads to it.
    bool inStore(const QString& canonical) const
    {
        return !store.isEmpty() && canonical.startsWith(store + QLatin1Char('/'));
    }

    /// @p profile, and its lock file as it is now.
    static InstalledPackages load(const PhosphorPackages::AppProfile& profile);
};

} // namespace Afterglow
