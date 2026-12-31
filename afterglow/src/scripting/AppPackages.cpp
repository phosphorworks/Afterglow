// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AppPackages.h"
#include "PackageDirs.h"
#include <PhosphorPaths/SuiteDirectories.h>

namespace Afterglow {

QString installedLibraryPath()
{
    return appPackageFolders().links;
}

PackageFolders appPackageFolders()
{
    return packageDirs(PhosphorPaths::appDirectoryName()).folders;
}

PhosphorPackages::AppProfile appPackageProfile(const QList<QPair<QString, QString>>& indexes)
{
    return packageProfile(appPackageFolders(), indexes);
}

} // namespace Afterglow
