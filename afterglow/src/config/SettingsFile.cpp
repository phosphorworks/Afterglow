// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SettingsFile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace Afterglow {

std::expected<void, QString> ensureSettingsFile(const QString& path)
{
    if (QFile::exists(path)) {
        return {};
    }
    // A link whose target is gone (a dotfiles checkout not made yet): the
    // file goes where the link points, as the saves through it do. Opened
    // through the link, NewOnly would refuse, since the link exists.
    QString target = path;
    for (int depth = 0; depth < 16 && QFileInfo(target).isSymLink(); ++depth)
        target = QFileInfo(target).symLinkTarget();
    // Here, not only when the store starts: the directory can be gone since.
    if (const QString directory = QFileInfo(target).absolutePath(); !QDir().mkpath(directory)) {
        return std::unexpected(QStringLiteral("cannot create %1").arg(directory));
    }
    // The file can come to hold Terminal.fileTransferPassword. Create it
    // private before the first save, which keeps the mode it finds.
    QFile file(target);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        // Another process may have made it in the meantime: it is there to open.
        if (QFile::exists(path)) {
            return {};
        }
        return std::unexpected(QStringLiteral("cannot create %1 - %2").arg(path, file.errorString()));
    }
    // A half-written file does not parse, and a save refuses to replace a
    // file that does not parse: remove a half-made one rather than leave it.
    if (file.write("{}\n") < 0 || !file.flush()) {
        const QString reason = file.errorString();
        file.remove();
        return std::unexpected(QStringLiteral("cannot write %1 - %2").arg(path, reason));
    }
    return {};
}

} // namespace Afterglow
