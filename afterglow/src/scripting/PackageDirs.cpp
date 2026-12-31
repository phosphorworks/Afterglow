// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PackageDirs.h"
#include <PhosphorPaths/SuiteDirectories.h>
#include <QStandardPaths>

namespace Afterglow {

PackageDirs packageDirs(const QString& appDirectory)
{
    const QString app = QLatin1Char('/') + PhosphorPaths::appDataSubdirFor(appDirectory);
    const QString config = PhosphorPaths::appConfigDirFor(appDirectory);
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + app;
    PackageDirs dirs;
    // standardLocations lists the most important first; scripts want the reverse.
    const QStringList roots = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (auto root = roots.crbegin(); root != roots.crend(); ++root) {
        dirs.scripts.append(*root + app + QStringLiteral("/scripts"));
        dirs.library.append(*root + app + QStringLiteral("/packages"));
    }
    dirs.scripts.append(config + QStringLiteral("/scripts"));
    dirs.folders = {
        .store = data + QStringLiteral("/package-store"),
        .links = data + QStringLiteral("/packages"),
        .lockFile = config + QStringLiteral("/packages.lock.json"),
        .cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + app,
    };
    return dirs;
}

} // namespace Afterglow
