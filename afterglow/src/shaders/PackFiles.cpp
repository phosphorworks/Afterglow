// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PackFiles.h"

#include "PackPlaces.h"
#include "app/BuildTree.h"

#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorShaders/ShaderRegistry.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

namespace Afterglow::Packs {

QStringList searchDirs(const QString& configDirectory)
{
    // An installed binary reads the packs of its own prefix, which need not be in XDG_DATA_DIRS.
    const bool checkout = runningFromBuildTree();
    const QString bundled =
        checkout ? QStringLiteral(AFTERGLOW_SOURCE_SHADER_DIR) : QStringLiteral(AFTERGLOW_INSTALLED_SHADER_DIR);
    QStringList dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation,
                                                 PhosphorPaths::commonDataSubdir(QStringLiteral(AFTERGLOW_SHADER_TREE)),
                                                 QStandardPaths::LocateDirectory);
    std::ranges::reverse(dirs);
    if (checkout) {
        dirs.removeAll(bundled);
        dirs.append(bundled);
    } else {
        dirs.prepend(bundled);
    }
    dirs.append(configDirectory + QStringLiteral("/shaders"));
    dirs.removeDuplicates();
    return dirs;
}

QList<Pack> available(const QStringList& dirs)
{
    // The registry of the terminal tells which packs there are, so a list names no pack that the terminal cannot find.
    PhosphorShaders::ShaderRegistry registry;
    registry.addSearchPaths(dirs, PhosphorFsLoader::LiveReload::Off,
                            PhosphorFsLoader::RegistrationOrder::LowestPriorityFirst);
    // The registry has the clean paths.
    const QStringList directories = registry.searchPaths();
    // Two packs with their own IDs can have one directory name. The one in the later directory has it.
    QMap<QString, std::pair<qsizetype, PhosphorShaders::ShaderRegistry::ShaderInfo>> packs;
    for (const auto& info : registry.availableShaders()) {
        const QFileInfo directory(info.packDir);
        const qsizetype priority = directories.indexOf(directory.path());
        const auto other = packs.constFind(directory.fileName());
        if (other == packs.constEnd() || other->first < priority) {
            packs.insert(directory.fileName(), {priority, info});
        }
    }
    QList<Pack> list;
    for (const auto& [ref, entry] : packs.asKeyValueRange()) {
        QFile file(entry.second.packDir + QStringLiteral("/metadata.json"));
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        if (const auto places = packPlaces(QJsonDocument::fromJson(file.readAll()).object())) {
            const QString name = entry.second.name.trimmed();
            list.append({ref, name.isEmpty() ? ref : name, *places});
        }
    }
    std::ranges::stable_sort(list, [](const Pack& a, const Pack& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return list;
}

} // namespace Afterglow::Packs
