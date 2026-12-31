// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PackFiles.h"

#include "PackPlaces.h"
#include "app/BuildTree.h"
#include "scripting/ScriptNames.h"

#include <PhosphorPaths/SuiteDirectories.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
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

QString packagedRef(const QString& packDir, const QMap<QString, QString>& packages)
{
    const QString parent = QFileInfo(packDir).absolutePath();
    for (const auto& [package, directory] : packages.asKeyValueRange()) {
        if (QFileInfo(directory).absoluteFilePath() == parent) {
            return package + QLatin1Char('.') + QDir(packDir).dirName();
        }
    }
    return {};
}

bool isPackagePack(const QString& packDir, const QString& ref)
{
    // The package loader's limit for a JSON file: a larger one never loaded.
    constexpr qint64 Limit = 64 * 1024;
    if (!packageShaderPack(QDir(packDir).dirName())) {
        return false;
    }
    QFile file(QDir(packDir).filePath(QStringLiteral("metadata.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = file.read(Limit + 1);
    return bytes.size() <= Limit
        && QJsonDocument::fromJson(bytes).object().value(QStringLiteral("id")).toString() == ref;
}

QString valueTypeProblem(const PhosphorShaders::ShaderRegistry::ParameterInfo& p, const QVariant& v)
{
    const auto type = v.metaType().id();
    if (p.type == QLatin1String("float") || p.type == QLatin1String("int")) {
        const double n = v.toDouble();
        if ((type != QMetaType::Double && type != QMetaType::Int && type != QMetaType::LongLong) || !std::isfinite(n)
            || std::abs(n) > std::numeric_limits<float>::max()
            || (p.type == QLatin1String("int")
                && (n != std::floor(n) || n < std::numeric_limits<int>::min() || n > std::numeric_limits<int>::max())))
            return QStringLiteral("Parameter %1 needs a finite %2").arg(p.id, p.type);
    } else if (p.type == QLatin1String("bool")) {
        if (type != QMetaType::Bool)
            return QStringLiteral("Parameter %1 needs a boolean").arg(p.id);
    } else if (p.type == QLatin1String("color")) {
        if (type != QMetaType::QString || !QColor(v.toString()).isValid())
            return QStringLiteral("Parameter %1 needs a color string").arg(p.id);
    } else if (p.type == QLatin1String("image") || p.type == QLatin1String("texture")) {
        if (type != QMetaType::QString)
            return QStringLiteral("Image parameter needs a path string");
    } else
        return QStringLiteral("Unsupported parameter type: %1").arg(p.type);
    return {};
}

void PackNames::add(qsizetype index, const QString& ref, const QString& id, const QString& name)
{
    m_byRef.insert(ref, index);
    m_byRef.insert(id, index);
    m_byName.insert(name.toCaseFolded(), index);
}

void PackNames::addPackaged(qsizetype index, const QString& ref)
{
    m_byRef.insert(ref, index);
}

std::optional<qsizetype> PackNames::find(const QString& ref) const
{
    if (const auto it = m_byRef.constFind(ref); it != m_byRef.cend()) {
        return *it;
    }
    if (const auto it = m_byName.constFind(ref.toCaseFolded()); it != m_byName.cend()) {
        return *it;
    }
    return std::nullopt;
}

PackNames namesOf(const QList<Pack>& packs)
{
    QList<qsizetype> order(packs.size());
    std::iota(order.begin(), order.end(), 0);
    // In one directory, the UUIDs give the order, as in the registry of the terminal.
    std::ranges::sort(order, {}, [&packs](qsizetype i) {
        return std::pair(packs.at(i).priority, packs.at(i).id);
    });
    PackNames names;
    for (const qsizetype i : std::as_const(order)) {
        const Pack& pack = packs.at(i);
        if (pack.priority) {
            names.add(i, pack.ref, pack.id, pack.name);
        } else {
            names.addPackaged(i, pack.ref);
        }
    }
    return names;
}

QList<Pack> available(const QStringList& dirs, const QMap<QString, QString>& packages)
{
    // The registry of the terminal tells which packs there are, so a list names no pack that the terminal cannot find.
    PhosphorShaders::ShaderRegistry registry;
    // The packages are below every other directory, as in the terminal: a pack of a package that declares the ID of
    // another pack does not replace it.
    registry.addSearchPaths(packages.values() + dirs, PhosphorFsLoader::LiveReload::Off,
                            PhosphorFsLoader::RegistrationOrder::LowestPriorityFirst);
    // The registry has the clean paths.
    const QStringList directories = registry.searchPaths();
    // Two packs with their own IDs can have one directory name. The one in the later directory has it.
    QMap<QString, std::pair<qsizetype, PhosphorShaders::ShaderRegistry::ShaderInfo>> packs;
    for (const auto& info : registry.availableShaders()) {
        const QFileInfo directory(info.packDir);
        const QString packaged = packagedRef(info.packDir, packages);
        if (!packaged.isEmpty()) {
            if (isPackagePack(info.packDir, packaged)) {
                packs.insert(packaged, {directories.size(), info});
            }
            continue;
        }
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
            const bool isPackaged = entry.first == directories.size();
            list.append({ref, entry.second.id, name.isEmpty() ? ref : name, *places, entry.second.parameters,
                         isPackaged ? std::nullopt : std::optional(entry.first)});
        }
    }
    std::ranges::stable_sort(list, [](const Pack& a, const Pack& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return list;
}

} // namespace Afterglow::Packs
