// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AppPackages.h"
#include <PhosphorPaths/SuiteDirectories.h>
#include <QStandardPaths>

namespace Afterglow {

QString installedLibraryPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QLatin1Char('/')
        + PhosphorPaths::appPackagesSubdir();
}

PackageFolders appPackageFolders()
{
    return {
        .store = PhosphorPaths::appDataDir() + QStringLiteral("/package-store"),
        .links = installedLibraryPath(),
        .lockFile = PhosphorPaths::appPackagesLockFile(),
        .cache = PhosphorPaths::appCacheDir(),
    };
}

PhosphorPackages::AppProfile appPackageProfile(const QList<QPair<QString, QString>>& indexes)
{
    return packageProfile(appPackageFolders(), indexes);
}

} // namespace Afterglow
