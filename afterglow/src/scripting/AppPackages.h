// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "PackageInstall.h"

namespace Afterglow {

/// The directory of the package library in the user's data directory, where
/// the user installs packages: ~/.local/share/phosphor-works/afterglow/packages.
QString installedLibraryPath();

/// The folders of the installed packages for this process: the store in its
/// data directory, the links in installedLibraryPath(), and
/// packages.lock.json in its config directory. They belong to the user, not
/// to one config file.
PackageFolders appPackageFolders();

/// packageProfile() with appPackageFolders().
PhosphorPackages::AppProfile appPackageProfile(const QList<QPair<QString, QString>>& indexes = {});

} // namespace Afterglow
