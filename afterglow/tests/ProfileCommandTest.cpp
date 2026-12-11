// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// afterglow profile, run as a program in a config directory of the test. Its
// standard input is no terminal, as in a script, or a terminal that holds
// the answer to the question of remove.

#include "QStringPrinter.h" // IWYU pragma: keep (gtest finds PrintTo(QString) by ADL)

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QScopeGuard>
#include <QThread>

#include <optional>

#include <pty.h>
#include <sys/stat.h>
#include <unistd.h>

#include <gtest/gtest.h>

namespace {

struct Result
{
    int status = -1;
    QString out;
    QString err;
};

class ProfileCommandTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // A umask that would let others read a file, so that the test sees
        // the mode that afterglow profile gives. The processes inherit it.
        // First, so that TearDown restores the umask also after a failure.
        m_umask = ::umask(022);
        ASSERT_TRUE(m_root.isValid());
        m_profiles = m_root.filePath(QStringLiteral("config/phosphor-works/afterglow/profiles"));
        m_bin = m_root.filePath(QStringLiteral("bin"));
        ASSERT_TRUE(QDir().mkpath(m_bin));
    }

    void TearDown() override
    {
        ::umask(m_umask);
    }

    /// Runs afterglow profile @p args. Its standard input is no terminal, or
    /// with @p answer a terminal that holds @p answer.
    Result profile(const QStringList& args, const QHash<QString, QString>& extra = {},
                   const std::optional<QByteArray>& answer = {}) const
    {
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("HOME"), m_root.filePath(QStringLiteral("home")));
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), m_root.filePath(QStringLiteral("config")));
        env.insert(QStringLiteral("XDG_DATA_HOME"), m_root.filePath(QStringLiteral("data")));
        env.insert(QStringLiteral("XDG_STATE_HOME"), m_root.filePath(QStringLiteral("state")));
        env.insert(QStringLiteral("XDG_CACHE_HOME"), m_root.filePath(QStringLiteral("cache")));
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), m_root.filePath(QStringLiteral("runtime")));
        // No editor of the user, no session, display or Afterglow of the user,
        // and the stub xdg-open of the test first.
        for (const char* name : {"VISUAL", "EDITOR", "DBUS_SESSION_BUS_ADDRESS", "WAYLAND_DISPLAY", "DISPLAY",
                                 "AFTERGLOW_SOCKET", "AFTERGLOW_PANE_ID", "AFTERGLOW_SESSION"})
            env.remove(QString::fromLatin1(name));
        env.insert(QStringLiteral("PATH"), m_bin + QLatin1Char(':') + env.value(QStringLiteral("PATH")));
        for (auto it = extra.begin(); it != extra.end(); ++it)
            env.insert(it.key(), it.value());
        process.setProcessEnvironment(env);
        int terminal = -1;
        int child = -1;
        if (answer) {
            // The answer waits in the terminal until the command reads it.
            if (::openpty(&terminal, &child, nullptr, nullptr, nullptr) != 0)
                return {};
            if (::write(terminal, answer->constData(), answer->size()) != answer->size()) {
                ::close(terminal);
                ::close(child);
                return {};
            }
            process.setChildProcessModifier([terminal, child] {
                ::close(terminal);
                ::dup2(child, STDIN_FILENO);
            });
        } else {
            process.setStandardInputFile(QProcess::nullDevice());
        }
        const auto closeTerminal = qScopeGuard([&] {
            if (terminal >= 0) {
                ::close(terminal);
                ::close(child);
            }
        });
        process.start(QStringLiteral(AFTERGLOW_BINARY), QStringList{QStringLiteral("profile")} + args);
        if (!process.waitForFinished(30000)) {
            process.kill();
            process.waitForFinished();
            return {};
        }
        return {process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1,
                QString::fromLocal8Bit(process.readAllStandardOutput()),
                QString::fromLocal8Bit(process.readAllStandardError())};
    }

    static void put(const QString& path, const QByteArray& bytes)
    {
        ASSERT_TRUE(QDir().mkpath(QFileInfo(path).absolutePath())) << path.toStdString();
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly)) << path.toStdString();
        ASSERT_EQ(file.write(bytes), bytes.size());
    }

    static QByteArray read(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    /// An executable script in the bin directory of the test.
    void script(const QString& name, const QByteArray& body)
    {
        const QString path = m_bin + QLatin1Char('/') + name;
        put(path, "#!/bin/sh\n" + body);
        ASSERT_TRUE(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }

    QString path(const QString& name) const
    {
        return m_profiles + QLatin1Char('/') + name + QStringLiteral(".json");
    }

    QTemporaryDir m_root;
    QString m_profiles;
    mode_t m_umask = 0;
    QString m_bin;
};

TEST_F(ProfileCommandTest, NewMakesAProfileThatListShows)
{
    Result r = profile({QStringLiteral("list")});
    EXPECT_EQ(r.status, 0) << r.err.toStdString();
    // Only names on stdout, for a script.
    EXPECT_EQ(r.out, QString());
    EXPECT_EQ(r.err, QStringLiteral("No profiles in %1.\n").arg(m_profiles));
    r = profile({QStringLiteral("new"), QStringLiteral("work")});
    ASSERT_EQ(r.status, 0) << r.err.toStdString();
    EXPECT_EQ(r.out, path(QStringLiteral("work")) + QLatin1Char('\n'));
    EXPECT_EQ(read(path(QStringLiteral("work"))), QByteArray("{}\n"));
    EXPECT_EQ(QFileInfo(path(QStringLiteral("work"))).permissions() & (QFile::ReadGroup | QFile::ReadOther),
              QFile::Permissions());
    ASSERT_EQ(profile({QStringLiteral("new"), QStringLiteral("play")}).status, 0);
    r = profile({QStringLiteral("list")});
    EXPECT_EQ(r.out, QStringLiteral("play\nwork\n"));
}

TEST_F(ProfileCommandTest, NewChecksTheNameAndNeverReplacesAProfile)
{
    Result r = profile({QStringLiteral("new"), QStringLiteral("a/b")});
    EXPECT_EQ(r.status, 1);
    EXPECT_EQ(
        r.err,
        QStringLiteral("afterglow profile new: a profile name has 1 to 64 letters, digits, underscores or hyphens\n"));
    EXPECT_EQ(profile({QStringLiteral("new"), QString(65, QLatin1Char('x'))}).status, 1);
    EXPECT_EQ(profile({QStringLiteral("new"), QString(64, QLatin1Char('x'))}).status, 0);
    ASSERT_NO_FATAL_FAILURE(put(path(QStringLiteral("work")), R"({"Font": {"size": 15}})"));
    r = profile({QStringLiteral("new"), QStringLiteral("work")});
    EXPECT_EQ(r.status, 1);
    EXPECT_EQ(r.err,
              QStringLiteral("afterglow profile new: profile work exists: %1\n").arg(path(QStringLiteral("work"))));
    EXPECT_EQ(read(path(QStringLiteral("work"))), QByteArray(R"({"Font": {"size": 15}})"));
    // A name that starts with - follows --.
    EXPECT_EQ(profile({QStringLiteral("new"), QStringLiteral("--"), QStringLiteral("-dark")}).status, 0);
    EXPECT_TRUE(QFileInfo(path(QStringLiteral("-dark"))).isFile());
    // The usage errors.
    EXPECT_EQ(profile({QStringLiteral("new")}).status, 2);
    EXPECT_EQ(profile({QStringLiteral("new"), QStringLiteral("a"), QStringLiteral("b")}).status, 2);
    EXPECT_EQ(profile({QStringLiteral("new"), QStringLiteral("a"), QStringLiteral("--copy")}).status, 2);
    EXPECT_EQ(profile({QStringLiteral("list"), QStringLiteral("--copy"), QStringLiteral("a")}).status, 2);
    EXPECT_EQ(profile({QStringLiteral("make")}).status, 2);
    EXPECT_FALSE(QFileInfo::exists(path(QStringLiteral("a"))));
}

TEST_F(ProfileCommandTest, NewCopiesAProfile)
{
    ASSERT_NO_FATAL_FAILURE(put(path(QStringLiteral("work")), R"({"Font": {"size": 15}})"));
    Result r =
        profile({QStringLiteral("new"), QStringLiteral("late"), QStringLiteral("--copy"), QStringLiteral("work")});
    ASSERT_EQ(r.status, 0) << r.err.toStdString();
    EXPECT_EQ(read(path(QStringLiteral("late"))), QByteArray(R"({"Font": {"size": 15}})"));
    r = profile({QStringLiteral("new"), QStringLiteral("other"), QStringLiteral("--copy"), QStringLiteral("gone")});
    EXPECT_EQ(r.status, 1);
    EXPECT_EQ(
        r.err,
        QStringLiteral("afterglow profile new: cannot copy gone: no profile gone. The profiles are: late, work\n"));
    EXPECT_FALSE(QFileInfo::exists(path(QStringLiteral("other"))));
}

// --config FILE: the profiles directory beside FILE.
TEST_F(ProfileCommandTest, ConfigChoosesTheProfilesDirectory)
{
    const QString config = m_root.filePath(QStringLiteral("elsewhere/config.json"));
    ASSERT_NO_FATAL_FAILURE(put(config, "{}"));
    ASSERT_EQ(profile({QStringLiteral("new"), QStringLiteral("work"), QStringLiteral("--config"), config}).status, 0);
    EXPECT_TRUE(QFileInfo(m_root.filePath(QStringLiteral("elsewhere/profiles/work.json"))).isFile());
    EXPECT_FALSE(QFileInfo::exists(path(QStringLiteral("work"))));
    EXPECT_EQ(profile({QStringLiteral("list"), QStringLiteral("--config"), config}).out, QStringLiteral("work\n"));
}

TEST_F(ProfileCommandTest, EditRunsTheEditorOnTheFile)
{
    const QString log = m_root.filePath(QStringLiteral("editor.log"));
    // VISUAL first, then EDITOR, each with its arguments, through a shell.
    ASSERT_NO_FATAL_FAILURE(script(QStringLiteral("ed-stub"),
                                   QByteArray("printf '%s|' \"$0\" \"$@\" >> '") + log.toLocal8Bit()
                                       + "'; printf '\\n' >> '" + log.toLocal8Bit() + "'\nexit ${STUB_EXIT:-0}\n"));
    Result r = profile({QStringLiteral("edit"), QStringLiteral("work")},
                       {{QStringLiteral("EDITOR"), QStringLiteral("ed-stub")}});
    EXPECT_EQ(r.status, 1);
    EXPECT_EQ(r.err, QStringLiteral("afterglow profile edit: no profile work: %1 holds no profiles\n").arg(m_profiles));
    EXPECT_FALSE(QFileInfo::exists(log));
    ASSERT_EQ(profile({QStringLiteral("new"), QStringLiteral("work")}).status, 0);
    r = profile({QStringLiteral("edit"), QStringLiteral("work")},
                {{QStringLiteral("VISUAL"), QStringLiteral("ed-stub --wait")},
                 {QStringLiteral("EDITOR"), QStringLiteral("no-such-editor")}});
    EXPECT_EQ(r.status, 0) << r.err.toStdString();
    r = profile({QStringLiteral("edit"), QStringLiteral("work")},
                {{QStringLiteral("EDITOR"), QStringLiteral("ed-stub")}});
    EXPECT_EQ(r.status, 0) << r.err.toStdString();
    const QString stub = m_bin + QStringLiteral("/ed-stub");
    EXPECT_EQ(QString::fromLocal8Bit(read(log)),
              QStringLiteral("%1|--wait|%2|\n%1|%2|\n").arg(stub, path(QStringLiteral("work"))));
    // A failed editor fails the command.
    r = profile(
        {QStringLiteral("edit"), QStringLiteral("work")},
        {{QStringLiteral("EDITOR"), QStringLiteral("ed-stub")}, {QStringLiteral("STUB_EXIT"), QStringLiteral("3")}});
    EXPECT_EQ(r.status, 1);
    EXPECT_EQ(r.err, QStringLiteral("afterglow profile edit: the editor ed-stub failed\n"));
}

TEST_F(ProfileCommandTest, EditWithoutAnEditorRunsXdgOpen)
{
    const QString log = m_root.filePath(QStringLiteral("open.log"));
    ASSERT_NO_FATAL_FAILURE(
        script(QStringLiteral("xdg-open"), QByteArray("printf '%s\\n' \"$@\" > '") + log.toLocal8Bit() + "'\n"));
    ASSERT_EQ(profile({QStringLiteral("new"), QStringLiteral("work")}).status, 0);
    const Result r = profile({QStringLiteral("edit"), QStringLiteral("work")});
    EXPECT_EQ(r.status, 0) << r.err.toStdString();
    // xdg-open runs detached: wait for its line.
    for (int i = 0; i < 100 && read(log).isEmpty(); ++i)
        QThread::msleep(50);
    EXPECT_EQ(QString::fromLocal8Bit(read(log)), path(QStringLiteral("work")) + QLatin1Char('\n'));
}

TEST_F(ProfileCommandTest, RemoveAsksOrTakesYes)
{
    ASSERT_EQ(profile({QStringLiteral("new"), QStringLiteral("work")}).status, 0);
    // No terminal to ask on.
    Result r = profile({QStringLiteral("remove"), QStringLiteral("work")});
    EXPECT_EQ(r.status, 1);
    EXPECT_EQ(r.err,
              QStringLiteral("afterglow profile remove: run the command in a terminal to answer the question, "
                             "or give --yes\n"));
    EXPECT_TRUE(QFileInfo(path(QStringLiteral("work"))).isFile());
    r = profile({QStringLiteral("remove"), QStringLiteral("work"), QStringLiteral("--yes")});
    EXPECT_EQ(r.status, 0) << r.err.toStdString();
    EXPECT_FALSE(QFileInfo::exists(path(QStringLiteral("work"))));
    r = profile({QStringLiteral("remove"), QStringLiteral("work"), QStringLiteral("--yes")});
    EXPECT_EQ(r.status, 1);
    EXPECT_EQ(r.err,
              QStringLiteral("afterglow profile remove: no profile work: %1 holds no profiles\n").arg(m_profiles));
    EXPECT_EQ(profile({QStringLiteral("remove"), QStringLiteral("../x"), QStringLiteral("--yes")}).status, 1);
}

// On a terminal, remove asks, and only a yes removes the file.
TEST_F(ProfileCommandTest, RemoveOnATerminalRemovesOnlyAfterAYes)
{
    ASSERT_EQ(profile({QStringLiteral("new"), QStringLiteral("work")}).status, 0);
    const QStringList remove{QStringLiteral("remove"), QStringLiteral("work")};
    const QString question =
        QStringLiteral("Remove %1 and the settings in it? [y/N] ").arg(path(QStringLiteral("work")));
    for (const QByteArray& no : {QByteArray("n\n"), QByteArray("\n"), QByteArray("yess\n"), QByteArray("\x04")}) {
        const Result r = profile(remove, {}, no);
        EXPECT_EQ(r.status, 1) << no.toStdString();
        EXPECT_EQ(r.err, question + QStringLiteral("Nothing removed.\n")) << no.toStdString();
        EXPECT_TRUE(QFileInfo(path(QStringLiteral("work"))).isFile()) << no.toStdString();
    }
    // Any case, and spaces around the answer.
    Result r = profile(remove, {}, QByteArray(" Yes \n"));
    EXPECT_EQ(r.status, 0) << r.err.toStdString();
    EXPECT_EQ(r.err, question);
    EXPECT_FALSE(QFileInfo::exists(path(QStringLiteral("work"))));
    // A link: the question names it, and its target stays.
    ASSERT_EQ(profile({QStringLiteral("new"), QStringLiteral("play")}).status, 0);
    ASSERT_TRUE(QFile::link(path(QStringLiteral("play")), path(QStringLiteral("linked"))));
    r = profile({QStringLiteral("remove"), QStringLiteral("linked")}, {}, QByteArray("Y\n"));
    EXPECT_EQ(r.status, 0) << r.err.toStdString();
    EXPECT_EQ(r.err, QStringLiteral("Remove the link %1? [y/N] ").arg(path(QStringLiteral("linked"))));
    EXPECT_FALSE(QFileInfo(path(QStringLiteral("linked"))).isSymLink());
    EXPECT_TRUE(QFileInfo(path(QStringLiteral("play"))).isFile());
}

// The configuration that still names a removed profile gets a note.
TEST_F(ProfileCommandTest, RemoveNamesTheKeysThatStillNameTheProfile)
{
    const QString config = m_root.filePath(QStringLiteral("config/phosphor-works/afterglow/config.json"));
    ASSERT_NO_FATAL_FAILURE(put(config, R"({"Window": {"profile": "work"}, "QuickTerminal": {"profile": "work"}})"));
    ASSERT_EQ(profile({QStringLiteral("new"), QStringLiteral("work")}).status, 0);
    const Result r = profile({QStringLiteral("remove"), QStringLiteral("work"), QStringLiteral("--yes")});
    EXPECT_EQ(r.status, 0) << r.err.toStdString();
    EXPECT_TRUE(r.err.contains(QStringLiteral("Window.profile in %1 still names work.\n").arg(config)))
        << r.err.toStdString();
    EXPECT_TRUE(r.err.contains(QStringLiteral("QuickTerminal.profile in %1 still names work.\n").arg(config)))
        << r.err.toStdString();
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
