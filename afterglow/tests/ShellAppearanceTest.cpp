// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The colors that a shell publishes on its socket reach the settings, with no
// GPU and no display. ChromeSceneTest.cpp has the main() of these tests.

#include "FakeDesktopAppearance.h"
#include "SavedEnvironment.h"

#include "config/Settings.h"
#include "config/ThemeRoles.h"
#include "desktop/ShellAppearance.h"

#include <PhosphorIpc/IpcRouter.h>

#include <QLocalServer>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QPalette>
#include <QJsonArray>
#include <QSaveFile>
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

/// A shell is another process: here it has a thread of its own.
class ThreadShell
{
public:
    bool start(const QString& socket, const QJsonObject& first)
    {
        m_desktop->current = first;
        m_desktop->moveToThread(&m_thread);
        m_router->moveToThread(&m_thread);
        QObject::connect(&m_thread, &QThread::finished, m_desktop, &QObject::deleteLater);
        QObject::connect(&m_thread, &QThread::finished, m_router, &QObject::deleteLater);
        m_thread.start();
        return call([this, socket] {
            return m_router->registerTarget(QStringLiteral("appearance"), m_desktop) && m_router->start(socket);
        });
    }
    void publish(const QJsonObject& next)
    {
        call([this, next] {
            m_desktop->current = next;
            m_router->broadcastEvent(QStringLiteral("appearance"), QStringLiteral("changed"), QJsonArray{next});
            return true;
        });
    }
    int connections()
    {
        return call([this] {
            return m_router->connectionCount();
        });
    }
    ThreadShell() = default;
    Q_DISABLE_COPY_MOVE(ThreadShell)
    ~ThreadShell()
    {
        m_thread.quit();
        m_thread.wait();
    }

private:
    template<typename F>
    auto call(F f) -> decltype(f())
    {
        decltype(f()) result{};
        QMetaObject::invokeMethod(
            m_router,
            [&] {
                result = f();
            },
            Qt::BlockingQueuedConnection);
        return result;
    }
    QThread m_thread;
    // Deleted at the end of the thread.
    FakeDesktopAppearance* const m_desktop = new FakeDesktopAppearance;
    PhosphorIpc::IpcRouter* const m_router = new PhosphorIpc::IpcRouter;
};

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
    ThreadShell shell;
    ASSERT_TRUE(shell.start(socket, appearance("light", "f4f6fa", "10203a", "336699")));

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
    shell.publish(appearance("dark", "12161c", "e2e8f4", "6699cc"));
    EXPECT_FALSE(wantedWithin(1000)); // the change arrives
    EXPECT_EQ(themed.settingsOfProfile(QStringLiteral("shell")).terminal.defaultBackground,
              AfterglowVt::Rgb(0x12, 0x16, 0x1c));
}

// A window whose chrome followed the shell closed, and then the shell changed.
// The process still has the colors of then, and the next window that takes the
// colors starts with those of now. A shell that publishes nothing says so at
// once.
TEST(ShellAppearance, TheFirstColorsAreNotTheLastOnesOfAnEarlierConnection)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString socket = directory.filePath(QStringLiteral("again.sock"));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", QFile::encodeName(socket));
    ThreadShell shell;
    ASSERT_TRUE(shell.start(socket, appearance("light", "f4f6fa", "10203a", "336699")));
    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    const auto noConnection = [&shell] {
        return waitFor([&shell] {
            return shell.connections() == 0;
        });
    };
    {
        const ShellAppearance follower(settings, std::chrono::seconds(10));
        EXPECT_EQ(settings.settings().terminal.defaultBackground, AfterglowVt::Rgb(0xf4, 0xf6, 0xfa));
    }
    ASSERT_TRUE(noConnection());
    shell.publish(appearance("dark", "12161c", "e2e8f4", "6699cc"));
    {
        const ShellAppearance follower(settings, std::chrono::seconds(10));
        EXPECT_EQ(settings.settings().terminal.defaultBackground, AfterglowVt::Rgb(0x12, 0x16, 0x1c));
    }
    ASSERT_TRUE(noConnection());
    shell.publish({});
    QElapsedTimer elapsed;
    elapsed.start();
    const ShellAppearance follower(settings, std::chrono::seconds(30));
    EXPECT_LT(elapsed.elapsed(), 15000);
    EXPECT_FALSE(settings.settings().window.shellColors);
}

// A shell that hangs takes the connection and does not answer. The window then
// starts in the last colors that the process has, not in the default ones.
TEST(ShellAppearance, TheLastColorsStayWhenTheShellDoesNotAnswer)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString socket = directory.filePath(QStringLiteral("hangs.sock"));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", QFile::encodeName(socket));
    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    {
        ThreadShell shell;
        ASSERT_TRUE(shell.start(socket, appearance("light", "f4f6fa", "10203a", "336699")));
        {
            const ShellAppearance follower(settings, std::chrono::seconds(10));
            EXPECT_EQ(settings.settings().terminal.defaultBackground, AfterglowVt::Rgb(0xf4, 0xf6, 0xfa));
        }
        ASSERT_TRUE(waitFor([&shell] {
            return shell.connections() == 0;
        }));
    }
    settings.setShellColors(std::nullopt);
    QLocalServer::removeServer(socket);
    QLocalServer hangs;
    ASSERT_TRUE(hangs.listen(socket));
    const ShellAppearance follower(settings, std::chrono::milliseconds(200));
    EXPECT_EQ(settings.settings().terminal.defaultBackground, AfterglowVt::Rgb(0xf4, 0xf6, 0xfa));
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

/// A Plasma session of a test, with configuration and data of its own.
class PlasmaSession
{
public:
    PlasmaSession()
        : m_desktop("XDG_CURRENT_DESKTOP", "KDE")
        , m_config("XDG_CONFIG_HOME", QFile::encodeName(m_directory.filePath(QStringLiteral("config"))))
        , m_dirs("XDG_CONFIG_DIRS", QFile::encodeName(m_directory.filePath(QStringLiteral("defaults"))))
        , m_data("XDG_DATA_HOME", QFile::encodeName(m_directory.filePath(QStringLiteral("data"))))
    {
    }
    /// Writes a file at once, as KDE does.
    [[nodiscard]] bool write(const char* name, const QByteArray& content)
    {
        const QString path = this->path(name);
        QSaveFile file(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly)
            && file.write(content) == content.size() && file.commit();
    }
    QString path(const char* name) const
    {
        return m_directory.filePath(QLatin1String(name));
    }

private:
    QTemporaryDir m_directory;
    const Afterglow::Test::Saved m_desktop, m_config, m_dirs, m_data;
};

/// A color scheme of KDE with the groups that the terminal reads.
QByteArray scheme(const char* background, const char* text, const char* accent)
{
    return QByteArray("[Colors:View]\nBackgroundNormal=") + background + "\nForegroundNormal=" + text
        + "\nDecorationFocus=" + accent + "\n\n[Colors:Selection]\nBackgroundNormal=" + accent
        + "\nForegroundNormal=252,252,252\n";
}

const QByteArray BreezeDark = scheme("20,22,24", "252,252,252", "61,174,233");
const QByteArray BreezeLight = scheme("255,255,255", "35,38,41", "61,174,233");
constexpr AfterglowVt::Rgb BreezeDarkGround{20, 22, 24};
constexpr AfterglowVt::Rgb BreezeLightGround{255, 255, 255};

// On Plasma with no shell, the default colors are those of the color scheme,
// from the first read on, and they change with it. The chrome follows the
// platform palette then.
TEST(PlasmaColors, AreTheDefaultOnPlasmaAndFollowTheScheme)
{
    PlasmaSession session;
    ASSERT_TRUE(session.write("config/kdeglobals", BreezeDark));
    SettingsStore store(session.path("config.json"));
    const AfterglowVt::Rgb accent{61, 174, 233};
    EXPECT_EQ(store.settings().terminal.defaultBackground, BreezeDarkGround);
    EXPECT_EQ(store.settings().terminal.defaultForeground, AfterglowVt::Rgb(252, 252, 252));
    EXPECT_EQ(store.settings().terminal.cursorColor, accent);
    EXPECT_EQ(store.settings().terminal.selectionBackground, accent);
    EXPECT_EQ(store.settings().accent, accent);
    EXPECT_TRUE(store.settings().window.plasmaColors);
    EXPECT_FALSE(store.settings().window.shellColors);
    EXPECT_FALSE(store.settings().window.plasmaPalette); // the platform of the tests has a palette of its own
    EXPECT_EQ(store.settings().window.focusFrameColor, std::nullopt); // the accent of the chrome
    EXPECT_EQ(store.themeName(), QString());
    ASSERT_TRUE(session.write("config/kdeglobals", BreezeLight));
    EXPECT_TRUE(waitFor([&store] {
        return store.settings().terminal.defaultBackground == BreezeLightGround;
    }));
    EXPECT_EQ(store.settings().terminal.defaultForeground, AfterglowVt::Rgb(35, 38, 41));

    // The shell comes first, and the scheme is there again when it goes.
    const ShellColors shell{true, {0x07, 0x0f, 0x22}, {0xe6, 0xed, 0xff}, {0x3b, 0x82, 0xf6}, {0x22, 0xd3, 0xee}};
    store.setShellColors(shell);
    EXPECT_EQ(store.settings().terminal.defaultBackground, shell.background);
    EXPECT_FALSE(store.settings().window.plasmaColors);
    store.setShellColors(std::nullopt);
    EXPECT_EQ(store.settings().terminal.defaultBackground, BreezeLightGround);
    EXPECT_TRUE(store.settings().window.plasmaColors);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

// The chrome follows the platform palette only while it has the background of
// the color scheme.
TEST(PlasmaColors, TellWhetherThePlatformPaletteHasTheScheme)
{
    PlasmaSession session;
    ASSERT_TRUE(session.write("config/kdeglobals", BreezeDark));
    SettingsStore store(session.path("config.json"));
    EXPECT_FALSE(store.settings().window.plasmaPalette);
    const QPalette saved = QGuiApplication::palette();
    const auto restore = qScopeGuard([&saved] {
        QGuiApplication::setPalette(saved);
    });
    QPalette breeze = saved;
    breeze.setColor(QPalette::Base, QColor(20, 22, 24));
    QGuiApplication::setPalette(breeze);
    EXPECT_TRUE(waitFor([&store] {
        return store.settings().window.plasmaPalette;
    }));
    breeze.setColor(QPalette::Base, QColor(255, 255, 255));
    QGuiApplication::setPalette(breeze);
    EXPECT_TRUE(waitFor([&store] {
        return !store.settings().window.plasmaPalette;
    }));
    EXPECT_TRUE(store.settings().window.plasmaColors);
}

// The palette can be read on Breeze, and on a ground that is neither black nor
// white.
TEST(PlasmaColors, HaveAReadablePaletteOnEachGround)
{
    struct Ground
    {
        const char* name;
        QByteArray scheme;
        bool dark;
    };
    const Ground grounds[] = {
        {"Breeze Dark", BreezeDark, true},
        {"Breeze Light", BreezeLight, false},
        {"olive", scheme("74,80,38", "240,240,220", "200,220,80"), true},
        {"a dark gray, near the limit", scheme("112,112,112", "255,255,255", "255,200,0"), true},
        {"a light gray, near the limit", scheme("122,122,122", "0,0,0", "0,0,120"), false},
        {"salmon", scheme("240,160,140", "40,10,0", "120,30,10"), false},
    };
    for (const auto& [name, colors, dark] : grounds) {
        PlasmaSession session;
        ASSERT_TRUE(session.write("config/kdeglobals", colors));
        SettingsStore store(session.path("config.json"));
        ASSERT_TRUE(store.settings().window.plasmaColors) << name;
        const AfterglowVt::TerminalOptions& t = store.settings().terminal;
        // Black on a dark ground is a ground itself, and the hints are gray.
        for (std::size_t i = dark ? 1 : 0; i < 16; ++i) {
            const double least = i == (dark ? 8u : 15u) ? ThemeRoles::HintContrast : ThemeRoles::TextContrast;
            const double contrast =
                ThemeRoles::contrast(ThemeRoles::fromRgb(t.basePalette[i]), ThemeRoles::fromRgb(t.defaultBackground));
            EXPECT_GE(contrast, least) << name << " " << i;
        }
    }
}

// The defaults of a Plasma theme name the scheme and hold no colors. The file
// of the scheme has them.
TEST(PlasmaColors, ComeFromTheFileOfTheSchemeThatTheDefaultsName)
{
    PlasmaSession session;
    ASSERT_TRUE(session.write("defaults/kdeglobals", "[General]\nColorScheme=Harbor\n"));
    SettingsStore unknown(session.path("unknown.json"));
    EXPECT_FALSE(unknown.settings().window.plasmaColors); // no such file
    ASSERT_TRUE(session.write("data/color-schemes/Harbor.colors", BreezeLight));
    SettingsStore store(session.path("config.json"));
    EXPECT_TRUE(store.settings().window.plasmaColors);
    EXPECT_EQ(store.settings().terminal.defaultBackground, BreezeLightGround);
    // A color in kdeglobals wins over the file.
    ASSERT_TRUE(session.write("config/kdeglobals", "[Colors:View]\nBackgroundNormal=250,240,230\n"));
    EXPECT_TRUE(waitFor([&store] {
        return store.settings().terminal.defaultBackground == AfterglowVt::Rgb(250, 240, 230);
    }));
    EXPECT_EQ(store.settings().terminal.defaultForeground, AfterglowVt::Rgb(35, 38, 41));
}

// A theme or a ground of the user, the dark and light schemes, another desktop
// and a scheme with no colors keep the colors of Plasma out. The system scheme
// and the other colors of the user do not.
TEST(PlasmaColors, YieldToAChoiceOfTheUserAndToAnotherDesktop)
{
    PlasmaSession session;
    ASSERT_TRUE(session.write("config/kdeglobals", BreezeLight));
    const auto takes = [&session](const char* config) {
        EXPECT_TRUE(session.write("config.json", config));
        const SettingsStore store(session.path("config.json"));
        EXPECT_EQ(store.settings().window.plasmaColors,
                  store.settings().terminal.defaultBackground == BreezeLightGround)
            << config;
        return store.settings().window.plasmaColors;
    };
    for (const char* config : {"{}", R"({"Window": {"colorScheme": "system"}})",
                               R"({"Window": {"colorScheme": "auto"}})", R"({"Colors": {"cursor": "#ff0000"}})"})
        EXPECT_TRUE(takes(config)) << config;
    for (const char* config : {R"({"Colors": {"theme": "nord"}})", R"({"Colors": {"background": "#101010"}})",
                               R"({"Window": {"colorScheme": "dark"}})", R"({"Window": {"colorScheme": "light"}})"})
        EXPECT_FALSE(takes(config)) << config;
    {
        const Afterglow::Test::Saved mixed("XDG_CURRENT_DESKTOP", "Other:kde");
        EXPECT_TRUE(takes("{}"));
    }
    {
        const Afterglow::Test::Saved gnome("XDG_CURRENT_DESKTOP", "GNOME");
        EXPECT_FALSE(takes("{}"));
    }
    ASSERT_TRUE(session.write("config/kdeglobals", "[KDE]\nSingleClick=false\n"));
    EXPECT_FALSE(takes("{}"));
    // The scheme can come later.
    SettingsStore store(session.path("config.json"));
    ASSERT_TRUE(session.write("config/kdeglobals", BreezeDark));
    EXPECT_TRUE(waitFor([&store] {
        return store.settings().terminal.defaultBackground == BreezeDarkGround;
    }));
}

} // namespace
} // namespace Afterglow
