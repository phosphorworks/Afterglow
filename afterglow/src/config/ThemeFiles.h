// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>

/// The files of the themes. The control module for the settings app lists them too, so nothing here depends on the
/// application or on the name of the process.
namespace Afterglow::Themes {

/// Where themes live, most important first: themes in @p configDirectory,
/// the directory of the config file (empty for ~/.config/phosphor-works/afterglow), then the XDG data directories'
/// (from
/// ~/.local/share on), then the bundled ones, then other terminals' themes:
/// Ghostty's (~/.config/ghostty/themes, then ghostty/themes in each XDG data
/// directory), Kitty's (~/.config/kitty/themes) and Konsole's (konsole in
/// each XDG data directory). A build-tree binary puts the checkout's themes
/// before the XDG data directories. The data directories' entries are listed
/// whether they exist or not, so that a watch of them sees a new one.
QStringList searchDirs(const QString& configDirectory = {});

/// Every file that could hold theme @p name, in search order: name.json,
/// name.conf, name.colorscheme and name in each of @p dirs. A name with a
/// slash is one path (~ for the home directory); a relative one is resolved
/// against @p base, the config file's directory.
QStringList candidates(const QString& name, const QStringList& dirs, const QString& base);

/// The first of candidates() that is a file. Empty if none is.
QString locate(const QString& name, const QStringList& dirs, const QString& base = {});

/// The names of the themes in @p dirs, each once, sorted without regard to
/// case: the files whose names end in .json, .conf or .colorscheme, without
/// that ending, and the files with no ending, as Ghostty names its themes.
/// locate() finds each name in @p dirs. Hidden files are left out.
QStringList available(const QStringList& dirs);

/// The theme name to use from @p spec: "name", or "light:a,dark:b" to follow
/// the desktop's color scheme (either half may be left out, and either may
/// be a path). A spec without a light: or dark: part is one name or path.
QString pick(const QString& spec, bool dark);

/// Whether theme name @p name is "plasma" or "plasma:NAME": colors from the
/// desktop's color scheme over theme NAME. @p base gets NAME, empty for
/// "plasma" alone.
bool isPlasma(const QString& name, QString* base = nullptr);

} // namespace Afterglow::Themes
