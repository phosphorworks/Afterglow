// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorShaders/ShaderRegistry.h>

#include <QHash>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <optional>

/// The files of the shader packs. The control module for the settings app lists them too, so nothing here depends on
/// the application, on the renderer or on the name of the process.
namespace Afterglow::Packs {

/// Where packs live, lowest priority first: the bundled ones, the ones in the XDG data directories, then `shaders` in
/// @p configDirectory. A binary of the build tree puts the packs of the checkout above the installed ones, so that an
/// installed copy does not shadow the packs that it tests.
[[nodiscard]] QStringList searchDirs(const QString& configDirectory);

using Parameter = PhosphorShaders::ShaderRegistry::ParameterInfo;

/// Why @p v cannot be a value of @p p, or empty. Phosphor checks only the
/// range, after a conversion that accepts strings, rounds a fraction for an
/// int and passes NaN, so the type and finiteness come first, for every
/// source of values alike.
[[nodiscard]] QString valueTypeProblem(const Parameter& p, const QVariant& v);

/// A pack as a list shows it.
struct Pack
{
    QString ref; ///< what a Shaders key holds: the name of its directory, or packagedRef()
    QString id; ///< the UUID that the registry gives it
    QString name; ///< the name that its metadata gives, else ref
    QStringList places; ///< the Shaders keys that it is made for (packPlaces())
    QList<Parameter> parameters;
    /// The place of its directory in the search path. A pack in a later one takes the names of the others. A pack of a
    /// package has none.
    std::optional<qsizetype> priority;
};

/// How a reference in the settings finds a pack: by the name of its directory, by its UUID, or by its display name in
/// any case. A pack of a package answers only to its packagedRef().
class PackNames
{
public:
    /// Adds the pack number @p index. One that comes later takes the names of the others.
    void add(qsizetype index, const QString& ref, const QString& id, const QString& name);
    void addPackaged(qsizetype index, const QString& ref);
    [[nodiscard]] std::optional<qsizetype> find(const QString& ref) const;

private:
    QHash<QString, qsizetype> m_byRef;
    QHash<QString, qsizetype> m_byName;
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
/// The names of @p packs, a list of available(), with their numbers in it.
[[nodiscard]] PackNames namesOf(const QList<Pack>& packs);

} // namespace Afterglow::Packs
