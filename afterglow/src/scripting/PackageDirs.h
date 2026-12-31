// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "PackageInstall.h"
#include <QString>
#include <QStringList>

namespace Afterglow {

/// Where the script packages of an app are.
struct PackageDirs
{
    /// The scripts directories, lowest priority first: those of the system,
    /// that of the user's data directory, then that of the config directory.
    QStringList scripts;
    /// The package library, lowest priority first. The last one is the user's.
    QStringList library;
    PackageFolders folders;
};

/// The directories for @p appDirectory, the name of the app's folder in each
/// XDG root ("afterglow"). It does not read the name of the process.
PackageDirs packageDirs(const QString& appDirectory);

} // namespace Afterglow
