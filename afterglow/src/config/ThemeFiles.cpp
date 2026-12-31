// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ThemeFiles.h"

#include "app/BuildTree.h"

#include <PhosphorPaths/SuiteDirectories.h>

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>

namespace Afterglow::Themes {

namespace {

QString bundledDirectory()
{
#if defined(AFTERGLOW_INSTALLED_THEME_DIR)
    // A build-tree binary reads the checkout; an installed one its own prefix,
    // which need not be in XDG_DATA_DIRS.
    return runningFromBuildTree() ? QStringLiteral(AFTERGLOW_SOURCE_THEME_DIR)
                                  : QStringLiteral(AFTERGLOW_INSTALLED_THEME_DIR);
#elif defined(AFTERGLOW_SOURCE_THEME_DIR)
    return QStringLiteral(AFTERGLOW_SOURCE_THEME_DIR);
#else
    return {};
#endif
}

/// @p sub in each XDG data directory, also where it does not exist yet:
/// SettingsStore watches these paths, and a theme saved into a directory
/// made later must still count (QStandardPaths::locateAll lists only
/// directories that exist).
QStringList dataDirs(const QString& sub)
{
    QStringList dirs;
    for (const QString& data : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation)) {
        dirs << data + QLatin1Char('/') + sub;
    }
    return dirs;
}

} // namespace

QStringList searchDirs(const QString& configDirectory)
{
    // Beside the config file, as its scripts are: afterglow --config
    // DIR/config.json takes DIR/themes in place of the user's own.
    QStringList dirs{(configDirectory.isEmpty()
                          ? PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME))
                          : configDirectory)
                     + QStringLiteral("/themes")};
    const QString bundled = bundledDirectory();
    // A build-tree binary puts the checkout above the data directories, so
    // that an installed copy does not shadow the themes that it is testing.
    const bool checkout = runningFromBuildTree();
    if (checkout && !bundled.isEmpty()) {
        dirs << bundled;
    }
    dirs << dataDirs(PhosphorPaths::appDataSubdirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME))
                     + QStringLiteral("/themes"));
    if (!checkout && !bundled.isEmpty()) {
        dirs << bundled;
    }
    // The themes other terminals installed, after Afterglow's own, so that an
    // Afterglow theme of the same name wins: Ghostty's (its user directory and
    // share/ghostty/themes, where it ships its own), Kitty's custom themes and
    // Konsole's color schemes.
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    dirs << config + QStringLiteral("/ghostty/themes");
    dirs << dataDirs(QStringLiteral("ghostty/themes"));
    dirs << config + QStringLiteral("/kitty/themes");
    dirs << dataDirs(QStringLiteral("konsole"));
    dirs.removeDuplicates();
    return dirs;
}

QStringList candidates(const QString& name, const QStringList& dirs, const QString& base)
{
    if (name.isEmpty()) {
        return {};
    }
    if (name.contains(QLatin1Char('/'))) {
        QString path = name.startsWith(QLatin1String("~/")) ? QDir::homePath() + name.mid(1) : name;
        // Relative to the config file, not to wherever Afterglow was started.
        if (QDir::isRelativePath(path) && !base.isEmpty()) {
            path = QDir(base).absoluteFilePath(path);
        }
        return {QDir::cleanPath(path)};
    }
    QStringList out;
    for (const QString& dir : dirs) {
        for (const QString& file : {name + QStringLiteral(".json"), name + QStringLiteral(".conf"),
                                    name + QStringLiteral(".colorscheme"), name}) {
            out << dir + QLatin1Char('/') + file;
        }
    }
    return out;
}

QStringList available(const QStringList& dirs)
{
    QStringList names;
    for (const QString& dir : dirs) {
        const QFileInfoList files = QDir(dir).entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo& file : files) {
            const QString fileName = file.fileName();
            QString name;
            for (const QLatin1String ending :
                 {QLatin1String(".json"), QLatin1String(".conf"), QLatin1String(".colorscheme")}) {
                if (fileName.endsWith(ending) && fileName.size() > ending.size())
                    name = fileName.chopped(ending.size());
            }
            // Konsole keeps its profiles and key tables beside its color
            // schemes: a file with another ending is no theme.
            if (name.isEmpty() && !fileName.contains(QLatin1Char('.')))
                name = fileName;
            if (!name.isEmpty())
                names << name;
        }
    }
    names.removeDuplicates();
    std::sort(names.begin(), names.end(), [](const QString& a, const QString& b) {
        const int folded = a.compare(b, Qt::CaseInsensitive);
        return folded != 0 ? folded < 0 : a < b;
    });
    return names;
}

QString locate(const QString& name, const QStringList& dirs, const QString& base)
{
    for (const QString& path : candidates(name, dirs, base)) {
        if (QFileInfo(path).isFile()) {
            return path;
        }
    }
    return {};
}

QString pick(const QString& spec, bool dark)
{
    // Each comma part is looked at alone, so a half may be a path.
    QString light;
    QString darkName;
    bool halves = false;
    for (const QString& part : spec.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const qsizetype colon = part.indexOf(QLatin1Char(':'));
        if (colon < 0) {
            continue;
        }
        const QString which = part.left(colon).trimmed().toLower();
        const QString name = part.mid(colon + 1).trimmed();
        if (which == QLatin1String("light")) {
            light = name;
            halves = true;
        } else if (which == QLatin1String("dark")) {
            darkName = name;
            halves = true;
        }
    }
    if (!halves) {
        return spec.trimmed();
    }
    if (dark) {
        return darkName.isEmpty() ? light : darkName;
    }
    return light.isEmpty() ? darkName : light;
}

bool isPlasma(const QString& name, QString* base)
{
    static const QLatin1String Prefix("plasma");
    // In any case, as the light: and dark: of pick().
    if (name.compare(Prefix, Qt::CaseInsensitive) != 0
        && !name.startsWith(Prefix + QLatin1Char(':'), Qt::CaseInsensitive)) {
        return false;
    }
    if (base) {
        *base = name.mid(Prefix.size() + 1).trimmed();
    }
    return true;
}

} // namespace Afterglow::Themes
