// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>

namespace Afterglow {

class SettingsStore;

/// The files of the profiles, profiles/NAME.json beside the config file of
/// @p store, for afterglow profile and the profile actions of a window. A
/// running Afterglow lists the files each time, so it sees a change at once.
namespace ProfileFiles {

/// Makes the file of profile @p name: a copy of the file of profile
/// @p copyOf, or an empty JSON object when @p copyOf is empty. Only the user
/// can read it, as Open Profile File makes it. Never replaces a file, a link
/// or a directory that is there. Returns why it cannot, else empty.
QString create(const SettingsStore& store, const QString& name, const QString& copyOf = {});

/// The keys of the config file of @p store that name profile @p name:
/// Window.profile and QuickTerminal.profile. After a removal their windows
/// get the configuration file and a notice.
QStringList keysNaming(const SettingsStore& store, const QString& name);

/// Whether profile @p name has a file or a link that remove() takes: a valid
/// name with a file, or with a link, also one whose target is gone.
bool removable(const SettingsStore& store, const QString& name);

/// Removes the file of profile @p name. A link goes, not the file that it
/// names. Returns why it cannot, else empty.
QString remove(const SettingsStore& store, const QString& name);

} // namespace ProfileFiles

} // namespace Afterglow
