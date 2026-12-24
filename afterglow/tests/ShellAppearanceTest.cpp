// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The colors that a shell publishes on its socket reach the settings, with no
// GPU and no display. ChromeSceneTest.cpp has the main() of these tests.

#include "FakeDesktopAppearance.h"
#include "SavedEnvironment.h"

#include "config/Settings.h"
#include "desktop/ShellAppearance.h"

#include <PhosphorIpc/IpcRouter.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QScopeGuard>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QThread>
#include <gtest/gtest.h>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformtheme.h>
#include <qpa/qwindowsysteminterface.h>

#include <chrono>
#include <cstring>
#include <functional>
#include <memory>
#include <utility>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace Afterglow {
namespace {

bool waitFor(const std::function<bool()>& ready, int milliseconds = 5000)
{
    const QDeadlineTimer deadline(milliseconds);
    while (!ready() && !deadline.hasExpired())
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents | QEventLoop::AllEvents, 20);
    return ready();
}

/// A platform theme with a preference that a test sets. The offscreen platform
/// has none, so QStyleHints::setColorScheme() has no effect there.
class PreferenceTheme : public QPlatformTheme
{
public:
    Qt::ColorScheme colorScheme() const override
    {
        return scheme;
    }
    Qt::ColorScheme scheme = Qt::ColorScheme::Unknown;
};

QJsonObject appearance(const char* mode, const char* surface, const char* text, const char* accent)
{
    const auto color = [](const char* c) {
        return QStringLiteral("#ff") + QLatin1String(c);
    };
    return {{QStringLiteral("version"), 1},
            {QStringLiteral("mode"), QLatin1String(mode)},
            {QStringLiteral("focusStop"), -1},
            {QStringLiteral("roles"),
             QJsonObject{{QStringLiteral("background"), color(surface)},
                         {QStringLiteral("surface_container"), color(surface)},
                         {QStringLiteral("surface_container_high"), color(surface)},
                         {QStringLiteral("on_surface"), color(text)},
                         {QStringLiteral("primary"), color(accent)}}}};
}

TEST(ShellAppearance, GivesTheSettingsTheColorsOfTheShellWhileTheyCanUseThem)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString socket = directory.filePath(QStringLiteral("appearance.sock"));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", QFile::encodeName(socket));

    FakeDesktopAppearance desktop;
    desktop.current = appearance("light", "f4f6fa", "10203a", "336699");
    PhosphorIpc::IpcRouter shell;
    int connections = 0;
    QObject::connect(&shell, &PhosphorIpc::IpcRouter::connectionOpened, &shell, [&connections] {
        ++connections;
    });
    ASSERT_TRUE(shell.registerTarget(QStringLiteral("appearance"), &desktop));
    ASSERT_TRUE(shell.start(socket));
    const auto publish = [&](const QJsonObject& next) {
        desktop.current = next;
        shell.broadcastEvent(QStringLiteral("appearance"), QStringLiteral("changed"), QJsonArray{next});
    };

    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    // A theme of the user: no connection to the shell.
    ASSERT_TRUE(settings.write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord")));
    const AfterglowVt::Rgb nord = settings.settings().terminal.defaultBackground;
    ShellAppearance follower(settings);
    EXPECT_FALSE(waitFor(
        [&] {
            return connections > 0;
        },
        300));

    // Back to the default: the colors of the shell, and each change of them.
    ASSERT_TRUE(settings.write(QStringLiteral("Colors"), QStringLiteral("theme"), QString()));
    const auto shows = [&settings](AfterglowVt::Rgb background, AfterglowVt::Rgb foreground) {
        return settings.settings().window.shellColors && settings.settings().terminal.defaultBackground == background
            && settings.settings().terminal.defaultForeground == foreground;
    };
    EXPECT_TRUE(waitFor([&] {
        return shows({0xf4, 0xf6, 0xfa}, {0x10, 0x20, 0x3a});
    }));
    EXPECT_EQ(settings.settings().accent, AfterglowVt::Rgb(0x33, 0x66, 0x99));
    publish(appearance("dark", "12161c", "e2e8f4", "6699cc"));
    EXPECT_TRUE(waitFor([&] {
        return shows({0x12, 0x16, 0x1c}, {0xe2, 0xe8, 0xf4});
    }));

    // The user selects a theme while the shell publishes.
    ASSERT_TRUE(settings.write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord")));
    EXPECT_EQ(settings.settings().terminal.defaultBackground, nord);
    publish(appearance("light", "f4f6fa", "10203a", "336699"));
    EXPECT_FALSE(waitFor(
        [&] {
            return settings.settings().terminal.defaultBackground != nord;
        },
        300));

    // The shell ends: the built-in colors.
    ASSERT_TRUE(settings.write(QStringLiteral("Colors"), QStringLiteral("theme"), QString()));
    EXPECT_TRUE(waitFor([&] {
        return shows({0xf4, 0xf6, 0xfa}, {0x10, 0x20, 0x3a});
    }));
    publish({});
    EXPECT_TRUE(waitFor([&] {
        return !settings.settings().window.shellColors;
    }));
}

// The first program starts before the event loop runs, and can ask for the
// background at once. The settings then have the colors of the shell already.
TEST(ShellAppearance, TheFirstColorsAreThereBeforeTheEventLoopRuns)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString socket = directory.filePath(QStringLiteral("first.sock"));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", QFile::encodeName(socket));
    // A shell is another process: here it has a thread of its own.
    QThread thread;
    auto* desktop = new FakeDesktopAppearance;
    desktop->current = appearance("light", "f4f6fa", "10203a", "336699");
    auto* shell = new PhosphorIpc::IpcRouter;
    desktop->moveToThread(&thread);
    shell->moveToThread(&thread);
    QObject::connect(&thread, &QThread::finished, desktop, &QObject::deleteLater);
    QObject::connect(&thread, &QThread::finished, shell, &QObject::deleteLater);
    const auto end = qScopeGuard([&thread] {
        thread.quit();
        thread.wait();
    });
    thread.start();
    bool serves = false;
    QMetaObject::invokeMethod(
        shell,
        [&] {
            serves = shell->registerTarget(QStringLiteral("appearance"), desktop) && shell->start(socket);
        },
        Qt::BlockingQueuedConnection);
    ASSERT_TRUE(serves);

    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    const AfterglowVt::Rgb surface{0xf4, 0xf6, 0xfa};
    {
        const ShellAppearance follower(settings, std::chrono::seconds(10));
        EXPECT_TRUE(settings.settings().window.shellColors);
        EXPECT_EQ(settings.settings().terminal.defaultBackground, surface);
    }

    // The first window of a profile that follows the shell over a theme.
    ASSERT_TRUE(QDir(directory.path()).mkpath(QStringLiteral("profiles")));
    QFile profile(directory.filePath(QStringLiteral("profiles/shell.json")));
    ASSERT_TRUE(profile.open(QIODevice::WriteOnly));
    profile.write(R"({"Colors": {"theme": ""}})");
    profile.close();
    SettingsStore themed(directory.filePath(QStringLiteral("themed.json")));
    ASSERT_TRUE(themed.write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord")));
    const ShellAppearance follower(themed, std::chrono::seconds(10));
    std::shared_ptr<SettingsStore> window = themed.profileStore(QStringLiteral("shell"));
    EXPECT_EQ(window->settings().terminal.defaultBackground, surface);

    // It closes, and the shell changes. The next one starts with the new
    // colors, not with the last that a window of the profile had.
    window.reset();
    ASSERT_TRUE(waitFor([&themed] {
        return !themed.wantsShellColors();
    }));
    const auto wantedWithin = [&themed](int milliseconds) {
        return waitFor(
            [&themed] {
                return themed.wantsShellColors();
            },
            milliseconds);
    };
    EXPECT_FALSE(wantedWithin(2500)); // longer than the shared reader keeps an unused connection
    QMetaObject::invokeMethod(
        shell,
        [&] {
            desktop->current = appearance("dark", "12161c", "e2e8f4", "6699cc");
            shell->broadcastEvent(QStringLiteral("appearance"), QStringLiteral("changed"),
                                  QJsonArray{desktop->current});
        },
        Qt::BlockingQueuedConnection);
    EXPECT_FALSE(wantedWithin(1000)); // the change arrives
    EXPECT_EQ(themed.settingsOfProfile(QStringLiteral("shell")).terminal.defaultBackground,
              AfterglowVt::Rgb(0x12, 0x16, 0x1c));
}

// A shell that crashed leaves its socket file. Nothing listens there, so the
// start does not wait for an answer.
TEST(ShellAppearance, ASocketFileWithNoListenerCostsNoWait)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QByteArray path = QFile::encodeName(directory.filePath(QStringLiteral("stale.sock")));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", path);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    ASSERT_LT(std::size_t(path.size()), sizeof(address.sun_path));
    std::memcpy(address.sun_path, path.constData(), std::size_t(path.size()));
    const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    ASSERT_GE(listener, 0);
    const bool left = ::bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0
        && ::listen(listener, 1) == 0;
    ::close(listener);
    ASSERT_TRUE(left);
    ASSERT_TRUE(QFile::exists(QFile::decodeName(path)));

    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    ASSERT_TRUE(settings.wantsShellColors());
    QElapsedTimer elapsed;
    elapsed.start();
    const ShellAppearance follower(settings, std::chrono::seconds(30));
    EXPECT_LT(elapsed.elapsed(), 15000);
    EXPECT_FALSE(settings.settings().window.shellColors);
}

// With no shell, the default colors follow the light or dark preference of the
// desktop. The shell comes before the preference, and a theme of the user
// before both.
TEST(ShellAppearance, ThePreferenceOfTheDesktopGivesTheDefaultColorsWithNoShell)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    PreferenceTheme preference;
    const auto prefer = [&preference](Qt::ColorScheme scheme) {
        preference.scheme = scheme;
        QWindowSystemInterface::handleThemeChange<QWindowSystemInterface::SynchronousDelivery>();
    };
    QPlatformTheme* const own = std::exchange(QGuiApplicationPrivate::platform_theme, &preference);
    const auto restore = qScopeGuard([&prefer, own] {
        prefer(Qt::ColorScheme::Unknown);
        QGuiApplicationPrivate::platform_theme = own;
    });
    prefer(Qt::ColorScheme::Light);
    ASSERT_EQ(QGuiApplication::styleHints()->colorScheme(), Qt::ColorScheme::Light);
    SettingsStore store(directory.filePath(QStringLiteral("config.json")));
    SettingsStore themed(directory.filePath(QStringLiteral("themed.json")));
    ASSERT_TRUE(themed.write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord")));
    const Settings nord = themed.settings();
    const AfterglowVt::Rgb light{0xf6, 0xf5, 0xf2};
    EXPECT_EQ(store.settings().terminal.defaultBackground, light);
    const ShellColors shell{true, {0x07, 0x0f, 0x22}, {0xe6, 0xed, 0xff}, {0x3b, 0x82, 0xf6}, {0x22, 0xd3, 0xee}};
    store.setShellColors(shell);
    EXPECT_EQ(store.settings().terminal.defaultBackground, shell.background);
    store.setShellColors(std::nullopt);
    EXPECT_EQ(store.settings().terminal.defaultBackground, light);
    prefer(Qt::ColorScheme::Dark);
    EXPECT_TRUE(waitFor([&store] {
        return store.settings().terminal.defaultBackground == AfterglowVt::TerminalOptions{}.defaultBackground;
    }));
    EXPECT_TRUE(themed.settings() == nord);
}

// The last window of a profile closes: nothing asks for the shell any more.
TEST(ShellAppearance, AProfileThatClosesNoLongerAsksForTheShell)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    ASSERT_TRUE(QDir(directory.path()).mkpath(QStringLiteral("profiles")));
    QFile profile(directory.filePath(QStringLiteral("profiles/shell.json")));
    ASSERT_TRUE(profile.open(QIODevice::WriteOnly));
    profile.write(R"({"Colors": {"theme": ""}})");
    profile.close();
    SettingsStore base(directory.filePath(QStringLiteral("config.json")));
    ASSERT_TRUE(base.write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord")));
    EXPECT_FALSE(base.wantsShellColors());
    std::shared_ptr<SettingsStore> follows = base.profileStore(QStringLiteral("shell"));
    EXPECT_TRUE(base.wantsShellColors());
    follows.reset();
    EXPECT_TRUE(waitFor([&base] {
        return !base.wantsShellColors();
    }));
}

} // namespace
} // namespace Afterglow
