// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ProfileCommand.h"

#include "CommandText.h"

#include "config/ProfileFiles.h"
#include "config/Settings.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>

#include <cstdio>
#include <string>
#include <unistd.h>

namespace Afterglow {

namespace {

using CommandText::print;
using CommandText::shown;

// The usage text names the limit.
static_assert(SettingsStore::MaxProfileName == 64);

const char* const Usage = R"(Usage: afterglow profile <command> [options]

Lists, makes, opens and removes the profiles. A profile is a file
profiles/NAME.json beside the config file, and gives the windows that use it
settings of their own. The command needs no running Afterglow. A running
Afterglow sees each change at once.

Commands:
  list                List the profiles.
  new NAME [--copy FROM]
                      Make profile NAME, and print the path of its file.
                      The file holds an empty JSON object, or with --copy
                      the settings of profile FROM. A name has 1 to 64
                      letters, digits, underscores or hyphens. The command
                      fails when profile NAME exists.
  edit NAME           Open the file of profile NAME in $VISUAL, else in
                      $EDITOR, and wait until the editor exits. Without
                      either, open the file with xdg-open.
  remove NAME [--yes] Remove the file of profile NAME, after a question.
                      --yes does not ask. Without a terminal, give --yes.
                      The windows with the profile then use the config
                      file alone.

A name that starts with - follows --, as in new -- -dark.

Each command takes --config FILE, the config file whose profiles directory it
uses, as afterglow --config takes it. The default is
$XDG_CONFIG_HOME/phosphor-works/afterglow/config.json, where XDG_CONFIG_HOME is
~/.config when it is not set.
)";

int usage(const QString& message = {})
{
    if (!message.isEmpty())
        std::fprintf(stderr, "afterglow profile: %s\n\n", shown(message).constData());
    std::fputs(Usage, stderr);
    return 2;
}

int fail(const QString& command, const QString& message)
{
    std::fprintf(stderr, "afterglow profile %s: %s\n", qPrintable(command), shown(message).constData());
    return 1;
}

struct Args
{
    QString command;
    QString name;
    QString copyOf; ///< --copy of new
    QString config;
    bool yes = false;
};

int list(const Args&, SettingsStore& store)
{
    const QStringList names = store.profileNames();
    // One name on each line, and nothing else on stdout, for a script.
    if (names.isEmpty()) {
        std::fprintf(stderr, "No profiles in %s.\n", shown(store.profilesDirectory()).constData());
        return 0;
    }
    for (const QString& name : names)
        print(name);
    return 0;
}

int create(const Args& args, SettingsStore& store)
{
    if (const QString problem = ProfileFiles::create(store, args.name, args.copyOf); !problem.isEmpty())
        return fail(args.command, problem);
    print(store.profilePath(args.name));
    return 0;
}

int edit(const Args& args, SettingsStore& store)
{
    if (const QString problem = store.profileLaunchProblem(args.name); !problem.isEmpty())
        return fail(args.command, problem);
    const QString path = store.profilePath(args.name);
    QString editor = qEnvironmentVariable("VISUAL");
    if (editor.trimmed().isEmpty())
        editor = qEnvironmentVariable("EDITOR");
    if (editor.trimmed().isEmpty()) {
        // xdg-open returns at once: the editor that it starts runs on.
        if (!QProcess::startDetached(QStringLiteral("xdg-open"), {path}))
            return fail(
                args.command,
                QStringLiteral("xdg-open did not start. Set VISUAL or EDITOR, or open %1 in an editor").arg(path));
        return 0;
    }
    // As git runs it: the variable can hold arguments, such as code --wait.
    // The path goes as an argument of the shell, never into its script.
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.setInputChannelMode(QProcess::ForwardedInputChannel);
    process.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), editor + QStringLiteral(" \"$@\""), editor, path});
    if (!process.waitForStarted(-1))
        return fail(args.command, QStringLiteral("cannot run /bin/sh for the editor %1").arg(editor));
    process.waitForFinished(-1);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return fail(args.command, QStringLiteral("the editor %1 failed").arg(editor));
    return 0;
}

int remove(const Args& args, SettingsStore& store)
{
    // Ask only about a profile that exists. For any other name,
    // ProfileFiles::remove reports the error.
    if (ProfileFiles::removable(store, args.name) && !args.yes) {
        if (!::isatty(STDIN_FILENO))
            return fail(args.command,
                        QStringLiteral("run the command in a terminal to answer the question, or give --yes"));
        const QString path = store.profilePath(args.name);
        if (!CommandText::ask(QFileInfo(path).isSymLink()
                                  ? QStringLiteral("Remove the link %1?").arg(path)
                                  : QStringLiteral("Remove %1 and the settings in it?").arg(path))) {
            std::fputs("Nothing removed.\n", stderr);
            return 1;
        }
    }
    if (const QString problem = ProfileFiles::remove(store, args.name); !problem.isEmpty())
        return fail(args.command, problem);
    // These keep the name: their windows get the configuration file and a notice.
    for (const QString& key : ProfileFiles::keysNaming(store, args.name))
        std::fprintf(stderr, "%s in %s still names %s.\n", qPrintable(key), shown(store.path()).constData(),
                     shown(args.name).constData());
    return 0;
}

/// A command: its function, whether it takes a name, and its option besides
/// --config, with no value or with one.
struct Command
{
    const char* name;
    int (*run)(const Args&, SettingsStore&);
    bool takesName;
    const char* option;
};
const Command Commands[] = {
    {"list", list, false, nullptr},
    {"new", create, true, "--copy"},
    {"edit", edit, true, nullptr},
    {"remove", remove, true, "--yes"},
};

} // namespace

int runProfile(int argc, char** argv)
{
    if (argc < 2)
        return usage();
    const std::string name = argv[1];
    if (name == "--help" || name == "-h" || name == "help") {
        std::fputs(Usage, stdout);
        return 0;
    }
    const Command* command = nullptr;
    for (const Command& c : Commands)
        if (name == c.name)
            command = &c;
    if (!command)
        return usage(QStringLiteral("unknown command: %1").arg(QString::fromLocal8Bit(argv[1])));
    Args args;
    args.command = QString::fromLatin1(command->name);
    const QLatin1StringView option(command->option ? command->option : "");
    for (int i = 2; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QLatin1String("--config")) {
            if (++i == argc)
                return usage(QStringLiteral("--config takes a file"));
            args.config = QString::fromLocal8Bit(argv[i]);
        } else if (arg == QLatin1String("--copy") && option == arg) {
            if (++i == argc)
                return usage(QStringLiteral("--copy takes the name of a profile"));
            args.copyOf = QString::fromLocal8Bit(argv[i]);
        } else if (arg == QLatin1String("--yes") && option == arg) {
            args.yes = true;
        } else if (command->takesName && args.name.isNull() && !arg.startsWith(QLatin1Char('-'))) {
            args.name = arg;
        } else if (arg == QLatin1String("--") && command->takesName && args.name.isNull() && i + 1 < argc) {
            // A name can start with -.
            args.name = QString::fromLocal8Bit(argv[++i]);
        } else {
            return usage(QStringLiteral("unknown argument of %1: %2").arg(args.command, arg));
        }
    }
    if (command->takesName && args.name.isNull())
        return usage(QStringLiteral("%1 takes the name of a profile").arg(args.command));
    // The settings log what they cannot read on stderr, as afterglow pkg does.
    int qtArgc = 1;
    char* qtArgv[] = {argv[0], nullptr};
    QCoreApplication app(qtArgc, qtArgv);
    SettingsStore store(args.config.isEmpty() ? SettingsStore::defaultPath()
                                              : QFileInfo(args.config).absoluteFilePath());
    return command->run(args, store);
}

} // namespace Afterglow
