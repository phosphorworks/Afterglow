// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
// Files between programs and the user: the questions of file transfers,
// downloads and uploads, and the output of a command that goes to the
// pager as a file.
#include "TerminalWindow.h"
#include "PaneDialog.h"
#include "PaneLaunch.h"
#include "app/NotificationCenter.h"
#include "chrome/ChromeController.h"
#include "desktop/Download.h"
#include "desktop/FileTransfer.h"
#include "desktop/UploadArchive.h"
#include "mux/MuxClient.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QtConcurrentRun>

#include <limits>
#include <memory>

namespace Afterglow {

namespace {
/// The window currently showing @p pane (or its host, for an overlay pane).
TerminalWindow* windowShowing(Pane* pane)
{
    if (!pane)
        return nullptr;
    Pane* const host = pane->overlayHost() ? pane->overlayHost() : pane;
    return qobject_cast<TerminalWindow*>(host->parent());
}

/// @p name in @p directory, or "name (N).ext" when that is taken: by a
/// file, or by the part file of a download that streams to it, which
/// DownloadFile makes at the answer, on this thread. Empty when every name
/// of DownloadNames is taken. A file that takes the name later does not go:
/// DownloadFile renames to the next free name then.
QString uniqueDownloadPath(const QString& directory, const QString& name)
{
    QDir().mkpath(directory);
    const QDir dir(directory);
    const auto taken = [](const QString& path) {
        return QFileInfo::exists(path) || QFileInfo(path).isSymLink()
            || QFileInfo::exists(path + QStringLiteral(".part"));
    };
    for (int n = 0; n < DownloadNames; ++n) {
        const QString path = dir.filePath(numberedDownloadName(name, n));
        if (!taken(path))
            return path;
    }
    return {};
}

/// Computes the numbered filename that a download would take if @p name is
/// already taken in @p directory, without creating @p directory. Empty if free.
QString downloadClashName(const QString& directory, const QString& name)
{
    const QDir dir(directory);
    const auto taken = [](const QString& path) {
        return QFileInfo::exists(path) || QFileInfo(path).isSymLink()
            || QFileInfo::exists(path + QStringLiteral(".part"));
    };
    if (!taken(dir.filePath(name)))
        return {};
    for (int n = 1; n < DownloadNames; ++n) {
        const QString candidate = numberedDownloadName(name, n);
        if (!taken(dir.filePath(candidate)))
            return candidate;
    }
    return {};
}

/// Answers download question @p serial of @p pane with a free name for
/// @p file in @p directory, or refuses it when there is none.
void saveDownloadIn(Pane* pane, const QString& directory, const QString& file, quint64 serial)
{
    const QString path = uniqueDownloadPath(directory, file);
    if (path.isEmpty())
        NotificationCenter::instance().showNotice(
            pane, TerminalWindow::tr("Download not saved"),
            TerminalWindow::tr("%1 has no free name for “%2”.").arg(directory, sanitizedText(file, 200)));
    pane->answerDownload(path, serial);
}
} // namespace

void TerminalWindow::syncTransferPrompts()
{
    QVariantList prompts;
    for (const auto& tab : m_tabs) {
        tab->splits->forEachPane([&](Pane* pane, const QRect&) {
            for (const Pane::TransferPrompt& p : pane->transferPrompts())
                prompts.append(Pane::transferPromptMap(p));
            if (PaneOverlay* overlay = pane->overlay()) {
                for (const Pane::TransferPrompt& p : overlay->pane()->transferPrompts())
                    prompts.append(Pane::transferPromptMap(p));
            }
        });
    }
    m_controller->setTransferPrompts(prompts);
}

void TerminalWindow::showTransferCard(const QVariantMap& card, std::function<void()> stop, QString openFolderPath,
                                      bool autoDismiss)
{
    m_transferStop = std::move(stop);
    m_transferOpenFolder = std::move(openFolderPath);
    m_controller->setTransferCard(card);
    if (autoDismiss)
        m_transferCardTimer.start(8000);
    else
        m_transferCardTimer.stop();
}

void TerminalWindow::clearTransferCard()
{
    m_transferCardTimer.stop();
    m_transferStop = {};
    m_transferOpenFolder.clear();
    m_controller->setTransferCard({});
}

void TerminalWindow::askDownload(Pane* pane, const QString& name, qint64 size, quint64 serial)
{
    const Settings& settings = this->settings();
    // Settings::read expanded a ~ of the config.
    QString directory = settings.downloadDirectory;
    if (directory.isEmpty())
        directory = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString file = name.isEmpty() ? QStringLiteral("download.bin") : name;
    switch (settings.downloads) {
    case Settings::Permission::Deny:
        pane->answerDownload({}, serial);
        return;
    case Settings::Permission::Allow:
        saveDownloadIn(pane, directory, file, serial);
        return;
    case Settings::Permission::Ask:
        break;
    }
    // One question, before the data comes, as iTerm2 asks: the program
    // waits. Deny holds the focus, so a Return typed for the shell denies.
    const QString shown = sanitizedText(file, 200);
    // The root directory has no name of its own.
    const QString place =
        QDir(directory).dirName().isEmpty() ? QDir::toNativeSeparators(directory) : QDir(directory).dirName();
    const QString clash = downloadClashName(directory, file);
    Pane::TransferPrompt prompt;
    prompt.kind = QStringLiteral("download");
    prompt.title = tr("Save %1?").arg(shown);
    prompt.text = tr("%1 sends this file.").arg(clipboardAsker(pane));
    prompt.acceptText = tr("Save to %1").arg(place);
    prompt.rejectText = tr("Deny");
    prompt.extraText = tr("Save as");
    prompt.fileName = shown;
    prompt.fileSize = size >= 0 ? QLocale().formattedDataSize(size) : tr("Size not known");
    prompt.fileSizeKnown = size >= 0;
    if (!clash.isEmpty())
        prompt.clashNotice =
            tr("%1 has a file with this name. The new file gets the name %2.").arg(place, sanitizedText(clash, 200));
    prompt.cancelKey = QStringLiteral("download");
    const QPointer<Pane> guard(pane);
    // The answer names its question: a later download of the pane waits
    // for an answer of its own.
    prompt.answer = [guard, directory, file, serial](int choice) {
        if (!guard)
            return;
        if (choice == 1)
            saveDownloadIn(guard, directory, file, serial);
        else if (choice == 2)
            saveDownloadAs(guard, directory, file, serial);
        else
            guard->answerDownload({}, serial);
    };
    pane->addTransferPrompt(std::move(prompt));
    if (!isActive())
        alert(0);
}

void TerminalWindow::askUpload(Pane* pane)
{
    const Settings& settings = this->settings();
    if (settings.uploads == Settings::Permission::Deny) {
        // Nothing goes to the program: Ctrl+C from a setting would signal
        // whatever runs in the foreground then.
        pane->refuseUpload();
        return;
    }
    // The limit of the question that the user answers, also when the
    // settings change before the files are chosen.
    const std::size_t limit = settings.uploadLimit;
    const QString who = clipboardAsker(pane);
    Pane::TransferPrompt prompt;
    prompt.kind = QStringLiteral("upload");
    prompt.title = tr("Send files to %1?").arg(who);
    prompt.text = tr("%1 asks for files. The files that you choose go to it as typed input.").arg(who);
    prompt.limitNotice = tr("The limit is %1 MiB after compression.").arg(QString::number(limit >> 20));
    prompt.acceptText = tr("Choose files");
    prompt.rejectText = tr("Deny");
    prompt.extraText = tr("Choose a folder");
    prompt.cancelKey = QStringLiteral("upload");
    const QPointer<Pane> guard(pane);
    prompt.answer = [guard, limit, who](int choice) {
        if (!guard)
            return;
        const bool directory = choice == 2;
        if (choice != 1 && !directory) {
            guard->answerUpload(std::nullopt);
            return;
        }
        auto* picker = new QFileDialog(nullptr, tr("Files to upload to %1").arg(sanitizedText(guard->title(), 100)));
        picker->setAttribute(Qt::WA_DeleteOnClose);
        picker->setAcceptMode(QFileDialog::AcceptOpen);
        picker->setFileMode(directory ? QFileDialog::Directory : QFileDialog::ExistingFiles);
        picker->setDirectory(QDir::homePath());
        keepDialogOverPane(picker, guard);
        if (auto* win = windowShowing(guard)) {
            const QPointer<QFileDialog> pickerGuard(picker);
            win->showTransferCard({{QStringLiteral("visible"), true},
                                   {QStringLiteral("icon"), QStringLiteral("upload")},
                                   {QStringLiteral("text"), tr("Upload to %1").arg(who)},
                                   {QStringLiteral("detail"), tr("Waiting for the file picker")},
                                   {QStringLiteral("status"), QStringLiteral("blocked")}},
                                  [pickerGuard] {
                                      if (pickerGuard)
                                          pickerGuard->reject();
                                  });
        }
        // Answered once: the files, or a cancel when it closes without them.
        auto answered = std::make_shared<bool>(false);
        connect(picker, &QFileDialog::filesSelected, picker, [guard, answered, limit](const QStringList& paths) {
            *answered = true;
            if (guard)
                sendUpload(guard, paths, limit);
        });
        connect(picker, &QDialog::finished, picker, [guard, answered] {
            if (!*answered && guard) {
                if (auto* win = windowShowing(guard))
                    win->clearTransferCard();
                guard->answerUpload(std::nullopt);
            }
        });
        connect(guard, &Pane::uploadCancelled, picker, &QDialog::reject);
        connect(guard, &QObject::destroyed, picker, &QDialog::reject);
        picker->open();
    };
    pane->addTransferPrompt(std::move(prompt));
    if (!isActive())
        alert(0);
}

void TerminalWindow::sendUpload(Pane* pane, const QStringList& paths, std::size_t limit)
{
    struct Made
    {
        std::optional<std::string> answer;
        QString error;
    };
    const QString label =
        paths.size() == 1 ? QFileInfo(paths.front()).fileName() : tr("%n files", "", int(paths.size()));
    const QString targetName = sanitizedText(pane->title(), 100);
    if (auto* win = windowShowing(pane)) {
        win->showTransferCard({{QStringLiteral("visible"), true},
                               {QStringLiteral("icon"), QStringLiteral("upload")},
                               {QStringLiteral("text"), label},
                               {QStringLiteral("detail"), tr("Compressing files")},
                               {QStringLiteral("status"), QStringLiteral("working")},
                               {QStringLiteral("value"), -1.0}});
    }
    // Owned by the pane: it answers in whichever window shows the pane then, and
    // goes with the pane, which no longer waits.
    auto* watcher = new QFutureWatcher<Made>(pane);
    connect(watcher, &QFutureWatcherBase::finished, watcher, [watcher, pane, label, targetName] {
        const Made made = watcher->result();
        watcher->deleteLater();
        auto* win = windowShowing(pane);
        if (!made.answer) {
            pane->answerUpload(std::nullopt);
            NotificationCenter::instance().showNotice(pane, tr("Upload refused"), made.error);
            if (win) {
                win->showTransferCard({{QStringLiteral("visible"), true},
                                       {QStringLiteral("icon"), QStringLiteral("upload")},
                                       {QStringLiteral("text"), label},
                                       {QStringLiteral("detail"), made.error},
                                       {QStringLiteral("status"), QStringLiteral("failed")}});
            }
        } else if (!pane->answerUpload(made.answer)) {
            const QString reason =
                tr("The files did not go to the program. Its input was full, and it got "
                   "Ctrl+C, or the command that asked for them ended.");
            NotificationCenter::instance().showNotice(pane, tr("Upload refused"), reason);
            if (win) {
                win->showTransferCard({{QStringLiteral("visible"), true},
                                       {QStringLiteral("icon"), QStringLiteral("upload")},
                                       {QStringLiteral("text"), label},
                                       {QStringLiteral("detail"), reason},
                                       {QStringLiteral("status"), QStringLiteral("failed")}});
            }
        } else if (win) {
            win->showTransferCard({{QStringLiteral("visible"), true},
                                   {QStringLiteral("icon"), QStringLiteral("upload")},
                                   {QStringLiteral("text"), label},
                                   {QStringLiteral("detail"), tr("Sent to %1").arg(targetName)},
                                   {QStringLiteral("status"), QStringLiteral("done")}},
                                  {}, {}, true);
        }
    });
    watcher->setFuture(QtConcurrent::run([paths, limit] {
        Made made;
        if (const auto archive = UploadArchive::build(paths, limit, made.error))
            made.answer = UploadArchive::answer(*archive);
        return made;
    }));
}

void TerminalWindow::saveDownloadAs(Pane* pane, const QString& directory, const QString& name, quint64 serial)
{
    auto* dialog = new QFileDialog(nullptr, tr("Save file received from %1").arg(sanitizedText(pane->title(), 100)));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setFileMode(QFileDialog::AnyFile);
    dialog->setDirectory(directory);
    dialog->selectFile(name);
    keepDialogOverPane(dialog, pane);
    if (auto* win = windowShowing(pane)) {
        const QPointer<QFileDialog> dialogGuard(dialog);
        win->showTransferCard({{QStringLiteral("visible"), true},
                               {QStringLiteral("icon"), QStringLiteral("download")},
                               {QStringLiteral("text"), sanitizedText(name, 200)},
                               {QStringLiteral("detail"), tr("Waiting for the file picker")},
                               {QStringLiteral("status"), QStringLiteral("blocked")}},
                              [dialogGuard] {
                                  if (dialogGuard)
                                      dialogGuard->reject();
                              });
    }
    const QPointer<Pane> guard(pane);
    // Answered once: a chosen file, or a refusal when the dialog closes
    // without one.
    auto answered = std::make_shared<bool>(false);
    // The dialog asked before it replaces a file: the download replaces it.
    connect(dialog, &QFileDialog::fileSelected, dialog, [guard, answered, serial](const QString& path) {
        *answered = true;
        if (guard)
            guard->answerDownload(path, serial, true);
    });
    connect(dialog, &QDialog::finished, dialog, [guard, answered, serial] {
        if (!*answered && guard) {
            if (auto* win = windowShowing(guard))
                win->clearTransferCard();
            guard->answerDownload({}, serial);
        }
    });
    connect(pane, &Pane::downloadCancelled, dialog, &QDialog::reject);
    connect(pane, &QObject::destroyed, dialog, &QDialog::reject);
    dialog->open();
}

void TerminalWindow::saveScrollbackAs(Pane* pane)
{
    auto* dialog = new QFileDialog(nullptr, tr("Save the scrollback of %1").arg(sanitizedText(pane->title(), 100)));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setFileMode(QFileDialog::AnyFile);
    // The directory of the shell, when it is one of this computer.
    const QString directory = pane->knownDirectory();
    dialog->setDirectory(!directory.isEmpty() && QFileInfo(directory).isDir() ? directory : QDir::homePath());
    dialog->selectFile(QStringLiteral("scrollback-%1.txt")
                           .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss"))));
    keepDialogOverPane(dialog, pane);
    const QPointer<Pane> guard(pane);
    // The text as it is when the user chose the file.
    connect(dialog, &QFileDialog::fileSelected, dialog, [guard](const QString& path) {
        if (guard)
            writeScrollback(guard, path);
    });
    connect(pane, &QObject::destroyed, dialog, &QDialog::reject);
    dialog->open();
}

void TerminalWindow::writeScrollback(Pane* pane, const QString& path)
{
    const auto fail = [pane](const QString& body) {
        NotificationCenter::instance().showNotice(pane, tr("Could not save the scrollback"), body);
    };
    // All of it: Terminal.scrollback bounds the history of a pane. The rows
    // of a session pane that the window does not keep come from the
    // daemon, which sends the end of them.
    AfterglowVt::TextFormat format;
    format.keepEnd = true;
    bool arriving = false;
    bool truncated = false;
    const QString text = pane->text(AfterglowVt::Terminal::TextScope::All, format, &arriving, &truncated,
                                    std::numeric_limits<std::size_t>::max());
    if (arriving) {
        fail(tr("The rows of the pane are still on their way from the session daemon. Try again."));
        return;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        fail(tr("%1 cannot be written: %2").arg(path, file.errorString()));
        return;
    }
    QByteArray bytes = text.toUtf8();
    if (!bytes.isEmpty())
        bytes.append('\n');
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        fail(tr("%1 cannot be written: %2").arg(path, file.errorString()));
        return;
    }
    if (truncated) {
        NotificationCenter::instance().showNotice(
            pane, tr("Scrollback saved in part"),
            tr("%1 holds the last %2 of the scrollback: the daemon of the session sends no more at once.")
                .arg(path, QLocale().formattedDataSize(qint64(Pane::MaxText))));
    }
}

void TerminalWindow::askFileTransfer(Pane* pane, const QString& token, bool writing, const QStringList& paths,
                                     int total, bool othersRefused)
{
    // Asked by the transfer itself, so the worker exists already.
    const QPointer<FileTransfer> guard = pane->fileTransfers();
    // A request that the pane sent before its tab or its overlay closed:
    // nobody is left to answer it.
    if (!takesInput(pane)) {
        guard->approve(token, false);
        return;
    }
    const QString who = clipboardAsker(pane);
    const QString resolvesPrefix = FileTransfer::tr("  resolves to %1").arg(QString());
    Pane::TransferPrompt prompt;
    prompt.kind = writing ? QStringLiteral("write") : QStringLiteral("read");
    prompt.title = writing
        ? (total == 1 ? tr("Let %1 write 1 file?").arg(who) : tr("Let %1 write %n files?", nullptr, total).arg(who))
        : (total == 1 ? tr("Let %1 read 1 path?").arg(who) : tr("Let %1 read %n paths?", nullptr, total).arg(who));
    prompt.text = writing ? tr("%1 writes these files on this computer. Existing files can be replaced.").arg(who)
                          : tr("%1 reads these paths on this computer.").arg(who);
    prompt.acceptText = tr("Allow");
    prompt.rejectText = tr("Deny");
    prompt.cancelKey = QStringLiteral("ft:") + token;

    for (const QString& entry : paths) {
        const qsizetype nl = entry.indexOf(QLatin1Char('\n'));
        const QString displayPath = nl >= 0 ? entry.left(nl) : entry;
        QString target;
        if (nl >= 0) {
            const QString second = entry.mid(nl + 1);
            target = second.startsWith(resolvesPrefix) ? second.mid(resolvesPrefix.size()) : second.trimmed();
        }
        const bool folder = !writing && displayPath.endsWith(QLatin1Char('/'));
        if (folder)
            prompt.hasDirectory = true;
        QString chip;
        QString chipTone;
        if (writing) {
            const QString checkPath = target.isEmpty() ? displayPath : target;
            const QFileInfo info(checkPath);
            if (info.exists() && !info.isDir()) {
                chip = tr("Replaces a file");
                chipTone = QStringLiteral("warning");
            }
        }
        prompt.allPaths.append(QVariantMap{{QStringLiteral("path"), displayPath},
                                           {QStringLiteral("folder"), folder},
                                           {QStringLiteral("chip"), chip},
                                           {QStringLiteral("chipTone"), chipTone},
                                           {QStringLiteral("target"), target}});
    }

    const int rest = total - int(paths.size());
    if (writing && othersRefused) {
        prompt.noticeKind = QStringLiteral("warning");
        prompt.noticeText = rest > 0 ? tr("Files not in this list: %1. Afterglow refuses them and any files that "
                                          "arrive while this question shows.")
                                           .arg(rest)
                                     : tr("Afterglow refuses each file that is not in this list.");
    } else if (rest > 0) {
        prompt.noticeKind = QStringLiteral("info");
        prompt.noticeText = writing ? tr("Files not in this list: %1. They get a question of their own.").arg(rest)
                                    : tr("Requested files not in this list: %1. They are refused.").arg(rest);
    }

    prompt.answer = [guard, token](int choice) {
        if (guard)
            guard->approve(token, choice == 1);
    };
    pane->addTransferPrompt(std::move(prompt));
    if (!isActive())
        alert(0);
}

bool TerminalWindow::showOutputInPager(Pane* pane, std::optional<std::uint64_t> region)
{
    // Handled from here on: a failure is a notification, not a key for the program.
    const auto fail = [pane](const QString& title, const QString& body) {
        NotificationCenter::instance().showNotice(pane, title, body);
        return true;
    };
    // The pager would run on the host of the session, where the file of
    // this computer is not.
    if (m_session && m_session->remote()) {
        return fail(tr("Could not show the output"),
                    tr("Session %1 runs on another host, and a pane there cannot read a file of this computer.")
                        .arg(m_session->session()));
    }
    auto command = QProcess::splitCommand(settings().pager);
    if (command.isEmpty() || QStandardPaths::findExecutable(command.front()).isEmpty()) {
        return fail(tr("No pager"),
                    command.isEmpty() ? tr("Terminal.pager is empty.")
                                      : tr("The pager %1 was not found.").arg(command.front()));
    }
    const std::size_t limit = settings().pagerOutputLimit;
    // The last output, or a command's output region: the first on the
    // screen, the one last visited, or the one under the pointer.
    const auto output =
        region ? pane->readRegion(*region, limit) : pane->readText(AfterglowVt::Terminal::TextScope::LastOutput, limit);
    if (!region && pane->lastOutputArriving()) {
        return fail(tr("No command output"),
                    tr("The output of the command is still on its way from the session. Try again in a moment."));
    }
    if (!output.value(QStringLiteral("available")).toBool()) {
        // A session pane's region can be on its way from the daemon, as the last output can.
        if (region && pane->regionArriving(*region)) {
            return fail(tr("No command output"),
                        tr("The output of the command is still on its way from the session. Try again in a moment."));
        }
        return fail(tr("No command output"),
                    region ? tr("The output of the command is no longer in the history.")
                           : tr("Shell integration has not recorded a command yet."));
    }
    auto file = std::make_unique<QTemporaryFile>();
    const QByteArray bytes = output.value(QStringLiteral("text")).toString().toUtf8();
    if (!file->open() || file->write(bytes) != bytes.size() || !file->flush()) {
        return fail(tr("Could not show the output"), tr("The temporary file could not be written."));
    }
    if (output.value(QStringLiteral("truncated")).toBool()) {
        file->write(
            tr("\n[Afterglow: output limited to %1]\n").arg(QLocale().formattedDataSize(qint64(limit))).toUtf8());
    }
    const QString path = file->fileName();
    file->close();
    const QString pager = launchedProgramName(command);
    if (m_session) {
        // The pager runs under the daemon, and can outlive this window and
        // Afterglow. A shell opens the file, removes it, and gives the
        // pager the open file (/dev/fd/4): nothing is left whatever ends
        // the pager. A trap could not do it: the end of a session hangs
        // up only the shell, which runs no trap while it waits for the
        // pager, and the shell gets SIGKILL soon after. The pager gets
        // the file through a redirection of its own command, which every
        // sh passes on (ksh closes what a bare exec opened). The path and
        // the pager's words go as arguments, never into the script.
        command = QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-c"),
                              QStringLiteral("exec 3<\"$1\"; rm -f -- \"$1\"; shift; exec \"$@\" /dev/fd/4 4<&3 3<&-"),
                              QStringLiteral("sh"), path}
            + command;
    } else {
        command << path;
    }
    QString error;
    // A project saves the tab as a shell in its directory, not as a
    // pager of a file that is gone. The daemon of a session does not
    // keep the command either, and names the pager as the pane's job.
    m_unsavedLaunch = pager;
    Pane* created = newTab(focusedDirectory(), command, {}, &error);
    m_unsavedLaunch.reset();
    if (!created)
        return fail(tr("Could not show the output"), error);
    created->setLaunch(created->launchDirectory(), {});
    // The file goes with the pane, whose program ends with it. In a
    // session the shell of the pane removes it once it is open, and the
    // pager outlives the pane: the pane's close removes it still when that
    // shell never ran.
    file->setParent(created);
    file.release();
    return true;
}

} // namespace Afterglow
