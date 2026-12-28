// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The colors and the font that a shell publishes on its socket reach the settings, with no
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
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QPalette>
#include <QJsonArray>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QThread>
#include <QWindow>
#include <gtest/gtest.h>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformtheme.h>
#include <qpa/qwindowsysteminterface.h>

#include <chrono>
#include <cstring>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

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
    const QFont* font(Font type) const override
    {
        return type == SystemFont ? &interface : nullptr;
    }
    Qt::ColorScheme scheme = Qt::ColorScheme::Unknown;
    QFont interface{QStringLiteral("Sans Serif")}; ///< the generic theme of Qt on Unix has it too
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

QJsonObject withFont(QJsonObject look, const QString& family)
{
    look[QStringLiteral("uiFont")] = family;
    return look;
}

// The bundled fonts, which are on each computer.
const QString mono = QStringLiteral("JetBrains Mono");
const QString manrope = QStringLiteral("Manrope");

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

TEST(ShellAppearance, GivesTheSettingsTheColorsAndTheFontOfTheShell)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString socket = directory.filePath(QStringLiteral("appearance.sock"));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", QFile::encodeName(socket));

    FakeDesktopAppearance desktop;
    desktop.current = withFont(appearance("light", "f4f6fa", "10203a", "336699"), mono);
    PhosphorIpc::IpcRouter shell;
    ASSERT_TRUE(shell.registerTarget(QStringLiteral("appearance"), &desktop));
    ASSERT_TRUE(shell.start(socket));
    const auto publish = [&](const QJsonObject& next) {
        desktop.current = next;
        shell.broadcastEvent(QStringLiteral("appearance"), QStringLiteral("changed"), QJsonArray{next});
    };

    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    // A theme of the user keeps the colors out, and the chrome has the font.
    ASSERT_TRUE(settings.write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord")));
    const AfterglowVt::Rgb nord = settings.settings().terminal.defaultBackground;
    ShellAppearance follower(settings);
    const auto font = [&settings] {
        return settings.settings().window.interfaceFont;
    };
    EXPECT_TRUE(waitFor([&] {
        return font() == mono;
    }));
    EXPECT_EQ(settings.settings().terminal.defaultBackground, nord);
    publish(withFont(desktop.current, manrope));
    EXPECT_TRUE(waitFor([&] {
        return font() == manrope;
    }));
    // An older shell publishes no font.
    publish(appearance("light", "f4f6fa", "10203a", "336699"));
    EXPECT_TRUE(waitFor([&] {
        return font() != manrope;
    }));
    publish(withFont(desktop.current, mono));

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

    // The shell ends: the built-in colors, and the font of the desktop.
    publish(withFont(desktop.current, mono));
    EXPECT_TRUE(waitFor([&] {
        return font() == mono;
    }));
    ASSERT_TRUE(settings.write(QStringLiteral("Colors"), QStringLiteral("theme"), QString()));
    EXPECT_TRUE(waitFor([&] {
        return shows({0xf4, 0xf6, 0xfa}, {0x10, 0x20, 0x3a});
    }));
    publish({});
    EXPECT_TRUE(waitFor([&] {
        return !settings.settings().window.shellColors;
    }));
    EXPECT_NE(font(), mono);
}

QJsonObject withStyle(QJsonObject look, int cornerRadius, const char* density, bool animations, int textScale = 100)
{
    look[QStringLiteral("cornerRadius")] = cornerRadius;
    look[QStringLiteral("density")] = QLatin1String(density);
    look[QStringLiteral("animations")] = animations;
    look[QStringLiteral("textScale")] = textScale;
    return look;
}

bool showsStyle(const SettingsStore& store, const ChromeStyle& style)
{
    return waitFor([&] {
        return store.settings().window.chromeStyle == style;
    });
}

// The radius, the density, the animations and the text size of the shell, also
// with a theme of the user, and each change of them.
TEST(ShellAppearance, GivesTheSettingsTheLookOfTheChrome)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString socket = directory.filePath(QStringLiteral("style.sock"));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", QFile::encodeName(socket));
    const Afterglow::Test::Saved gnome("XDG_CURRENT_DESKTOP", "GNOME");
    const QJsonObject plain = appearance("light", "f4f6fa", "10203a", "336699");
    const QString compact = QStringLiteral("compact");
    const QString comfortable = QStringLiteral("comfortable");
    ThreadShell shell;
    ASSERT_TRUE(shell.start(socket, withStyle(plain, 6, "compact", false, 110)));
    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    ASSERT_TRUE(settings.write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord")));
    // The first window has them at its start.
    const ShellAppearance follower(settings, std::chrono::seconds(10));
    EXPECT_EQ(settings.settings().window.chromeStyle, (ChromeStyle{6, compact, false, 110}));
    // One value at a time: each one tells its change.
    shell.publish(withStyle(plain, 0, "compact", false, 110));
    EXPECT_TRUE(showsStyle(settings, {0, compact, false, 110}));
    shell.publish(withStyle(plain, 0, "comfortable", false, 110));
    EXPECT_TRUE(showsStyle(settings, {0, comfortable, false, 110}));
    shell.publish(withStyle(plain, 0, "comfortable", true, 110));
    EXPECT_TRUE(showsStyle(settings, {0, comfortable, true, 110}));
    // The controls have room for the text sizes that the shell offers.
    for (const auto& [published, used] : std::vector<std::pair<int, int>>{{95, 95}, {50, 90}, {300, 115}, {100, 100}}) {
        shell.publish(withStyle(plain, 0, "comfortable", true, published));
        EXPECT_TRUE(showsStyle(settings, {0, comfortable, true, used})) << published;
    }
    // An older shell publishes none of them, and a shell that ends takes them back.
    shell.publish(plain);
    EXPECT_TRUE(showsStyle(settings, {}));
    shell.publish(withStyle(plain, 24, "compact", false));
    EXPECT_TRUE(showsStyle(settings, {24, compact, false, 100}));
    shell.publish({});
    EXPECT_TRUE(showsStyle(settings, {}));
}

// The first program starts before the event loop runs, and can ask for the
// background at once. The settings then have the colors and the font of the
// shell already.
TEST(ShellAppearance, TheFirstColorsAreThereBeforeTheEventLoopRuns)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString socket = directory.filePath(QStringLiteral("first.sock"));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", QFile::encodeName(socket));
    ThreadShell shell;
    ASSERT_TRUE(shell.start(socket, withFont(appearance("light", "f4f6fa", "10203a", "336699"), mono)));

    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    const AfterglowVt::Rgb surface{0xf4, 0xf6, 0xfa};
    {
        const ShellAppearance follower(settings, std::chrono::seconds(10));
        EXPECT_TRUE(settings.settings().window.shellColors);
        EXPECT_EQ(settings.settings().terminal.defaultBackground, surface);
        EXPECT_EQ(settings.settings().window.interfaceFont, mono);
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
    EXPECT_EQ(themed.settings().window.interfaceFont, mono); // also with a theme of the user
    EXPECT_EQ(themed.profileStore(QStringLiteral("shell"))->settings().terminal.defaultBackground, surface);

    // No window of the profile is open, and the shell changes. The next one
    // starts with the new colors.
    shell.publish(appearance("dark", "12161c", "e2e8f4", "6699cc"));
    EXPECT_TRUE(waitFor([&themed] {
        return themed.settingsOfProfile(QStringLiteral("shell")).terminal.defaultBackground
            == AfterglowVt::Rgb(0x12, 0x16, 0x1c);
    }));
}

// A shell can listen and publish nothing. Its answer ends the wait.
TEST(ShellAppearance, AShellThatPublishesNothingCostsNoWait)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QString socket = directory.filePath(QStringLiteral("nothing.sock"));
    const Afterglow::Test::Saved saved("PHOSPHOR_APPEARANCE_SOCKET", QFile::encodeName(socket));
    ThreadShell shell;
    ASSERT_TRUE(shell.start(socket, {}));
    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    QElapsedTimer elapsed;
    elapsed.start();
    const ShellAppearance follower(settings, std::chrono::seconds(30));
    EXPECT_LT(elapsed.elapsed(), 15000);
    EXPECT_FALSE(settings.settings().window.shellColors);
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
    ASSERT_TRUE(shell.start(socket, withFont(appearance("light", "f4f6fa", "10203a", "336699"), mono)));
    SettingsStore settings(directory.filePath(QStringLiteral("config.json")));
    const auto noConnection = [&shell] {
        return waitFor([&shell] {
            return shell.connections() == 0;
        });
    };
    {
        const ShellAppearance follower(settings, std::chrono::seconds(10));
        EXPECT_EQ(settings.settings().terminal.defaultBackground, AfterglowVt::Rgb(0xf4, 0xf6, 0xfa));
        EXPECT_EQ(settings.settings().window.interfaceFont, mono);
    }
    ASSERT_TRUE(noConnection());
    shell.publish(withFont(appearance("dark", "12161c", "e2e8f4", "6699cc"), manrope));
    {
        const ShellAppearance follower(settings, std::chrono::seconds(10));
        EXPECT_EQ(settings.settings().terminal.defaultBackground, AfterglowVt::Rgb(0x12, 0x16, 0x1c));
        EXPECT_EQ(settings.settings().window.interfaceFont, manrope);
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
        ASSERT_TRUE(shell.start(socket, withFont(appearance("light", "f4f6fa", "10203a", "336699"), mono)));
        {
            const ShellAppearance follower(settings, std::chrono::seconds(10));
            EXPECT_EQ(settings.settings().terminal.defaultBackground, AfterglowVt::Rgb(0xf4, 0xf6, 0xfa));
            EXPECT_EQ(settings.settings().window.interfaceFont, mono);
        }
        ASSERT_TRUE(waitFor([&shell] {
            return shell.connections() == 0;
        }));
    }
    settings.setShell(std::nullopt);
    QLocalServer::removeServer(socket);
    QLocalServer hangs;
    ASSERT_TRUE(hangs.listen(socket));
    const ShellAppearance follower(settings, std::chrono::milliseconds(200));
    EXPECT_EQ(settings.settings().terminal.defaultBackground, AfterglowVt::Rgb(0xf4, 0xf6, 0xfa));
    EXPECT_EQ(settings.settings().window.interfaceFont, mono);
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
    store.setShell(shell);
    EXPECT_EQ(store.settings().terminal.defaultBackground, shell.background);
    store.setShell(std::nullopt);
    EXPECT_EQ(store.settings().terminal.defaultBackground, light);
    prefer(Qt::ColorScheme::Dark);
    EXPECT_TRUE(waitFor([&store] {
        return store.settings().terminal.defaultBackground == AfterglowVt::TerminalOptions{}.defaultBackground;
    }));
    EXPECT_TRUE(themed.settings() == nord);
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
    store.setShell(shell);
    EXPECT_EQ(store.settings().terminal.defaultBackground, shell.background);
    EXPECT_FALSE(store.settings().window.plasmaColors);
    store.setShell(std::nullopt);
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

/// Puts a platform theme in place for a test.
class PlatformTheme
{
public:
    PlatformTheme()
        : m_own(std::exchange(QGuiApplicationPrivate::platform_theme, &theme))
    {
    }
    ~PlatformTheme()
    {
        QGuiApplicationPrivate::platform_theme = m_own;
    }
    Q_DISABLE_COPY_MOVE(PlatformTheme)
    /// The user selects another font on the desktop.
    void select(const QString& family)
    {
        theme.interface = QFont(family);
        QWindowSystemInterface::handleThemeChange<QWindowSystemInterface::SynchronousDelivery>();
    }
    PreferenceTheme theme;

private:
    QWindow m_window; ///< Qt tells the change to the windows
    QPlatformTheme* const m_own;
};

QByteArray plasmaFont(const char* family)
{
    return QByteArray("[General]\nfont=") + family + ",10,-1,5,400,0,0,0,0,0,0,0,0,0,0,1\n";
}

const QString Mono = QStringLiteral("JetBrains Mono");
const QString Manrope = QStringLiteral("Manrope");

bool showsFont(const SettingsStore& store, const QString& family)
{
    return waitFor([&] {
        return store.settings().window.interfaceFont == family;
    });
}

// The shell, then KDE Plasma, then the platform theme, then the font that
// Phosphor.Design brings (empty). Each step also while Afterglow runs.
TEST(InterfaceFont, ComesFromTheShellThenFromTheDesktop)
{
    const int sans =
        QFontDatabase::addApplicationFont(QStringLiteral(AFTERGLOW_TEST_FONTS "/PhosphorTestSans-Medium.ttf"));
    ASSERT_GE(sans, 0);
    const auto remove = qScopeGuard([sans] {
        QFontDatabase::removeApplicationFont(sans);
    });
    const QString testSans = QStringLiteral("Phosphor Test Sans");
    PlasmaSession session;
    PlatformTheme platform;
    SettingsStore store(session.path("config.json"));
    EXPECT_EQ(store.settings().window.interfaceFont, QString());
    platform.select(Manrope);
    EXPECT_TRUE(showsFont(store, Manrope));
    ASSERT_TRUE(session.write("config/kdeglobals", plasmaFont("JetBrains Mono")));
    EXPECT_TRUE(showsFont(store, Mono));
    store.setShell(std::nullopt, testSans);
    EXPECT_EQ(store.settings().window.interfaceFont, testSans);
    // The font of the terminal is another one.
    EXPECT_NE(store.settings().font.regular.family, testSans.toStdString());

    // A new start has them from the first read.
    EXPECT_EQ(SettingsStore(session.path("config.json")).settings().window.interfaceFont, Mono);
    {
        const Afterglow::Test::Saved gnome("XDG_CURRENT_DESKTOP", "GNOME");
        EXPECT_EQ(SettingsStore(session.path("config.json")).settings().window.interfaceFont, Manrope);
    }

    // The shell ends, KDE forgets its font, and then the platform theme.
    store.setShell(std::nullopt);
    EXPECT_EQ(store.settings().window.interfaceFont, Mono);
    ASSERT_TRUE(session.write("config/kdeglobals", "[General]\nColorScheme=Harbor\n"));
    EXPECT_TRUE(showsFont(store, Manrope));
    platform.select(QStringLiteral("Sans Serif")); // a generic name selects no font
    EXPECT_TRUE(showsFont(store, QString()));
}

QByteArray plasmaAnimations(const char* factor)
{
    return QByteArray("[KDE]\nAnimationDurationFactor=") + factor + "\n";
}

// Without a shell, the animations of the chrome follow the animation speed of
// KDE Plasma. It has no radius and no density.
TEST(ChromeStyle, TheAnimationsFollowKdeWithoutAShell)
{
    PlasmaSession session;
    ASSERT_TRUE(session.write("config/kdeglobals", plasmaAnimations("0")));
    ASSERT_TRUE(session.write("config.json", R"({"Colors": {"theme": "nord"}})"));
    ASSERT_TRUE(session.write("profiles/own.json", R"({"Colors": {"theme": "dracula"}})"));
    SettingsStore store(session.path("config.json"));
    const std::shared_ptr<SettingsStore> profile = store.profileStore(QStringLiteral("own"));
    ASSERT_NE(profile, nullptr);
    const ChromeStyle still{-1, QString(), false};
    EXPECT_EQ(store.settings().window.chromeStyle, still);
    EXPECT_EQ(profile->settings().window.chromeStyle, still);
    for (const char* moves : {"0.5", "1", "text", ""}) {
        ASSERT_TRUE(session.write("config/kdeglobals", plasmaAnimations(moves)));
        EXPECT_TRUE(showsStyle(store, {})) << moves;
        EXPECT_EQ(profile->settings().window.chromeStyle, ChromeStyle{}) << moves;
        ASSERT_TRUE(session.write("config/kdeglobals", plasmaAnimations("0")));
        EXPECT_TRUE(showsStyle(store, still)) << moves;
    }

    // The shell wins, and KDE counts again after it. The shell gives the font
    // here too, so only the animations follow kdeglobals.
    const ChromeStyle shell{8, QStringLiteral("compact"), true};
    store.setShell(std::nullopt, Manrope, shell);
    EXPECT_EQ(store.settings().window.chromeStyle, shell);
    EXPECT_EQ(profile->settings().window.chromeStyle, shell);
    store.setShell(std::nullopt, Manrope);
    EXPECT_EQ(store.settings().window.chromeStyle, still);
    ASSERT_TRUE(session.write("config/kdeglobals", plasmaAnimations("1")));
    EXPECT_TRUE(showsStyle(store, {}));

    // Another desktop does not read the file of KDE.
    ASSERT_TRUE(session.write("config/kdeglobals", plasmaAnimations("0")));
    const Afterglow::Test::Saved gnome("XDG_CURRENT_DESKTOP", "GNOME");
    EXPECT_EQ(SettingsStore(session.path("config.json")).settings().window.chromeStyle, ChromeStyle{});
}

// Without a shell, the text size of the chrome follows the size of the general
// font of KDE Plasma. Its default of 10 points is the size of the design.
TEST(ChromeStyle, TheTextSizeFollowsKdeWithoutAShell)
{
    PlasmaSession session;
    const auto font = [&session](const char* size) {
        return session.write("config/kdeglobals", QByteArray("[General]\nfont=Manrope,") + size + ",-1,5,400,0\n");
    };
    ASSERT_TRUE(font("11"));
    ASSERT_TRUE(session.write("profiles/own.json", R"({"Colors": {"theme": "dracula"}})"));
    SettingsStore store(session.path("config.json"));
    const std::shared_ptr<SettingsStore> profile = store.profileStore(QStringLiteral("own"));
    ASSERT_NE(profile, nullptr);
    const auto sized = [](int textScale) {
        return ChromeStyle{-1, QString(), true, textScale};
    };
    EXPECT_EQ(store.settings().window.chromeStyle, sized(110));
    EXPECT_EQ(profile->settings().window.chromeStyle, sized(110));
    // A size in pixels (-1 points) and a text that is no size count as none.
    for (const auto& [size, textScale] : std::vector<std::pair<const char*, int>>{{"10", 100},
                                                                                  {"9.5", 95},
                                                                                  {"-1", 0},
                                                                                  {"6", 90},
                                                                                  {"nan", 0},
                                                                                  {"24", 115},
                                                                                  {"text", 0},
                                                                                  {"10.4", 104},
                                                                                  {"", 0}}) {
        ASSERT_TRUE(font(size));
        EXPECT_TRUE(showsStyle(store, sized(textScale))) << size;
        EXPECT_EQ(profile->settings().window.chromeStyle, sized(textScale)) << size;
    }

    // The shell wins, also one that gives no text size, and KDE counts again after it.
    ASSERT_TRUE(font("9"));
    EXPECT_TRUE(showsStyle(store, sized(90)));
    for (const int textScale : {105, 0}) {
        store.setShell(std::nullopt, Manrope, sized(textScale));
        EXPECT_EQ(store.settings().window.chromeStyle, sized(textScale));
        EXPECT_EQ(profile->settings().window.chromeStyle, sized(textScale));
    }
    store.setShell(std::nullopt);
    EXPECT_EQ(store.settings().window.chromeStyle, sized(90));

    // Another desktop does not read the file of KDE.
    const Afterglow::Test::Saved gnome("XDG_CURRENT_DESKTOP", "GNOME");
    EXPECT_EQ(SettingsStore(session.path("config.json")).settings().window.chromeStyle, ChromeStyle{});
}

// An administrator can lock a value in the file of the system. KDE ignores the
// file of the user for it, and so do the animations, the font and the colors.
TEST(PlasmaColors, AValueThatTheSystemLockedWinsOverTheUser)
{
    const QByteArray user = "[KDE]\nAnimationDurationFactor=1\n[General]\nfont=JetBrains Mono,10\n" + BreezeLight;
    struct Case
    {
        const char* name;
        QByteArray system;
        bool animations, font, colors; ///< locked
    };
    const auto system = [](const QByteArray& kde, const QByteArray& general, const QByteArray& view) -> QByteArray {
        QByteArray colors = BreezeDark;
        return "[KDE]" + kde + "=0\n[General]" + general + "=Manrope,10\n" + colors.replace("[Colors:View]", view);
    };
    const QByteArray speed = "\nAnimationDurationFactor", font = "\nfont", view = "[Colors:View]";
    const std::vector<Case> cases{
        {"nothing", system(speed, font, view), false, false, false},
        {"the keys", system(speed + "[$i]", font + "[$ei]", view), true, true, false},
        {"the groups", system("[$i]" + speed, "[$i]" + font, view + "[$i]"), true, true, true},
        {"another option of a key", system(speed + "[$e]", font + "[$e]", view), false, false, false},
        {"a group in the group", system("[$ei]" + speed, "[$e]" + font, view + "[Inactive][$i]"), false, false, false},
        {"the file", "[$i]\n" + system(speed, font, view), true, true, true},
        {"a group that sets a key two times", system("[$i]" + speed, font, view) + "[KDE]\nAnimationDurationFactor=1\n",
         true, false, false},
    };
    for (const Case& locks : cases) {
        SCOPED_TRACE(locks.name);
        PlasmaSession session;
        ASSERT_TRUE(session.write("defaults/kdeglobals", locks.system));
        ASSERT_TRUE(session.write("config/kdeglobals", user));
        const QStringList sources = Themes::plasmaSources();
        EXPECT_EQ(Themes::plasmaAnimations(sources), !locks.animations);
        EXPECT_EQ(Themes::plasmaFont(sources),
                  locks.font ? QStringLiteral("Manrope") : QStringLiteral("JetBrains Mono"));
        EXPECT_EQ(Themes::plasmaColors(sources).background, locks.colors ? BreezeDarkGround : BreezeLightGround);
    }

    // A deleted key has its default, with a lock and also without one.
    {
        PlasmaSession session;
        ASSERT_TRUE(
            session.write("defaults/kdeglobals", "[KDE]\nAnimationDurationFactor[$di]\n[General]\nfont=Manrope\n"));
        ASSERT_TRUE(session.write("config/kdeglobals", "[KDE]\nAnimationDurationFactor=0\n[General]\nfont[$d]\n"));
        const QStringList sources = Themes::plasmaSources();
        EXPECT_TRUE(Themes::plasmaAnimations(sources));
        EXPECT_EQ(Themes::plasmaFont(sources), QString());
    }

    PlasmaSession session;
    ASSERT_TRUE(session.write("data/color-schemes/Dark.colors", BreezeDark));
    ASSERT_TRUE(session.write("data/color-schemes/Light.colors", BreezeLight));
    ASSERT_TRUE(session.write("defaults/kdeglobals", "[General]\nColorScheme[$i]=Dark\n"));
    ASSERT_TRUE(session.write("config/kdeglobals", "[General]\nColorScheme=Light\n"));
    EXPECT_EQ(Themes::plasmaColors(Themes::plasmaSources()).background, BreezeDarkGround);
}

// The colors have a condition of their own: a theme of the user keeps the
// colors of the desktop out, and the font still follows KDE. The windows of a
// profile have it too.
TEST(InterfaceFont, FollowsKdeWithAThemeOfTheUser)
{
    PlasmaSession session;
    ASSERT_TRUE(session.write("config/kdeglobals", BreezeLight + plasmaFont("JetBrains Mono")));
    ASSERT_TRUE(
        session.write("config.json", R"({"Colors": {"theme": "nord"}, "Font": {"family": "mono", "size": 11}})"));
    ASSERT_TRUE(session.write("profiles/own.json", R"({"Colors": {"theme": "dracula"}})"));
    SettingsStore store(session.path("config.json"));
    const std::shared_ptr<SettingsStore> profile = store.profileStore(QStringLiteral("own"));
    ASSERT_NE(profile, nullptr);
    EXPECT_FALSE(store.settings().window.plasmaColors);
    EXPECT_EQ(store.settings().window.interfaceFont, Mono);
    EXPECT_EQ(profile->settings().window.interfaceFont, Mono);
    const AfterglowVt::TerminalOptions nord = store.settings().terminal;
    ASSERT_TRUE(session.write("config/kdeglobals", BreezeLight + plasmaFont("Manrope")));
    EXPECT_TRUE(showsFont(store, Manrope));
    EXPECT_EQ(profile->settings().window.interfaceFont, Manrope);
    EXPECT_EQ(store.settings().terminal, nord);

    // While the shell gives the font, a change of KDE waits for its end.
    store.setShell(std::nullopt, Manrope);
    ASSERT_TRUE(session.write("config/kdeglobals", BreezeLight + plasmaFont("JetBrains Mono")));
    EXPECT_FALSE(waitFor(
        [&store] {
            return store.settings().window.interfaceFont != Manrope;
        },
        300));
    store.setShell(std::nullopt);
    EXPECT_EQ(store.settings().window.interfaceFont, Mono);
}

// The font of another desktop has a condition of its own too: a config with a
// terminal font and a size follows no other font of the desktop.
TEST(InterfaceFont, FollowsAnotherDesktopWithATerminalFontOfTheUser)
{
    PlasmaSession session;
    const Afterglow::Test::Saved gnome("XDG_CURRENT_DESKTOP", "GNOME");
    PlatformTheme platform;
    platform.select(Manrope);
    ASSERT_TRUE(session.write("config.json", R"({"Font": {"family": "mono", "size": 11}})"));
    SettingsStore store(session.path("config.json"));
    EXPECT_EQ(store.settings().window.interfaceFont, Manrope);
    platform.select(Mono);
    EXPECT_TRUE(showsFont(store, Mono));
}

// A family that is not installed, or that has no letters, gives way to the
// next step, and it counts when the program adds it later.
TEST(InterfaceFont, SkipsAFamilyThatCannotDrawTheInterface)
{
    const int icons =
        QFontDatabase::addApplicationFont(QStringLiteral(AFTERGLOW_TEST_FONTS "/PhosphorTestIcons-Regular.ttf"));
    ASSERT_GE(icons, 0);
    const auto remove = qScopeGuard([icons] {
        QFontDatabase::removeApplicationFont(icons);
    });
    PlasmaSession session;
    PlatformTheme platform;
    platform.select(Manrope);
    ASSERT_TRUE(session.write("config/kdeglobals", plasmaFont("JetBrains Mono")));
    SettingsStore store(session.path("config.json"));
    for (const char* family : {"Afterglow No Such Font", "Phosphor Test Icons", "Sans"}) {
        store.setShell(std::nullopt, QLatin1String(family));
        EXPECT_EQ(store.settings().window.interfaceFont, Mono) << family;
        ASSERT_TRUE(session.write("config/kdeglobals", plasmaFont(family)));
        EXPECT_TRUE(showsFont(store, Manrope)) << family;
        ASSERT_TRUE(session.write("config/kdeglobals", plasmaFont("JetBrains Mono")));
        EXPECT_TRUE(showsFont(store, Mono)) << family;
    }

    const QString testSans = QStringLiteral("Phosphor Test Sans");
    store.setShell(std::nullopt, testSans);
    ASSERT_EQ(store.settings().window.interfaceFont, Mono);
    const int sans =
        QFontDatabase::addApplicationFont(QStringLiteral(AFTERGLOW_TEST_FONTS "/PhosphorTestSans-Medium.ttf"));
    ASSERT_GE(sans, 0);
    EXPECT_TRUE(showsFont(store, testSans));
    QFontDatabase::removeApplicationFont(sans);
    EXPECT_TRUE(showsFont(store, Mono));
}

} // namespace
} // namespace Afterglow
