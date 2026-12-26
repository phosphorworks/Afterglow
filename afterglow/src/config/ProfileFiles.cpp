// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ProfileFiles.h"

#include "Settings.h"
#include "scripting/ScriptNames.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QTemporaryFile>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace Afterglow::ProfileFiles {

// The rule that the prompts and the usage text give, and the rule of validName.
static_assert(SettingsStore::MaxProfileName == MaxNameLength);

namespace {

/// Whether something is at @p path: a file, a directory, or a link, also
/// one whose target is gone.
bool taken(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

/// Writes @p content into @p file, and through to the disk. Returns why it
/// cannot, with @p path in the text, else empty.
QString writeThrough(QFile& file, const QByteArray& content, const QString& path)
{
    if (file.write(content) != content.size() || !file.flush())
        return QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
    if (::fsync(file.handle()) != 0)
        return QStringLiteral("cannot write %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
    return {};
}

/// Writes the entries of @p directory through to the disk, so that a new
/// name stays after a crash. The file is there either way, so a failure
/// changes nothing that create() reports.
void syncDirectory(const QString& directory)
{
    const int fd = ::open(QFile::encodeName(directory).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return;
    ::fsync(fd);
    ::close(fd);
}

} // namespace

QString create(const SettingsStore& store, const QString& name, const QString& copyOf)
{
    // profileLaunchProblem() gives the rule of the names.
    if (!SettingsStore::validProfileName(name))
        return store.profileLaunchProblem(name);
    const QString path = store.profilePath(name);
    if (taken(path))
        return QStringLiteral("profile %1 exists: %2").arg(name, path);
    QByteArray content = "{}\n";
    if (!copyOf.isEmpty()) {
        if (const QString problem = store.profileLaunchProblem(copyOf); !problem.isEmpty())
            return QStringLiteral("cannot copy %1: %2").arg(copyOf, problem);
        QFile source(store.profilePath(copyOf));
        if (!source.open(QIODevice::ReadOnly))
            return QStringLiteral("cannot read %1: %2").arg(source.fileName(), source.errorString());
        content = source.readAll();
        if (source.error() != QFileDevice::NoError)
            return QStringLiteral("cannot read %1: %2").arg(source.fileName(), source.errorString());
        // A copy of a file that does not parse would give the new profile
        // the base config and a problem entry. An empty or white-space file,
        // as after a touch, holds no setting: its copy gets an empty object,
        // which takes a save.
        if (content.trimmed().isEmpty())
            content = "{}\n";
        QJsonParseError error{};
        if (!QJsonDocument::fromJson(content, &error).isObject())
            return QStringLiteral("%1 does not hold a JSON object%2")
                .arg(source.fileName(),
                     error.error == QJsonParseError::NoError ? QString() : QStringLiteral(": ") + error.errorString());
    }
    const QString directory = store.profilesDirectory();
    if (!QDir().mkpath(directory))
        return QStringLiteral("cannot create %1").arg(directory);
    // The whole file in a temporary one first, then a hard link to the
    // path: a window that watches the path never reads half of it, and
    // link() fails when another process made the profile in the meantime.
    // QTemporaryFile is private from the start, as SettingsStore::ensureFileAt
    // makes a file: the profile can come to hold Terminal.fileTransferPassword.
    // Its name does not end in .json, so a file that a crash leaves is no
    // profile.
    QTemporaryFile file(directory + QStringLiteral("/.new-XXXXXX.tmp"));
    if (!file.open())
        return QStringLiteral("cannot create a file in %1: %2").arg(directory, file.errorString());
    if (const QString problem = writeThrough(file, content, path); !problem.isEmpty())
        return problem;
    if (::link(QFile::encodeName(file.fileName()).constData(), QFile::encodeName(path).constData()) == 0) {
        syncDirectory(directory);
        return {};
    }
    const int error = errno;
    if (error == EEXIST)
        return QStringLiteral("profile %1 exists: %2").arg(name, path);
    if (error != EPERM && error != EOPNOTSUPP && error != ENOSYS)
        return QStringLiteral("cannot create %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(error)));
    // A file system without hard links, as vfat: the file at the path at
    // once, which NewOnly never replaces. There a window that watches the
    // path can read the file before the write ends, and reloads after it.
    QFile direct(path);
    if (!direct.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        return taken(path) ? QStringLiteral("profile %1 exists: %2").arg(name, path)
                           : QStringLiteral("cannot create %1: %2").arg(path, direct.errorString());
    if (const QString problem = writeThrough(direct, content, path); !problem.isEmpty()) {
        direct.remove();
        return problem;
    }
    syncDirectory(directory);
    return {};
}

QStringList keysNaming(const SettingsStore& store, const QString& name)
{
    // The file, not the settings: a command-line override names no key in it.
    QStringList keys;
    for (const QString& group : {QStringLiteral("Window"), QStringLiteral("QuickTerminal")})
        if (store.base().persisted(group, QStringLiteral("profile")).toString().trimmed() == name)
            keys << group + QStringLiteral(".profile");
    return keys;
}

bool removable(const SettingsStore& store, const QString& name)
{
    if (!SettingsStore::validProfileName(name))
        return false;
    // A link whose target is gone is no profile, but it is the user's to remove.
    const QFileInfo info(store.profilePath(name));
    return info.isFile() || info.isSymLink();
}

QString remove(const SettingsStore& store, const QString& name)
{
    if (!removable(store, name))
        return store.profileLaunchProblem(name);
    const QString path = store.profilePath(name);
    // QFile::remove removes a link, not its target.
    QFile file(path);
    if (!file.remove())
        return QStringLiteral("cannot remove %1: %2").arg(path, file.errorString());
    return {};
}

} // namespace Afterglow::ProfileFiles
