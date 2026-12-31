// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SavedEnvironment.h"

#include "config/ProfileFiles.h"
#include "config/SettingRules.h"
#include "config/Settings.h"
#include "config/Theme.h"
#include "config/ThemeRoles.h"
#include "animation/MomentumScroll.h"
#include "desktop/DragDrop.h"
#include "desktop/FileTransfer.h"
#include "scripting/ScriptHost.h"
#include "app/ScriptSettings.h"

#include "MuxProtocol.h"
#include "MuxStart.h"

#include <AfterglowRender/Snapshot.h>

#include <PhosphorConfig/Schema.h>

#include <QColor>
#include <QDir>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QSaveFile>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <tuple>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

using namespace Afterglow;
using AfterglowVt::Rgb;

namespace {

bool operator==(const std::optional<Rgb>& a, Rgb b)
{
    return a && a->r == b.r && a->g == b.g && a->b == b.b;
}

bool same(Rgb a, Rgb b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

/// Config and data directories of its own, so the user's themes stay out of it.
class ConfigTest : public ::testing::Test
{
protected:
    static constexpr const char* Variables[] = {"XDG_CONFIG_HOME", "XDG_CONFIG_DIRS", "XDG_DATA_HOME", "XDG_DATA_DIRS"};

    void SetUp() override
    {
        ASSERT_TRUE(m_home.isValid());
        for (const char* name : Variables) {
            m_saved.append({name, qEnvironmentVariableIsSet(name), qgetenv(name)});
        }
        qputenv("XDG_CONFIG_HOME", m_home.path().toUtf8());
        // No system kdeglobals: a plasma theme reads only what a test writes.
        qputenv("XDG_CONFIG_DIRS", m_home.filePath(QStringLiteral("config-dirs")).toUtf8());
        qputenv("XDG_DATA_HOME", m_home.filePath(QStringLiteral("data-home")).toUtf8());
        qputenv("XDG_DATA_DIRS", m_home.filePath(QStringLiteral("data-dirs")).toUtf8());
    }

    void TearDown() override
    {
        for (const auto& [name, wasSet, value] : m_saved) {
            if (wasSet)
                qputenv(name, value);
            else
                qunsetenv(name);
        }
    }

    struct Saved
    {
        const char* name;
        bool wasSet;
        QByteArray value;
    };
    QList<Saved> m_saved;

    QString write(const QString& name, const QByteArray& content)
    {
        const QString path = m_home.path() + QLatin1Char('/') + name;
        QFile f(path);
        EXPECT_TRUE(f.open(QIODevice::WriteOnly)) << path.toStdString();
        // A short write would leave the test reading a file it did not mean.
        EXPECT_EQ(f.write(content), content.size()) << path.toStdString();
        return path;
    }

    QByteArray read(const QString& path)
    {
        QFile f(path);
        EXPECT_TRUE(f.open(QIODevice::ReadOnly));
        return f.readAll();
    }

    QTemporaryDir m_home;
};

/// A umask that lets group and others read new files, for the time of a
/// test: a private file must then come from Afterglow, not from the umask
/// that the test run inherited.
struct OpenUmask
{
    mode_t saved = ::umask(022);
    ~OpenUmask()
    {
        ::umask(saved);
    }
};

bool mentions(const QStringList& problems, const QString& text)
{
    return std::any_of(problems.begin(), problems.end(), [&](const QString& p) {
        return p.contains(text);
    });
}

/// The application that the file watchers need, unless a test made one.
std::unique_ptr<QCoreApplication> watchApplication()
{
    static int argc = 1;
    static char name[] = "config-test";
    static char* argv[] = {name, nullptr};
    if (QCoreApplication::instance())
        return {};
    return std::make_unique<QCoreApplication>(argc, argv);
}

/// Runs the event loop until @p done holds, for at most 2.5 seconds.
bool waitUntil(const std::function<bool()>& done)
{
    QElapsedTimer timer;
    timer.start();
    do {
        QCoreApplication::processEvents();
        if (done())
            return true;
        QThread::msleep(5);
    } while (timer.elapsed() < 2500);
    return done();
}

QKeyEvent press(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier, bool autoRepeat = false)
{
    return QKeyEvent(QEvent::KeyPress, key, modifiers, QString(), autoRepeat);
}

} // namespace

TEST(Themes, PicksTheHalfForTheColourScheme)
{
    EXPECT_EQ(Themes::pick(QStringLiteral("nord"), true), QStringLiteral("nord"));
    EXPECT_EQ(Themes::pick(QStringLiteral("light:paper,dark:night"), true), QStringLiteral("night"));
    EXPECT_EQ(Themes::pick(QStringLiteral("light:paper,dark:night"), false), QStringLiteral("paper"));
    EXPECT_EQ(Themes::pick(QStringLiteral("dark: night , light: paper"), false), QStringLiteral("paper"));
    // A missing half falls back to the other.
    EXPECT_EQ(Themes::pick(QStringLiteral("light:paper"), true), QStringLiteral("paper"));
    // Paths are names, colons and all.
    EXPECT_EQ(Themes::pick(QStringLiteral("~/themes/a:b"), true), QStringLiteral("~/themes/a:b"));
    // Either half may be a path.
    EXPECT_EQ(Themes::pick(QStringLiteral("light:~/t/a.conf,dark:nord"), false), QStringLiteral("~/t/a.conf"));
    EXPECT_EQ(Themes::pick(QStringLiteral("light:~/t/a.conf,dark:nord"), true), QStringLiteral("nord"));
}

TEST(Themes, ReadsGhosttyThemes)
{
    const auto theme = Themes::parse(
        "# a comment\n"
        "palette = 0=#1d1f21\n"
        "palette = 12=81a2be\n"
        "background = 1d1f21\n"
        "foreground = #c5c8c6\n"
        "cursor-color = #c5c8c6\n"
        "cursor-text = #1d1f21\n"
        "selection-background = #373b41\n"
        "selection-foreground = #c5c8c6\n");
    ASSERT_TRUE(theme);
    EXPECT_TRUE(theme->palette[0] == Rgb(0x1d, 0x1f, 0x21));
    EXPECT_TRUE(theme->palette[12] == Rgb(0x81, 0xa2, 0xbe));
    EXPECT_FALSE(theme->palette[1].has_value());
    EXPECT_TRUE(theme->background == Rgb(0x1d, 0x1f, 0x21));
    EXPECT_TRUE(theme->foreground == Rgb(0xc5, 0xc8, 0xc6));
    EXPECT_TRUE(theme->cursor == Rgb(0xc5, 0xc8, 0xc6));
    EXPECT_TRUE(theme->cursorText == Rgb(0x1d, 0x1f, 0x21));
    EXPECT_TRUE(theme->selectionBackground == Rgb(0x37, 0x3b, 0x41));
    EXPECT_TRUE(theme->selectionForeground == Rgb(0xc5, 0xc8, 0xc6));
}

TEST(Themes, ReadsKonsoleColorSchemes)
{
    const QByteArray scheme =
        "[Background]\nColor=35,38,39\n\n"
        "[BackgroundFaint]\nColor=49,54,59\n\n"
        "[Color0]\nColor=35,38,39\n\n"
        "[Color1]\nColor=237,21,21\n\n"
        "[Color1Intense]\nColor=192,57,43\n\n"
        "[Color7Intense]\nColor=255,255,255\n\n"
        "[Foreground]\nColor=252,252,252\n\n"
        "[ForegroundIntense]\nColor=255,255,255\n\n"
        "[General]\nDescription=Breeze\nOpacity=1\nWallpaper=\n";
    EXPECT_TRUE(Themes::isKonsole(scheme));
    EXPECT_FALSE(Themes::isKonsole("background = #000000\n"));
    QStringList ignored;
    const auto theme = Themes::parse(scheme, nullptr, &ignored);
    ASSERT_TRUE(theme);
    EXPECT_TRUE(theme->background == Rgb(35, 38, 39));
    EXPECT_TRUE(theme->foreground == Rgb(252, 252, 252));
    EXPECT_TRUE(theme->palette[0] == Rgb(35, 38, 39));
    EXPECT_TRUE(theme->palette[1] == Rgb(237, 21, 21));
    // ColorNIntense is the bright color N + 8.
    EXPECT_TRUE(theme->palette[9] == Rgb(192, 57, 43));
    EXPECT_TRUE(theme->palette[15] == Rgb(255, 255, 255));
    EXPECT_FALSE(theme->palette[2].has_value());
    EXPECT_FALSE(theme->cursor.has_value());
    // Faint and intense text colors have no Afterglow counterpart.
    EXPECT_TRUE(ignored.contains(QStringLiteral("BackgroundFaint")));
    EXPECT_TRUE(ignored.contains(QStringLiteral("ForegroundIntense")));
    QStringList invalid;
    EXPECT_FALSE(Themes::parse("[Color3]\nColor=300,0,0\n", nullptr, nullptr, &invalid));
    EXPECT_EQ(invalid, QStringList{QStringLiteral("Color3")});
}

TEST(Themes, PlasmaNamesTakeAnOptionalBaseTheme)
{
    QString base = QStringLiteral("unset");
    EXPECT_TRUE(Themes::isPlasma(QStringLiteral("plasma"), &base));
    EXPECT_TRUE(base.isEmpty());
    EXPECT_TRUE(Themes::isPlasma(QStringLiteral("plasma:nord"), &base));
    EXPECT_EQ(base, QStringLiteral("nord"));
    // In any case, as light: and dark: are.
    EXPECT_TRUE(Themes::isPlasma(QStringLiteral("Plasma:Nord"), &base));
    EXPECT_EQ(base, QStringLiteral("Nord"));
    EXPECT_TRUE(Themes::isPlasma(QStringLiteral("PLASMA")));
    EXPECT_FALSE(Themes::isPlasma(QStringLiteral("plasmatic")));
    EXPECT_FALSE(Themes::isPlasma(QStringLiteral("nord")));
    // Each half of a light:/dark: spec may be a plasma theme of its own.
    EXPECT_EQ(Themes::pick(QStringLiteral("light:plasma:paper,dark:plasma"), false), QStringLiteral("plasma:paper"));
}

TEST(Themes, ReadsKittyThemes)
{
    const auto theme = Themes::parse(
        "## name: Example\n"
        "foreground            #c0caf5\n"
        "background #1a1b26\n"
        "cursor_text_color #1a1b26\n"
        "selection_background #283457\n"
        "color1 #f7768e\n"
        "color15 #c0caf5\n"
        "url_color #73daca\n");
    ASSERT_TRUE(theme);
    EXPECT_TRUE(theme->foreground == Rgb(0xc0, 0xca, 0xf5));
    EXPECT_TRUE(theme->background == Rgb(0x1a, 0x1b, 0x26));
    EXPECT_TRUE(theme->cursorText == Rgb(0x1a, 0x1b, 0x26));
    EXPECT_TRUE(theme->selectionBackground == Rgb(0x28, 0x34, 0x57));
    EXPECT_TRUE(theme->palette[1] == Rgb(0xf7, 0x76, 0x8e));
    EXPECT_TRUE(theme->palette[15] == Rgb(0xc0, 0xca, 0xf5));
}

TEST(Themes, ReadsOklchAndLabInKittyAndJsonThemes)
{
    // As kitty 0.50 reads them, with spaces inside the value. The values
    // follow CSS Color 4: kitty itself gives lab(10 0 0) as a middle gray.
    QStringList invalid;
    const auto kitty = Themes::parse(
        "foreground   oklch(0.9 0.05 140)\n"
        "background lab(10 0 0)\n"
        "color1     oklch(0.7, 0.25, 25)    \n"
        "color2 #00ff00\n"
        "color3 oklch(0.5 0.1 100) # a comment\n"
        "color4 oklch(0.5 0.1 100)x\n"
        "color5 dark slate gray\n",
        nullptr, nullptr, &invalid);
    ASSERT_TRUE(kitty);
    EXPECT_TRUE(kitty->foreground == Rgb(205, 231, 199));
    EXPECT_TRUE(kitty->background == Rgb(27, 27, 27));
    EXPECT_TRUE(kitty->palette[1] == Rgb(255, 86, 85));
    EXPECT_TRUE(kitty->palette[2] == Rgb(0, 255, 0));
    EXPECT_TRUE(kitty->palette[3] == Rgb(113, 100, 11));
    // kitty reads the rest of the line, so a name can have spaces.
    EXPECT_TRUE(kitty->palette[5] == Rgb(47, 79, 79));
    // A tail glued to the ')' is no color, as "#ff0000x" is none.
    EXPECT_FALSE(kitty->palette[4]);
    EXPECT_EQ(invalid, QStringList{QStringLiteral("color4")});
    const auto ghostty = Themes::parse("foreground = oklch(0.9 0.05 140)\npalette = 4=lab(50 0 -50)\n");
    ASSERT_TRUE(ghostty);
    EXPECT_TRUE(ghostty->foreground == Rgb(205, 231, 199));
    EXPECT_TRUE(ghostty->palette[4] == Rgb(54, 122, 205));
    // Konsole writes "r,g,b": the commas of an OKLCH value are not that.
    const auto konsole = Themes::parse(
        "[Background]\nColor=oklch(0.5, 0.1, 100)\n\n"
        "[Foreground]\nColor=lab(50 0 -50)\n\n[Color0]\nColor=1,2,3\n");
    ASSERT_TRUE(konsole);
    EXPECT_TRUE(konsole->background == Rgb(113, 100, 11));
    EXPECT_TRUE(konsole->foreground == Rgb(54, 122, 205));
    EXPECT_TRUE(konsole->palette[0] == Rgb(1, 2, 3));
    const auto json = Themes::parse(R"json({"background": "LAB(50 0 -50)", "palette": ["oklch(70% 0.1 200)"]})json");
    ASSERT_TRUE(json);
    EXPECT_TRUE(json->background == Rgb(54, 122, 205));
    EXPECT_TRUE(json->palette[0] == Rgb(64, 177, 183));
    EXPECT_TRUE(Themes::isColorName(QStringLiteral("oklch(0.5 0.1 100)")));
    EXPECT_TRUE(Themes::isColorName(QStringLiteral("lab(50 60 40)")));
    // Terminal colors have no alpha: kitty reads one in these forms, and
    // ignores it.
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("oklch(0.5 0.1 100 / 0.5)")) == Rgb(113, 100, 11));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("oklch(0.5 0.1)")));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("rgb(1, 2, 3)")));
}

TEST(Themes, ReadsJsonThemes)
{
    const auto theme = Themes::parse(R"({"background": "#101010", "selectionBackground": "#334455",
                                         "divider": "#222222", "palette": ["#000000", "#ff0000"]})");
    ASSERT_TRUE(theme);
    EXPECT_TRUE(theme->background == Rgb(0x10, 0x10, 0x10));
    EXPECT_TRUE(theme->selectionBackground == Rgb(0x33, 0x44, 0x55));
    EXPECT_TRUE(theme->divider == Rgb(0x22, 0x22, 0x22));
    EXPECT_TRUE(theme->palette[1] == Rgb(0xff, 0x00, 0x00));
}

TEST(Themes, ReadsAPopupBorderInJsonGhosttyAndKittyThemes)
{
    const auto json = Themes::parse(R"({"background": "#101010", "popupBorder": "#a0b0c0"})");
    ASSERT_TRUE(json);
    EXPECT_TRUE(json->popupBorder == Rgb(0xa0, 0xb0, 0xc0));
    const auto ghostty = Themes::parse("background = #101010\npopup-border = #010203\n");
    ASSERT_TRUE(ghostty);
    EXPECT_TRUE(ghostty->popupBorder == Rgb(1, 2, 3));
    const auto kitty = Themes::parse("background #101010\npopup_border #040506\n");
    ASSERT_TRUE(kitty);
    EXPECT_TRUE(kitty->popupBorder == Rgb(4, 5, 6));
    // A theme without one leaves it unset, for the fallback.
    const auto plain = Themes::parse("background = #101010\n");
    ASSERT_TRUE(plain);
    EXPECT_FALSE(plain->popupBorder);
    // Halfway from the background to the text; the divider a fifth.
    static_assert(Themes::derivedPopupBorder({0x1c, 0x1c, 0x1c}, {0xd8, 0xd8, 0xd8}) == Rgb(0x7a, 0x7a, 0x7a));
    static_assert(Themes::derivedPopupBorder({0xf6, 0xf5, 0xf2}, {0x2b, 0x2b, 0x2f}) == Rgb(0x91, 0x90, 0x91));
    static_assert(Themes::derivedDivider({0, 0, 0}, {0xff, 0xff, 0xff}) == Rgb(0x33, 0x33, 0x33));
}

TEST(Themes, ReadsAFocusFrameInJsonGhosttyAndKittyThemes)
{
    const auto json = Themes::parse(R"({"background": "#101010", "focusFrame": "#a0b0c0"})");
    ASSERT_TRUE(json);
    EXPECT_TRUE(json->focusFrame == Rgb(0xa0, 0xb0, 0xc0));
    const auto ghostty = Themes::parse("background = #101010\nfocus-frame = #010203\n");
    ASSERT_TRUE(ghostty);
    EXPECT_TRUE(ghostty->focusFrame == Rgb(1, 2, 3));
    const auto kitty = Themes::parse("background #101010\nfocus_frame #040506\n");
    ASSERT_TRUE(kitty);
    EXPECT_TRUE(kitty->focusFrame == Rgb(4, 5, 6));
    const auto plain = Themes::parse("background = #101010\n");
    ASSERT_TRUE(plain);
    EXPECT_FALSE(plain->focusFrame);
}

TEST(Themes, EightDigitHexIsNotAColour)
{
    // Qt reads eight digits as #AARRGGBB; these colors have no alpha.
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("#1e1e2eff")));
    EXPECT_TRUE(Themes::isColorName(QStringLiteral("#1e1e2e")));
    QStringList ignored;
    QStringList invalid;
    const auto theme =
        Themes::parse(R"({"background": "#101010", "foreground": "#1e1e2eff"})", nullptr, &ignored, &invalid);
    ASSERT_TRUE(theme);
    EXPECT_FALSE(theme->foreground);
    // A key Afterglow uses, with a value it cannot: not an unused key.
    EXPECT_TRUE(ignored.isEmpty());
    EXPECT_EQ(invalid, QStringList{QStringLiteral("foreground")});
}

TEST(Themes, ReadsColorForms)
{
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("#1e1e2e")) == Rgb(0x1e, 0x1e, 0x2e));
    // White, as in CSS and kitty, where the escape codes read f0f0f0.
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("#fff")) == Rgb(255, 255, 255));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("#fffeeeddd")) == Rgb(255, 238, 221));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("red")) == Rgb(255, 0, 0));
    // The X11 names, as the escape codes and kitty read them, not the SVG
    // names of Qt, where green is #008000 and gray #808080.
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("green")) == Rgb(0, 255, 0));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("Gray")) == Rgb(190, 190, 190));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("dark slate gray")) == Rgb(47, 79, 79));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("teal")));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("rgb:ff/80/00")) == Rgb(255, 128, 0));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("rgbi:1/0/0")) == Rgb(255, 0, 0));
    // White space around a color does not count, in every form.
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral(" #1e1e2e\t")) == Rgb(0x1e, 0x1e, 0x2e));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral(" red ")) == Rgb(255, 0, 0));
    EXPECT_FALSE(Themes::isColorName(QString()));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("#12345")));
    // Each hex form as QColor widens it, and no alpha.
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("#abc")) == Rgb(0xaa, 0xbb, 0xcc));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("#123456789")) == Rgb(0x12, 0x45, 0x78));
    EXPECT_TRUE(Themes::rgbFromName(QStringLiteral("#ffff80000000")) == Rgb(255, 128, 0));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("#1e1e2eff")));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("#12g")));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("  ")));
    // hexName writes what rgbFromName reads back.
    EXPECT_EQ(Themes::hexName(Rgb(0x0a, 0xbc, 0xff)), QStringLiteral("#0abcff"));
    EXPECT_TRUE(Themes::rgbFromName(Themes::hexName(Rgb(1, 2, 3))) == Rgb(1, 2, 3));
}

TEST(Themes, RejectsFilesWithoutColours)
{
    QString error;
    EXPECT_FALSE(Themes::parse("font-size = 12\n", &error));
    EXPECT_FALSE(error.isEmpty());
    // Each parse sets its own error: the first one must not pass for the second.
    error.clear();
    EXPECT_FALSE(Themes::parse("{ not json", &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(Themes, BundledThemesLoad)
{
    const QStringList names =
        QDir(QStringLiteral(AFTERGLOW_THEME_DIR)).entryList({QStringLiteral("*.json")}, QDir::Files);
    // CHANGELOG.md counts them.
    ASSERT_EQ(names.size(), 35);
    for (const QString& file : names) {
        const QString name = QFileInfo(file).completeBaseName();
        const QString path = Themes::locate(name, {QStringLiteral(AFTERGLOW_THEME_DIR)});
        // A broken theme fails its own row: the others are still checked.
        if (path.isEmpty()) {
            ADD_FAILURE() << name.toStdString() << ": not found";
            continue;
        }
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            ADD_FAILURE() << name.toStdString() << ": cannot open";
            continue;
        }
        QStringList ignored;
        QStringList invalid;
        const auto theme = Themes::parse(f.readAll(), nullptr, &ignored, &invalid);
        if (!theme) {
            ADD_FAILURE() << name.toStdString() << ": does not parse";
            continue;
        }
        // A misspelt key would be dropped without a word.
        EXPECT_TRUE(ignored.isEmpty()) << name.toStdString() << ": " << ignored.join(QLatin1Char(' ')).toStdString();
        EXPECT_TRUE(invalid.isEmpty()) << name.toStdString() << ": " << invalid.join(QLatin1Char(' ')).toStdString();
        EXPECT_TRUE(theme->foreground && theme->background) << name.toStdString();
        for (const auto& c : theme->palette) {
            EXPECT_TRUE(c.has_value()) << name.toStdString();
        }
    }
}

// Choose Theme lists each theme name once: the files of the theme formats,
// and Ghostty's files without an ending, by the name that locate() finds.
TEST_F(ConfigTest, AvailableThemesAreTheThemeFilesOfTheDirectories)
{
    QTemporaryDir first;
    QTemporaryDir second;
    ASSERT_TRUE(first.isValid() && second.isValid());
    const auto make = [](const QTemporaryDir& dir, const char* name) {
        QFile file(dir.filePath(QString::fromUtf8(name)));
        return file.open(QIODevice::WriteOnly) && file.write("{}") == 2;
    };
    for (const char* name :
         {"nord.json", "zenburn.conf", "Breeze.colorscheme", "Dark Pastel", "Shell.profile", ".hidden", "notes.txt"})
        ASSERT_TRUE(make(first, name)) << name;
    for (const char* name : {"nord.conf", "alpha.json"})
        ASSERT_TRUE(make(second, name)) << name;
    ASSERT_TRUE(QDir(first.path()).mkdir(QStringLiteral("folder")));
    const QStringList dirs{first.path(), second.path(), first.filePath(QStringLiteral("no-such-dir"))};
    const QStringList names = Themes::available(dirs);
    EXPECT_EQ(names,
              (QStringList{QStringLiteral("alpha"), QStringLiteral("Breeze"), QStringLiteral("Dark Pastel"),
                           QStringLiteral("nord"), QStringLiteral("zenburn")}));
    for (const QString& name : names)
        EXPECT_FALSE(Themes::locate(name, dirs).isEmpty()) << name.toStdString();
    // The first directory's nord comes first, as locate() finds it.
    EXPECT_EQ(Themes::locate(QStringLiteral("nord"), dirs), first.filePath(QStringLiteral("nord.json")));
    EXPECT_TRUE(Themes::available({}).isEmpty());
}

TEST_F(ConfigTest, ThemeColoursReplaceTheConfigs)
{
    const QString config =
        write(QStringLiteral("config.json"), R"({"Colors": {"theme": "afterglow-light", "background": "#000000"}})");
    SettingsStore store(config);
    const Settings& s = store.settings();
    EXPECT_TRUE(same(s.terminal.defaultBackground, {0xf6, 0xf5, 0xf2}));
    EXPECT_TRUE(s.terminal.selectionBackground == Rgb(0xc9, 0xd6, 0xee));
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

namespace {
// What the built-in palette of Phosphor.Design gives in its two modes.
const ShellColors DarkShell{true, Rgb(0x07, 0x0f, 0x22), Rgb(0xe6, 0xed, 0xff), Rgb(0x3b, 0x82, 0xf6),
                            Rgb(0x22, 0xd3, 0xee)};
const ShellColors LightShell{false, Rgb(0xf8, 0xfa, 0xfc), Rgb(0x0b, 0x17, 0x30), Rgb(0x25, 0x63, 0xeb),
                             Rgb(0x0e, 0x74, 0x90)};

bool hasColorsOf(const Settings& s, const ShellColors& shell)
{
    return s.window.shellColors && s.terminal.defaultBackground == shell.background
        && s.terminal.defaultForeground == shell.foreground && s.terminal.cursorColor == shell.focus
        && s.window.focusFrameColor == AfterglowRender::packRgba(shell.accent) && s.accent == shell.accent;
}

bool hasBuiltInColors(const Settings& s)
{
    const AfterglowVt::TerminalOptions d;
    return !s.window.shellColors && s.terminal.defaultBackground == d.defaultBackground
        && s.terminal.defaultForeground == d.defaultForeground && s.terminal.basePalette == d.basePalette
        && s.terminal.cursorColor == d.cursorColor && !s.accent;
}

double contrastOf(Rgb a, Rgb b)
{
    return ThemeRoles::contrast(ThemeRoles::fromRgb(a), ThemeRoles::fromRgb(b));
}

// Each entry can be read on the background: 4.5 to 1, and 3 to 1 for the gray
// of the hints. Black on a dark ground is a ground itself.
void expectReadablePalette(const Settings& s, bool dark)
{
    for (std::size_t i = dark ? 1 : 0; i < 16; ++i) {
        const double least = i == (dark ? 8u : 15u) ? 3.0 : 4.5;
        EXPECT_GE(contrastOf(s.terminal.basePalette[i], s.terminal.defaultBackground), least) << i;
    }
}
} // namespace

// With no colors of the user, the terminal has the colors that the shell
// publishes and changes with them. Without them it goes back to its own.
TEST_F(ConfigTest, TheDefaultColorsFollowTheShell)
{
    SettingsStore store(write(QStringLiteral("config.json"), "{}"));
    EXPECT_TRUE(hasBuiltInColors(store.settings()));
    int changes = 0;
    QObject::connect(&store, &SettingsStore::changed, &store, [&changes] {
        ++changes;
    });
    store.setShell(DarkShell);
    EXPECT_TRUE(hasColorsOf(store.settings(), DarkShell));
    expectReadablePalette(store.settings(), true);
    EXPECT_EQ(store.settings().terminal.selectionForeground, DarkShell.foreground);
    EXPECT_GE(
        contrastOf(*store.settings().terminal.selectionForeground, *store.settings().terminal.selectionBackground),
        4.5);
    EXPECT_FALSE(store.settings().window.dividerColorExplicit);
    // No theme of the user gives the colors.
    EXPECT_EQ(store.themeName(), QString());
    store.setShell(LightShell);
    EXPECT_TRUE(hasColorsOf(store.settings(), LightShell));
    expectReadablePalette(store.settings(), false);
    EXPECT_EQ(changes, 2);
    store.setShell(LightShell);
    EXPECT_EQ(changes, 2);
    store.setShell(std::nullopt);
    EXPECT_TRUE(hasBuiltInColors(store.settings()));
    EXPECT_EQ(store.settings().window.focusFrameColor, AfterglowRender::packRgba(Themes::defaultFocusFrame()));
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

// A shell can take its grounds from a wallpaper: the palette moves until it
// can be read there too.
TEST_F(ConfigTest, ThePaletteIsReadableOnEachGroundOfAShell)
{
    SettingsStore store(write(QStringLiteral("config.json"), "{}"));
    for (const Rgb ground : {Rgb(0x2a, 0x24, 0x38), Rgb(0x30, 0x38, 0x30), Rgb(0x00, 0x00, 0x00)}) {
        store.setShell(ShellColors{true, ground, Rgb(0xf0, 0xf0, 0xf0), Rgb(0xd0, 0xa0, 0x60), Rgb(0xa0, 0xd0, 0x60)});
        expectReadablePalette(store.settings(), true);
    }
    for (const Rgb ground : {Rgb(0xe8, 0xdc, 0xd0), Rgb(0xd8, 0xe4, 0xd8), Rgb(0xff, 0xff, 0xff)}) {
        store.setShell(ShellColors{false, ground, Rgb(0x20, 0x18, 0x10), Rgb(0x80, 0x40, 0x10), Rgb(0x30, 0x60, 0x10)});
        expectReadablePalette(store.settings(), false);
    }
}

// A user can have a theme file with the name of a supplied theme and only some
// colors in it. The rest is readable on the ground of the shell too.
TEST_F(ConfigTest, ThePaletteIsReadableWithAPartOfTheThemeOnly)
{
    ASSERT_TRUE(QDir().mkpath(m_home.filePath(QStringLiteral("themes"))));
    write(QStringLiteral("themes/phosphor-light.json"), R"({"background": "#ffffff"})");
    SettingsStore store(write(QStringLiteral("config.json"), "{}"));
    store.setShell(LightShell);
    EXPECT_TRUE(hasColorsOf(store.settings(), LightShell));
    expectReadablePalette(store.settings(), false);
}

// The same without a shell, with a dark file in the place of the light theme.
TEST_F(ConfigTest, ThePaletteIsReadableWithADarkFileInPlaceOfTheLightTheme)
{
    ASSERT_TRUE(QDir().mkpath(m_home.filePath(QStringLiteral("themes"))));
    write(QStringLiteral("themes/afterglow-light.json"), R"({"background": "#1e1e2e", "foreground": "#e0e0e0"})");
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Window": {"colorScheme": "light"}})"));
    EXPECT_EQ(store.settings().terminal.defaultBackground, Rgb(0x1e, 0x1e, 0x2e));
    expectReadablePalette(store.settings(), true);

    // Dark inks and no background: the ground is the built-in dark one.
    write(QStringLiteral("themes/afterglow-light.json"),
          R"({"palette": ["#000000", "#400000", "#004000", "#404000", "#000040", "#400040", "#004040", "#404040"]})");
    SettingsStore inks(write(QStringLiteral("inks.json"), R"({"Window": {"colorScheme": "light"}})"));
    EXPECT_EQ(inks.settings().terminal.defaultBackground, AfterglowVt::TerminalOptions{}.defaultBackground);
    expectReadablePalette(inks.settings(), true);

    // Only a background, or only a text: the built-in other one need not suit it.
    for (const char* theme : {R"({"background": "#ffffff"})", R"({"foreground": "#2b2b2f"})"}) {
        write(QStringLiteral("themes/afterglow-light.json"), theme);
        SettingsStore half(write(QStringLiteral("half.json"), R"({"Window": {"colorScheme": "light"}})"));
        const AfterglowVt::TerminalOptions& t = half.settings().terminal;
        EXPECT_GE(contrastOf(t.defaultForeground, t.defaultBackground), 4.5) << theme;
        // The same file as a choice of the user keeps its exact colors.
        SettingsStore named(write(QStringLiteral("named.json"), R"({"Colors": {"theme": "afterglow-light"}})"));
        const AfterglowVt::TerminalOptions& exact = named.settings().terminal;
        EXPECT_LT(contrastOf(exact.defaultForeground, exact.defaultBackground), 4.5) << theme;
    }
}

// A bell color that is no color leaves the bell the color of the chrome.
TEST_F(ConfigTest, ABellColorOfAnotherTypeIsNoChoice)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Colors": {"visualBell": 5}})"));
    EXPECT_FALSE(store.settings().colors.visualBellExplicit);
}

// The two supplied themes are the colors that the terminal has with the
// built-in palette of the shell.
TEST_F(ConfigTest, ThePhosphorThemesAreTheColorsOfTheBuiltInShellPalette)
{
    for (const auto& [name, shell] : {std::pair("phosphor-dark", DarkShell), std::pair("phosphor-light", LightShell)}) {
        SettingsStore follows(write(QStringLiteral("follows.json"), "{}"));
        follows.setShell(shell);
        SettingsStore named(
            write(QStringLiteral("named.json"), QByteArray(R"({"Colors": {"theme": ")") + name + R"("}})"));
        EXPECT_EQ(named.settings().terminal, follows.settings().terminal) << name;
        EXPECT_EQ(named.settings().window.focusFrameColor, follows.settings().window.focusFrameColor) << name;
    }
}

// A theme that the user selected gives every color, whatever the shell
// publishes: in the config file, in a profile and with -o. The shell gives no
// frame color then, and Colors.focusFrame wins over both.
TEST_F(ConfigTest, ASelectedThemeWinsOverTheShell)
{
    const QString themed = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "nord"}})");
    SettingsStore store(themed);
    const Settings before = store.settings();
    store.setShell(LightShell);
    EXPECT_TRUE(store.settings() == before);
    EXPECT_EQ(store.themeName(), QStringLiteral("nord"));
    EXPECT_EQ(store.settings().window.focusFrameColor, std::nullopt);

    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Colors.theme=nord")));
    SettingsStore over(write(QStringLiteral("plain.json"), "{}"), overrides);
    over.setShell(LightShell);
    EXPECT_EQ(over.settings().terminal, before.terminal);

    for (const char* config : {R"({"Colors": {"focusFrame": "#010203"}})",
                               R"({"Colors": {"focusFrame": "#010203", "theme": "afterglow-light"}})"}) {
        SettingsStore framed(write(QStringLiteral("framed.json"), config));
        framed.setShell(LightShell);
        EXPECT_EQ(framed.settings().window.focusFrameColor, AfterglowRender::packRgba(1, 2, 3)) << config;
    }
}

// A ground of the user (the background, the text or the palette) keeps the
// colors of the shell out: they need not suit it. A value that equals the
// default is a choice too, and one that is no color is none.
TEST_F(ConfigTest, AGroundOfTheUserKeepsTheColorsOfTheShellOut)
{
    for (const char* colors :
         {R"("background": "#000000")", R"("foreground": "#ffffff")", R"("palette": ["#000000", "#ff0000"])",
          R"("background": "#1c1c1c")", R"("background": "#101010", "cursor": "#ff0000")"}) {
        SettingsStore store(write(QStringLiteral("config.json"), QByteArray(R"({"Colors": {)") + colors + "}}"));
        const Settings before = store.settings();
        store.setShell(LightShell);
        EXPECT_TRUE(store.settings() == before) << colors;
    }
    for (const char* colors : {R"("background": "")", R"("background": "no color")", R"("palette": [])",
                               R"("background": 123)", R"("palette": "red")"}) {
        SettingsStore store(write(QStringLiteral("config.json"), QByteArray(R"({"Colors": {)") + colors + "}}"));
        store.setShell(LightShell);
        EXPECT_TRUE(hasColorsOf(store.settings(), LightShell)) << colors;
    }
}

// Another color of the user wins, and the rest follows the shell. The colors
// of a cursor, or of a selection, belong together.
TEST_F(ConfigTest, OtherColorsOfTheUserWinOverTheShell)
{
    SettingsStore store(write(QStringLiteral("config.json"),
                              R"({"Colors": {"cursor": "#ff0000", "selectionBackground": "#ffff00",
                                  "divider": "#112233", "popupBorder": "#445566", "searchMatch": "#0a0b0c",
                                  "visualBell": "#778899"}})"));
    store.setShell(LightShell);
    const Settings& s = store.settings();
    EXPECT_TRUE(s.window.shellColors);
    EXPECT_EQ(s.terminal.defaultBackground, LightShell.background);
    EXPECT_EQ(s.terminal.cursorColor, Rgb(0xff, 0, 0));
    EXPECT_EQ(s.terminal.cursorTextColor, std::nullopt);
    EXPECT_EQ(s.terminal.selectionBackground, Rgb(0xff, 0xff, 0));
    EXPECT_EQ(s.terminal.selectionForeground, std::nullopt);
    EXPECT_EQ(s.window.dividerColor, AfterglowRender::packRgba(0x11, 0x22, 0x33));
    EXPECT_EQ(s.window.popupBorderColor, AfterglowRender::packRgba(0x44, 0x55, 0x66));
    EXPECT_EQ(s.colors.searchMatch, Rgb(0x0a, 0x0b, 0x0c));
    EXPECT_EQ(s.colors.visualBell, Rgb(0x77, 0x88, 0x99));
}

// A profile decides for its own windows whether they have the colors of the
// shell.
TEST_F(ConfigTest, AProfileFollowsTheShellOrItsOwnTheme)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "nord"}})");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/shell.json"), R"({"Colors": {"theme": ""}})");
    write(QStringLiteral("profiles/own.json"), R"({"Colors": {"theme": "dracula"}})");
    SettingsStore base(path);
    const auto own = base.profileStore(QStringLiteral("own"));
    auto follows = base.profileStore(QStringLiteral("shell"));
    const Settings nord = base.settings();
    const Settings dracula = own->settings();
    base.setShell(LightShell);
    EXPECT_TRUE(hasColorsOf(follows->settings(), LightShell));
    EXPECT_TRUE(base.settings() == nord);
    EXPECT_TRUE(own->settings() == dracula);
    // A profile that opens later has them from its start.
    write(QStringLiteral("profiles/late.json"), R"({"Colors": {"theme": ""}})");
    EXPECT_TRUE(hasColorsOf(base.settingsOfProfile(QStringLiteral("late")), LightShell));
    // The user goes back to the default.
    ASSERT_TRUE(base.write(QStringLiteral("Colors"), QStringLiteral("theme"), QString()));
    EXPECT_TRUE(hasColorsOf(base.settings(), LightShell));
}

// A color scheme of the chrome that does not follow the shell keeps the
// terminal from it too. "dark" and "light" are the mode of the default colors.
TEST_F(ConfigTest, TheColorSchemeDecidesWhetherTheDefaultColorsFollowTheShell)
{
    const auto storeWith = [this](const char* scheme) {
        return std::make_unique<SettingsStore>(
            write(QStringLiteral("config.json"), QByteArray(R"({"Window": {"colorScheme": ")") + scheme + R"("}})"));
    };
    for (const char* scheme : {"theme", "auto"}) {
        const auto store = storeWith(scheme);
        store->setShell(LightShell);
        EXPECT_TRUE(hasColorsOf(store->settings(), LightShell)) << scheme;
    }
    const auto dark = storeWith("dark");
    dark->setShell(LightShell);
    EXPECT_TRUE(hasBuiltInColors(dark->settings()));
    const auto light = storeWith("light");
    light->setShell(DarkShell);
    EXPECT_EQ(light->settings().terminal.defaultBackground, Rgb(0xf6, 0xf5, 0xf2));
    expectReadablePalette(light->settings(), false);
    EXPECT_FALSE(light->settings().window.shellColors);
    EXPECT_EQ(light->themeName(), QString());
}

// Scripts get the theme of a window (Window.theme) by its name and its colors
// as the panes draw them. Without a theme, or with one that is not found, the
// name is empty and the colors are the config's.
TEST_F(ConfigTest, ScriptsGetTheNameAndTheColorsOfTheTheme)
{
    const QString light = write(QStringLiteral("light.json"), R"({"Colors": {"theme": "afterglow-light"}})");
    SettingsStore themed(light);
    EXPECT_EQ(themed.themeName(), QStringLiteral("afterglow-light"));
    const QVariantMap given = Themes::scriptColors(themed.settings().terminal, themed.themeName());
    EXPECT_EQ(given.value(QStringLiteral("name")), QStringLiteral("afterglow-light"));
    EXPECT_EQ(given.value(QStringLiteral("foreground")), QStringLiteral("#2b2b2f"));
    EXPECT_EQ(given.value(QStringLiteral("background")), QStringLiteral("#f6f5f2"));
    const QVariantList palette = given.value(QStringLiteral("palette")).toList();
    ASSERT_EQ(palette.size(), 16);
    EXPECT_EQ(palette.first(), QStringLiteral("#2b2b2f"));
    EXPECT_EQ(palette[4], QStringLiteral("#2f5fae"));
    EXPECT_EQ(palette.last(), QStringLiteral("#e8e6e1"));

    const QString none = write(QStringLiteral("none.json"), R"({"Colors": {"background": "#123456"}})");
    SettingsStore plain(none);
    EXPECT_EQ(plain.themeName(), QString());
    EXPECT_EQ(Themes::scriptColors(plain.settings().terminal, plain.themeName()).value(QStringLiteral("background")),
              QStringLiteral("#123456"));

    const QString missing =
        write(QStringLiteral("missing.json"), R"({"Colors": {"theme": "no-such-theme", "background": "#123456"}})");
    SettingsStore lost(missing);
    EXPECT_EQ(lost.themeName(), QString());
    EXPECT_EQ(Themes::scriptColors(lost.settings().terminal, lost.themeName()).value(QStringLiteral("background")),
              QStringLiteral("#123456"));

    // A light: and dark: pair names the half that the color scheme picked:
    // the theme whose colors the settings have.
    const QString pair =
        write(QStringLiteral("pair.json"), R"({"Colors": {"theme": "light:afterglow-light,dark:afterglow-dark"}})");
    SettingsStore paired(pair);
    EXPECT_EQ(paired.settings().themeName, paired.themeName());
    const QString background = Themes::scriptColors(paired.settings().terminal, paired.themeName())
                                   .value(QStringLiteral("background"))
                                   .toString();
    if (paired.themeName() == QLatin1String("afterglow-light"))
        EXPECT_EQ(background, QStringLiteral("#f6f5f2"));
    else if (paired.themeName() == QLatin1String("afterglow-dark"))
        EXPECT_EQ(background, QStringLiteral("#1c1c1c"));
    else
        ADD_FAILURE() << "the name of the pair: " << paired.themeName().toStdString();
}

namespace {

/// @p color (a "#rrggbb", or a "#aarrggbb" that lies over @p ground) as it
/// shows on the opaque @p ground.
ThemeRoles::Color shownOn(const QString& color, ThemeRoles::Color ground)
{
    const QColor c(color);
    const ThemeRoles::Color solid{double(c.red()), double(c.green()), double(c.blue())};
    return ThemeRoles::mix(ground, solid, c.alphaF());
}

ThemeRoles::Color colorOf(const QVariantMap& palette, const char* role)
{
    return shownOn(palette.value(QLatin1String(role)).toString(), {});
}

/// The roles that Phosphor.Design's Theme reads for the sidebar, the
/// surface, the card and the field, in the dark or the light mode.
std::array<const char*, 4> groundRoles(bool dark)
{
    if (dark)
        return {"surface_container", "surface_container_high", "surface_container_highest", "surface_bright"};
    return {"surface_container_high", "surface_container", "surface", "surface_container_highest"};
}

} // namespace

// Window.theme has the roles that the host derives from the colors of the
// theme. The window chrome takes the same grounds.
TEST_F(ConfigTest, ScriptsGetTheRolesOfTheTheme)
{
    SettingsStore themed(write(QStringLiteral("dark.json"), R"({"Colors": {"theme": "afterglow-dark"}})"));
    const AfterglowVt::TerminalOptions& terminal = themed.settings().terminal;
    const QVariantMap given = Themes::scriptColors(terminal, themed.themeName());
    const ThemeRoles::Roles roles =
        ThemeRoles::derive(terminal.defaultForeground, terminal.defaultBackground, terminal.basePalette);
    const QVariantMap expected = ThemeRoles::scriptRoles(roles);
    EXPECT_EQ(given.value(QStringLiteral("roles")), expected.value(QStringLiteral("roles")));
    EXPECT_EQ(given.value(QStringLiteral("states")), expected.value(QStringLiteral("states")));
    const QVariantMap scripted = given.value(QStringLiteral("roles")).toMap();
    const QVariantMap chrome = ThemeRoles::designPalette(roles);
    // The chrome and the scripts take the same grounds: on a dark theme
    // under the roles that Theme reads for the sidebar, the surface, the
    // card, the field and the track.
    EXPECT_EQ(chrome.value(QStringLiteral("surface_container")), scripted.value(QStringLiteral("sidebar_bg")));
    EXPECT_EQ(chrome.value(QStringLiteral("surface_container_high")), scripted.value(QStringLiteral("bar_bg")));
    EXPECT_EQ(chrome.value(QStringLiteral("surface_container_highest")), scripted.value(QStringLiteral("header_bg")));
    EXPECT_EQ(chrome.value(QStringLiteral("surface_bright")), scripted.value(QStringLiteral("surface")));
    EXPECT_EQ(chrome.value(QStringLiteral("surface_variant")), scripted.value(QStringLiteral("surface_hi")));
    EXPECT_EQ(chrome.value(QStringLiteral("line")), scripted.value(QStringLiteral("border")));
    EXPECT_TRUE(roles.dark);
    EXPECT_EQ(ThemeRoles::hex(roles.background), QStringLiteral("#1c1c1c"));
    // The surfaces go from the background toward the foreground.
    EXPECT_LT(ThemeRoles::luminance(roles.sidebarBg), ThemeRoles::luminance(roles.surface));
    EXPECT_LT(ThemeRoles::luminance(roles.surface), ThemeRoles::luminance(roles.hoverBg));

    SettingsStore light(write(QStringLiteral("light.json"), R"({"Colors": {"theme": "afterglow-light"}})"));
    const AfterglowVt::TerminalOptions& lightTerminal = light.settings().terminal;
    EXPECT_FALSE(
        ThemeRoles::derive(lightTerminal.defaultForeground, lightTerminal.defaultBackground, lightTerminal.basePalette)
            .dark);
}

// The roles of three bundled themes, as fixed values: a change of the math
// shows here.
TEST_F(ConfigTest, TheRolesOfThreeBundledThemesKeepTheirValues)
{
    const std::map<QString, std::map<QString, QString>> expected{
        {QStringLiteral("afterglow-dark"),
         {{QStringLiteral("text"), QStringLiteral("#d8d8d8")},
          {QStringLiteral("text_strong"), QStringLiteral("#f4f4f4")},
          {QStringLiteral("text_muted"), QStringLiteral("#b7b7b7")},
          {QStringLiteral("text_subtle"), QStringLiteral("#969696")},
          {QStringLiteral("accent"), QStringLiteral("#bbbbff")},
          {QStringLiteral("focused_bg"), QStringLiteral("#414149")},
          {QStringLiteral("error"), QStringLiteral("#ff9999")}}},
        {QStringLiteral("afterglow-light"),
         {{QStringLiteral("text"), QStringLiteral("#2b2b2f")},
          {QStringLiteral("text_strong"), QStringLiteral("#0d0d12")},
          {QStringLiteral("text_muted"), QStringLiteral("#4f4e51")},
          {QStringLiteral("text_subtle"), QStringLiteral("#68686a")},
          {QStringLiteral("accent"), QStringLiteral("#264c8b")},
          {QStringLiteral("focused_bg"), QStringLiteral("#c9cdd3")},
          {QStringLiteral("error"), QStringLiteral("#8f2b2f")}}},
        {QStringLiteral("nord"),
         {{QStringLiteral("text"), QStringLiteral("#d8dee9")},
          {QStringLiteral("text_strong"), QStringLiteral("#f2f8ff")},
          {QStringLiteral("text_muted"), QStringLiteral("#ccd2dd")},
          {QStringLiteral("text_subtle"), QStringLiteral("#a5abb6")},
          {QStringLiteral("accent"), QStringLiteral("#cdd9e6")},
          {QStringLiteral("focused_bg"), QStringLiteral("#515864")},
          {QStringLiteral("error"), QStringLiteral("#ecd0d2")}}}};
    for (const auto& [name, values] : expected) {
        SettingsStore store(
            write(name + QStringLiteral(".conf"), QStringLiteral(R"({"Colors": {"theme": "%1"}})").arg(name).toUtf8()));
        ASSERT_EQ(store.themeName(), name);
        const QVariantMap colors = Themes::scriptColors(store.settings().terminal, name);
        const QVariantMap roles = colors.value(QStringLiteral("roles")).toMap();
        for (const auto& [role, value] : values) {
            const QString given = role == QLatin1String("error") ? colors.value(QStringLiteral("states"))
                                                                       .toMap()
                                                                       .value(role)
                                                                       .toMap()
                                                                       .value(QStringLiteral("text"))
                                                                       .toString()
                                                                 : roles.value(role).toString();
            EXPECT_EQ(given, value) << name.toStdString() << ": " << role.toStdString();
        }
    }
}

// The layer over a pane without the keys has the ground of the chrome, or the
// background of the pane when that ground is on the side of its text.
TEST(ThemeRoles, TheFadeLayerTakesTheGroundOnTheSideOfTheBackground)
{
    using AfterglowRender::packRgba;
    const auto dark = packRgba(0x1c, 0x1c, 0x1c), light = packRgba(0xf6, 0xf5, 0xf2);
    const auto black = packRgba(0, 0, 0), white = packRgba(0xff, 0xff, 0xff);
    const ThemeRoles::Color darkGround{5, 9, 22}, lightGround{0xdd, 0xe4, 0xef};
    const auto shown = [](std::uint32_t background, std::uint32_t text, const std::optional<ThemeRoles::Color>& ground,
                          std::optional<double> opacity = std::nullopt) {
        return ThemeRoles::fadeLayer(background, text, ground, opacity).at(1);
    };
    EXPECT_EQ(shown(dark, light, darkGround), packRgba(5, 9, 22, 64));
    EXPECT_EQ(shown(light, dark, lightGround), packRgba(0xdd, 0xe4, 0xef, 64));
    // A ground of the other mode, also with a text beyond it, and none yet.
    EXPECT_EQ(shown(light, black, darkGround), packRgba(0xf6, 0xf5, 0xf2, 64));
    EXPECT_EQ(shown(dark, white, lightGround), packRgba(0x1c, 0x1c, 0x1c, 64));
    EXPECT_EQ(shown(dark, light, std::nullopt), packRgba(0x1c, 0x1c, 0x1c, 64));
    // The overview takes the layer away.
    EXPECT_EQ(ThemeRoles::fadeLayer(dark, light, darkGround, 0.8).at(0.5), packRgba(5, 9, 22, 102));
    EXPECT_EQ(ThemeRoles::fadeLayer(dark, light, darkGround, 0.8).at(0) >> 24, 0u);

    // The layer that a pane keeps follows each of its inputs.
    ThemeRoles::PaneFade kept;
    const auto follows = [&](std::uint32_t background, std::uint32_t text,
                             const std::optional<ThemeRoles::Color>& ground, std::optional<double> opacity) {
        return kept.layer(background, text, ground, opacity)
            == ThemeRoles::fadeLayer(background, text, ground, opacity);
    };
    EXPECT_TRUE(follows(dark, light, darkGround, std::nullopt));
    EXPECT_TRUE(follows(dark, packRgba(0x70, 0x70, 0x70), darkGround, std::nullopt));
    EXPECT_TRUE(follows(black, packRgba(0x70, 0x70, 0x70), darkGround, std::nullopt));
    EXPECT_TRUE(follows(black, packRgba(0x70, 0x70, 0x70), std::nullopt, std::nullopt));
    EXPECT_TRUE(follows(black, packRgba(0x70, 0x70, 0x70), std::nullopt, 0.45));
}

// Without a value of the user, the fade leaves normal text a contrast of 3 to
// 1. The colors of the storybook and of Afterglow's own themes have enough for
// the full fade under each chrome, and keep it exactly.
TEST_F(ConfigTest, TheDefaultFadeKeepsNormalTextReadable)
{
    using ThemeRoles::Color;
    const auto windowOf = [&](const QString& theme, const QString& dim) {
        const QString json = QStringLiteral(R"({"Colors": {"theme": "%1"%2}})")
                                 .arg(theme, dim.isEmpty() ? dim : QStringLiteral(R"(, "unfocusedDim": )") + dim);
        SettingsStore store(write(QStringLiteral("config.json"), json.toUtf8()));
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
        EXPECT_EQ(store.settings().themeName, theme);
        return store.settings();
    };
    // The grounds of the chrome: in the colors of the theme, dark and light.
    const auto grounds = [](const Settings& s) {
        const auto& t = s.terminal;
        return std::array<Color, 3>{
            ThemeRoles::chromeGrounds(ThemeRoles::derive(t.defaultForeground, t.defaultBackground, t.basePalette))
                .desktop,
            Color{5, 9, 22}, Color{0xdd, 0xe4, 0xef}};
    };
    const auto layerOf = [](const Settings& s, const Color& ground) {
        return ThemeRoles::fadeLayer(AfterglowRender::packRgba(s.terminal.defaultBackground),
                                     AfterglowRender::packRgba(s.terminal.defaultForeground), ground,
                                     s.window.unfocusedDim);
    };
    // Normal text on its background, both under the layer with @p alpha.
    const auto contrastUnder = [](const Settings& s, const ThemeRoles::FadeLayer& layer, int alpha) {
        const Color over{double(layer.color & 0xff), double((layer.color >> 8) & 0xff),
                         double((layer.color >> 16) & 0xff)};
        const auto under = [&](AfterglowVt::Rgb color) {
            return ThemeRoles::rounded(ThemeRoles::mix(ThemeRoles::fromRgb(color), over, alpha / 255.0));
        };
        return ThemeRoles::contrast(under(s.terminal.defaultBackground), under(s.terminal.defaultForeground));
    };
    QDir().mkpath(m_home.filePath(QStringLiteral("themes")));
    write(QStringLiteral("themes/story-dark.json"), R"({"background": "#070f22", "foreground": "#e6edff"})");
    write(QStringLiteral("themes/story-light.json"), R"({"background": "#f8fafc", "foreground": "#0b1730"})");
    write(QStringLiteral("themes/faint.json"), R"({"background": "#202020", "foreground": "#606060"})");

    for (const char* theme : {"story-dark", "story-light", "afterglow-dark", "afterglow-light"}) {
        const Settings s = windowOf(QLatin1String(theme), {});
        for (const Color& ground : grounds(s)) {
            const auto layer = layerOf(s, ground);
            EXPECT_EQ(layer.opacity, 0.25) << theme;
            EXPECT_EQ(layer.at(1) >> 24, 64u) << theme;
            EXPECT_GE(contrastUnder(s, layer, 64), 3.0) << theme;
        }
    }
    for (const char* theme : {"solarized-light", "everforest-light", "tokyonight-day"}) {
        const Settings s = windowOf(QLatin1String(theme), {});
        for (const Color& ground : grounds(s)) {
            const auto layer = layerOf(s, ground);
            const int alpha = int(layer.at(1) >> 24);
            EXPECT_GT(alpha, 0) << theme;
            EXPECT_LT(alpha, 64) << theme;
            // No weaker than it has to be.
            EXPECT_GE(contrastUnder(s, layer, alpha), 3.0) << theme;
            EXPECT_LT(contrastUnder(s, layer, alpha + 1), 3.0) << theme;
        }
    }
    // A theme below 3 to 1 of its own: no fade at all.
    const Settings faint = windowOf(QStringLiteral("faint"), {});
    for (const Color& ground : grounds(faint)) {
        EXPECT_LT(contrastUnder(faint, layerOf(faint, ground), 0), 3.0);
        EXPECT_EQ(layerOf(faint, ground).at(1) >> 24, 0u);
    }
    // Also where the ground of the chrome would raise the contrast.
    EXPECT_EQ(ThemeRoles::fadeLayer(AfterglowRender::packRgba(0x58, 0x58, 0x58), AfterglowRender::packRgba(0, 0, 0),
                                    Color{0xdd, 0xe4, 0xef}, std::nullopt)
                  .opacity,
              0.0);
    // The value of the user has no limit, also when it is that of the default.
    for (const char* theme : {"solarized-light", "faint", "afterglow-dark"}) {
        for (const double dim : {0.0, 0.25, 0.8, 1.0}) {
            const Settings s = windowOf(QLatin1String(theme), QString::number(dim));
            for (const Color& ground : grounds(s))
                EXPECT_EQ(layerOf(s, ground).opacity, dim) << theme;
        }
    }
}

// The text in the palette colors of the default colors can be read in a pane
// without the keys too. The gray of the hints and white on a light ground have
// less contrast before the fade.
TEST_F(ConfigTest, TheDefaultFadeKeepsThePaletteOfTheShellReadable)
{
    for (const auto& [shell, ground] : {std::pair(DarkShell, ThemeRoles::Color{5, 9, 22}),
                                        std::pair(LightShell, ThemeRoles::Color{0xdd, 0xe4, 0xef})}) {
        SettingsStore store(write(QStringLiteral("config.json"), "{}"));
        store.setShell(shell);
        const AfterglowVt::TerminalOptions& t = store.settings().terminal;
        const auto layer = ThemeRoles::fadeLayer(AfterglowRender::packRgba(t.defaultBackground),
                                                 AfterglowRender::packRgba(t.defaultForeground), ground, std::nullopt);
        const auto under = [&](Rgb color) {
            return ThemeRoles::rounded(ThemeRoles::mix(ThemeRoles::fromRgb(color), ground, layer.opacity));
        };
        for (const std::size_t i : {1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 14})
            EXPECT_GE(ThemeRoles::contrast(under(t.basePalette[i]), under(t.defaultBackground)), 3.0)
                << shell.dark << ' ' << i;
    }
}

// A value of the user that equals the default is exact, so the store must keep it apart from no value.
TEST_F(ConfigTest, TheFadeOfTheUserIsNeverTakenForTheDefault)
{
    const QString dim = QStringLiteral("unfocusedDim"), colors = QStringLiteral("Colors");
    const QString path = write(QStringLiteral("config.json"), "{}");
    EXPECT_EQ(SettingsStore(path).settings().window.unfocusedDim, std::nullopt);
    for (const double value : {0.25, 0.0, 1.0}) {
        SettingsStore store(path);
        ASSERT_TRUE(store.write(colors, dim, value));
        EXPECT_EQ(store.settings().window.unfocusedDim, value);
        EXPECT_EQ(SettingsStore(path).settings().window.unfocusedDim, value);
    }
    SettingsStore store(path);
    ASSERT_TRUE(store.write(colors, dim, -1.0));
    EXPECT_EQ(store.settings().window.unfocusedDim, std::nullopt);
    // A profile takes the default again over the file, or sets the fade.
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("config.json"), R"({"Colors": {"unfocusedDim": 0.25}})");
    write(QStringLiteral("profiles/p.json"), R"({"Colors": {"unfocusedDim": -1}})");
    write(QStringLiteral("profiles/q.json"), R"({"Colors": {"unfocusedDim": 0.25}})");
    {
        SettingsStore base(path);
        EXPECT_EQ(base.settingsOfProfile(QStringLiteral("p")).window.unfocusedDim, std::nullopt);
        write(QStringLiteral("config.json"), "{}");
        base.reload();
        EXPECT_EQ(base.settingsOfProfile(QStringLiteral("q")).window.unfocusedDim, 0.25);
    }
    // Of the command line, and out of range.
    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Colors.unfocusedDim=0.25")));
    EXPECT_EQ(SettingsStore(path, overrides).settings().window.unfocusedDim, 0.25);
    for (const double wrong : {7.0, -0.5}) {
        write(QStringLiteral("config.json"), QStringLiteral(R"({"Colors": {"unfocusedDim": %1}})").arg(wrong).toUtf8());
        SettingsStore refused(path);
        EXPECT_EQ(refused.settings().window.unfocusedDim, std::nullopt) << wrong;
        EXPECT_TRUE(mentions(refused.problems(), QStringLiteral("Colors.unfocusedDim must be a number from 0 to 1")))
            << wrong;
    }
    // Less than -1 is the default too, and no mistake.
    write(QStringLiteral("config.json"), R"({"Colors": {"unfocusedDim": -7}})");
    SettingsStore automatic(path);
    EXPECT_EQ(automatic.settings().window.unfocusedDim, std::nullopt);
    EXPECT_TRUE(automatic.problems().isEmpty());
}

// The chrome's accent settles on its own current rows, for any theme: it is
// readable on them, or it is white or black when no color is.
TEST_F(ConfigTest, TheChromeAccentIsReadableOnItsOwnRows)
{
    std::mt19937 random(1);
    const auto channel = [&](int low, int high) {
        return std::uniform_int_distribution<int>(low, high)(random);
    };
    int settled = 0;
    for (int theme = 0; theme < 2000; ++theme) {
        const int back = channel(0, 60);
        const int front = channel(150, 255);
        AfterglowVt::Rgb bg{uint8_t(back + channel(0, 20)), uint8_t(back), uint8_t(back + channel(0, 30))};
        AfterglowVt::Rgb fg{uint8_t(front), uint8_t(front - channel(0, 30)), uint8_t(front)};
        std::array<AfterglowVt::Rgb, 16> palette;
        for (AfterglowVt::Rgb& color : palette)
            color = {uint8_t(channel(0, 255)), uint8_t(channel(0, 255)), uint8_t(channel(0, 255))};
        // Every second theme is light: a light background, a dark text.
        if (theme % 2 == 1) {
            for (AfterglowVt::Rgb* c : {&bg, &fg})
                *c = {uint8_t(255 - c->r), uint8_t(255 - c->g), uint8_t(255 - c->b)};
        }
        const ThemeRoles::Roles roles = ThemeRoles::derive(fg, bg, palette);
        const QVariantMap chrome = ThemeRoles::designPalette(roles);
        const ThemeRoles::Color primary = colorOf(chrome, "primary");
        bool readable = true;
        const ThemeRoles::ChromeGrounds grounds = ThemeRoles::chromeGrounds(roles);
        for (const ThemeRoles::Color& ground : {grounds.sidebar, grounds.surface, grounds.card, grounds.field}) {
            const ThemeRoles::Color row =
                ThemeRoles::rounded(ThemeRoles::mix(ThemeRoles::rounded(ground), primary, ThemeRoles::SelectedAlpha));
            readable = readable && ThemeRoles::contrast(primary, row) >= ThemeRoles::TextContrast;
        }
        const QString written = chrome.value(QStringLiteral("primary")).toString();
        EXPECT_TRUE(readable || written == QLatin1String(roles.dark ? "#ffffff" : "#000000"))
            << "fg " << ThemeRoles::hex(ThemeRoles::fromRgb(fg)).toStdString() << " bg "
            << ThemeRoles::hex(ThemeRoles::fromRgb(bg)).toStdString() << ": primary " << written.toStdString();
        settled += readable;
    }
    // Nearly every theme has a readable accent.
    EXPECT_GT(settled, 1990);
}

// The chrome's focus comes from the theme (its cyan), is a mark of 3 to 1 on
// every ground, and stays apart from the accent and the red, for any theme:
// a light one, one with a mid-tone background, one whose cyan is its
// background, its blue or its red.
TEST_F(ConfigTest, TheChromeFocusIsReadableAndApartFromTheAccent)
{
    std::mt19937 random(7);
    const auto channel = [&](int low, int high) {
        return std::uniform_int_distribution<int>(low, high)(random);
    };
    const int themes = 1500;
    for (int theme = 0; theme < themes; ++theme) {
        const int back = channel(0, 60);
        const int front = channel(150, 255);
        AfterglowVt::Rgb bg{uint8_t(back + channel(0, 20)), uint8_t(back), uint8_t(back + channel(0, 30))};
        AfterglowVt::Rgb fg{uint8_t(front), uint8_t(front - channel(0, 30)), uint8_t(front)};
        std::array<AfterglowVt::Rgb, 16> palette;
        for (AfterglowVt::Rgb& color : palette)
            color = {uint8_t(channel(0, 255)), uint8_t(channel(0, 255)), uint8_t(channel(0, 255))};
        if (theme % 2 == 1) {
            for (AfterglowVt::Rgb* c : {&bg, &fg})
                *c = {uint8_t(255 - c->r), uint8_t(255 - c->g), uint8_t(255 - c->b)};
        }
        // A mid-tone background whose text still has 4.5:1: a dark theme
        // with white text (luminance 0.13 to 0.22), or a light theme with
        // black text (luminance 0.26 to 0.46, a mid gray).
        if (theme % 5 == 4) {
            const bool light = theme % 2 == 1;
            const auto gray = uint8_t(light ? channel(140, 180) : channel(100, 130));
            bg = {gray, gray, uint8_t(gray + channel(0, 10))};
            fg = light ? AfterglowVt::Rgb{0, 0, 0} : AfterglowVt::Rgb{255, 255, 255};
        }
        // Cyan is entry 6 and 14, blue entry 4 and 12.
        if (theme % 3 == 1)
            palette[6] = palette[14] = bg;
        else if (theme % 3 == 2)
            palette[6] = palette[14] = palette[4] = palette[12];
        // Red is entry 1 and 9: a theme whose red is its cyan.
        if (theme % 4 == 3)
            palette[1] = palette[9] = palette[6];
        const ThemeRoles::Roles roles = ThemeRoles::derive(fg, bg, palette);
        const QVariantMap chrome = ThemeRoles::designPalette(roles);
        const ThemeRoles::Color focus = colorOf(chrome, "focus");
        const ThemeRoles::ChromeGrounds g = ThemeRoles::chromeGrounds(roles);
        for (const ThemeRoles::Color& ground : {g.desktop, g.sidebar, g.surface, g.card, g.field})
            EXPECT_GE(ThemeRoles::contrast(focus, ThemeRoles::rounded(ground)), ThemeRoles::HintContrast)
                << "theme " << theme << ": focus " << ThemeRoles::hex(focus).toStdString();
        // A focused row can also be the current row: the accent at
        // SelectedAlpha over a ground. On a mid-tone dark theme with a light
        // accent, white is the most that a light focus can do there.
        const ThemeRoles::Color far = roles.dark ? ThemeRoles::Color{255, 255, 255} : ThemeRoles::Color{0, 0, 0};
        for (const ThemeRoles::Color& ground : {g.sidebar, g.surface, g.card, g.field}) {
            const ThemeRoles::Color row = ThemeRoles::rounded(
                ThemeRoles::mix(ThemeRoles::rounded(ground), colorOf(chrome, "primary"), ThemeRoles::SelectedAlpha));
            EXPECT_TRUE(ThemeRoles::contrast(focus, row) >= ThemeRoles::HintContrast
                        || (focus == far && ThemeRoles::contrast(far, row) < ThemeRoles::HintContrast))
                << "theme " << theme << ": focus " << ThemeRoles::hex(focus).toStdString() << " on a current row";
        }
        EXPECT_EQ(chrome.value(QStringLiteral("focus")), chrome.value(QStringLiteral("secondary")));
        EXPECT_EQ(chrome.value(QStringLiteral("focus")), chrome.value(QStringLiteral("brand_stop_0")));
        // The focus is apart: 3:1 on every ground of the chrome, and apart
        // from the accent and the red. It can fail only when both ends of
        // its moves, the text and white or black, fail too.
        std::vector<ThemeRoles::Color> grounds;
        for (const ThemeRoles::Color& ground : {g.desktop, g.sidebar, g.surface, g.card, g.field, roles.surfaceHi,
                                                roles.hoverBg, roles.focusedBg, roles.accentBg})
            grounds.push_back(ThemeRoles::rounded(ground));
        for (const ThemeRoles::Color& ground : {g.sidebar, g.surface, g.card, g.field})
            grounds.push_back(ThemeRoles::rounded(
                ThemeRoles::mix(ThemeRoles::rounded(ground), colorOf(chrome, "primary"), ThemeRoles::SelectedAlpha)));
        const auto apart = [&](ThemeRoles::Color c) {
            return std::ranges::all_of(grounds,
                                       [&](const ThemeRoles::Color& ground) {
                                           return ThemeRoles::contrast(c, ground) >= ThemeRoles::HintContrast;
                                       })
                && ThemeRoles::difference(c, colorOf(chrome, "primary")) >= ThemeRoles::FocusDistance
                && ThemeRoles::difference(c, colorOf(chrome, "danger")) >= ThemeRoles::FocusDistance;
        };
        if (!apart(focus)) {
            EXPECT_TRUE(!apart(colorOf(chrome, "on_surface")) && !apart(far))
                << "theme " << theme << ": focus " << ThemeRoles::hex(focus).toStdString() << " near the accent "
                << chrome.value(QStringLiteral("primary")).toString().toStdString() << " or the red "
                << chrome.value(QStringLiteral("danger")).toString().toStdString();
        }
    }
}

// A focus that must move apart from the accent moves toward the text of
// the theme first, as Theme's focus does, and not straight to white: with
// amber text, its blue falls and its red rises.
TEST_F(ConfigTest, TheChromeFocusMovesTowardTheTextFirst)
{
    std::array<AfterglowVt::Rgb, 16> palette;
    palette.fill({0x80, 0x80, 0x80});
    // The cyan (6, 14) is the blue (4, 12), so the focus starts on the accent.
    for (const std::size_t i : {4, 6, 12, 14})
        palette[i] = {0x20, 0xb0, 0xd0};
    palette[1] = palette[9] = {0xf0, 0x40, 0x40};
    const ThemeRoles::Roles roles = ThemeRoles::derive({0xff, 0xd0, 0x40}, {0x10, 0x14, 0x18}, palette);
    const QVariantMap chrome = ThemeRoles::designPalette(roles);
    const ThemeRoles::Color focus = colorOf(chrome, "focus");
    const ThemeRoles::Color start = ThemeRoles::rounded(roles.focus);
    EXPECT_GE(ThemeRoles::difference(focus, colorOf(chrome, "primary")), ThemeRoles::FocusDistance);
    EXPECT_LT(focus.b, start.b) << ThemeRoles::hex(focus).toStdString();
    EXPECT_GT(focus.r, start.r) << ThemeRoles::hex(focus).toStdString();
}

// The palette of the chrome gives its mode, so that Theme reads the role
// names of that mode: a light theme with a mid-gray background, which
// Theme's luminance rule calls dark, keeps its light grounds.
TEST_F(ConfigTest, TheChromePaletteGivesItsMode)
{
    std::array<AfterglowVt::Rgb, 16> palette;
    for (std::size_t i = 0; i < palette.size(); ++i)
        palette[i] = {uint8_t(i * 15), uint8_t(255 - i * 12), uint8_t(i * 9 + 40)};
    for (const auto& [bg, fg, dark] : std::initializer_list<std::tuple<AfterglowVt::Rgb, AfterglowVt::Rgb, bool>>{
             {{0xa0, 0xa0, 0xa0}, {0x00, 0x00, 0x00}, false},
             {{0xf5, 0xf5, 0xf0}, {0x20, 0x20, 0x20}, false},
             {{0x1e, 0x1e, 0x2e}, {0xcd, 0xd6, 0xf4}, true},
         }) {
        const ThemeRoles::Roles roles = ThemeRoles::derive(fg, bg, palette);
        const QVariantMap chrome = ThemeRoles::designPalette(roles);
        const ThemeRoles::ChromeGrounds g = ThemeRoles::chromeGrounds(roles);
        ASSERT_EQ(chrome.value(QStringLiteral("dark")).typeId(), QMetaType::Bool);
        EXPECT_EQ(chrome.value(QStringLiteral("dark")).toBool(), dark);
        const auto role = [&chrome](const char* name) {
            return chrome.value(QString::fromLatin1(name)).toString().toStdString();
        };
        const auto hex = [](ThemeRoles::Color c) {
            return ThemeRoles::hex(ThemeRoles::rounded(c)).toStdString();
        };
        EXPECT_EQ(role(dark ? "surface_container_high" : "surface_container"), hex(g.surface));
        EXPECT_EQ(role(dark ? "surface_container_highest" : "surface"), hex(g.card));
        EXPECT_EQ(role(dark ? "surface_bright" : "surface_container_highest"), hex(g.field));
    }
}

// The chrome's roles keep each text of a dialog readable on every ground it
// can sit on, for every bundled theme: the surfaces, a row under the pointer
// (hover over a surface) and the current row (the accent at the
// selectedAlpha of Phosphor.Design's Theme, 0.2, over a surface).
TEST_F(ConfigTest, TheChromeRolesOfEveryBundledThemeKeepTheTextReadable)
{
    const QStringList files =
        QDir(QStringLiteral(AFTERGLOW_THEME_DIR)).entryList({QStringLiteral("*.json")}, QDir::Files);
    ASSERT_GE(files.size(), 33);
    int checks = 0;
    for (const QString& file : files) {
        const QString name = QFileInfo(file).completeBaseName();
        SettingsStore store(
            write(name + QStringLiteral(".conf"), QStringLiteral(R"({"Colors": {"theme": "%1"}})").arg(name).toUtf8()));
        EXPECT_EQ(store.themeName(), name);
        if (store.themeName() != name)
            continue;
        const AfterglowVt::TerminalOptions& terminal = store.settings().terminal;
        const ThemeRoles::Roles roles =
            ThemeRoles::derive(terminal.defaultForeground, terminal.defaultBackground, terminal.basePalette);
        const QVariantMap palette = ThemeRoles::designPalette(roles);
        // The grounds of the chrome's dialogs, menus and bars: the roles that
        // Theme reads for the sidebar, the surface, the card and the field.
        QList<std::pair<QString, ThemeRoles::Color>> grounds;
        for (const char* role : groundRoles(roles.dark)) {
            const ThemeRoles::Color ground = colorOf(palette, role);
            const QString base = QLatin1String(role);
            grounds << std::pair{base, ground}
                    << std::pair{QStringLiteral("hover on ") + base,
                                 shownOn(palette.value(QStringLiteral("hover")).toString(), ground)}
                    << std::pair{QStringLiteral("selected on ") + base,
                                 ThemeRoles::mix(ground, colorOf(palette, "primary"), ThemeRoles::SelectedAlpha)};
        }
        for (const char* role : {"on_surface", "on_surface_variant", "primary", "danger", "success", "warning"}) {
            for (const auto& [where, ground] : std::as_const(grounds)) {
                // A ground that lies over another is drawn in whole numbers too.
                EXPECT_GE(ThemeRoles::contrast(colorOf(palette, role), ThemeRoles::rounded(ground)),
                          ThemeRoles::TextContrast)
                    << name.toStdString() << ": " << role << " "
                    << palette.value(QLatin1String(role)).toString().toStdString() << " on " << where.toStdString()
                    << " " << ThemeRoles::hex(ground).toStdString();
                ++checks;
            }
        }
        // A focus ring and the edge of a field: 3 to 1 on the surfaces. The
        // spectrum and the drop target: 3 to 1 too.
        for (const char* role : groundRoles(roles.dark)) {
            for (const char* mark :
                 {"focus", "tertiary", "brand_stop_0", "brand_stop_1", "brand_stop_2", "brand_stop_3"})
                EXPECT_GE(ThemeRoles::contrast(colorOf(palette, mark), colorOf(palette, role)),
                          ThemeRoles::HintContrast)
                    << name.toStdString() << ": " << mark << " on " << role;
        }
        // Focus and selection look different.
        EXPECT_GE(ThemeRoles::difference(colorOf(palette, "focus"), colorOf(palette, "primary")),
                  ThemeRoles::FocusDistance)
            << name.toStdString() << ": focus " << palette.value(QStringLiteral("focus")).toString().toStdString()
            << " primary " << palette.value(QStringLiteral("primary")).toString().toStdString();
        // Each ground in front is lighter.
        const ThemeRoles::ChromeGrounds g = ThemeRoles::chromeGrounds(roles);
        EXPECT_GT(ThemeRoles::luminance(g.card), ThemeRoles::luminance(g.surface)) << name.toStdString();
        EXPECT_GT(ThemeRoles::luminance(g.surface), ThemeRoles::luminance(g.desktop)) << name.toStdString();
        // Text and icons on a fill of the accent.
        EXPECT_GE(ThemeRoles::contrast(colorOf(palette, "on_primary"), colorOf(palette, "primary")),
                  ThemeRoles::TextContrast)
            << name.toStdString() << ": on_primary on primary";
    }
    EXPECT_EQ(checks, files.size() * 6 * 12);
}

TEST_F(ConfigTest, ColorSettingsTakeOklchAndLab)
{
    const QString config = write(QStringLiteral("config.json"),
                                 R"json({"Colors": {"background": "lab(10 0 0)", "foreground": "oklch(0.9 0.05 140)",
                                     "palette": ["oklch(0.5 0.1 100)", "lab(50 60 40)"], "visualBell": "oklch(0.5)"}})json");
    SettingsStore store(config);
    const Settings& s = store.settings();
    EXPECT_TRUE(same(s.terminal.defaultBackground, {27, 27, 27}));
    EXPECT_TRUE(same(s.terminal.defaultForeground, {205, 231, 199}));
    EXPECT_TRUE(same(s.terminal.basePalette[0], {113, 100, 11}));
    EXPECT_TRUE(same(s.terminal.basePalette[1], {214, 60, 55}));
    // A form that is no color is reported, as a hex value with a typo is,
    // and the default stays.
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Colors.visualBell is not a color")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(same(s.colors.visualBell, Settings{}.colors.visualBell));
}

TEST_F(ConfigTest, UserThemesComeFirstAndDeriveADivider)
{
    // The same name as a bundled theme, whose background is #1c1c1c.
    QDir().mkpath(m_home.path() + QStringLiteral("/themes"));
    write(QStringLiteral("themes/afterglow-dark"), "background = #000000\nforeground = #ffffff\n");
    const QString config = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "afterglow-dark"}})");
    SettingsStore store(config);
    const Settings& s = store.settings();
    EXPECT_TRUE(same(s.terminal.defaultBackground, {0, 0, 0}));
    // A fifth of the way from the background to the text.
    EXPECT_EQ(s.window.dividerColor, AfterglowRender::packRgba(0x33, 0x33, 0x33));
    // The popup border, halfway.
    EXPECT_EQ(s.window.popupBorderColor, AfterglowRender::packRgba(0x7f, 0x7f, 0x7f));
}

TEST_F(ConfigTest, APopupBorderComesFromTheThemeOrItsColorsOrTheConfig)
{
    auto borderOf = [&](const QByteArray& json) {
        SettingsStore store(write(QStringLiteral("config.json"), json));
        EXPECT_TRUE(store.problems().isEmpty())
            << json.toStdString() << ": " << store.problems().join(QLatin1Char('\n')).toStdString();
        return store.settings().window.popupBorderColor;
    };
    // No theme: halfway from the background to the text in use, or the user's own.
    EXPECT_EQ(borderOf("{}"), AfterglowRender::packRgba(0x7a, 0x7a, 0x7a));
    EXPECT_EQ(borderOf(R"({"Colors": {"background": "#ffffff", "foreground": "#000000"}})"),
              AfterglowRender::packRgba(0x80, 0x80, 0x80));
    EXPECT_EQ(borderOf(R"({"Colors": {"popupBorder": "#123456"}})"), AfterglowRender::packRgba(0x12, 0x34, 0x56));
    // The bundled themes set none: halfway from their background to their
    // text, not the config's.
    EXPECT_EQ(borderOf(R"({"Colors": {"theme": "afterglow-dark", "popupBorder": "#ff00ff"}})"),
              AfterglowRender::packRgba(0x7a, 0x7a, 0x7a));
    EXPECT_EQ(borderOf(R"({"Colors": {"theme": "afterglow-light"}})"), AfterglowRender::packRgba(0x91, 0x90, 0x91));
    // A theme replaces the config's, as it does the divider.
    EXPECT_EQ(borderOf(R"({"Colors": {"theme": "afterglow-light", "popupBorder": "#123456"}})"),
              AfterglowRender::packRgba(0x91, 0x90, 0x91));
    // A theme that sets one, and Ghostty and Kitty themes without one.
    QDir().mkpath(m_home.filePath(QStringLiteral("themes")));
    QDir().mkpath(m_home.filePath(QStringLiteral("ghostty/themes")));
    QDir().mkpath(m_home.filePath(QStringLiteral("kitty/themes")));
    write(QStringLiteral("themes/boxed.json"),
          R"({"background": "#000000", "foreground": "#ffffff", "popupBorder": "#ff8800"})");
    write(QStringLiteral("ghostty/themes/Night"), "background = #000000\nforeground = #c8c8c8\n");
    write(QStringLiteral("kitty/themes/Paper.conf"), "background #ffffff\nforeground #000000\n");
    EXPECT_EQ(borderOf(R"({"Colors": {"theme": "boxed"}})"), AfterglowRender::packRgba(0xff, 0x88, 0x00));
    EXPECT_EQ(borderOf(R"({"Colors": {"theme": "Night"}})"), AfterglowRender::packRgba(0x64, 0x64, 0x64));
    EXPECT_EQ(borderOf(R"({"Colors": {"theme": "Paper"}})"), AfterglowRender::packRgba(0x80, 0x80, 0x80));
    // light: and dark: pick a theme, and get its fallback. With no desktop
    // preference (no QGuiApplication here) the dark one counts.
    EXPECT_EQ(borderOf(R"({"Colors": {"theme": "light:afterglow-dark,dark:afterglow-light"}})"),
              AfterglowRender::packRgba(0x91, 0x90, 0x91));
}

TEST_F(ConfigTest, WindowColorSchemeTakesItsFiveChoices)
{
    auto schemeOf = [&](const QByteArray& json, QStringList* problems = nullptr) {
        SettingsStore store(write(QStringLiteral("config.json"), json));
        if (problems)
            *problems = store.problems();
        return store.settings().window.colorScheme;
    };
    EXPECT_EQ(schemeOf("{}"), WindowSettings::ColorScheme::Theme);
    EXPECT_EQ(schemeOf(R"({"Window": {"colorScheme": "theme"}})"), WindowSettings::ColorScheme::Theme);
    EXPECT_EQ(schemeOf(R"({"Window": {"colorScheme": "system"}})"), WindowSettings::ColorScheme::System);
    EXPECT_EQ(schemeOf(R"({"Window": {"colorScheme": "auto"}})"), WindowSettings::ColorScheme::Auto);
    EXPECT_EQ(schemeOf(R"({"Window": {"colorScheme": "DARK"}})"), WindowSettings::ColorScheme::Dark);
    EXPECT_EQ(schemeOf(R"({"Window": {"colorScheme": "light"}})"), WindowSettings::ColorScheme::Light);
    QStringList problems;
    EXPECT_EQ(schemeOf(R"({"Window": {"colorScheme": "neon"}})", &problems), WindowSettings::ColorScheme::Theme);
    EXPECT_TRUE(mentions(problems, QStringLiteral("Window.colorScheme must be one of")));
    EXPECT_FALSE(SettingsStore::profileCanSet(QStringLiteral("Window"), QStringLiteral("colorScheme")));
}

TEST_F(ConfigTest, PopupCornersAreRoundedOrSquare)
{
    auto cornersOf = [&](const QByteArray& json) {
        SettingsStore store(write(QStringLiteral("config.json"), json));
        return store.settings().window.popupCorners;
    };
    EXPECT_EQ(cornersOf("{}"), WindowSettings::PopupCorners::Rounded);
    EXPECT_EQ(cornersOf(R"({"Window": {"popupCorners": "square"}})"), WindowSettings::PopupCorners::Square);
    // A value that is not a choice keeps the default.
    EXPECT_EQ(cornersOf(R"({"Window": {"popupCorners": "pointy"}})"), WindowSettings::PopupCorners::Rounded);
}

TEST_F(ConfigTest, TheFocusFrameTakesTheColorOfTheConfigThenOfTheThemeThenTheDefault)
{
    auto windowOf = [&](const QByteArray& json) {
        SettingsStore store(write(QStringLiteral("config.json"), json));
        EXPECT_TRUE(store.problems().isEmpty())
            << json.toStdString() << ": " << store.problems().join(QLatin1Char('\n')).toStdString();
        return store.settings().window;
    };
    const auto blue = AfterglowRender::packRgba(0x3b, 0x82, 0xf6);
    const auto lightBlue = AfterglowRender::packRgba(0x25, 0x63, 0xeb);
    // Afterglow's own colors: the defaults, and its two themes.
    EXPECT_EQ(windowOf("{}").focusFrameColor, blue);
    EXPECT_EQ(windowOf(R"({"Colors": {"theme": "afterglow-dark"}})").focusFrameColor, blue);
    EXPECT_EQ(windowOf(R"({"Colors": {"theme": "afterglow-light"}})").focusFrameColor, lightBlue);
    // Written out, the default colors are still the default colors.
    EXPECT_EQ(windowOf(R"({"Colors": {"background": "#1c1c1c"}})").focusFrameColor, blue);

    // A theme without the color keeps the accent of its palette: a bundled
    // one, one of the user, one that sets a single color and so shows the
    // default ones, and one that hides a theme of Afterglow.
    QDir().mkpath(m_home.filePath(QStringLiteral("themes")));
    write(QStringLiteral("themes/own.json"), R"({"background": "#102030", "foreground": "#e0e0e0"})");
    write(QStringLiteral("themes/sparse.json"), R"({"cursor": "#ff8800"})");
    EXPECT_FALSE(windowOf(R"({"Colors": {"theme": "nord"}})").focusFrameColor);
    EXPECT_FALSE(windowOf(R"({"Colors": {"theme": "own"}})").focusFrameColor);
    EXPECT_FALSE(windowOf(R"({"Colors": {"theme": "sparse"}})").focusFrameColor);
    write(QStringLiteral("themes/afterglow-light.json"), R"({"background": "#ffffff", "foreground": "#000000"})");
    EXPECT_FALSE(windowOf(R"({"Colors": {"theme": "afterglow-light"}})").focusFrameColor);
    // So do colors that the config changes without a theme.
    EXPECT_FALSE(windowOf(R"({"Colors": {"background": "#102030"}})").focusFrameColor);
    EXPECT_FALSE(windowOf(R"({"Colors": {"foreground": "#ffffff"}})").focusFrameColor);
    QStringList palette(16, QStringLiteral("\"#336699\""));
    EXPECT_FALSE(
        windowOf(QStringLiteral(R"({"Colors": {"palette": [%1]}})").arg(palette.join(u',')).toUtf8()).focusFrameColor);

    // A theme with the color, and the config's over each of them.
    write(QStringLiteral("themes/framed.json"), R"({"background": "#000000", "focusFrame": "#ff8800"})");
    EXPECT_EQ(windowOf(R"({"Colors": {"theme": "framed"}})").focusFrameColor,
              AfterglowRender::packRgba(0xff, 0x88, 0x00));
    const auto green = AfterglowRender::packRgba(0x12, 0xc8, 0x34);
    EXPECT_EQ(windowOf(R"({"Colors": {"focusFrame": "#12c834"}})").focusFrameColor, green);
    for (const char* theme : {"afterglow-dark", "own", "framed"}) {
        const QString json = QStringLiteral(R"({"Colors": {"theme": "%1", "focusFrame": "#12c834"}})");
        EXPECT_EQ(windowOf(json.arg(QLatin1String(theme)).toUtf8()).focusFrameColor, green) << theme;
    }
    EXPECT_EQ(windowOf("{}").focusFrameWidth, 2);
    EXPECT_EQ(windowOf(R"({"Window": {"focusFrameWidth": 0}})").focusFrameWidth, 0);
    EXPECT_EQ(windowOf(R"({"Window": {"focusFrameWidth": 5}})").focusFrameWidth, 5);
}

TEST_F(ConfigTest, AThemeWhosePopupBorderChangesAppliesOnReload)
{
    const QString theme = write(QStringLiteral("theme.json"), R"({"background": "#000000", "popupBorder": "#112233"})");
    SettingsStore store(
        write(QStringLiteral("config.json"),
              QJsonDocument(QJsonObject{{QStringLiteral("Colors"), QJsonObject{{QStringLiteral("theme"), theme}}}})
                  .toJson()));
    ASSERT_EQ(store.settings().window.popupBorderColor, AfterglowRender::packRgba(0x11, 0x22, 0x33));
    int changes = 0;
    QObject::connect(&store, &SettingsStore::changed, [&](const Settings& previous) {
        ++changes;
        EXPECT_EQ(previous.window.popupBorderColor, AfterglowRender::packRgba(0x11, 0x22, 0x33));
    });
    write(QStringLiteral("theme.json"), R"({"background": "#000000", "popupBorder": "#445566"})");
    store.reload();
    EXPECT_EQ(store.settings().window.popupBorderColor, AfterglowRender::packRgba(0x44, 0x55, 0x66));
    EXPECT_EQ(changes, 1);
}

namespace {
std::optional<Theme> bundled(const char* name)
{
    QFile file(Themes::locate(QString::fromLatin1(name), Themes::searchDirs()));
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return Themes::parse(file.readAll());
}
const QByteArray DarkPlasma =
    "[Colors:View]\nBackgroundNormal=20,22,24\nForegroundNormal=230,231,232\n"
    "DecorationFocus=61,174,233\n\n[Colors:Selection]\nBackgroundNormal=30,90,150\n"
    "ForegroundNormal=250,251,252\n";
} // namespace

TEST_F(ConfigTest, KonsoleColorSchemesAreFoundByNameAfterAfterglowThemes)
{
    QDir().mkpath(m_home.filePath(QStringLiteral("data-home/konsole")));
    write(QStringLiteral("data-home/konsole/Breezy.colorscheme"),
          "[Background]\nColor=1,2,3\n[Foreground]\nColor=4,5,6\n");
    const QString config = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "Breezy"}})");
    {
        SettingsStore store(config);
        EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {1, 2, 3}));
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }
    // An Afterglow theme of the same name comes first.
    QDir().mkpath(m_home.filePath(QStringLiteral("themes")));
    write(QStringLiteral("themes/Breezy.json"), R"({"background": "#0a0b0c"})");
    SettingsStore store(config);
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {0x0a, 0x0b, 0x0c}));
}

TEST_F(ConfigTest, GhosttyAndKittyThemesAreFoundInTheirOwnDirectories)
{
    // Ghostty's user themes, the ones it ships (share/ghostty/themes, no
    // extension) and Kitty's custom themes (NAME.conf).
    QDir().mkpath(m_home.filePath(QStringLiteral("ghostty/themes")));
    QDir().mkpath(m_home.filePath(QStringLiteral("data-dirs/ghostty/themes")));
    QDir().mkpath(m_home.filePath(QStringLiteral("kitty/themes")));
    write(QStringLiteral("ghostty/themes/Mine"), "background = #010203\n");
    write(QStringLiteral("data-dirs/ghostty/themes/Shipped Night"), "background = #040506\n");
    write(QStringLiteral("kitty/themes/Paper.conf"), "background #070809\n");
    auto backgroundOf = [&](const char* theme) {
        const QString config =
            write(QStringLiteral("config.json"),
                  QJsonDocument(QJsonObject{{QStringLiteral("Colors"),
                                             QJsonObject{{QStringLiteral("theme"), QString::fromUtf8(theme)}}}})
                      .toJson());
        SettingsStore store(config);
        EXPECT_TRUE(store.problems().isEmpty())
            << theme << ": " << store.problems().join(QLatin1Char('\n')).toStdString();
        return store.settings().terminal.defaultBackground;
    };
    EXPECT_TRUE(same(backgroundOf("Mine"), {1, 2, 3}));
    EXPECT_TRUE(same(backgroundOf("Shipped Night"), {4, 5, 6}));
    EXPECT_TRUE(same(backgroundOf("Paper"), {7, 8, 9}));
}

TEST_F(ConfigTest, PlasmaThemeTakesTheDesktopColorsOverTheNamedTheme)
{
    write(QStringLiteral("kdeglobals"), DarkPlasma);
    const QString config = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "plasma:afterglow-light"}})");
    SettingsStore store(config);
    const Settings& s = store.settings();
    EXPECT_TRUE(same(s.terminal.defaultBackground, {20, 22, 24}));
    EXPECT_TRUE(same(s.terminal.defaultForeground, {230, 231, 232}));
    EXPECT_TRUE(s.terminal.selectionBackground == Rgb(30, 90, 150));
    EXPECT_TRUE(s.terminal.selectionForeground == Rgb(250, 251, 252));
    EXPECT_TRUE(s.terminal.cursorColor == Rgb(61, 174, 233));
    EXPECT_TRUE(s.terminal.cursorTextColor == Rgb(20, 22, 24));
    // The 16 colors are the named theme's.
    const auto light = bundled("afterglow-light");
    ASSERT_TRUE(light && light->palette[1]);
    EXPECT_TRUE(same(s.terminal.basePalette[1], *light->palette[1]));
    // The divider and the popup border come from the desktop's background and text.
    auto mix = [](int a, int b) {
        return a + (b - a) / 5;
    };
    EXPECT_EQ(s.window.dividerColor, AfterglowRender::packRgba(mix(20, 230), mix(22, 231), mix(24, 232)));
    auto half = [](int a, int b) {
        return a + (b - a) / 2;
    };
    EXPECT_EQ(s.window.popupBorderColor, AfterglowRender::packRgba(half(20, 230), half(22, 231), half(24, 232)));
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(store.watchedPaths().contains(m_home.filePath(QStringLiteral("kdeglobals"))));
    // Also over a theme that sets its own, picked for its own background.
    QDir().mkpath(m_home.filePath(QStringLiteral("themes")));
    write(QStringLiteral("themes/boxed.json"),
          R"({"background": "#ffffff", "divider": "#00ff00", "popupBorder": "#ff8800", "focusFrame": "#8800ff"})");
    SettingsStore boxed(write(QStringLiteral("boxed.json"), R"({"Colors": {"theme": "plasma:boxed"}})"));
    EXPECT_EQ(boxed.settings().window.dividerColor,
              AfterglowRender::packRgba(mix(20, 230), mix(22, 231), mix(24, 232)));
    EXPECT_EQ(boxed.settings().window.popupBorderColor,
              AfterglowRender::packRgba(half(20, 230), half(22, 231), half(24, 232)));
    // The focus frame does not depend on the background: the color of the theme stays.
    EXPECT_EQ(boxed.settings().window.focusFrameColor, AfterglowRender::packRgba(0x88, 0x00, 0xff));
    // The config's color wins there too, and a theme without one keeps the accent.
    SettingsStore green(
        write(QStringLiteral("green.json"), R"({"Colors": {"theme": "plasma:boxed", "focusFrame": "#12c834"}})"));
    EXPECT_EQ(green.settings().window.focusFrameColor, AfterglowRender::packRgba(0x12, 0xc8, 0x34));
    SettingsStore plain(write(QStringLiteral("plain.json"), R"({"Colors": {"theme": "plasma:nord"}})"));
    EXPECT_FALSE(plain.settings().window.focusFrameColor);
}

TEST_F(ConfigTest, PlasmaColorsReadHexValuesTheViewSectionAndTheSystemFile)
{
    // As Plasma writes it today: hex values, and the same keys in other sections.
    write(QStringLiteral("kdeglobals"),
          "[Colors:Button]\nBackgroundNormal=#ff0000\nForegroundNormal=#00ff00\n\n"
          "[Colors:View]\nBackgroundAlternate=#071C33\nBackgroundNormal=#2E4159\n"
          "DecorationFocus=#80B9FF\nForegroundNormal=#e2e2e6\n");
    // The system's file under the user's: it supplies what the user's leaves out.
    QDir().mkpath(m_home.filePath(QStringLiteral("config-dirs")));
    write(QStringLiteral("config-dirs/kdeglobals"),
          "[Colors:View]\nBackgroundNormal=1,1,1\n\n"
          "[Colors:Selection]\nBackgroundNormal=61,174,233,255\nForegroundNormal=252,252,252\n");
    const QStringList sources = Themes::plasmaSources();
    ASSERT_EQ(sources.size(), 2);
    EXPECT_EQ(sources.last(), m_home.filePath(QStringLiteral("kdeglobals")));
    const Theme theme = Themes::plasmaColors(sources);
    EXPECT_TRUE(theme.background == Rgb(0x2e, 0x41, 0x59));
    EXPECT_TRUE(theme.foreground == Rgb(0xe2, 0xe2, 0xe6));
    EXPECT_TRUE(theme.cursor == Rgb(0x80, 0xb9, 0xff));
    EXPECT_TRUE(theme.selectionBackground == Rgb(61, 174, 233));
    EXPECT_TRUE(theme.selectionForeground == Rgb(252, 252, 252));
}

// The tests run without a QGuiApplication, as afterglow mux new does: a
// color that the scheme leaves out stays the theme's, not a fixed one.
TEST_F(ConfigTest, WithoutTheDesktopPlasmaKeepsTheColorsThatTheSchemeLeavesOut)
{
    ASSERT_EQ(qobject_cast<QGuiApplication*>(QCoreApplication::instance()), nullptr);
    write(QStringLiteral("kdeglobals"), "[Colors:View]\nBackgroundNormal=10,20,30\nForegroundNormal=200,210,220\n");
    const auto light = bundled("afterglow-light");
    ASSERT_TRUE(light);
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Colors": {"theme": "plasma:afterglow-light"}})"));
    const auto& t = store.settings().terminal;
    EXPECT_TRUE(t.defaultBackground == Rgb(10, 20, 30));
    EXPECT_TRUE(t.defaultForeground == Rgb(200, 210, 220));
    EXPECT_TRUE(t.selectionBackground == light->selectionBackground);
    EXPECT_TRUE(t.cursorColor == light->cursor);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

// afterglow mux new on Plasma: the session has no desktop, so it keeps the
// built-in colors until a window shows it.
TEST_F(ConfigTest, ASessionWithNoDesktopTakesNoColorsOfPlasma)
{
    ASSERT_EQ(qobject_cast<QGuiApplication*>(QCoreApplication::instance()), nullptr);
    const Afterglow::Test::Saved desktop("XDG_CURRENT_DESKTOP", "KDE");
    write(QStringLiteral("kdeglobals"), "[Colors:View]\nBackgroundNormal=252,252,252\nForegroundNormal=35,38,41\n");
    SettingsStore store(write(QStringLiteral("config.json"), "{}"));
    EXPECT_TRUE(hasBuiltInColors(store.settings()));
    EXPECT_FALSE(store.settings().window.plasmaColors);
}

// plasma alone with a scheme that gives no background: dark, as afterglow
// mux new, which has no desktop, takes the dark side.
TEST_F(ConfigTest, PlasmaWithoutABackgroundTakesTheDarkTheme)
{
    ASSERT_EQ(qobject_cast<QGuiApplication*>(QCoreApplication::instance()), nullptr);
    const auto dark = bundled("afterglow-dark");
    ASSERT_TRUE(dark && dark->palette[4]);
    write(QStringLiteral("kdeglobals"), "[Colors:View]\nForegroundNormal=200,210,220\n");
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Colors": {"theme": "plasma"}})"));
    EXPECT_TRUE(same(store.settings().terminal.basePalette[4], *dark->palette[4]));
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, PlasmaThemeAloneTakesTheColorsOfTheSchemesBrightness)
{
    const QString config = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "plasma"}})");
    const auto dark = bundled("afterglow-dark");
    const auto light = bundled("afterglow-light");
    ASSERT_TRUE(dark && light && dark->palette[4] && light->palette[4]);
    write(QStringLiteral("kdeglobals"), DarkPlasma);
    {
        SettingsStore store(config);
        EXPECT_TRUE(same(store.settings().terminal.basePalette[4], *dark->palette[4]));
        EXPECT_EQ(store.settings().window.focusFrameColor, AfterglowRender::packRgba(0x3b, 0x82, 0xf6));
    }
    write(QStringLiteral("kdeglobals"), "[Colors:View]\nBackgroundNormal=252,252,252\nForegroundNormal=35,38,41\n");
    SettingsStore store(config);
    EXPECT_TRUE(same(store.settings().terminal.basePalette[4], *light->palette[4]));
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {252, 252, 252}));
    EXPECT_EQ(store.settings().window.focusFrameColor, AfterglowRender::packRgba(0x25, 0x63, 0xeb));
    // The watch follows the theme that was read, not another read of kdeglobals.
    const QStringList watched = store.watchedPaths();
    auto watches = [&](const QString& file) {
        return std::any_of(watched.begin(), watched.end(), [&](const QString& p) {
            return p.endsWith(file);
        });
    };
    EXPECT_TRUE(watches(QStringLiteral("/afterglow-light.json")));
    EXPECT_FALSE(watches(QStringLiteral("/afterglow-dark.json")));
    EXPECT_TRUE(watched.contains(m_home.filePath(QStringLiteral("kdeglobals"))));
}

TEST_F(ConfigTest, PlasmaThemeFollowsAChangedColorScheme)
{
    const auto app = watchApplication();
    write(QStringLiteral("kdeglobals"), DarkPlasma);
    const QString config = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "plasma:afterglow-dark"}})");
    SettingsStore store(config);
    ASSERT_TRUE(same(store.settings().terminal.defaultBackground, {20, 22, 24}));
    // Plasma rewrites kdeglobals when the user picks another scheme.
    QSaveFile file(m_home.filePath(QStringLiteral("kdeglobals")));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("[Colors:View]\nBackgroundNormal=1,2,3\nForegroundNormal=200,200,200\n");
    ASSERT_TRUE(file.commit());
    QElapsedTimer timer;
    timer.start();
    while (!same(store.settings().terminal.defaultBackground, {1, 2, 3}) && timer.elapsed() < 2500) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {1, 2, 3}));
}

TEST_F(ConfigTest, PlasmaThemeRereadsTheColorsOnANewApplicationPalette)
{
    const auto app = watchApplication();
    write(QStringLiteral("kdeglobals"), DarkPlasma);
    const QString config = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "plasma:afterglow-dark"}})");
    SettingsStore store(config);
    ASSERT_TRUE(same(store.settings().terminal.defaultBackground, {20, 22, 24}));
    // Before the file watcher's debounce: only the palette event reads it now.
    write(QStringLiteral("kdeglobals"), "[Colors:View]\nBackgroundNormal=7,8,9\nForegroundNormal=200,200,200\n");
    QEvent event(QEvent::ApplicationPaletteChange);
    QCoreApplication::sendEvent(QCoreApplication::instance(), &event);
    QCoreApplication::processEvents();
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {7, 8, 9}));
}

TEST_F(ConfigTest, TheDesktopEventsOfOneChangeReadOnce)
{
    const auto app = watchApplication();
    write(QStringLiteral("kdeglobals"), DarkPlasma);
    // A plasma theme and the desktop font: both kinds of event pass the filter.
    const QString config = write(QStringLiteral("config.json"), R"({"Colors": {"theme": "plasma:afterglow-dark"}})");
    SettingsStore store(config);
    ASSERT_TRUE(same(store.settings().terminal.defaultBackground, {20, 22, 24}));
    int changes = 0;
    QObject::connect(&store, &SettingsStore::changed, &store, [&] {
        ++changes;
    });
    QEvent palette(QEvent::ApplicationPaletteChange);
    QEvent font(QEvent::ApplicationFontChange);
    // Qt delivers a desktop change as several events in a row. The read
    // waits until they are all delivered.
    write(QStringLiteral("kdeglobals"), "[Colors:View]\nBackgroundNormal=7,8,9\nForegroundNormal=200,200,200\n");
    QCoreApplication::sendEvent(QCoreApplication::instance(), &palette);
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {20, 22, 24}));
    write(QStringLiteral("kdeglobals"), "[Colors:View]\nBackgroundNormal=1,2,3\nForegroundNormal=200,200,200\n");
    QCoreApplication::sendEvent(QCoreApplication::instance(), &font);
    QCoreApplication::sendEvent(QCoreApplication::instance(), &palette);
    QCoreApplication::processEvents();
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {1, 2, 3}));
    EXPECT_EQ(changes, 1);
    // An event after the read queues the next one.
    write(QStringLiteral("kdeglobals"), "[Colors:View]\nBackgroundNormal=4,5,6\nForegroundNormal=200,200,200\n");
    QCoreApplication::sendEvent(QCoreApplication::instance(), &palette);
    QCoreApplication::processEvents();
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {4, 5, 6}));
    EXPECT_EQ(changes, 2);
}

TEST_F(ConfigTest, MissingThemeKeepsTheConfigsColours)
{
    const QString config =
        write(QStringLiteral("config.json"), R"({"Colors": {"theme": "no-such-theme", "background": "#123456"}})");
    SettingsStore store(config);
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {0x12, 0x34, 0x56}));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("no-such-theme")));
}

TEST_F(ConfigTest, ReadsFontColorTerminalAndWindowSettings)
{
    const QString config = write(QStringLiteral("config.json"), R"({
        "Font": {"fallbackFamilies": ["Symbols Nerd Font", ""], "cellHeight": 1.2, "cellWidth": 3},
        "Colors": {"cursorText": "#010203", "selectionForeground": "#ffffff", "boldIsBright": true, "minimumContrast": 4.5},
        "Terminal": {"env": {"EDITOR": "nvim", "BAD=KEY": "x"}, "wordSeparators": " ,", "scrollLines": 5,
                     "confirmClose": false, "hideMouseWhileTyping": true},
        "Window": {"workingDirectory": "home", "startMode": "MAXIMIZED", "decorations": false, "tabBar": "sometimes", "tabBarHeight": 64,
                   "scrollbar": "always", "scrollbarHideDelay": 60000, "scrollbarWidth": 4, "resizeStepCells": 1},
        "Animation": {"splitCurve": " 0.2,0,0,1 ", "splitDuration": 16}
    })");
    SettingsStore store(config);
    const Settings& s = store.settings();
    ASSERT_EQ(s.font.fallbackFamilies.size(), 1u);
    EXPECT_EQ(s.font.fallbackFamilies[0], "Symbols Nerd Font");
    EXPECT_FLOAT_EQ(s.font.cellHeightScale, 1.2f);
    EXPECT_FLOAT_EQ(s.font.cellWidthScale, 3.0f);
    EXPECT_TRUE(s.terminal.cursorTextColor == Rgb(1, 2, 3));
    EXPECT_TRUE(s.terminal.selectionForeground == Rgb(0xff, 0xff, 0xff));
    EXPECT_FALSE(s.terminal.selectionBackground.has_value());
    EXPECT_TRUE(s.terminal.boldIsBright);
    EXPECT_DOUBLE_EQ(s.terminal.minimumContrast, 4.5);
    ASSERT_EQ(s.environment.size(), 1u);
    EXPECT_EQ(s.environment[0].first, "EDITOR");
    EXPECT_EQ(s.environment[0].second, "nvim");
    EXPECT_EQ(s.terminal.wordBoundaries, U" ,");
    EXPECT_EQ(s.scrollLines, 5);
    EXPECT_FALSE(s.confirmClose);
    EXPECT_TRUE(s.hideMouseWhileTyping);
    EXPECT_EQ(s.window.workingDirectory, QStringLiteral("home"));
    EXPECT_EQ(s.window.startMode, WindowSettings::StartMode::Maximized);
    EXPECT_FALSE(s.window.decorations);
    EXPECT_EQ(s.window.tabBar, WindowSettings::TabBar::Auto); // not a choice: the default
    EXPECT_EQ(s.window.scrollbar, WindowSettings::Scrollbar::Always);
    EXPECT_EQ(s.window.scrollbarHideDelay, 60000);
    EXPECT_EQ(s.window.scrollbarWidth, 4);
    EXPECT_EQ(s.window.tabBarHeight, 64);
    EXPECT_EQ(WindowSettings{}.tabBarHeight, 38);
    EXPECT_EQ(WindowSettings{}.scrollbarWidth, 12);
    EXPECT_EQ(s.window.resizeStepCells, 1);
    EXPECT_EQ(WindowSettings{}.resizeStepCells, 2);
    const QString frame = write(QStringLiteral("frame.json"), R"({"Window": {"focusFrameWidth": 20}})");
    EXPECT_EQ(SettingsStore(frame).settings().window.focusFrameWidth, WindowSettings::MaxFocusFrameWidth);
    const QString steps = write(QStringLiteral("steps.json"), R"({"Window": {"resizeStepCells": 5}})");
    EXPECT_EQ(SettingsStore(steps).settings().window.resizeStepCells, 5);
    const QString far = write(QStringLiteral("far.json"), R"({"Window": {"resizeStepCells": 10000}})");
    EXPECT_EQ(SettingsStore(far).settings().window.resizeStepCells, WindowSettings::MaxResizeStepCells);
    EXPECT_EQ(s.animation.splitCurve, QStringLiteral("0.2,0,0,1"));
    EXPECT_EQ(s.animation.splitDuration, 16);
}

TEST(Keybinds, TextBindingsSendTheirBytes)
{
    EXPECT_EQ(Keybinds::unescape(QStringLiteral("\\x1b\\r")), QByteArray("\x1b\r"));
    EXPECT_EQ(Keybinds::unescape(QStringLiteral("a\\e[A\\t\\\\\\u00e9")), QByteArray("a\x1b[A\t\\\xc3\xa9"));
    EXPECT_TRUE(Keybinds::unescape(QStringLiteral("\\q")).isEmpty());
    EXPECT_TRUE(Keybinds::unescape(QStringLiteral("\\x1")).isEmpty());

    QStringList errors;
    const Keybinds kb = Keybinds::fromMap({{QStringLiteral("text:\\x1b\\r"), QStringLiteral("Shift+Return")},
                                           {QStringLiteral("text:\\z"), QStringLiteral("Ctrl+Return")}},
                                          &errors);
    EXPECT_EQ(errors.size(), 1); // the malformed one
    const QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::ShiftModifier);
    EXPECT_EQ(kb.matchText(&press), QByteArray("\x1b\r"));
    EXPECT_EQ(kb.match(&press), Action::None);
}

TEST_F(ConfigTest, ReadsWhatClosingTheWindowOfASessionDoes)
{
    EXPECT_EQ(MuxSettings{}.onClose, MuxSettings::Close::Kill);
    {
        SettingsStore store(write(QStringLiteral("detach.json"), R"({"Mux": {"onClose": "detach"}})"));
        EXPECT_EQ(store.settings().mux.onClose, MuxSettings::Close::Detach);
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }
    // Not a choice: the default, and the problem says so.
    SettingsStore store(write(QStringLiteral("other.json"), R"({"Mux": {"onClose": "keep"}})"));
    EXPECT_EQ(store.settings().mux.onClose, MuxSettings::Close::Kill);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Mux.onClose must be one of")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, ReadsTheEventQueueOfASessionWithinTheDaemonsBounds)
{
    // The daemon's default, for an attach that passes none.
    EXPECT_EQ(std::int64_t(MuxSettings{}.eventQueue), AfterglowMux::DefaultEventQueue);
    // The bounds are the daemon's: every value of the setting is one that an
    // attach call may pass.
    const auto key = [](const char* group, const char* name) {
        return SettingsStore::reference()
            .value(QStringLiteral("groups"))
            .toObject()
            .value(QLatin1String(group))
            .toObject()
            .value(QLatin1String(name))
            .toObject();
    };
    const auto queue = key("Mux", "eventQueue");
    EXPECT_EQ(std::int64_t(queue.value(QStringLiteral("minimum")).toInt()) << 20, AfterglowMux::MinEventQueue);
    EXPECT_EQ(std::int64_t(queue.value(QStringLiteral("maximum")).toInt()) << 20, AfterglowMux::MaxEventQueue);
    // The other settings that a session takes: a range past the daemon's
    // bound would make it refuse the settings of every window.
    EXPECT_EQ(key("Terminal", "scrollback").value(QStringLiteral("maximum")).toInteger(), AfterglowMux::MaxScrollback);
    EXPECT_EQ(key("Colors", "minimumContrast").value(QStringLiteral("minimum")).toDouble(), AfterglowMux::MinContrast);
    EXPECT_EQ(key("Colors", "minimumContrast").value(QStringLiteral("maximum")).toDouble(), AfterglowMux::MaxContrast);
    EXPECT_EQ(key("Graphics", "quota").value(QStringLiteral("maximum")).toInteger() << 20,
              AfterglowMux::MaxGraphicsQuota);
    EXPECT_EQ(key("Control", "eventInterval").value(QStringLiteral("minimum")).toInteger(), 0);
    EXPECT_EQ(key("Control", "eventInterval").value(QStringLiteral("maximum")).toInteger(),
              AfterglowMux::MaxEventInterval);
    // A session that no window showed follows the Control settings of the
    // afterglow mux new or afterglow mcp that started it: the same defaults.
    const AfterglowMux::ControlOptions daemon;
    const ControlSettings control;
    EXPECT_EQ(daemon.enabled, control.enabled);
    EXPECT_EQ(daemon.allowReadText, control.allowReadText);
    EXPECT_EQ(daemon.eventInterval, control.eventInterval);
    EXPECT_EQ(daemon.allowAdopt, control.allowAdopt);
    for (const auto& [given, expected] : std::vector<std::pair<int, std::size_t>>{{16, 16}, {1, 1}, {64, 64}}) {
        SettingsStore store(
            write(QStringLiteral("queue.json"), QStringLiteral(R"({"Mux": {"eventQueue": %1}})").arg(given).toUtf8()));
        EXPECT_EQ(store.settings().mux.eventQueue, expected << 20) << given;
    }
}

// The history rows that a window keeps of a session pane: what its attach
// names, at most Terminal.scrollback, within the bound of an attach.
TEST_F(ConfigTest, ReadsTheWindowHistoryOfASession)
{
    EXPECT_EQ(MuxSettings{}.windowHistory, 5000);
    const QJsonObject key = SettingsStore::reference()
                                .value(QStringLiteral("groups"))
                                .toObject()
                                .value(QStringLiteral("Mux"))
                                .toObject()
                                .value(QStringLiteral("windowHistory"))
                                .toObject();
    EXPECT_EQ(key.value(QStringLiteral("default")).toInt(), MuxSettings{}.windowHistory);
    EXPECT_EQ(key.value(QStringLiteral("maximum")).toInteger(), AfterglowMux::MaxHistory);
    for (const auto& [given, scrollback, expected] :
         std::vector<std::tuple<int, int, std::size_t>>{{1000, 10000, 1000}, {20000, 10000, 10000}, {0, 10000, 0}}) {
        SettingsStore store(write(QStringLiteral("window.json"),
                                  QStringLiteral(R"({"Mux": {"windowHistory": %1}, "Terminal": {"scrollback": %2}})")
                                      .arg(given)
                                      .arg(scrollback)
                                      .toUtf8()));
        const Settings& settings = store.settings();
        EXPECT_EQ(settings.mux.windowRows(settings.terminal.maxScrollback), expected) << given;
    }
}

// How long a session pane waits for the pages of the rows that its view
// shows: the default in one place, and the bounds of the schema.
TEST_F(ConfigTest, ReadsTheHistoryWaitOfASession)
{
    EXPECT_EQ(MuxSettings{}.historyWait, 50);
    const QJsonObject key = SettingsStore::reference()
                                .value(QStringLiteral("groups"))
                                .toObject()
                                .value(QStringLiteral("Mux"))
                                .toObject()
                                .value(QStringLiteral("historyWait"))
                                .toObject();
    EXPECT_EQ(key.value(QStringLiteral("default")).toInt(), MuxSettings{}.historyWait);
    EXPECT_EQ(key.value(QStringLiteral("maximum")).toInt(), 1000);
    for (const auto& [given, expected] : std::vector<std::pair<int, int>>{{0, 0}, {200, 200}, {1000, 1000}}) {
        SettingsStore store(
            write(QStringLiteral("wait.json"), QStringLiteral(R"({"Mux": {"historyWait": %1}})").arg(given).toUtf8()));
        EXPECT_EQ(store.settings().mux.historyWait, expected) << given;
    }
}

// The notifications that a pane of a session keeps while no window shows
// it: the daemon's default and bounds, which it checks in the settings of a
// window.
TEST_F(ConfigTest, ReadsTheKeptNotificationsOfASessionWithinTheDaemonsBounds)
{
    EXPECT_EQ(std::int64_t(MuxSettings{}.keptNotifications), AfterglowMux::DefaultKeptNotifications);
    EXPECT_EQ(AfterglowMux::SessionSettings{}.keptNotifications, MuxSettings{}.keptNotifications);
    const QJsonObject kept = SettingsStore::reference()
                                 .value(QStringLiteral("groups"))
                                 .toObject()
                                 .value(QStringLiteral("Mux"))
                                 .toObject()
                                 .value(QStringLiteral("keptNotifications"))
                                 .toObject();
    EXPECT_EQ(kept.value(QStringLiteral("minimum")).toInteger(), 0);
    EXPECT_EQ(kept.value(QStringLiteral("maximum")).toInteger(), AfterglowMux::MaxKeptNotifications);
    for (const auto& [given, expected] : std::vector<std::pair<int, int>>{{3, 3}, {0, 0}, {100, 100}}) {
        SettingsStore store(write(QStringLiteral("kept.json"),
                                  QStringLiteral(R"({"Mux": {"keptNotifications": %1}})").arg(given).toUtf8()));
        EXPECT_EQ(store.settings().mux.keptNotifications, expected) << given;
    }
}

// How long a start of the daemon waits for its answer: the daemon's default
// in seconds, and the bounds of the store.
TEST_F(ConfigTest, ReadsTheStartWaitOfTheDaemonWithinItsBounds)
{
    EXPECT_EQ(std::chrono::milliseconds(std::chrono::seconds(MuxSettings{}.startTimeout)),
              AfterglowMux::DefaultStartWait);
    for (const auto& [given, expected] : std::vector<std::pair<int, int>>{{30, 30}, {1, 1}, {120, 120}}) {
        SettingsStore store(write(QStringLiteral("start.json"),
                                  QStringLiteral(R"({"Mux": {"startTimeout": %1}})").arg(given).toUtf8()));
        EXPECT_EQ(store.settings().mux.startTimeout, expected) << given;
    }
}

// The badge of an agent session: "agent" with no color of its own by
// default (the window then takes color13 of the palette), the user's text
// and color, and no badge for an empty text.
TEST_F(ConfigTest, ReadsTheBadgeOfAnAgentSession)
{
    SettingsStore defaults(write(QStringLiteral("agent-default.json"), "{}"));
    EXPECT_EQ(defaults.settings().mux.agentLabel, QStringLiteral("agent"));
    EXPECT_FALSE(defaults.settings().mux.agentColor);
    SettingsStore given(
        write(QStringLiteral("agent.json"), R"({"Mux": {"agentLabel": "claude", "agentColor": "#102030"}})"));
    EXPECT_EQ(given.settings().mux.agentLabel, QStringLiteral("claude"));
    ASSERT_TRUE(given.settings().mux.agentColor);
    EXPECT_EQ(*given.settings().mux.agentColor, (AfterglowVt::Rgb{0x10, 0x20, 0x30}));
    EXPECT_TRUE(given.problems().isEmpty()) << given.problems().join(QLatin1Char('\n')).toStdString();
    SettingsStore none(write(QStringLiteral("agent-none.json"), R"({"Mux": {"agentLabel": ""}})"));
    EXPECT_EQ(none.settings().mux.agentLabel, QString());
}

// The session's name in the window title: on by default, and off.
TEST_F(ConfigTest, ReadsWhetherTheTitleNamesTheSession)
{
    SettingsStore defaults(write(QStringLiteral("title-default.json"), "{}"));
    EXPECT_TRUE(defaults.settings().mux.sessionInTitle);
    SettingsStore off(write(QStringLiteral("title-off.json"), R"({"Mux": {"sessionInTitle": false}})"));
    EXPECT_FALSE(off.settings().mux.sessionInTitle);
    EXPECT_TRUE(off.problems().isEmpty()) << off.problems().join(QLatin1Char('\n')).toStdString();
}

// A color that is none: the default, and a problem that says so, as for the
// colors of Colors.
TEST_F(ConfigTest, ReportsAnAgentColorThatIsNoColor)
{
    SettingsStore store(write(QStringLiteral("agent-color.json"), R"({"Mux": {"agentColor": "not-a-color"}})"));
    EXPECT_FALSE(store.settings().mux.agentColor);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Mux.agentColor is not a color")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
}

// One line in the tab bar and the title: the label loses its spaces at the
// ends and its control characters, and is cut at MaxAgentLabel with a
// problem that says so.
TEST_F(ConfigTest, KeepsTheAgentLabelToOneShortLine)
{
    SettingsStore spaced(
        write(QStringLiteral("agent-spaced.json"), "{\"Mux\": {\"agentLabel\": \"  ai\\u001b[31m\\u0007bot\\t \"}}"));
    EXPECT_EQ(spaced.settings().mux.agentLabel, QStringLiteral("ai[31mbot"));
    EXPECT_TRUE(spaced.problems().isEmpty()) << spaced.problems().join(QLatin1Char('\n')).toStdString();
    const QString exact(MuxSettings::MaxAgentLabel, QLatin1Char('a'));
    SettingsStore fits(write(QStringLiteral("agent-fits.json"),
                             QStringLiteral(R"({"Mux": {"agentLabel": "%1"}})").arg(exact).toUtf8()));
    EXPECT_EQ(fits.settings().mux.agentLabel, exact);
    EXPECT_TRUE(fits.problems().isEmpty());
    SettingsStore longer(write(QStringLiteral("agent-long.json"),
                               QStringLiteral(R"({"Mux": {"agentLabel": "%1b"}})").arg(exact).toUtf8()));
    EXPECT_EQ(longer.settings().mux.agentLabel, exact);
    EXPECT_TRUE(
        mentions(longer.problems(),
                 QStringLiteral("Mux.agentLabel is longer than %1 UTF-16 units").arg(MuxSettings::MaxAgentLabel)))
        << longer.problems().join(QLatin1Char('\n')).toStdString();
}

// Control.allowAdopt: off by default, and on when the user says so.
TEST_F(ConfigTest, ReadsWhetherAnAgentCanAdoptASession)
{
    SettingsStore defaults(write(QStringLiteral("adopt-default.json"), "{}"));
    EXPECT_FALSE(defaults.settings().control.allowAdopt);
    SettingsStore given(write(QStringLiteral("adopt.json"), R"({"Control": {"allowAdopt": true}})"));
    EXPECT_TRUE(given.settings().control.allowAdopt);
}

// The settings of afterglow mcp: the defaults, the user's values, and the
// bounds of each number.
TEST_F(ConfigTest, ReadsTheSettingsOfTheMcpServer)
{
    SettingsStore defaults(write(QStringLiteral("mcp-default.json"), "{}"));
    const McpSettings& d = defaults.settings().mcp;
    EXPECT_EQ(d.waitTimeout, 120000);
    EXPECT_EQ(d.maxWaitTimeout, 3600000);
    EXPECT_EQ(d.outputLimit, 65536);
    EXPECT_EQ(d.tailLines, 200);
    EXPECT_EQ(d.screenshotMaxSize, 2048);
    EXPECT_TRUE(d.endSessionOnExit);
    SettingsStore given(write(QStringLiteral("mcp.json"),
                              R"({"Mcp": {"waitTimeout": 5000, "maxWaitTimeout": 60000, "outputLimit": 4096,
                                          "tailLines": 10, "screenshotMaxSize": 512, "endSessionOnExit": false}})"));
    const McpSettings& g = given.settings().mcp;
    EXPECT_EQ(g.waitTimeout, 5000);
    EXPECT_EQ(g.maxWaitTimeout, 60000);
    EXPECT_EQ(g.outputLimit, 4096);
    EXPECT_EQ(g.tailLines, 10);
    EXPECT_EQ(g.screenshotMaxSize, 512);
    EXPECT_FALSE(g.endSessionOnExit);
    SettingsStore low(
        write(QStringLiteral("mcp-low.json"),
              R"({"Mcp": {"waitTimeout": 1000, "maxWaitTimeout": 1000, "outputLimit": 1024, "tailLines": 1,
                                        "screenshotMaxSize": 64}})"));
    EXPECT_EQ(low.settings().mcp.waitTimeout, McpSettings::MinTimeout);
    EXPECT_EQ(low.settings().mcp.maxWaitTimeout, McpSettings::MinTimeout);
    EXPECT_EQ(low.settings().mcp.outputLimit, McpSettings::MinOutputLimit);
    EXPECT_EQ(low.settings().mcp.tailLines, 1);
    EXPECT_EQ(low.settings().mcp.screenshotMaxSize, McpSettings::MinScreenshotSize);
    SettingsStore high(write(QStringLiteral("mcp-high.json"),
                             R"({"Mcp": {"waitTimeout": 86400000, "maxWaitTimeout": 86400000,
                                         "outputLimit": 1048576, "tailLines": 1000000,
                                         "screenshotMaxSize": 16384}})"));
    EXPECT_EQ(high.settings().mcp.waitTimeout, McpSettings::MaxTimeout);
    EXPECT_EQ(high.settings().mcp.maxWaitTimeout, McpSettings::MaxTimeout);
    EXPECT_EQ(high.settings().mcp.outputLimit, McpSettings::MaxOutputLimit);
    EXPECT_EQ(high.settings().mcp.tailLines, McpSettings::MaxTailLines);
    EXPECT_EQ(high.settings().mcp.screenshotMaxSize, McpSettings::MaxScreenshotSize);
    // The time of a call that gives none is at most the longest that one
    // can ask for, for every tool that waits.
    SettingsStore capped(
        write(QStringLiteral("mcp-capped.json"), R"({"Mcp": {"waitTimeout": 600000, "maxWaitTimeout": 60000}})"));
    EXPECT_EQ(capped.settings().mcp.waitTimeout, 60000);
    EXPECT_EQ(capped.settings().mcp.maxWaitTimeout, 60000);
}

// The variables that a session takes from Afterglow: tmux 3.8's without
// MSYSTEM, WINDOWID and the XDG_ desktop names, or the user's names, without
// the ones that are not variable names or that Afterglow keeps for itself.
TEST_F(ConfigTest, ReadsTheVariablesThatASessionUpdates)
{
    EXPECT_EQ(
        MuxSettings{}.updateEnvironment,
        (QStringList{QStringLiteral("DISPLAY"), QStringLiteral("WAYLAND_DISPLAY"), QStringLiteral("XAUTHORITY"),
                     QStringLiteral("SSH_AUTH_SOCK"), QStringLiteral("SSH_AGENT_PID"), QStringLiteral("SSH_CONNECTION"),
                     QStringLiteral("SSH_ASKPASS"), QStringLiteral("KRB5CCNAME")}));
    SettingsStore store(
        write(QStringLiteral("environment.json"),
              R"({"Mux": {"updateEnvironment": ["GPG_AGENT_INFO", "BAD NAME", "AFTERGLOW_SOCKET", "GPG_AGENT_INFO",
                                                                "_X1", "AFTERGLOW_MINE", "TERM", "AFTERGLOW_SHELL_INTEGRATION"]}})"));
    // AFTERGLOW_SHELL_INTEGRATION is the user's, as in Terminal.env.
    EXPECT_EQ(store.settings().mux.updateEnvironment,
              (QStringList{QStringLiteral("GPG_AGENT_INFO"), QStringLiteral("_X1"),
                           QStringLiteral("AFTERGLOW_SHELL_INTEGRATION")}));
    const std::string problems = store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("BAD NAME, which is not a variable name"))) << problems;
    // A name that Afterglow sets gets the reason of Terminal.env; another
    // name of its prefix, the prefix.
    EXPECT_TRUE(mentions(store.problems(),
                         QStringLiteral("AFTERGLOW_SOCKET, which is not used. Afterglow sets it for each pane")))
        << problems;
    EXPECT_TRUE(mentions(
        store.problems(),
        QStringLiteral("AFTERGLOW_MINE, which is not used. Afterglow keeps the names that start with AFTERGLOW_")))
        << problems;
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("TERM, which is not used. Use Terminal.term"))) << problems;
    SettingsStore none(write(QStringLiteral("none.json"), R"({"Mux": {"updateEnvironment": []}})"));
    EXPECT_TRUE(none.settings().mux.updateEnvironment.isEmpty());
}

// The daemon refuses the settings of a window that name more variables: the
// read keeps the first ones, and a duplicate does not count.
TEST_F(ConfigTest, KeepsTheVariablesOfASessionWithinTheDaemonsBound)
{
    const int most = int(AfterglowMux::MaxUpdatedVariables);
    QJsonArray names{QStringLiteral("V0")};
    for (int i = 0; i <= most; ++i)
        names.append(QStringLiteral("V%1").arg(i));
    const QJsonObject config{{QStringLiteral("Mux"), QJsonObject{{QStringLiteral("updateEnvironment"), names}}}};
    SettingsStore store(write(QStringLiteral("many.json"), QJsonDocument(config).toJson()));
    const QStringList& kept = store.settings().mux.updateEnvironment;
    ASSERT_EQ(kept.size(), most);
    EXPECT_EQ(kept.first(), QStringLiteral("V0"));
    EXPECT_EQ(kept.last(), QStringLiteral("V%1").arg(most - 1));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("names more than %1 variables").arg(most)))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    // At the bound: every name, and no problem.
    names.removeLast();
    SettingsStore full(write(
        QStringLiteral("full.json"),
        QJsonDocument(QJsonObject{{QStringLiteral("Mux"), QJsonObject{{QStringLiteral("updateEnvironment"), names}}}})
            .toJson()));
    EXPECT_EQ(full.settings().mux.updateEnvironment.size(), most);
    EXPECT_TRUE(full.problems().isEmpty()) << full.problems().join(QLatin1Char('\n')).toStdString();
}

// The systemd scope of each pane, and its memory limit, which the sessions
// follow too.
TEST_F(ConfigTest, ReadsThePaneScopes)
{
    const Settings defaults;
    EXPECT_TRUE(defaults.paneScopes);
    EXPECT_EQ(defaults.paneMemoryMax, 0);
    {
        SettingsStore store(
            write(QStringLiteral("scopes.json"), R"({"Terminal": {"paneScopes": false, "paneMemoryMax": 4096}})"));
        EXPECT_FALSE(store.settings().paneScopes);
        EXPECT_EQ(store.settings().paneMemoryMax, 4096);
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }
    {
        // 0 to 1 TiB in MiB.
        SettingsStore store(write(QStringLiteral("scopes.json"), R"({"Terminal": {"paneMemoryMax": 0}})"));
        EXPECT_EQ(store.settings().paneMemoryMax, 0);
    }
    SettingsStore store(write(QStringLiteral("scopes.json"), R"({"Terminal": {"paneMemoryMax": 1048576}})"));
    EXPECT_EQ(store.settings().paneMemoryMax, 1048576);
}

// The restore of the windows after a logout: off by default, as in kitty,
// and the rows of history that each pane saves.
TEST_F(ConfigTest, ReadsTheRestoreAfterALogout)
{
    const Settings defaults;
    EXPECT_FALSE(defaults.window.restoreAfterLogout);
    EXPECT_EQ(defaults.window.restoreScrollback, 10000);
    {
        SettingsStore store(write(QStringLiteral("restore.json"),
                                  R"({"Window": {"restoreAfterLogout": true, "restoreScrollback": 0}})"));
        EXPECT_TRUE(store.settings().window.restoreAfterLogout);
        EXPECT_EQ(store.settings().window.restoreScrollback, 0);
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }
    SettingsStore store(write(QStringLiteral("restore.json"), R"({"Window": {"restoreScrollback": 1000000}})"));
    EXPECT_EQ(store.settings().window.restoreScrollback, 1000000);
}

// How a session of another host is reached: the program that ssh runs there,
// the wait for a sign-in and the life of Afterglow's own ssh master.
TEST_F(ConfigTest, ReadsHowASessionOfAnotherHostIsReached)
{
    const Settings defaults;
    EXPECT_EQ(defaults.mux.remoteCommand, QStringLiteral("aglow-mux"));
    EXPECT_EQ(defaults.mux.signInTimeout, 120);
    EXPECT_EQ(defaults.sshControlPersist, 10);
    {
        SettingsStore store(write(QStringLiteral("remote.json"),
                                  R"({"Mux": {"remoteCommand": " /opt/aglow/bin/aglow-mux ", "signInTimeout": 30},
                                      "Terminal": {"sshControlPersist": 60}})"));
        EXPECT_EQ(store.settings().mux.remoteCommand, QStringLiteral("/opt/aglow/bin/aglow-mux"));
        EXPECT_EQ(store.settings().mux.signInTimeout, 30);
        EXPECT_EQ(store.settings().sshControlPersist, 60);
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }
    {
        // The least of each, and an empty program is the default: never a
        // command without a program.
        SettingsStore store(
            write(QStringLiteral("remote.json"),
                  R"({"Mux": {"remoteCommand": "  ", "signInTimeout": 5}, "Terminal": {"sshControlPersist": 1}})"));
        EXPECT_EQ(store.settings().mux.remoteCommand, QStringLiteral("aglow-mux"));
        EXPECT_EQ(store.settings().mux.signInTimeout, 5);
        EXPECT_EQ(store.settings().sshControlPersist, 1);
    }
    SettingsStore store(write(QStringLiteral("remote.json"),
                              R"({"Mux": {"signInTimeout": 600}, "Terminal": {"sshControlPersist": 3600}})"));
    EXPECT_EQ(store.settings().mux.signInTimeout, 600);
    EXPECT_EQ(store.settings().sshControlPersist, 3600);
}

// A file that means to turn scripts or the control socket off, and says it
// wrongly, turns them off: they fail closed.
TEST_F(ConfigTest, ScriptsAndControlStayOffForAValueThatIsNotABoolean)
{
    for (const char* json : {R"({"Scripts": {"enabled": "disabled"}, "Control": {"enabled": "False "}})",
                             R"({"Scripts": false, "Control": 0})"}) {
        SCOPED_TRACE(json);
        SettingsStore store(write(QStringLiteral("off.json"), json));
        EXPECT_FALSE(store.settings().scripts);
        EXPECT_FALSE(store.settings().control.enabled);
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Scripts")))
            << store.problems().join(QLatin1Char('\n')).toStdString();
    }
    {
        SettingsStore store(
            write(QStringLiteral("off.json"), R"({"Scripts": {"enabled": "no way"}, "Control": {"enabled": 7}})"));
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Scripts.enabled must be true or false. It is off now")));
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Control.enabled must be true or false. It is off now")));
    }
    {
        SettingsStore store(write(QStringLiteral("off.json"), R"({"Scripts": false})"));
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Scripts must be an object of settings. It is off now")))
            << store.problems().join(QLatin1Char('\n')).toStdString();
    }
    // A command-line override still wins, over a bad value and over a group
    // that is no object.
    for (const char* json : {R"({"Scripts": {"enabled": "no way"}})", R"({"Scripts": false})"}) {
        SettingsStore store(write(QStringLiteral("off.json"), json),
                            QJsonObject{{QStringLiteral("Scripts"), QJsonObject{{QStringLiteral("enabled"), true}}}});
        EXPECT_TRUE(store.settings().scripts) << json;
    }
    // A valid false stays false, with no problem.
    SettingsStore store(write(QStringLiteral("off.json"), R"({"Scripts": {"enabled": false}})"));
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, LinkSchemesThatAreNoSchemeAreReported)
{
    SettingsStore store(write(QStringLiteral("schemes.json"),
                              R"({"Links": {"schemes": ["HTTPS:", "https://", "mailto:x", "git+ssh"]}})"));
    const QStringList& schemes = store.settings().links.schemes;
    EXPECT_TRUE(schemes.contains(QStringLiteral("https")));
    EXPECT_TRUE(schemes.contains(QStringLiteral("git+ssh")));
    for (const QString& scheme : schemes)
        EXPECT_FALSE(scheme.contains(QLatin1Char('/')) || scheme.contains(QLatin1Char(':'))) << scheme.toStdString();
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("https://")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("mailto:x")));
}

TEST_F(ConfigTest, ReadsSymbolMapMouseAndLinkSettings)
{
    const QString config = write(QStringLiteral("config.json"), R"({
        "Font": {"symbolMap": {"U+E000-U+F8FF,U+2500": "Symbols Nerd Font Mono", "U+zz": "Broken", "U+41": ""},
                 "hinting": "full"},
        "Terminal": {"cursorBlinkInterval": 100, "scrollOnOutput": true, "scrollOnInput": false,
                     "ambiguousWide": true, "bellSound": " default "},
        "Window": {"balancePadding": true},
        "Mouse": {"rightClick": "copy-or-paste", "middleClick": "clipboard", "commandOutputClick": "select"},
        "Links": {"detectUrls": false, "detectPaths": false, "openWith": "firefox --new-tab", "modifier": "none",
                  "openFilesWith": ["kate", "--line", "{line}", " {file} ", ""]}
    })");
    SettingsStore store(config);
    const Settings& s = store.settings();
    ASSERT_EQ(s.font.symbolMap.size(), 2u); // the broken and empty entries are skipped
    EXPECT_EQ(s.font.symbolMap[0].first, 0xE000u);
    EXPECT_EQ(s.font.symbolMap[0].last, 0xF8FFu);
    EXPECT_EQ(s.font.symbolMap[1].first, 0x2500u);
    EXPECT_EQ(s.font.symbolMap[1].last, 0x2500u);
    EXPECT_EQ(s.font.symbolMap[1].family, "Symbols Nerd Font Mono");
    EXPECT_EQ(s.font.hinting, AfterglowRender::Hinting::Full);
    EXPECT_EQ(s.cursorBlinkInterval, 100);
    EXPECT_TRUE(s.scrollOnOutput);
    EXPECT_FALSE(s.scrollOnInput);
    EXPECT_TRUE(s.terminal.ambiguousWide);
    EXPECT_EQ(s.bellSound, QStringLiteral("default"));
    EXPECT_TRUE(s.window.balancePadding);
    EXPECT_EQ(s.mouse.rightClick, MouseSettings::RightClick::CopyOrPaste);
    EXPECT_EQ(s.mouse.middleClick, MouseSettings::MiddleClick::Clipboard);
    EXPECT_EQ(s.mouse.commandOutputClick, MouseSettings::CommandOutputClick::Select);
    EXPECT_FALSE(s.links.detectUrls);
    EXPECT_EQ(s.links.openWith, QStringLiteral("firefox --new-tab"));
    EXPECT_EQ(s.links.modifier, Qt::KeyboardModifiers(Qt::NoModifier));
    EXPECT_FALSE(s.links.detectPaths);
    // Each argument as written: the program gets what the list says.
    EXPECT_EQ(s.links.openFilesWith,
              (QStringList{QStringLiteral("kate"), QStringLiteral("--line"), QStringLiteral("{line}"),
                           QStringLiteral(" {file} "), QString()}));
    EXPECT_FALSE(mentions(store.problems(), QStringLiteral("Links")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, PathLinksDefaultOnAndOpenFilesWithIsChecked)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_TRUE(defaults.settings().links.detectPaths);
    EXPECT_TRUE(defaults.settings().links.openFilesWith.isEmpty());
    EXPECT_EQ(defaults.settings().links.remoteClients,
              (QStringList{QStringLiteral("ssh"), QStringLiteral("mosh-client"), QStringLiteral("et"),
                           QStringLiteral("telnet"), QStringLiteral("rlogin")}));
    SettingsStore clients(
        write(QStringLiteral("clients.json"), R"({"Links": {"remoteClients": [" kitten ", "", "ssh"]}})"));
    EXPECT_EQ(clients.settings().links.remoteClients, (QStringList{QStringLiteral("kitten"), QStringLiteral("ssh")}));
    SettingsStore none(write(QStringLiteral("none.json"), R"({"Links": {"remoteClients": []}})"));
    EXPECT_TRUE(none.settings().links.remoteClients.isEmpty());

    for (const char* value : {R"([" ", "{file}"])", R"(["kate", 5])", R"("kate {file}")"}) {
        const QString config = QStringLiteral(R"({"Links": {"openFilesWith": %1}})").arg(QString::fromUtf8(value));
        SettingsStore store(write(QStringLiteral("config.json"), config.toUtf8()));
        EXPECT_TRUE(store.settings().links.openFilesWith.isEmpty()) << value;
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Links.openFilesWith"))) << value;
    }
    QJsonArray many;
    for (qsizetype i = 0; i <= MaxHintCommandArguments; ++i)
        many.append(QStringLiteral("a"));
    SettingsStore capped(write(
        QStringLiteral("many.json"),
        QJsonDocument(QJsonObject{{QStringLiteral("Links"), QJsonObject{{QStringLiteral("openFilesWith"), many}}}})
            .toJson()));
    EXPECT_TRUE(capped.settings().links.openFilesWith.isEmpty());
    EXPECT_TRUE(mentions(capped.problems(), QStringLiteral("1 to %1 strings").arg(MaxHintCommandArguments)));
}

// Links.searchUrl is a URL with a scheme and %s, or empty for no Search
// the Web item. Another value is a problem, and the default stays.
TEST_F(ConfigTest, TheWebSearchIsAUrlWithAPlaceForTheText)
{
    const QString fallback = QStringLiteral("https://duckduckgo.com/?q=%s");
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().links.searchUrl, fallback);
    SettingsStore google(
        write(QStringLiteral("google.json"), R"({"Links": {"searchUrl": " https://www.google.com/search?q=%s "}})"));
    EXPECT_EQ(google.settings().links.searchUrl, QStringLiteral("https://www.google.com/search?q=%s"));
    EXPECT_TRUE(google.problems().isEmpty()) << google.problems().join(QLatin1Char('\n')).toStdString();
    SettingsStore none(write(QStringLiteral("none.json"), R"({"Links": {"searchUrl": ""}})"));
    EXPECT_TRUE(none.settings().links.searchUrl.isEmpty());
    for (const char* value : {"https://www.google.com/search", "duckduckgo.com/?q=%s", "%s"}) {
        const QString config = QStringLiteral(R"({"Links": {"searchUrl": "%1"}})").arg(QString::fromUtf8(value));
        SettingsStore store(write(QStringLiteral("config.json"), config.toUtf8()));
        EXPECT_EQ(store.settings().links.searchUrl, fallback) << value;
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Links.searchUrl"))) << value;
    }
}

TEST_F(ConfigTest, TheLinkModifierCanBeSuper)
{
    SettingsStore store(write(QStringLiteral("links.json"), R"({"Links": {"modifier": "super"}})"));
    EXPECT_EQ(store.settings().links.modifier, Qt::KeyboardModifiers(Qt::MetaModifier));
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST(Overrides, ParseAssignments)
{
    QJsonObject o;
    EXPECT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Font.size=14")));
    EXPECT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Font.family=Monaspace Radon Var")));
    EXPECT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Window.decorations=false")));
    EXPECT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Font.features=[\"calt\"]")));
    EXPECT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Colors.theme=light:a,dark:b")));
    EXPECT_FALSE(SettingsStore::addOverride(o, QStringLiteral("size=14")));
    EXPECT_FALSE(SettingsStore::addOverride(o, QStringLiteral("Font.size")));
    EXPECT_FALSE(SettingsStore::addOverride(o, QStringLiteral(".size=1")));
    const QJsonObject font = o.value(QStringLiteral("Font")).toObject();
    EXPECT_EQ(font.value(QStringLiteral("size")).toDouble(), 14.0);
    EXPECT_EQ(font.value(QStringLiteral("family")).toString(), QStringLiteral("Monaspace Radon Var"));
    EXPECT_TRUE(font.value(QStringLiteral("features")).isArray());
    EXPECT_EQ(o.value(QStringLiteral("Window")).toObject().value(QStringLiteral("decorations")), QJsonValue(false));
    EXPECT_EQ(o.value(QStringLiteral("Colors")).toObject().value(QStringLiteral("theme")).toString(),
              QStringLiteral("light:a,dark:b"));
}

TEST_F(ConfigTest, OverridesWinOverTheFileAndLeaveItAlone)
{
    const QByteArray original = R"({"Font": {"size": 11, "family": "Monaspace Krypton Var"}})";
    const QString config = write(QStringLiteral("config.json"), original);
    QJsonObject o;
    SettingsStore::addOverride(o, QStringLiteral("Font.size=14"));
    {
        SettingsStore store(config, o);
        EXPECT_FLOAT_EQ(store.settings().font.sizePoints, 14.0f);
        EXPECT_EQ(store.settings().font.regular.family, "Monaspace Krypton Var"); // the rest from the file
    }
    QFile f(config);
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    EXPECT_EQ(f.readAll(), original);
}

TEST_F(ConfigTest, AudioDefaultsAndOverrides)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().audio, AudioSettings{});
    SettingsStore custom(write(QStringLiteral("audio.json"), R"({"Audio": {
        "enabled": false, "inputSource": "speakers.monitor"
    }})"));
    EXPECT_FALSE(custom.settings().audio.enabled);
    EXPECT_EQ(custom.settings().audio.inputSource, QStringLiteral("speakers.monitor"));
    EXPECT_TRUE(custom.problems().isEmpty()) << custom.problems().join(QLatin1Char('\n')).toStdString();

    // Retired inputMethod is reported as unknown while valid Audio keys still load.
    SettingsStore retired(write(QStringLiteral("retired-audio.json"), R"({"Audio": {
        "enabled": false, "inputMethod": "pulse", "inputSource": "speakers.monitor"
    }})"));
    EXPECT_FALSE(retired.settings().audio.enabled);
    EXPECT_EQ(retired.settings().audio.inputSource, QStringLiteral("speakers.monitor"));
    EXPECT_TRUE(mentions(retired.problems(), QStringLiteral("Unknown setting Audio.inputMethod")))
        << retired.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, CommandOutputClickDefaultsToThePagerAndFallsBack)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().mouse.commandOutputClick, MouseSettings::CommandOutputClick::Pager);
    SettingsStore none(write(QStringLiteral("none.json"), R"({"Mouse": {"commandOutputClick": "none"}})"));
    EXPECT_EQ(none.settings().mouse.commandOutputClick, MouseSettings::CommandOutputClick::None);
    SettingsStore bad(write(QStringLiteral("bad.json"), R"({"Mouse": {"commandOutputClick": "open"}})"));
    EXPECT_EQ(bad.settings().mouse.commandOutputClick, MouseSettings::CommandOutputClick::Pager);
    EXPECT_TRUE(mentions(bad.problems(), QStringLiteral("Mouse.commandOutputClick must be one of")))
        << bad.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, CommandOutputModifierIsACombinationOfModifiers)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().mouse.commandOutputModifier, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(modifierText(defaults.settings().mouse.commandOutputModifier), QStringLiteral("Ctrl+Shift"));
    SettingsStore alt(write(QStringLiteral("alt.json"), R"({"Mouse": {"commandOutputModifier": " Super + alt "}})"));
    EXPECT_EQ(alt.settings().mouse.commandOutputModifier, Qt::AltModifier | Qt::MetaModifier);
    EXPECT_TRUE(alt.problems().isEmpty()) << alt.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_EQ(modifierText(alt.settings().mouse.commandOutputModifier), QStringLiteral("Alt+Super"));
    // No modifier, another name, or one twice: the default, with a problem.
    for (const char* chord : {"", "none", "ctrl+hyper", "ctrl+ctrl", "ctrl+"}) {
        SettingsStore bad(
            write(QStringLiteral("bad.json"),
                  QStringLiteral(R"({"Mouse": {"commandOutputModifier": "%1"}})").arg(QLatin1String(chord)).toUtf8()));
        EXPECT_EQ(bad.settings().mouse.commandOutputModifier, Qt::ControlModifier | Qt::ShiftModifier) << chord;
        EXPECT_TRUE(mentions(bad.problems(), QStringLiteral("Mouse.commandOutputModifier"))) << chord;
    }
}

TEST_F(ConfigTest, ActionTraitsGateTextReadsSessionsAndPaneActions)
{
    // Every action has its entry, with its traits: the last of the enum
    // too.
    for (int i = int(Action::None) + 1; i < int(Action::Count); ++i) {
        EXPECT_TRUE(Keybinds::allActions().contains(Action(i))) << i;
    }
    EXPECT_EQ(Keybinds::allActions().size(), qsizetype(Action::Count) - 1);
    for (Action a : Keybinds::allActions()) {
        // Every action is found by its name and carries a Phosphor icon and group.
        EXPECT_EQ(Keybinds::fromToken(Keybinds::token(a)), a) << Keybinds::token(a).toStdString();
        EXPECT_FALSE(Keybinds::icon(a).isEmpty()) << Keybinds::token(a).toStdString();
        EXPECT_FALSE(Keybinds::group(a).isEmpty()) << Keybinds::token(a).toStdString();
        // An action that reads pane text reaches past a session's window too.
        if (Keybinds::readsPaneText(a)) {
            EXPECT_TRUE(Keybinds::reachesThisComputer(a)) << Keybinds::token(a).toStdString();
        }
    }
    EXPECT_EQ(Keybinds::fromToken(QStringLiteral("no_such_action")), Action::None);
    for (Action a : {Action::Copy, Action::Paste, Action::SelectAll, Action::ShowLastOutput,
                     Action::ShowFirstOutputOnScreen, Action::ShowLastVisitedOutput})
        EXPECT_TRUE(Keybinds::readsPaneText(a)) << Keybinds::token(a).toStdString();
    // The user chooses the file of Save Scrollback: a step between.
    for (Action a : {Action::Search, Action::CopyMode, Action::NewTab, Action::SaveScrollback, Action::None})
        EXPECT_FALSE(Keybinds::readsPaneText(a)) << Keybinds::token(a).toStdString();
    for (Action a : {Action::NewWindow, Action::OpenConfig, Action::OpenSettings, Action::ReloadConfig,
                     Action::UsePackageShaders, Action::SaveProject, Action::SwitchProject, Action::SwitchSession,
                     Action::EndScriptKeyMode, Action::CancelOverlay, Action::SaveScrollback, Action::ChooseTheme,
                     Action::ChooseColorScheme, Action::ManagePackages})
        EXPECT_TRUE(Keybinds::reachesThisComputer(a)) << Keybinds::token(a).toStdString();
    for (Action a : {Action::SplitRight, Action::NewTab, Action::CommandPalette, Action::DetachTab,
                     Action::DetachSession, Action::None})
        EXPECT_FALSE(Keybinds::reachesThisComputer(a)) << Keybinds::token(a).toStdString();
    for (Action a : {Action::Copy, Action::SplitRight, Action::NewTab, Action::NewWindow, Action::ShowLastVisitedOutput,
                     Action::MovePaneToWindow})
        EXPECT_TRUE(Keybinds::isPaneAction(a)) << Keybinds::token(a).toStdString();
    for (Action a :
         {Action::CloseTab, Action::CommandPalette, Action::EndScriptKeyMode, Action::CancelOverlay, Action::OpenConfig,
          Action::OpenSettings, Action::ChooseTheme, Action::ChooseColorScheme, Action::ManagePackages, Action::None})
        EXPECT_FALSE(Keybinds::isPaneAction(a)) << Keybinds::token(a).toStdString();
}

TEST_F(ConfigTest, ShellIntegrationReadsKittysWordsInOneForm)
{
    const auto read = [&](const char* value, QStringList* problems = nullptr) {
        SettingsStore store(write(
            QStringLiteral("shell.json"),
            QStringLiteral(R"({"Terminal": {"shellIntegration": "%1"}})").arg(QString::fromUtf8(value)).toUtf8()));
        if (problems)
            *problems = store.problems();
        return store.settings().shellIntegration;
    };
    EXPECT_EQ(SettingsStore(write(QStringLiteral("none.json"), "{}")).settings().shellIntegration,
              QStringLiteral("enabled"));
    EXPECT_EQ(read(""), QStringLiteral("enabled"));
    EXPECT_EQ(read("disabled"), QStringLiteral("disabled"));
    // Any case and any white space, each switch once; enabled adds nothing to switches.
    EXPECT_EQ(read("No-Title\\tno-sudo\\n no-title Enabled"), QStringLiteral("no-title no-sudo"));
    // Kitty's no-rc and no-complete are switches too.
    QStringList problems;
    EXPECT_EQ(read("no-rc No-Complete no-rc", &problems), QStringLiteral("no-rc no-complete"));
    EXPECT_TRUE(problems.isEmpty()) << problems.join(QLatin1Char('\n')).toStdString();
    EXPECT_EQ(read("no-cwd no-color", &problems), QStringLiteral("no-cwd"));
    EXPECT_TRUE(mentions(problems, QStringLiteral("\"no-color\" is not a switch")));
    EXPECT_EQ(read("no-color", &problems), QStringLiteral("enabled"));
    // disabled wins, and the words that do nothing beside it are reported.
    EXPECT_EQ(read("enabled disabled", &problems), QStringLiteral("disabled"));
    EXPECT_TRUE(mentions(problems, QStringLiteral("has disabled with other words")));
    EXPECT_EQ(read("disabled no-cwd", &problems), QStringLiteral("disabled"));
    EXPECT_TRUE(mentions(problems, QStringLiteral("has disabled with other words")));
    EXPECT_EQ(read("DISABLED", &problems), QStringLiteral("disabled"));
    EXPECT_TRUE(problems.isEmpty()) << problems.join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, DownloadsAndUploadsHaveTheirChoicesAndLimits)
{
    const Settings defaults = SettingsStore(write(QStringLiteral("none.json"), "{}")).settings();
    EXPECT_EQ(defaults.downloads, Settings::Permission::Ask);
    EXPECT_EQ(defaults.uploads, Settings::Permission::Ask);
    EXPECT_TRUE(defaults.downloadDirectory.isEmpty());
    EXPECT_EQ(defaults.uploadLimit, std::size_t(16) << 20);
    // uploads has no allow: the picker is the consent.
    SettingsStore allow(
        write(QStringLiteral("allow.json"), R"({"Terminal": {"uploads": "allow", "downloads": "never"}})"));
    EXPECT_EQ(allow.settings().uploads, Settings::Permission::Ask);
    EXPECT_EQ(allow.settings().downloads, Settings::Permission::Ask);
    EXPECT_TRUE(mentions(allow.problems(), QStringLiteral("Terminal.uploads must be one of")));
    EXPECT_TRUE(mentions(allow.problems(), QStringLiteral("Terminal.downloads must be one of")));
    SettingsStore low(write(QStringLiteral("low.json"), R"({"Terminal": {"uploadLimit": 1}})"));
    EXPECT_EQ(low.settings().uploadLimit, std::size_t(1) << 20);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Terminal": {"uploadLimit": 23}})"));
    EXPECT_EQ(high.settings().uploadLimit, std::size_t(Settings::MaxUploadLimit) << 20);
    // 32 MiB of input holds the answer of 23 MiB in base64, with its line ends.
    EXPECT_EQ(Settings::MaxUploadLimit, 23);
    // A directory that would resolve against wherever Afterglow started is the desktop's.
    for (const char* directory : {"Downloads", "~someone/Downloads", "./here", ":got"}) {
        SettingsStore relative(write(
            QStringLiteral("relative.json"),
            QStringLiteral(R"({"Terminal": {"downloadDirectory": "%1"}})").arg(QString::fromUtf8(directory)).toUtf8()));
        EXPECT_TRUE(relative.settings().downloadDirectory.isEmpty()) << directory;
        EXPECT_TRUE(mentions(relative.problems(), QStringLiteral("Terminal.downloadDirectory"))) << directory;
    }
    // ~ is the home directory once, at the read.
    for (const auto& [directory, expected] :
         {std::pair{"/tmp/afterglow", QStringLiteral("/tmp/afterglow")}, std::pair{"~", QDir::homePath()},
          std::pair{"~/Downloads", QDir::homePath() + QStringLiteral("/Downloads")}}) {
        SettingsStore kept(write(QStringLiteral("kept.json"),
                                 QStringLiteral(R"({"Terminal": {"downloadDirectory": " %1 "}})")
                                     .arg(QString::fromUtf8(directory))
                                     .toUtf8()));
        EXPECT_EQ(kept.settings().downloadDirectory, expected) << directory;
        EXPECT_TRUE(kept.problems().isEmpty()) << directory;
    }
}

TEST_F(ConfigTest, StructuralActionClassification)
{
    for (Action action : {Action::SplitRight, Action::SplitLeft, Action::SplitDown, Action::SplitUp, Action::SplitAuto,
                          Action::NewTab, Action::NewWindow, Action::ClosePane, Action::CloseTab, Action::CloseWindow,
                          Action::ShowLastOutput, Action::ShowFirstOutputOnScreen, Action::ShowLastVisitedOutput,
                          Action::MovePaneToTab, Action::MovePaneToWindow, Action::DetachTab, Action::SwitchProject}) {
        EXPECT_TRUE(Keybinds::isStructural(action)) << Keybinds::token(action).toStdString();
    }
    for (Action action : {Action::Copy, Action::NextTab, Action::MoveTabLeft, Action::RenamePane,
                          Action::EqualizeSplits, Action::None}) {
        EXPECT_FALSE(Keybinds::isStructural(action)) << Keybinds::token(action).toStdString();
    }
}

TEST_F(ConfigTest, SplitAutoActionMetadataAndTraits)
{
    EXPECT_EQ(Keybinds::token(Action::SplitAuto), QStringLiteral("split_auto"));
    EXPECT_EQ(Keybinds::fromToken(QStringLiteral("split_auto")), Action::SplitAuto);
    EXPECT_EQ(Keybinds::title(Action::SplitAuto), QStringLiteral("Split Automatically"));
    EXPECT_EQ(Keybinds::icon(Action::SplitAuto), QStringLiteral("tiling"));
    EXPECT_EQ(Keybinds::group(Action::SplitAuto), QStringLiteral("Panes"));
    EXPECT_TRUE(Keybinds::isPaneAction(Action::SplitAuto));
    EXPECT_TRUE(Keybinds::isStructural(Action::SplitAuto));
    EXPECT_FALSE(Keybinds::readsPaneText(Action::SplitAuto));
    EXPECT_FALSE(Keybinds::reachesThisComputer(Action::SplitAuto));
    QStringList errors;
    const Keybinds kb = Keybinds::fromMap(Keybinds::defaultMap(), &errors);
    EXPECT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(kb.bindingsOf(Action::SplitAuto).isEmpty());
}

TEST_F(ConfigTest, WindowPaneHeadersChoicesFallbackAndScope)
{
    EXPECT_EQ(WindowSettings{}.paneHeaders, WindowSettings::PaneHeaders::Never);
    EXPECT_EQ(WindowSettings{}.paneHeaderHeight, 30);
    EXPECT_EQ(SettingsStore::scopeOf(QStringLiteral("Window"), QStringLiteral("paneHeaders")),
              SettingsStore::Scope::Window);
    EXPECT_EQ(SettingsStore::scopeOf(QStringLiteral("Window"), QStringLiteral("paneHeaderHeight")),
              SettingsStore::Scope::Window);
    EXPECT_TRUE(SettingsStore::profileCanSet(QStringLiteral("Window"), QStringLiteral("paneHeaders")));
    EXPECT_TRUE(SettingsStore::profileCanSet(QStringLiteral("Window"), QStringLiteral("paneHeaderHeight")));

    const QString empty = write(QStringLiteral("headers-default.json"), "{}");
    {
        SettingsStore store(empty);
        EXPECT_EQ(store.settings().window.paneHeaders, WindowSettings::PaneHeaders::Never);
        EXPECT_EQ(store.settings().window.paneHeaderHeight, 30);
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }

    const QString autoFile =
        write(QStringLiteral("headers-auto.json"), R"({"Window": {"paneHeaders": "auto", "paneHeaderHeight": 24}})");
    {
        SettingsStore store(autoFile);
        EXPECT_EQ(store.settings().window.paneHeaders, WindowSettings::PaneHeaders::Auto);
        EXPECT_EQ(store.settings().window.paneHeaderHeight, 24);
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }

    const QString alwaysFile = write(QStringLiteral("headers-always.json"),
                                     R"({"Window": {"paneHeaders": "ALWAYS", "paneHeaderHeight": 48}})");
    {
        SettingsStore store(alwaysFile);
        EXPECT_EQ(store.settings().window.paneHeaders, WindowSettings::PaneHeaders::Always);
        EXPECT_EQ(store.settings().window.paneHeaderHeight, 48);
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }

    const QString neverFile =
        write(QStringLiteral("headers-never.json"), R"({"Window": {"paneHeaders": "never", "paneHeaderHeight": 36}})");
    {
        SettingsStore store(neverFile);
        EXPECT_EQ(store.settings().window.paneHeaders, WindowSettings::PaneHeaders::Never);
        EXPECT_EQ(store.settings().window.paneHeaderHeight, 36);
        EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    }

    const QString badFile = write(QStringLiteral("headers-bad.json"), R"({"Window": {"paneHeaders": "sometimes"}})");
    {
        SettingsStore bad(badFile);
        EXPECT_EQ(bad.settings().window.paneHeaders, WindowSettings::PaneHeaders::Never);
        EXPECT_TRUE(mentions(bad.problems(), QStringLiteral("Window.paneHeaders must be one of")))
            << bad.problems().join(QLatin1Char('\n')).toStdString();
    }

    for (const int badHeight : {10, 90}) {
        const QString file = write(QStringLiteral("headers-height-bad.json"),
                                   QStringLiteral(R"({"Window": {"paneHeaderHeight": %1}})").arg(badHeight).toUtf8());
        SettingsStore bad(file);
        EXPECT_EQ(bad.settings().window.paneHeaderHeight, 30) << badHeight;
        EXPECT_TRUE(
            mentions(bad.problems(), QStringLiteral("Window.paneHeaderHeight must be a whole number from 24 to 48")))
            << bad.problems().join(QLatin1Char('\n')).toStdString();
    }

    // write() clamps paneHeaderHeight to [24, 48] and reload() preserves updated values.
    const QString livePath = write(QStringLiteral("headers-live.json"), R"({"Window": {"paneHeaders": "auto"}})");
    {
        SettingsStore store(livePath);
        ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("paneHeaderHeight"), 10));
        EXPECT_EQ(store.settings().window.paneHeaderHeight, 24);
        EXPECT_TRUE(store.problems().isEmpty());
        ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("paneHeaderHeight"), 90));
        EXPECT_EQ(store.settings().window.paneHeaderHeight, 48);
        EXPECT_TRUE(store.problems().isEmpty());
        store.reload();
        EXPECT_EQ(store.settings().window.paneHeaders, WindowSettings::PaneHeaders::Auto);
        EXPECT_EQ(store.settings().window.paneHeaderHeight, 48);
        EXPECT_TRUE(store.problems().isEmpty());
    }

    // CLI -o overrides win over the config file.
    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Window.paneHeaders=always")));
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Window.paneHeaderHeight=42")));
    {
        SettingsStore overridden(livePath, overrides);
        EXPECT_EQ(overridden.settings().window.paneHeaders, WindowSettings::PaneHeaders::Always);
        EXPECT_EQ(overridden.settings().window.paneHeaderHeight, 42);
        EXPECT_TRUE(overridden.problems().isEmpty()) << overridden.problems().join(QLatin1Char('\n')).toStdString();
    }

    // Profile overlay can override both keys independently.
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    const QString basePath =
        write(QStringLiteral("config.json"), R"({"Window": {"paneHeaders": "never", "paneHeaderHeight": 30}})");
    write(QStringLiteral("profiles/compact.json"), R"({"Window": {"paneHeaders": "always", "paneHeaderHeight": 26}})");
    {
        SettingsStore base(basePath);
        const Settings prof = base.settingsOfProfile(QStringLiteral("compact"));
        EXPECT_EQ(prof.window.paneHeaders, WindowSettings::PaneHeaders::Always);
        EXPECT_EQ(prof.window.paneHeaderHeight, 26);
        EXPECT_TRUE(base.problems().isEmpty()) << base.problems().join(QLatin1Char('\n')).toStdString();
    }
}

TEST_F(ConfigTest, TogglePaneHeadersActionMetadataAndTraits)
{
    EXPECT_EQ(Keybinds::token(Action::TogglePaneHeaders), QStringLiteral("toggle_pane_headers"));
    EXPECT_EQ(Keybinds::fromToken(QStringLiteral("toggle_pane_headers")), Action::TogglePaneHeaders);
    EXPECT_EQ(Keybinds::title(Action::TogglePaneHeaders), QStringLiteral("Pane Headers"));
    EXPECT_EQ(Keybinds::icon(Action::TogglePaneHeaders), QStringLiteral("window"));
    EXPECT_EQ(Keybinds::group(Action::TogglePaneHeaders), QStringLiteral("Panes"));
    EXPECT_FALSE(Keybinds::isPaneAction(Action::TogglePaneHeaders));
    EXPECT_FALSE(Keybinds::isStructural(Action::TogglePaneHeaders));
    EXPECT_FALSE(Keybinds::readsPaneText(Action::TogglePaneHeaders));
    EXPECT_FALSE(Keybinds::reachesThisComputer(Action::TogglePaneHeaders));
    QStringList errors;
    const Keybinds kb = Keybinds::fromMap(Keybinds::defaultMap(), &errors);
    EXPECT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(kb.bindingsOf(Action::TogglePaneHeaders).isEmpty());
}

TEST_F(ConfigTest, FontRenderingDefaultsNormalizationAndReload)
{
    const QString path = write(QStringLiteral("fonts.json"), "{}");
    SettingsStore store(path);
    EXPECT_EQ(store.settings().font.antialiasing, AfterglowRender::Antialiasing::Grayscale);
    EXPECT_EQ(store.settings().font.hinting, AfterglowRender::Hinting::Light);
    EXPECT_FLOAT_EQ(store.settings().font.gamma, 1.0f);
    const std::pair<const char*, AfterglowRender::Antialiasing> modes[] = {
        {"RGB", AfterglowRender::Antialiasing::Rgb},
        {"bgr", AfterglowRender::Antialiasing::Bgr},
        {"none", AfterglowRender::Antialiasing::None},
        // A wrong value keeps the one in use.
        {"invalid", AfterglowRender::Antialiasing::None},
    };
    for (const auto& [name, aa] : modes) {
        write(QStringLiteral("fonts.json"), QByteArray("{\"Font\":{\"antialiasing\":\"") + name + "\",\"gamma\":1.4}}");
        store.reload();
        EXPECT_EQ(store.settings().font.antialiasing, aa);
        EXPECT_FLOAT_EQ(store.settings().font.gamma, 1.4f);
    }
    for (const auto& [value, expected] : {std::pair{-5, 1.4f}, std::pair{10, 1.4f}, std::pair{3, 3.0f}}) {
        write(QStringLiteral("fonts.json"), QByteArray("{\"Font\":{\"gamma\":") + QByteArray::number(value) + "}}");
        store.reload();
        EXPECT_FLOAT_EQ(store.settings().font.gamma, expected);
    }
    QJsonObject overrides;
    SettingsStore::addOverride(overrides, QStringLiteral("Font.antialiasing=bgr"));
    SettingsStore::addOverride(overrides, QStringLiteral("Font.gamma=1.2"));
    SettingsStore overridden(path, overrides);
    EXPECT_EQ(overridden.settings().font.antialiasing, AfterglowRender::Antialiasing::Bgr);
    EXPECT_FLOAT_EQ(overridden.settings().font.gamma, 1.2f);
}

TEST_F(ConfigTest, FontRenderingFollowsTheDesktop)
{
    const Afterglow::Test::Saved platform("QT_QPA_PLATFORM", "offscreen");
    int argc = 1;
    char program[] = "config-test";
    char* argv[] = {program, nullptr};
    const QGuiApplication application(argc, argv);
    // Only the file of the user, not the configuration of the machine.
    const QString machine = write(QStringLiteral("machine.conf"), R"(<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig><include ignore_missing="yes" prefix="xdg">fontconfig/fonts.conf</include></fontconfig>)");
    const Afterglow::Test::Saved rules("FONTCONFIG_FILE", machine.toUtf8());
    ASSERT_TRUE(QDir().mkpath(m_home.filePath(QStringLiteral("fontconfig"))));
    const auto desktop = [&](const char* target, const QByteArray& values) {
        write(
            QStringLiteral("fontconfig/fonts.conf"),
            QByteArray("<?xml version=\"1.0\"?><!DOCTYPE fontconfig SYSTEM \"fonts.dtd\"><fontconfig><match target=\"")
                + target + "\">" + values + "</match></fontconfig>");
    };
    const auto edit = [](const char* name, const char* value) {
        return QByteArray("<edit name=\"") + name + "\" mode=\"assign\">" + value + "</edit>";
    };
    // The font rendering follows the desktop by default.
    SettingsStore store(write(QStringLiteral("follow.json"), R"({"Terminal": {"bell": "desktop"}})"));
    EXPECT_TRUE(store.problems().isEmpty());
    EXPECT_EQ(store.settings().bell, Settings::Bell::Desktop);
    EXPECT_TRUE(store.watchedPaths().contains(m_home.filePath(QStringLiteral("fontconfig/fonts.conf"))));
    // The desktop sets nothing: the defaults of Afterglow.
    EXPECT_EQ(store.settings().font.antialiasing, AfterglowRender::Antialiasing::Grayscale);
    EXPECT_EQ(store.settings().font.hinting, AfterglowRender::Hinting::Light);

    using AfterglowRender::Antialiasing;
    using AfterglowRender::Hinting;
    const struct
    {
        const char* target;
        QByteArray values;
        Antialiasing antialiasing;
        Hinting hinting;
    } cases[] = {
        // As the font settings of KDE Plasma write it.
        {"font",
         edit("rgba", "<const>rgb</const>") + edit("hintstyle", "<const>hintfull</const>")
             + edit("hinting", "<bool>true</bool>") + edit("antialias", "<bool>true</bool>"),
         Antialiasing::Rgb, Hinting::Full},
        {"pattern", edit("rgba", "<const>bgr</const>") + edit("hintstyle", "<const>hintslight</const>"),
         Antialiasing::Bgr, Hinting::Light},
        {"font", edit("rgba", "<const>vrgb</const>") + edit("hintstyle", "<const>hintmedium</const>"),
         Antialiasing::Grayscale, Hinting::Full},
        {"font", edit("rgba", "<const>none</const>") + edit("hintstyle", "<const>hintnone</const>"),
         Antialiasing::Grayscale, Hinting::None},
        {"font",
         edit("rgba", "<const>rgb</const>") + edit("antialias", "<bool>false</bool>")
             + edit("hinting", "<bool>false</bool>"),
         Antialiasing::None, Hinting::None},
        // A rule for one font is not the setting of the desktop.
        {"font",
         "<test name=\"family\"><string>monospace</string></test>" + edit("antialias", "<bool>false</bool>")
             + edit("hinting", "<bool>false</bool>"),
         Antialiasing::Grayscale, Hinting::Light},
        // A rule for all fonts but one is.
        {"font",
         "<test name=\"family\" compare=\"not_eq\"><string>Fixed</string></test>" + edit("rgba", "<const>rgb</const>")
             + edit("hinting", "<bool>false</bool>"),
         Antialiasing::Rgb, Hinting::None},
        {"font",
         "<test qual=\"all\" name=\"family\"><string>Fixed</string></test>" + edit("antialias", "<bool>false</bool>")
             + edit("hinting", "<bool>false</bool>"),
         Antialiasing::Grayscale, Hinting::Light},
    };
    for (const auto& c : cases) {
        desktop(c.target, c.values);
        EXPECT_TRUE(waitUntil([&] {
            return store.settings().font.antialiasing == c.antialiasing && store.settings().font.hinting == c.hinting;
        })) << c.values.constData();
    }

    // A value of the user wins, and with both of them nothing follows the desktop.
    desktop("font", edit("antialias", "<bool>false</bool>") + edit("hinting", "<bool>false</bool>"));
    SettingsStore named(
        write(QStringLiteral("named.json"), R"({"Font": {"antialiasing": "desktop", "hinting": "desktop"}})"));
    EXPECT_EQ(named.settings().font.antialiasing, Antialiasing::None);
    EXPECT_EQ(named.settings().font.hinting, Hinting::None);
    SettingsStore half(write(QStringLiteral("half.json"), R"({"Font": {"antialiasing": "grayscale"}})"));
    EXPECT_EQ(half.settings().font.antialiasing, Antialiasing::Grayscale);
    EXPECT_EQ(half.settings().font.hinting, Hinting::None);
    SettingsStore own(
        write(QStringLiteral("own.json"), R"({"Font": {"antialiasing": "grayscale", "hinting": "light"}})"));
    EXPECT_EQ(own.settings().font.antialiasing, Antialiasing::Grayscale);
    EXPECT_EQ(own.settings().font.hinting, Hinting::Light);
    EXPECT_EQ(own.settings().bell, Settings::Bell::Attention);
    EXPECT_FALSE(own.watchedPaths().contains(m_home.filePath(QStringLiteral("fontconfig/fonts.conf"))));
}

// afterglow ctl draws no text, so its settings do not load fontconfig, which also tells of its problems on standard
// error.
TEST_F(ConfigTest, WithoutTheDesktopTheFontRenderingFollowsNothing)
{
    ASSERT_EQ(qobject_cast<QGuiApplication*>(QCoreApplication::instance()), nullptr);
    const QString machine = write(QStringLiteral("machine.conf"), R"(<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig><match target="font"><edit name="antialias" mode="assign"><bool>false</bool></edit>
<edit name="hinting" mode="assign"><bool>false</bool></edit></match></fontconfig>)");
    const Afterglow::Test::Saved rules("FONTCONFIG_FILE", machine.toUtf8());
    const SettingsStore store(write(QStringLiteral("config.json"), "{}"));
    EXPECT_EQ(store.settings().font.antialiasing, AfterglowRender::Antialiasing::Grayscale);
    EXPECT_EQ(store.settings().font.hinting, AfterglowRender::Hinting::Light);
    EXPECT_FALSE(store.watchedPaths().contains(m_home.filePath(QStringLiteral("fontconfig/fonts.conf"))));
}

TEST(KeyModes, LeaderSequenceAndMismatchFallback)
{
    QVariantMap bindings{{QStringLiteral("split_right"), QStringLiteral("Leader, E")},
                         {QStringLiteral("split_down"), QStringLiteral("Leader, O")}};
    QStringList errors;
    const auto singles = Keybinds::fromMap(bindings, &errors);
    const auto modes = KeyModes::fromConfig(bindings, {}, QStringLiteral("Ctrl+Space"), 1000, 5000, singles, &errors);
    EXPECT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    KeyModes::State state;
    QKeyEvent leader(QEvent::KeyPress, Qt::Key_Space, Qt::ControlModifier);
    QKeyEvent e(QEvent::KeyPress, Qt::Key_E, Qt::NoModifier);
    QKeyEvent x(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier);
    EXPECT_TRUE(modes.press(&leader, state, 0).consumed);
    EXPECT_TRUE(state.active());
    EXPECT_EQ(modes.press(&e, state, 100).target, QStringLiteral("split_right"));
    EXPECT_FALSE(state.active());
    modes.press(&leader, state, 200);
    EXPECT_FALSE(modes.press(&x, state, 300).consumed);
    EXPECT_FALSE(state.active());
    modes.press(&leader, state, 400);
    EXPECT_FALSE(modes.press(&e, state, 1400).consumed);
    EXPECT_FALSE(state.active());
}

TEST(KeyModes, TablesCancelExpireAndDoNotTrapUnmatchedInput)
{
    QVariantMap bindings{{QStringLiteral("table:resize"), QStringLiteral("Ctrl+Space, R")}};
    QVariantMap resize{{QStringLiteral("resize_left"), QStringLiteral("H")},
                       {QStringLiteral("resize_right"), QStringLiteral("L")},
                       {QStringLiteral("pop_key_table"), QStringLiteral("Return")}};
    QStringList errors;
    const auto modes = KeyModes::fromConfig(bindings, {{QStringLiteral("resize"), resize}}, {}, 1000, 5000,
                                            Keybinds::fromMap(bindings, &errors), &errors);
    EXPECT_TRUE(errors.isEmpty());
    KeyModes::State state;
    QKeyEvent leader(QEvent::KeyPress, Qt::Key_Space, Qt::ControlModifier);
    QKeyEvent r(QEvent::KeyPress, Qt::Key_R, Qt::NoModifier);
    QKeyEvent h(QEvent::KeyPress, Qt::Key_H, Qt::NoModifier);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QKeyEvent x(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier);
    auto enter = [&] {
        modes.press(&leader, state, 0);
        modes.press(&r, state, 100);
    };
    enter();
    EXPECT_EQ(state.table, QStringLiteral("resize"));
    EXPECT_EQ(modes.press(&h, state, 200).target, QStringLiteral("resize_left"));
    EXPECT_TRUE(state.active());
    EXPECT_TRUE(modes.press(&escape, state, 300).consumed);
    EXPECT_FALSE(state.active());
    enter();
    EXPECT_FALSE(modes.press(&x, state, 300).consumed);
    EXPECT_FALSE(state.active());
    enter();
    KeyModes::expire(state, 5100);
    EXPECT_FALSE(state.active());
}

TEST(KeyModes, TablesMatchTheCallersBaseKey)
{
    // On a Russian layout R and H report the Cyrillic К and Р. The caller
    // gives the Latin key of the same position, and the table matches it.
    QVariantMap bindings{{QStringLiteral("table:resize"), QStringLiteral("Ctrl+Space, R")}};
    QVariantMap resize{{QStringLiteral("resize_left"), QStringLiteral("H")}};
    QStringList errors;
    const auto modes = KeyModes::fromConfig(bindings, {{QStringLiteral("resize"), resize}}, {}, 1000, 5000,
                                            Keybinds::fromMap(bindings, &errors), &errors);
    ASSERT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    KeyModes::State state;
    const QKeyEvent leader = press(Qt::Key_Space, Qt::ControlModifier);
    const QKeyEvent ka = press(0x041A);
    const QKeyEvent er = press(0x0420);
    modes.press(&leader, state, 0);
    EXPECT_TRUE(modes.press(&ka, state, 10, U'r').consumed);
    EXPECT_EQ(state.table, QStringLiteral("resize"));
    EXPECT_EQ(modes.press(&er, state, 20, U'h').target, QStringLiteral("resize_left"));
    // Without the base key the Cyrillic letter matches nothing and leaves the table.
    EXPECT_FALSE(modes.press(&er, state, 30).consumed);
    EXPECT_FALSE(state.active());
}

TEST(KeyModes, RejectsAmbiguousPrefixesAndPreservesExistingSingles)
{
    QStringList errors;
    QVariantMap bindings{{QStringLiteral("split_right"), QStringLiteral("Ctrl+Shift+C, E")},
                         {QStringLiteral("split_down"), QStringLiteral("Ctrl+Space, X")},
                         {QStringLiteral("new_tab"), QStringLiteral("Ctrl+Space, X, T")}};
    const auto singles = Keybinds::fromMap(bindings, &errors);
    const auto modes = KeyModes::fromConfig(bindings, {}, {}, 1000, 5000, singles, &errors);
    EXPECT_EQ(errors.size(), 2);
    // One error for each mistake, not two for one of them.
    EXPECT_TRUE(mentions(errors, QStringLiteral("conflicts with an existing single-key binding")))
        << errors.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(mentions(errors, QStringLiteral("ambiguous key sequence")))
        << errors.join(QLatin1Char('\n')).toStdString();
    KeyModes::State state;
    QKeyEvent copy(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_FALSE(modes.press(&copy, state, 0).consumed);
    EXPECT_EQ(singles.match(&copy), Action::Copy);
}

TEST(Config, ReferenceUsesRuntimeDefaultsAndChoices)
{
    const auto groups = Afterglow::SettingsStore::reference().value(QStringLiteral("groups")).toObject();
    const auto font = groups.value(QStringLiteral("Font")).toObject();
    EXPECT_EQ(font.value(QStringLiteral("antialiasing")).toObject().value(QStringLiteral("default")).toString(),
              QStringLiteral("desktop"));
    // The choices are the ones that the store reads, in their order. A key
    // with a narrower set than its type (graphicsFileTransfer has no ask)
    // lists only its own.
    EXPECT_EQ(font.value(QStringLiteral("antialiasing")).toObject().value(QStringLiteral("choices")).toArray(),
              (QJsonArray{QStringLiteral("desktop"), QStringLiteral("grayscale"), QStringLiteral("none"),
                          QStringLiteral("rgb"), QStringLiteral("bgr")}));
    const auto transfer =
        groups.value(QStringLiteral("Terminal")).toObject().value(QStringLiteral("graphicsFileTransfer")).toObject();
    EXPECT_EQ(transfer.value(QStringLiteral("choices")).toArray(),
              (QJsonArray{QStringLiteral("allow"), QStringLiteral("deny")}));
    // A key without choices has no list.
    EXPECT_FALSE(font.value(QStringLiteral("family")).toObject().contains(QStringLiteral("choices")));
    // 0 is the desktop's size; other sizes are from 4 to 96, the limits
    // font_bigger keeps to. The range leaves 0 out, and the description
    // names it.
    EXPECT_EQ(font.value(QStringLiteral("size")).toObject().value(QStringLiteral("minimum")).toInt(), 4);
    EXPECT_EQ(font.value(QStringLiteral("size")).toObject().value(QStringLiteral("maximum")).toInt(), 96);
    EXPECT_EQ(AfterglowRender::FontSpec::MinPoints, 4.0f);
    EXPECT_EQ(AfterglowRender::FontSpec::MaxPoints, 96.0f);
    EXPECT_TRUE(font.value(QStringLiteral("size"))
                    .toObject()
                    .value(QStringLiteral("description"))
                    .toString()
                    .contains(QStringLiteral("from 4 to 96")));
    EXPECT_TRUE(font.value(QStringLiteral("family")).toObject().value(QStringLiteral("default")).toString().isEmpty());
    EXPECT_TRUE(groups.value(QStringLiteral("Keybinds"))
                    .toObject()
                    .value(QStringLiteral("bindings"))
                    .toObject()
                    .value(QStringLiteral("default"))
                    .isObject());
}

// A settings program makes its controls from these two fields.
TEST(Config, EachKeyOfTheReferenceHasATypeAndEachStringAKind)
{
    const QJsonObject groups = SettingsStore::reference().value(QStringLiteral("groups")).toObject();
    const QStringList kinds = QStringLiteral(
                                  "choice color command curve directory file font modifiers profile program secret "
                                  "shader shortcut text theme url")
                                  .split(QLatin1Char(' '));
    const auto typeFits = [](const QString& type, const QJsonValue& value) {
        if (type == QLatin1String("boolean"))
            return value.isBool();
        if (type == QLatin1String("integer"))
            return value.isDouble() && value.toDouble() == std::floor(value.toDouble());
        if (type == QLatin1String("number"))
            return value.isDouble();
        if (type == QLatin1String("string"))
            return value.isString();
        if (type == QLatin1String("array"))
            return value.isArray();
        return type == QLatin1String("object") && value.isObject();
    };
    int checked = 0;
    for (auto group = groups.begin(); group != groups.end(); ++group) {
        const QJsonObject keys = group.value().toObject();
        for (auto key = keys.begin(); key != keys.end(); ++key) {
            const std::string name = (group.key() + QLatin1Char('.') + key.key()).toStdString();
            const QJsonObject entry = key.value().toObject();
            const QString type = entry.value(QStringLiteral("type")).toString();
            const QString kind = entry.value(QStringLiteral("kind")).toString();
            EXPECT_TRUE(typeFits(type, entry.value(QStringLiteral("default")))) << name << ": " << type.toStdString();
            if (type == QLatin1String("string")) {
                EXPECT_TRUE(kinds.contains(kind)) << name << " needs a kind in textKind(): " << kind.toStdString();
            } else {
                EXPECT_FALSE(entry.contains(QStringLiteral("kind"))) << name;
            }
            EXPECT_EQ(kind == QLatin1String("choice"), entry.contains(QStringLiteral("choices"))) << name;
            ++checked;
        }
    }
    EXPECT_GT(checked, 200);

    const auto kindOf = [&groups](QLatin1String group, QLatin1String key) {
        const QJsonObject entry = groups.value(group).toObject().value(key).toObject();
        return entry.value(QStringLiteral("kind")).toString();
    };
    EXPECT_EQ(kindOf(QLatin1String("Colors"), QLatin1String("background")), QStringLiteral("color"));
    EXPECT_EQ(kindOf(QLatin1String("Mux"), QLatin1String("agentColor")), QStringLiteral("color"));
    EXPECT_EQ(kindOf(QLatin1String("Animation"), QLatin1String("splitCurve")), QStringLiteral("curve"));
    EXPECT_EQ(kindOf(QLatin1String("QuickTerminal"), QLatin1String("curve")), QStringLiteral("curve"));
    EXPECT_EQ(kindOf(QLatin1String("QuickTerminal"), QLatin1String("shortcut")), QStringLiteral("shortcut"));
    EXPECT_EQ(kindOf(QLatin1String("Terminal"), QLatin1String("downloadDirectory")), QStringLiteral("directory"));
}

TEST(Config, TheBuildWritesTheReference)
{
    QFile file(QStringLiteral(AFTERGLOW_CONFIG_SCHEMA));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly)) << file.errorString().toStdString();
    EXPECT_EQ(QJsonDocument::fromJson(file.readAll()).object(), SettingsStore::reference());
}

// As in the other programs of the suite: a fraction, as a number or as text,
// is no whole number.
TEST_F(ConfigTest, AnIntegerKeyRefusesAFraction)
{
    for (const char* value : {"6.7", "\"6.7\""}) {
        SettingsStore store(write(QStringLiteral("fraction.json"),
                                  QByteArray(R"({"Notifications": {"statusInterval": )") + value + "}}"));
        EXPECT_EQ(store.settings().statusNotificationInterval, Settings{}.statusNotificationInterval) << value;
        EXPECT_TRUE(mentions(store.problems(),
                             QStringLiteral("Notifications.statusInterval must be a whole number from 0 to ")))
            << value;
    }
    SettingsStore whole(write(QStringLiteral("whole.json"), R"({"Notifications": {"statusInterval": 6.0}})"));
    EXPECT_EQ(whole.settings().statusNotificationInterval, 6);
    EXPECT_TRUE(whole.problems().isEmpty());
}

// The reference gives the range of each number key, and the reading keeps to
// it: the limits are good, and a number outside them is a wrong value.
TEST_F(ConfigTest, EachNumberKeyRefusesANumberOutsideItsRange)
{
    const QJsonObject groups = SettingsStore::reference().value(QStringLiteral("groups")).toObject();
    const QString path = m_home.filePath(QStringLiteral("range.json"));
    int checked = 0;
    for (auto group = groups.begin(); group != groups.end(); ++group) {
        const QJsonObject keys = group.value().toObject();
        for (auto key = keys.begin(); key != keys.end(); ++key) {
            const QJsonObject entry = key.value().toObject();
            if (!entry.contains(QStringLiteral("minimum")))
                continue;
            ++checked;
            const double minimum = entry.value(QStringLiteral("minimum")).toDouble();
            const double maximum = entry.value(QStringLiteral("maximum")).toDouble();
            const QString name = group.key() + QLatin1Char('.') + key.key();
            const auto isTold = [&](double value) {
                const QJsonObject root{{group.key(), QJsonObject{{key.key(), value}}}};
                write(QStringLiteral("range.json"), QJsonDocument(root).toJson());
                const SettingsStore store(path);
                const bool told = mentions(store.problems(), name + QStringLiteral(" must be a "));
                // The default counts then.
                if (told) {
                    EXPECT_EQ(store.persisted(group.key(), key.key()).toDouble(),
                              entry.value(QStringLiteral("default")).toDouble())
                        << name.toStdString();
                }
                return told;
            };
            EXPECT_FALSE(isTold(minimum)) << name.toStdString();
            EXPECT_FALSE(isTold(maximum)) << name.toStdString();
            EXPECT_TRUE(isTold(maximum + 1)) << name.toStdString();
            // The numbers below the range that have a meaning of their own.
            const bool hasSpecial = name == QLatin1String("Font.size") || name == QLatin1String("Colors.unfocusedDim");
            EXPECT_EQ(entry.contains(QStringLiteral("special")), hasSpecial) << name.toStdString();
            // The default is in the range, or it is the special value.
            const double fallback = entry.value(QStringLiteral("default")).toDouble();
            EXPECT_TRUE((fallback >= minimum && fallback <= maximum)
                        || (hasSpecial && fallback == entry.value(QStringLiteral("special")).toDouble()))
                << name.toStdString();
            EXPECT_EQ(isTold(minimum - 100), !hasSpecial) << name.toStdString();
        }
    }
    EXPECT_GT(checked, 50);
}

// A number outside the range keeps the one in use, and the other changes of
// the save count.
TEST_F(ConfigTest, ANumberOutsideItsRangeKeepsTheOneInUse)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 12}})");
    SettingsStore store(path);
    EXPECT_EQ(store.settings().window.padding, 12);
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 5000, "scrollbarWidth": 20}})");
    store.reload();
    EXPECT_EQ(store.settings().window.padding, 12);
    EXPECT_EQ(store.settings().window.scrollbarWidth, 20);
    // Afterglow keeps to the range when it writes the value itself.
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("scrollbarWidth"), 1));
    EXPECT_EQ(store.settings().window.scrollbarWidth, 4);
    EXPECT_FALSE(mentions(store.problems(), QStringLiteral("Window.scrollbarWidth")));

    // A profile keeps the value below it, and an override has the default.
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/wide.json"), R"({"Window": {"padding": 5000, "scrollbarWidth": 8}})");
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 12}})");
    SettingsStore base(path);
    const Settings wide = base.settingsOfProfile(QStringLiteral("wide"));
    EXPECT_EQ(wide.window.padding, 12);
    EXPECT_EQ(wide.window.scrollbarWidth, 8);
    for (const QString& value : {QStringLiteral("5000"), QStringLiteral("6.7")}) {
        QJsonObject overrides;
        ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Window.padding=") + value));
        SettingsStore overridden(path, overrides);
        EXPECT_EQ(overridden.settings().window.padding, WindowSettings{}.padding) << value.toStdString();
        EXPECT_TRUE(
            mentions(overridden.problems(), QStringLiteral("Window.padding must be a whole number from 0 to 200")))
            << value.toStdString();
    }
}

TEST(Keybinds, SupplementaryUnicodeSurvivesLiteralAndEscapedBindings)
{
    EXPECT_EQ(Keybinds::unescape(QString::fromUtf8("a🙂é\\n")), QByteArray("a🙂é\n"));
    EXPECT_EQ(Keybinds::unescape(QStringLiteral("\\uD83D\\uDE42")), QByteArray("🙂"));
    EXPECT_TRUE(Keybinds::unescape(QStringLiteral("\\uD83D")).isEmpty());
    EXPECT_TRUE(Keybinds::unescape(QStringLiteral("\\uDE42")).isEmpty());
    EXPECT_TRUE(Keybinds::unescape(QStringLiteral("\\uD83D\\u0041")).isEmpty());
}

TEST_F(ConfigTest, BidiAndScriptReadPolicyHaveExplicitDefaultsAndOverrides)
{
    const auto path = write(QStringLiteral("options.json"), "{}");
    SettingsStore defaults(path);
    EXPECT_EQ(defaults.settings().terminal.bidi, AfterglowVt::BidiMode::Off);
    EXPECT_TRUE(defaults.settings().scriptsAllowReadText);
    SettingsStore configured(
        path,
        QJsonObject{{QStringLiteral("Terminal"), QJsonObject{{QStringLiteral("bidi"), QStringLiteral("rtl")}}},
                    {QStringLiteral("Scripts"), QJsonObject{{QStringLiteral("allowReadText"), false}}}});
    EXPECT_EQ(configured.settings().terminal.bidi, AfterglowVt::BidiMode::RightToLeft);
    EXPECT_FALSE(configured.settings().scriptsAllowReadText);
}

TEST_F(ConfigTest, ScriptCommandLimitsHaveDefaultsOverridesAndRanges)
{
    // The two byte limits are KiB in the file and bytes in Settings, as
    // Terminal.pagerOutputLimit.
    const auto path = write(QStringLiteral("commands.json"), "{}");
    const Settings defaults = SettingsStore(path).settings();
    EXPECT_EQ(defaults.scriptCommandTimeout, 600000);
    EXPECT_EQ(defaults.scriptCommandStdinLimit, qint64(1024) << 10);
    EXPECT_EQ(defaults.scriptCommandRunLimit, 16);
    EXPECT_EQ(defaults.scriptCommandOutputLimit, qint64(16384) << 10);
    const auto scripts = SettingsStore::reference()
                             .value(QStringLiteral("groups"))
                             .toObject()
                             .value(QStringLiteral("Scripts"))
                             .toObject();
    EXPECT_EQ(scripts.value(QStringLiteral("commandStdinLimit")).toObject().value(QStringLiteral("default")).toInt(),
              1024);
    EXPECT_EQ(scripts.value(QStringLiteral("commandOutputLimit")).toObject().value(QStringLiteral("default")).toInt(),
              16384);
    const Settings set = SettingsStore(path,
                                       QJsonObject{{QStringLiteral("Scripts"),
                                                    QJsonObject{{QStringLiteral("commandTimeout"), 5000},
                                                                {QStringLiteral("commandStdinLimit"), 0},
                                                                {QStringLiteral("commandRunLimit"), 2},
                                                                {QStringLiteral("commandOutputLimit"), 100}}}})
                             .settings();
    EXPECT_EQ(set.scriptCommandTimeout, 5000);
    EXPECT_EQ(set.scriptCommandStdinLimit, 0); // refuses any input
    EXPECT_EQ(set.scriptCommandRunLimit, 2);
    EXPECT_EQ(set.scriptCommandOutputLimit, qint64(100) << 10);
    const Settings low = SettingsStore(path,
                                       QJsonObject{{QStringLiteral("Scripts"),
                                                    QJsonObject{{QStringLiteral("commandTimeout"), 1000},
                                                                {QStringLiteral("commandStdinLimit"), 0},
                                                                {QStringLiteral("commandRunLimit"), 1},
                                                                {QStringLiteral("commandOutputLimit"), 64}}}})
                             .settings();
    EXPECT_EQ(low.scriptCommandTimeout, 1000);
    EXPECT_EQ(low.scriptCommandStdinLimit, 0);
    EXPECT_EQ(low.scriptCommandRunLimit, 1);
    EXPECT_EQ(low.scriptCommandOutputLimit, qint64(64) << 10);
    // Stdin stays well below the 16 MiB heap of a script, and runs at the
    // 16 waiting handlers of a script.
    const Settings high = SettingsStore(path,
                                        QJsonObject{{QStringLiteral("Scripts"),
                                                     QJsonObject{{QStringLiteral("commandTimeout"), 3600000},
                                                                 {QStringLiteral("commandStdinLimit"), 4096},
                                                                 {QStringLiteral("commandRunLimit"), 16},
                                                                 {QStringLiteral("commandOutputLimit"), 262144}}}})
                              .settings();
    EXPECT_EQ(high.scriptCommandTimeout, 3600000);
    EXPECT_EQ(high.scriptCommandStdinLimit, qint64(4096) << 10);
    EXPECT_EQ(high.scriptCommandRunLimit, 16);
    EXPECT_EQ(high.scriptCommandOutputLimit, qint64(262144) << 10);
    // A value of the wrong type is reported and uses the default.
    SettingsStore wrong(path,
                        QJsonObject{{QStringLiteral("Scripts"),
                                     QJsonObject{{QStringLiteral("commandStdinLimit"), QStringLiteral("lots")},
                                                 {QStringLiteral("commandRunLimit"), true}}}});
    EXPECT_EQ(wrong.settings().scriptCommandStdinLimit, defaults.scriptCommandStdinLimit);
    EXPECT_TRUE(mentions(wrong.problems(), QStringLiteral("Scripts.commandStdinLimit must be a whole number")));
}

TEST(Config, ScriptCommandLimitsOfTheHostMatchTheSettingDefaults)
{
    // ScriptHost starts with its own limits until Application hands it the
    // settings: both must be the documented defaults.
    const ScriptHost::CommandLimits limits;
    const Settings settings;
    EXPECT_EQ(limits.timeoutMs, settings.scriptCommandTimeout);
    EXPECT_EQ(limits.inputBytes, settings.scriptCommandStdinLimit);
    EXPECT_EQ(limits.runs, settings.scriptCommandRunLimit);
    EXPECT_EQ(limits.outputBytes, settings.scriptCommandOutputLimit);
    // The description states the host's rule for disabling a script.
    const QString cpu = SettingsStore::reference()
                            .value(QStringLiteral("groups"))
                            .toObject()
                            .value(QStringLiteral("Scripts"))
                            .toObject()
                            .value(QStringLiteral("cpuBudget"))
                            .toObject()
                            .value(QStringLiteral("description"))
                            .toString();
    EXPECT_TRUE(cpu.contains(QStringLiteral("After %1 such seconds, each less than %2 seconds after")
                                 .arg(ScriptHost::MaxCpuOverruns)
                                 .arg(ScriptHost::CpuOverrunGapMs / 1000)))
        << cpu.toStdString();
}

TEST_F(ConfigTest, ExternalThemeWatchRecoversCreationReplacementAndDeletion)
{
    const auto app = watchApplication();
    const auto theme = m_home.filePath(QStringLiteral("new/sub/theme.json"));
    const auto config =
        write(QStringLiteral("watch.json"),
              QJsonDocument(QJsonObject{{QStringLiteral("Colors"),
                                         QJsonObject{{QStringLiteral("theme"), theme},
                                                     {QStringLiteral("foreground"), QStringLiteral("#112233")}}}})
                  .toJson());
    SettingsStore store(config);
    auto waitFor = [&](Rgb color) {
        QElapsedTimer timer;
        timer.start();
        do {
            QCoreApplication::processEvents();
            QThread::msleep(5);
            if (same(store.settings().terminal.defaultForeground, color))
                return true;
        } while (timer.elapsed() < 2500);
        return false;
    };
    auto replace = [&](const QByteArray& value) {
        QSaveFile file(theme);
        EXPECT_TRUE(file.open(QIODevice::WriteOnly));
        EXPECT_EQ(file.write(value), value.size());
        EXPECT_TRUE(file.commit());
    };
    ASSERT_TRUE(QDir().mkpath(QFileInfo(theme).absolutePath()));
    replace("{\"foreground\":\"#445566\"}");
    ASSERT_TRUE(waitFor({0x44, 0x55, 0x66}));
    replace("{\"foreground\":\"#778899\"}");
    ASSERT_TRUE(waitFor({0x77, 0x88, 0x99}));
    ASSERT_TRUE(QFile::remove(theme));
    ASSERT_TRUE(waitFor({0x11, 0x22, 0x33}));
    replace("{\"foreground\":\"#aabbcc\"}");
    ASSERT_TRUE(waitFor({0xaa, 0xbb, 0xcc}));
    const auto other = write(QStringLiteral("other.json"), "{\"foreground\":\"#123456\"}");
    QFile file(config);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(
        QJsonDocument(QJsonObject{{QStringLiteral("Colors"), QJsonObject{{QStringLiteral("theme"), other}}}}).toJson());
    file.close();
    ASSERT_TRUE(waitFor({0x12, 0x34, 0x56}));
    // After the switch only the new theme is watched. A reload that changes
    // nothing emits nothing, so the watched set is what shows a stale watch.
    const QStringList watched = store.watchedPaths();
    EXPECT_TRUE(watched.contains(config));
    EXPECT_TRUE(watched.contains(other));
    EXPECT_FALSE(watched.contains(theme));
}

TEST_F(ConfigTest, WritesOneKeyAndKeepsTheRest)
{
    const QString path =
        write(QStringLiteral("config.json"), R"({"Font": {"size": 15}, "Shaders": {"window": ["bloom"]}})");
    SettingsStore store(path);
    ASSERT_TRUE(
        store.write(QStringLiteral("Shaders"), QStringLiteral("overview"), QStringLiteral("scripted-overview.wall")));
    EXPECT_EQ(store.settings().shaders.overview, QStringLiteral("scripted-overview.wall"));
    EXPECT_EQ(store.settings().shaders.window, QStringList{QStringLiteral("bloom")});
    EXPECT_EQ(store.settings().font.sizePoints, 15.0f);
    SettingsStore reread(path);
    EXPECT_EQ(reread.settings().shaders.overview, QStringLiteral("scripted-overview.wall"));
}

TEST_F(ConfigTest, SecurityPoliciesDefaultAndOverride)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    const Settings& d = defaults.settings();
    EXPECT_EQ(d.clipboardWrite, Settings::Permission::Allow);
    EXPECT_EQ(d.links.schemes,
              (QStringList{QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("mailto"),
                           QStringLiteral("ftp"), QStringLiteral("file")}));

    SettingsStore custom(write(QStringLiteral("custom.json"), R"({
        "Terminal": {"allowScreenReadback": true, "graphicsFileTransfer": "DENY", "clipboardWrite": "ask"},
        "Links": {"schemes": [" HTTPS ", "gemini:", "", "https"]}
    })"));
    const Settings& c = custom.settings();
    // The terminal core enforces them: they are its options.
    EXPECT_TRUE(c.terminal.allowScreenReadback);
    EXPECT_FALSE(c.terminal.graphicsFileTransfer);
    EXPECT_FALSE(d.terminal.allowScreenReadback);
    EXPECT_TRUE(d.terminal.graphicsFileTransfer);
    EXPECT_EQ(c.clipboardWrite, Settings::Permission::Ask);
    // Trimmed, lower case, without the colon or repeats.
    EXPECT_EQ(c.links.schemes, (QStringList{QStringLiteral("https"), QStringLiteral("gemini")}));

    // Not a choice: the default. graphicsFileTransfer has no ask.
    SettingsStore invalid(write(QStringLiteral("invalid.json"),
                                R"({"Terminal": {"graphicsFileTransfer": "ask", "clipboardWrite": "maybe"}})"));
    EXPECT_TRUE(invalid.settings().terminal.graphicsFileTransfer);
    EXPECT_EQ(invalid.settings().clipboardWrite, Settings::Permission::Allow);
}

TEST(Keybinds, EndScriptKeyModeHasADefaultChord)
{
    const Keybinds kb = Keybinds::defaults();
    EXPECT_EQ(Keybinds::token(Action::EndScriptKeyMode), QStringLiteral("end_script_key_mode"));
    const QKeyEvent press(QEvent::KeyPress, Qt::Key_Escape, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(kb.match(&press), Action::EndScriptKeyMode);
    const Keybinds moved = Keybinds::fromMap({{QStringLiteral("end_script_key_mode"), QStringLiteral("Ctrl+Alt+Q")}});
    EXPECT_EQ(moved.match(&press), Action::None);
    const QKeyEvent other(QEvent::KeyPress, Qt::Key_Q, Qt::ControlModifier | Qt::AltModifier);
    EXPECT_EQ(moved.match(&other), Action::EndScriptKeyMode);
}

TEST(Keybinds, CancelOverlayHasADefaultChord)
{
    const Keybinds kb = Keybinds::defaults();
    EXPECT_EQ(Keybinds::token(Action::CancelOverlay), QStringLiteral("cancel_overlay"));
    EXPECT_EQ(Keybinds::defaultMap().value(QStringLiteral("cancel_overlay")).toString(),
              QStringLiteral("Ctrl+Shift+Alt+Escape"));
    const QKeyEvent press(QEvent::KeyPress, Qt::Key_Escape, Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
    EXPECT_EQ(kb.match(&press), Action::CancelOverlay);
    // The chord without Alt still ends a script's key mode.
    const QKeyEvent endMode(QEvent::KeyPress, Qt::Key_Escape, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(kb.match(&endMode), Action::EndScriptKeyMode);
    const Keybinds moved = Keybinds::fromMap({{QStringLiteral("cancel_overlay"), QStringLiteral("Ctrl+Alt+Q")}});
    EXPECT_EQ(moved.match(&press), Action::None);
    const QKeyEvent other(QEvent::KeyPress, Qt::Key_Q, Qt::ControlModifier | Qt::AltModifier);
    EXPECT_EQ(moved.match(&other), Action::CancelOverlay);
}

TEST_F(ConfigTest, FontFollowsTheDesktopUntilSet)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    const AfterglowRender::FontSpec& d = defaults.settings().font;
    EXPECT_FALSE(d.regular.family.empty());
    EXPECT_EQ(d.bold.family, d.regular.family);
    EXPECT_GT(d.sizePoints, 0.0f);
    // qGuiApp is a cast that a QCoreApplication passes too.
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        // No platform theme to ask: fontconfig's alias at 11 points.
        EXPECT_EQ(d.regular.family, "monospace");
        EXPECT_FLOAT_EQ(d.sizePoints, 11.0f);
    }
    EXPECT_EQ(d.features, (std::vector<std::string>{"calt", "liga"}));
    EXPECT_DOUBLE_EQ(defaults.settings().fontSizeStep, 1.0);

    SettingsStore custom(
        write(QStringLiteral("custom.json"), R"({"Font": {"family": " Iosevka ", "size": 13.5, "sizeStep": 0.5,
                                                                           "features": ["-liga"]}})"));
    const AfterglowRender::FontSpec& c = custom.settings().font;
    EXPECT_EQ(c.regular.family, "Iosevka");
    EXPECT_EQ(c.boldItalic.family, "Iosevka");
    EXPECT_FLOAT_EQ(c.sizePoints, 13.5f);
    EXPECT_EQ(c.features, std::vector<std::string>{"-liga"});
    EXPECT_DOUBLE_EQ(custom.settings().fontSizeStep, 0.5);

    SettingsStore small(write(QStringLiteral("small.json"), R"({"Font": {"size": 4, "sizeStep": 12}})"));
    EXPECT_FLOAT_EQ(small.settings().font.sizePoints, 4.0f);
    EXPECT_DOUBLE_EQ(small.settings().fontSizeStep, 12.0);
    // Negative sizes mean the desktop's, as 0 does. One between 0 and 4 is wrong.
    SettingsStore negative(write(QStringLiteral("negative.json"), R"({"Font": {"size": -3}})"));
    EXPECT_FLOAT_EQ(negative.settings().font.sizePoints, d.sizePoints);
    EXPECT_TRUE(negative.problems().isEmpty());
    SettingsStore tiny(write(QStringLiteral("tiny.json"), R"({"Font": {"size": 2}})"));
    EXPECT_FLOAT_EQ(tiny.settings().font.sizePoints, d.sizePoints);
    EXPECT_TRUE(mentions(tiny.problems(), QStringLiteral("Font.size must be a number from 4 to 96")));
}

TEST_F(ConfigTest, DoubleKeysRejectNonFiniteValues)
{
    const QString path = write(QStringLiteral("config.json"), "{}");
    // Overrides are not parsed from text, so they can carry what JSON cannot.
    const QJsonObject overrides{{QStringLiteral("Font"),
                                 QJsonObject{{QStringLiteral("size"), std::numeric_limits<double>::quiet_NaN()},
                                             {QStringLiteral("gamma"), std::numeric_limits<double>::infinity()}}}};
    SettingsStore store(path, overrides);
    EXPECT_TRUE(std::isfinite(store.settings().font.sizePoints));
    // The default, the desktop's size, not some clamped value.
    EXPECT_FLOAT_EQ(store.settings().font.sizePoints, SettingsStore(path).settings().font.sizePoints);
    EXPECT_FLOAT_EQ(store.settings().font.gamma, 1.0f); // the default, not the maximum
}

TEST_F(ConfigTest, AnimationCurvesAndTextBlinkDefaultAndOverride)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    const Settings& d = defaults.settings();
    EXPECT_EQ(d.animation.cursorCurve, QStringLiteral("spring:48,1"));
    EXPECT_EQ(d.animation.scrollCurve, QStringLiteral("spring:26,1"));
    EXPECT_EQ(d.animation.bellCurve, QStringLiteral("spring:14,1"));
    EXPECT_EQ(d.animation.cursorDuration, 150);
    EXPECT_EQ(d.quickTerminal.curve, QStringLiteral("spring:22,1"));
    EXPECT_EQ(d.quickTerminal.duration, 150);
    EXPECT_EQ(d.textBlinkInterval, 500);

    SettingsStore custom(write(QStringLiteral("custom.json"), R"({
        "Animation": {"cursorCurve": " 0.2,0,0,1 ", "cursorDuration": 90, "scrollCurve": "spring:10,0.8",
                      "bellCurve": "elastic-out", "bellDuration": 5000, "scrollDuration": 16},
        "QuickTerminal": {"curve": "spring:30,1", "duration": 300},
        "Terminal": {"textBlinkInterval": 100}
    })"));
    const Settings& c = custom.settings();
    EXPECT_EQ(c.animation.cursorCurve, QStringLiteral("0.2,0,0,1"));
    EXPECT_EQ(c.animation.cursorDuration, 90);
    EXPECT_EQ(c.animation.scrollCurve, QStringLiteral("spring:10,0.8"));
    EXPECT_EQ(c.animation.scrollDuration, 16);
    EXPECT_EQ(c.animation.bellCurve, QStringLiteral("elastic-out"));
    EXPECT_EQ(c.animation.bellDuration, 5000);
    EXPECT_EQ(c.quickTerminal.curve, QStringLiteral("spring:30,1"));
    EXPECT_EQ(c.quickTerminal.duration, 300);
    EXPECT_EQ(c.textBlinkInterval, 100);
}

TEST_F(ConfigTest, PopupDimDefaultsOverridesAndLimits)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_DOUBLE_EQ(defaults.settings().window.popupDim, 0.35);
    SettingsStore off(write(QStringLiteral("off.json"), R"({"Colors": {"popupDim": 0}})"));
    EXPECT_DOUBLE_EQ(off.settings().window.popupDim, 0.0);
    SettingsStore custom(write(QStringLiteral("custom.json"), R"({"Colors": {"popupDim": 0.6}})"));
    EXPECT_DOUBLE_EQ(custom.settings().window.popupDim, 0.6);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Colors": {"popupDim": 1}})"));
    EXPECT_DOUBLE_EQ(high.settings().window.popupDim, 1.0);
}

TEST_F(ConfigTest, TheDefaultShadersAreTheBundledEventPacksAndNoLayerShaders)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    const ShaderRefs& shaders = defaults.settings().shaders;
    EXPECT_EQ(shaders.overview, QStringLiteral("phosphor-overview"));
    EXPECT_EQ(shaders.tabTransition, QStringLiteral("phosphor-tabs"));
    EXPECT_EQ(shaders.paneEffects, QStringLiteral("phosphor-panes"));
    EXPECT_EQ(shaders.overlayTransition, QStringLiteral("overlay-fade"));
    // A default names a pack that installs: the example packs do not.
    for (const QString* ref :
         {&shaders.overview, &shaders.tabTransition, &shaders.paneEffects, &shaders.overlayTransition}) {
        EXPECT_TRUE(
            QFile::exists(QStringLiteral(AFTERGLOW_BUNDLED_SHADERS "/") + *ref + QStringLiteral("/metadata.json")))
            << ref->toStdString();
    }
    // The layer chains draw nothing until the user names a pack.
    EXPECT_EQ(shaders.size(), 4);
}

TEST_F(ConfigTest, ComputeOfRenderGraphsIsOnByDefaultAndCanBeTurnedOff)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_TRUE(defaults.settings().shaderCompute);
    SettingsStore off(write(QStringLiteral("off.json"), R"({"Shaders": {"compute": false}})"));
    EXPECT_FALSE(off.settings().shaderCompute);
    // The words of a boolean count, and a value that is not a boolean gives the default.
    SettingsStore word(write(QStringLiteral("word.json"), R"({"Shaders": {"compute": "no"}})"));
    EXPECT_FALSE(word.settings().shaderCompute);
    SettingsStore wrong(write(QStringLiteral("wrong.json"), R"({"Shaders": {"compute": "sometimes"}})"));
    EXPECT_TRUE(wrong.settings().shaderCompute);
}

TEST_F(ConfigTest, TheLoopLimitOfScriptGraphsHasADefaultAndARange)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().scriptGraphLoopLimit, 4096);
    SettingsStore lower(write(QStringLiteral("lower.json"), R"({"Scripts": {"graphLoopLimit": 1000}})"));
    EXPECT_EQ(lower.settings().scriptGraphLoopLimit, 1000);
    SettingsStore least(write(QStringLiteral("least.json"), R"({"Scripts": {"graphLoopLimit": 1}})"));
    EXPECT_EQ(least.settings().scriptGraphLoopLimit, 1);
    SettingsStore huge(write(QStringLiteral("huge.json"), R"({"Scripts": {"graphLoopLimit": 65536}})"));
    EXPECT_EQ(huge.settings().scriptGraphLoopLimit, 65536);
}

TEST_F(ConfigTest, TheCacheOfScriptGraphStagesHasADefaultAndARange)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().scriptGraphCacheEntries, 256);
    SettingsStore none(write(QStringLiteral("none.json"), R"({"Scripts": {"graphCacheEntries": 0}})"));
    EXPECT_EQ(none.settings().scriptGraphCacheEntries, 0);
    SettingsStore huge(write(QStringLiteral("huge.json"), R"({"Scripts": {"graphCacheEntries": 4096}})"));
    EXPECT_EQ(huge.settings().scriptGraphCacheEntries, 4096);
}

TEST_F(ConfigTest, TheMemoryAndCompileTimeOfScriptGraphsHaveDefaultsAndRanges)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().shaderGraphMemory, 256);
    EXPECT_EQ(defaults.settings().scriptGraphCompileTime, 10);
    SettingsStore set(
        write(QStringLiteral("set.json"), R"({"Shaders": {"graphMemory": 512}, "Scripts": {"graphCompileTime": 3}})"));
    EXPECT_EQ(set.settings().shaderGraphMemory, 512);
    EXPECT_EQ(set.settings().scriptGraphCompileTime, 3);
    SettingsStore low(
        write(QStringLiteral("low.json"), R"({"Shaders": {"graphMemory": 16}, "Scripts": {"graphCompileTime": 1}})"));
    EXPECT_EQ(low.settings().shaderGraphMemory, 16);
    EXPECT_EQ(low.settings().scriptGraphCompileTime, 1);
    SettingsStore high(write(QStringLiteral("high.json"),
                             R"({"Shaders": {"graphMemory": 4096}, "Scripts": {"graphCompileTime": 60}})"));
    EXPECT_EQ(high.settings().shaderGraphMemory, 4096);
    EXPECT_EQ(high.settings().scriptGraphCompileTime, 60);
}

TEST_F(ConfigTest, TheGpuTimeOfScriptGraphsHasDefaultsAndRanges)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().scriptGraphGpuBudget, 8);
    EXPECT_EQ(defaults.settings().scriptGraphGpuFrameLimit, 100);
    SettingsStore given(
        write(QStringLiteral("given.json"), R"({"Scripts": {"graphGpuBudget": 5, "graphGpuFrameLimit": 250}})"));
    EXPECT_EQ(given.settings().scriptGraphGpuBudget, 5);
    EXPECT_EQ(given.settings().scriptGraphGpuFrameLimit, 250);
    SettingsStore low(
        write(QStringLiteral("low.json"), R"({"Scripts": {"graphGpuBudget": 1, "graphGpuFrameLimit": 20}})"));
    EXPECT_EQ(low.settings().scriptGraphGpuBudget, 1);
    EXPECT_EQ(low.settings().scriptGraphGpuFrameLimit, 20);
    SettingsStore high(
        write(QStringLiteral("high.json"), R"({"Scripts": {"graphGpuBudget": 100, "graphGpuFrameLimit": 5000}})"));
    EXPECT_EQ(high.settings().scriptGraphGpuBudget, 100);
    EXPECT_EQ(high.settings().scriptGraphGpuFrameLimit, 5000);
}

TEST_F(ConfigTest, OverlayTransitionAndFadeDefaultsOverridesAndLimits)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().shaders.overlayTransition, QStringLiteral("overlay-fade"));
    EXPECT_EQ(defaults.settings().animation.overlayCurve, QStringLiteral("0.4,0,0.2,1"));
    EXPECT_EQ(defaults.settings().animation.overlayDuration, 180);

    SettingsStore custom(write(QStringLiteral("custom.json"),
                               R"({"Animation": {"overlayCurve": " spring:20,1 ", "overlayDuration": 600}})"));
    EXPECT_EQ(custom.settings().animation.overlayCurve, QStringLiteral("spring:20,1"));
    EXPECT_EQ(custom.settings().animation.overlayDuration, 600);

    // An invalid curve is the default, not a curve that the fade cannot run.
    SettingsStore invalid(write(QStringLiteral("invalid.json"), R"({"Animation": {"overlayCurve": "not-a-curve"}})"));
    EXPECT_EQ(invalid.settings().animation.overlayCurve, QStringLiteral("0.4,0,0.2,1"));
    EXPECT_TRUE(mentions(invalid.problems(), QStringLiteral("Animation.overlayCurve is not a curve")));

    // The setting keeps an empty reference and a package's <package>.<pack>
    // as written (ShaderControlsTest resolves them into the chain).
    SettingsStore none(write(QStringLiteral("none.json"), R"({"Shaders": {"overlayTransition": ""}})"));
    EXPECT_TRUE(none.settings().shaders.overlayTransition.isEmpty());
    SettingsStore packaged(
        write(QStringLiteral("packaged.json"), R"({"Shaders": {"overlayTransition": " my-kit.dissolve "}})"));
    EXPECT_EQ(packaged.settings().shaders.overlayTransition, QStringLiteral("my-kit.dissolve"));

    SettingsStore low(write(QStringLiteral("low.json"), R"({"Animation": {"overlayDuration": 16}})"));
    EXPECT_EQ(low.settings().animation.overlayDuration, 16);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Animation": {"overlayDuration": 5000}})"));
    EXPECT_EQ(high.settings().animation.overlayDuration, 5000);
}

TEST_F(ConfigTest, ContextDurationDefaultOverrideAndLimits)
{
    // A portal has its own time: it is longer than a pane's open and close.
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().animation.contextDuration, 1000);
    EXPECT_EQ(defaults.settings().animation.paneEffectDuration, 420);

    SettingsStore custom(write(QStringLiteral("custom.json"), R"({"Animation": {"contextDuration": 2500}})"));
    EXPECT_EQ(custom.settings().animation.contextDuration, 2500);
    EXPECT_EQ(custom.settings().animation.paneEffectDuration, 420);

    SettingsStore low(write(QStringLiteral("low.json"), R"({"Animation": {"contextDuration": 16}})"));
    EXPECT_EQ(low.settings().animation.contextDuration, 16);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Animation": {"contextDuration": 5000}})"));
    EXPECT_EQ(high.settings().animation.contextDuration, 5000);
}

TEST_F(ConfigTest, SilenceSecondsHaveADefaultAndLimits)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().silenceSeconds, 10);
    SettingsStore custom(write(QStringLiteral("custom.json"), R"({"Terminal": {"silenceSeconds": 30}})"));
    EXPECT_EQ(custom.settings().silenceSeconds, 30);
    SettingsStore low(write(QStringLiteral("low.json"), R"({"Terminal": {"silenceSeconds": 1}})"));
    EXPECT_EQ(low.settings().silenceSeconds, 1);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Terminal": {"silenceSeconds": 86400}})"));
    EXPECT_EQ(high.settings().silenceSeconds, 86400);
}

TEST_F(ConfigTest, PagerOutputLimitIsKibibytesWithLimits)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().pagerOutputLimit, std::size_t(1024) << 10);

    SettingsStore custom(write(QStringLiteral("custom.json"), R"({"Terminal": {"pagerOutputLimit": 4096}})"));
    EXPECT_EQ(custom.settings().pagerOutputLimit, std::size_t(4096) << 10);

    SettingsStore low(write(QStringLiteral("low.json"), R"({"Terminal": {"pagerOutputLimit": 1}})"));
    EXPECT_EQ(low.settings().pagerOutputLimit, std::size_t(1) << 10);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Terminal": {"pagerOutputLimit": 65536}})"));
    EXPECT_EQ(high.settings().pagerOutputLimit, std::size_t(65536) << 10);
}

TEST_F(ConfigTest, FileTransferDeltaLimitIsGibibytesWithLimits)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().fileTransferDeltaLimit, qint64(64) << 30);
    // The transfer service keeps the same default for a worker that gets no setting.
    EXPECT_EQ(Settings{}.fileTransferDeltaLimit, FileTransfer::DefaultDeltaLimit);

    SettingsStore custom(write(QStringLiteral("custom.json"), R"({"Terminal": {"fileTransferDeltaLimit": 2}})"));
    EXPECT_EQ(custom.settings().fileTransferDeltaLimit, qint64(2) << 30);

    SettingsStore off(write(QStringLiteral("off.json"), R"({"Terminal": {"fileTransferDeltaLimit": 0}})"));
    EXPECT_EQ(off.settings().fileTransferDeltaLimit, 0);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Terminal": {"fileTransferDeltaLimit": 1048576}})"));
    EXPECT_EQ(high.settings().fileTransferDeltaLimit, qint64(1048576) << 30);
}

TEST_F(ConfigTest, DragAnswerWaitIsMillisecondsWithLimits)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().dragAnswerWait, 100);
    // The drag and drop handler keeps the same default for a pane that gets no setting.
    EXPECT_EQ(Settings{}.dragAnswerWait, DragDrop::DefaultAnswerWaitMs);
    SettingsStore custom(write(QStringLiteral("custom.json"), R"({"Terminal": {"dragAnswerWait": 250}})"));
    EXPECT_EQ(custom.settings().dragAnswerWait, 250);
    SettingsStore off(write(QStringLiteral("off.json"), R"({"Terminal": {"dragAnswerWait": 0}})"));
    EXPECT_EQ(off.settings().dragAnswerWait, 0);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Terminal": {"dragAnswerWait": 1000}})"));
    EXPECT_EQ(high.settings().dragAnswerWait, 1000);
}

TEST_F(ConfigTest, RemoteCommandsOverSshAreOffByDefault)
{
    // On, a remote host can start local code: the user turns it on.
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_FALSE(defaults.settings().sshRemoteCommands);
    SettingsStore on(write(QStringLiteral("on.json"), R"({"Terminal": {"sshRemoteCommands": true}})"));
    EXPECT_TRUE(on.settings().sshRemoteCommands);
}

TEST_F(ConfigTest, DragSelectionIsOffByDefault)
{
    // As in Kitty: a press inside the selection starts a new selection.
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_FALSE(defaults.settings().mouse.dragSelection);
    SettingsStore on(write(QStringLiteral("on.json"), R"({"Mouse": {"dragSelection": true}})"));
    EXPECT_TRUE(on.settings().mouse.dragSelection);
}

TEST_F(ConfigTest, DragTreeLifetimeIsMinutesWithLimits)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().dragTreeLifetime, 10);
    // The trees keep the same default in a process that applies no setting.
    EXPECT_EQ(Settings{}.dragTreeLifetime, DragTrees::DefaultLifetime.count());
    SettingsStore custom(write(QStringLiteral("custom.json"), R"({"Terminal": {"dragTreeLifetime": 60}})"));
    EXPECT_EQ(custom.settings().dragTreeLifetime, 60);
    SettingsStore low(write(QStringLiteral("low.json"), R"({"Terminal": {"dragTreeLifetime": 1}})"));
    EXPECT_EQ(low.settings().dragTreeLifetime, 1);
    SettingsStore high(write(QStringLiteral("high.json"), R"({"Terminal": {"dragTreeLifetime": 1440}})"));
    EXPECT_EQ(high.settings().dragTreeLifetime, 1440);
}

TEST_F(ConfigTest, IntervalsOfBellsStatusPasteReadsAndAutoScrollAreSettings)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_EQ(defaults.settings().bellSoundInterval, 250);
    EXPECT_EQ(defaults.settings().statusNotificationInterval, 3000);
    EXPECT_EQ(defaults.settings().pasteReadTimeout, 10);
    EXPECT_EQ(defaults.settings().mouse.autoScrollInterval, 50);
    EXPECT_EQ(defaults.settings().control.eventInterval, 100);

    SettingsStore custom(write(QStringLiteral("custom.json"), R"({
        "Terminal": {"bellSoundInterval": 0, "pasteReadTimeout": 30},
        "Notifications": {"statusInterval": 0},
        "Mouse": {"autoScrollInterval": 120},
        "Control": {"eventInterval": 0}
    })"));
    EXPECT_EQ(custom.settings().control.eventInterval, 0);
    EXPECT_EQ(custom.settings().bellSoundInterval, 0);
    EXPECT_EQ(custom.settings().statusNotificationInterval, 0);
    EXPECT_EQ(custom.settings().pasteReadTimeout, 30);
    EXPECT_EQ(custom.settings().mouse.autoScrollInterval, 120);

    SettingsStore limits(write(QStringLiteral("limits.json"), R"({
        "Terminal": {"bellSoundInterval": 10000, "pasteReadTimeout": 1},
        "Mouse": {"autoScrollInterval": 10},
        "Control": {"eventInterval": 10000}
    })"));
    EXPECT_EQ(limits.settings().control.eventInterval, 10000);
    EXPECT_EQ(limits.settings().bellSoundInterval, 10000);
    EXPECT_EQ(limits.settings().pasteReadTimeout, 1);
    EXPECT_EQ(limits.settings().mouse.autoScrollInterval, 10);
}

TEST_F(ConfigTest, FingerScrollsAreSettingsWithKittysDefaults)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    EXPECT_DOUBLE_EQ(defaults.settings().mouse.momentumScroll, 0.96);
    EXPECT_DOUBLE_EQ(defaults.settings().mouse.touchScrollMultiplier, 1.0);
    EXPECT_EQ(defaults.settings().mouse.touchSelectHold, 400);
    // The coast keeps the same friction in a window that has applied no
    // setting yet.
    EXPECT_DOUBLE_EQ(Settings{}.mouse.momentumScroll, MomentumScroll::DefaultFriction);
    EXPECT_DOUBLE_EQ(MomentumScroll{}.friction(), MomentumScroll::DefaultFriction);

    SettingsStore custom(
        write(QStringLiteral("custom.json"),
              R"({"Mouse": {"momentumScroll": 0, "touchScrollMultiplier": -2.5, "touchSelectHold": 800}})"));
    EXPECT_DOUBLE_EQ(custom.settings().mouse.momentumScroll, 0.0);
    EXPECT_DOUBLE_EQ(custom.settings().mouse.touchScrollMultiplier, -2.5);
    EXPECT_EQ(custom.settings().mouse.touchSelectHold, 800);

    SettingsStore high(
        write(QStringLiteral("high.json"),
              R"({"Mouse": {"momentumScroll": 1, "touchScrollMultiplier": 10, "touchSelectHold": 2000}})"));
    EXPECT_DOUBLE_EQ(high.settings().mouse.momentumScroll, 1.0);
    EXPECT_DOUBLE_EQ(high.settings().mouse.touchScrollMultiplier, 10.0);
    EXPECT_EQ(high.settings().mouse.touchSelectHold, 2000);

    SettingsStore low(
        write(QStringLiteral("low.json"),
              R"({"Mouse": {"momentumScroll": 0, "touchScrollMultiplier": -10, "touchSelectHold": 100}})"));
    EXPECT_DOUBLE_EQ(low.settings().mouse.momentumScroll, 0.0);
    EXPECT_DOUBLE_EQ(low.settings().mouse.touchScrollMultiplier, -10.0);
    EXPECT_EQ(low.settings().mouse.touchSelectHold, 100);
}

TEST_F(ConfigTest, HighlightColoursComeFromTheConfigAndTheTheme)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    const HighlightColors& d = defaults.settings().colors;
    EXPECT_TRUE(same(d.searchMatch, {0xe5, 0xc0, 0x7b}));
    EXPECT_TRUE(same(d.searchCurrentMatch, {0xff, 0x8c, 0x42}));
    EXPECT_TRUE(same(d.searchMatchText, {0x10, 0x10, 0x10}));
    EXPECT_TRUE(same(d.visualBell, {0xff, 0xff, 0xff}));
    EXPECT_DOUBLE_EQ(d.visualBellIntensity, 0.18);

    SettingsStore custom(write(QStringLiteral("custom.json"), R"({"Colors": {
        "searchMatch": "#010203", "searchCurrentMatch": "#040506", "searchMatchText": "not a colour",
        "visualBell": "#ff0000", "visualBellIntensity": 1}})"));
    const HighlightColors& c = custom.settings().colors;
    EXPECT_TRUE(same(c.searchMatch, {1, 2, 3}));
    EXPECT_TRUE(same(c.searchCurrentMatch, {4, 5, 6}));
    EXPECT_TRUE(same(c.searchMatchText, {0x10, 0x10, 0x10})); // invalid: the default
    EXPECT_TRUE(same(c.visualBell, {0xff, 0, 0}));
    EXPECT_DOUBLE_EQ(c.visualBellIntensity, 1.0);

    // A theme's colors replace the config's; what it leaves out stays.
    QDir().mkpath(m_home.path() + QStringLiteral("/themes"));
    write(
        QStringLiteral("themes/marks.json"),
        R"({"background": "#000000", "searchMatch": "#111111", "visualBell": "#222222", "visualBellIntensity": 0.5})");
    SettingsStore themed(
        write(QStringLiteral("themed.json"),
              R"({"Colors": {"theme": "marks", "searchMatch": "#010203", "searchCurrentMatch": "#040506"}})"));
    const HighlightColors& t = themed.settings().colors;
    EXPECT_TRUE(same(t.searchMatch, {0x11, 0x11, 0x11}));
    EXPECT_TRUE(same(t.searchCurrentMatch, {4, 5, 6}));
    EXPECT_TRUE(same(t.visualBell, {0x22, 0x22, 0x22}));
    EXPECT_DOUBLE_EQ(t.visualBellIntensity, 0.5);
}

TEST(Themes, ReadsHighlightColours)
{
    const auto json = Themes::parse(R"({"searchCurrentMatch": "#123456", "searchMatchText": "#000000",
                                        "visualBellIntensity": 2})");
    ASSERT_TRUE(json);
    EXPECT_TRUE(json->searchCurrentMatch == Rgb(0x12, 0x34, 0x56));
    EXPECT_TRUE(json->searchMatchText == Rgb(0, 0, 0));
    EXPECT_FALSE(json->visualBellIntensity.has_value()); // out of range
    const auto kitty = Themes::parse("visual_bell_color #abcdef\n");
    ASSERT_TRUE(kitty);
    EXPECT_TRUE(kitty->visualBell == Rgb(0xab, 0xcd, 0xef));
    // An intensity alone is not a theme.
    EXPECT_FALSE(Themes::parse(R"({"visualBellIntensity": 0.4})"));
}

TEST_F(ConfigTest, LimitsDefaultAndOverride)
{
    SettingsStore defaults(write(QStringLiteral("default.json"), "{}"));
    const Settings& d = defaults.settings();
    EXPECT_EQ(d.terminal.graphicsQuota, std::size_t(320) << 20);
    EXPECT_EQ(d.notificationRateLimit, 20);
    EXPECT_EQ(d.notificationRateWindow, 10);
    EXPECT_TRUE(d.notifications);
    EXPECT_EQ(d.hintAlphabet, QStringLiteral("asdfjklghqweruiopzxcvbnmty"));
    EXPECT_EQ(d.quickTerminal.position, QuickTerminalSettings::Position::Top);
    EXPECT_TRUE(d.quickTerminal.screen.isEmpty());
    EXPECT_EQ(d.audio, AudioSettings{});
    EXPECT_EQ(d.audio.framerate, 60);
    EXPECT_EQ(d.audio.smoothing, 65);
    EXPECT_DOUBLE_EQ(d.audio.extraSmoothing, 0.2);
    EXPECT_EQ(d.audio.lowerCutoff, 50);
    EXPECT_EQ(d.audio.higherCutoff, 10000);

    SettingsStore custom(write(QStringLiteral("custom.json"), R"({
        "Graphics": {"quota": 64},
        "Notifications": {"rateLimit": 0, "rateWindow": 60, "enabled": false},
        "Hints": {"alphabet": "Q W E R"},
        "QuickTerminal": {"position": "bottom", "screen": " DP-1 "},
        "Audio": {"framerate": 144, "smoothing": 30, "extraSmoothing": 0.95, "lowerCutoff": 20, "higherCutoff": 12000}
    })"));
    const Settings& c = custom.settings();
    EXPECT_EQ(c.terminal.graphicsQuota, std::size_t(64) << 20);
    EXPECT_EQ(c.notificationRateLimit, 0);
    EXPECT_EQ(c.notificationRateWindow, 60);
    EXPECT_FALSE(c.notifications);
    EXPECT_EQ(c.hintAlphabet, QStringLiteral("qwer"));
    EXPECT_TRUE(custom.problems().filter(QStringLiteral("Hints.alphabet")).isEmpty());
    EXPECT_EQ(c.quickTerminal.position, QuickTerminalSettings::Position::Bottom);
    EXPECT_EQ(c.quickTerminal.screen, QStringLiteral("DP-1"));
    EXPECT_EQ(c.audio.framerate, 144);
    EXPECT_EQ(c.audio.smoothing, 30);
    EXPECT_DOUBLE_EQ(c.audio.extraSmoothing, 0.95);
    EXPECT_EQ(c.audio.lowerCutoff, 20);
    EXPECT_EQ(c.audio.higherCutoff, 12000);

    // Repeated letters, a single letter and non-letters fall back to the
    // default, and the user hears of it.
    for (const char* alphabet : {"aab", "a", "ab1"}) {
        SettingsStore bad(
            write(QStringLiteral("bad.json"), QByteArray(R"({"Hints": {"alphabet": ")") + alphabet + "\"}}"));
        EXPECT_EQ(bad.settings().hintAlphabet, QStringLiteral("asdfjklghqweruiopzxcvbnmty")) << alphabet;
        EXPECT_TRUE(mentions(bad.problems(), QStringLiteral("Hints.alphabet"))) << alphabet;
    }
    SettingsStore quotaFloor(
        write(QStringLiteral("quota.json"),
              R"({"Graphics": {"quota": 16}, "Notifications": {"rateLimit": 0, "rateWindow": 1}})"));
    EXPECT_EQ(quotaFloor.settings().terminal.graphicsQuota, std::size_t(16) << 20);
    EXPECT_EQ(quotaFloor.settings().notificationRateLimit, 0);
    EXPECT_EQ(quotaFloor.settings().notificationRateWindow, 1);
    SettingsStore windowCeiling(write(QStringLiteral("window.json"), R"({"Notifications": {"rateWindow": 3600}})"));
    EXPECT_EQ(windowCeiling.settings().notificationRateWindow, 3600);
    // The switch moved to the Notifications group: the old key is unknown.
    SettingsStore moved(write(QStringLiteral("moved.json"), R"({"Terminal": {"notifications": false}})"));
    EXPECT_TRUE(moved.settings().notifications);
    EXPECT_TRUE(mentions(moved.problems(), QStringLiteral("Unknown setting Terminal.notifications")));
}

// Notifications.filters, as kitty's filter_notification: field:regexp terms
// with and, or, not, parentheses and all. A rule that does not parse is a
// problem, and the others stay.
TEST_F(ConfigTest, NotificationFilterRules)
{
    using Fields = NotificationFilter::Fields;
    const auto all = NotificationFilter::parse(QStringLiteral("all"), nullptr);
    ASSERT_TRUE(all);
    const auto rule = [&](const char* text) {
        QString error;
        auto filter = NotificationFilter::parse(QString::fromUtf8(text), &error);
        EXPECT_TRUE(filter) << text << ": " << error.toStdString();
        return filter.value_or(*all);
    };
    const Fields vimUpdate{QStringLiteral("vim"), QStringLiteral("An Update is ready"), QStringLiteral("nvim"), {}};
    const Fields vimSaved{QStringLiteral("vim"), QStringLiteral("saved"), QStringLiteral("gvim"), {}};
    const Fields mail{QStringLiteral("hello there"),
                      QStringLiteral("abc then def"),
                      QStringLiteral("mutt"),
                      {QStringLiteral("im.received"), QStringLiteral("x")}};
    // kitty's examples.
    const NotificationFilter vim = rule(R"(app:"[ng]?vim" and not body:"(?i)update")");
    EXPECT_FALSE(vim.matches(vimUpdate));
    EXPECT_TRUE(vim.matches(vimSaved));
    EXPECT_FALSE(vim.matches(mail));
    const NotificationFilter either = rule(R"(title:hello or body:"abc.*def")");
    EXPECT_TRUE(either.matches(mail));
    EXPECT_FALSE(either.matches(vimSaved));
    EXPECT_TRUE(rule("all").matches(Fields{}));
    // A search anywhere in the field; terms side by side join with and;
    // parentheses group; a type matches any of the types.
    EXPECT_TRUE(rule("title:ell").matches(mail));
    EXPECT_FALSE(rule("title:ell app:vim").matches(mail));
    EXPECT_TRUE(rule("not (app:vim or app:emacs) type:^im\\.").matches(mail));
    EXPECT_TRUE(rule("type:(im|x)$").matches(mail));
    EXPECT_FALSE(rule("type:im").matches(vimSaved));
    // Keywords and fields in any case, and a quoted value after a space, as
    // in kitty. In quotes, \" and \\ stand for a quote and a backslash.
    EXPECT_TRUE(rule("Title:ell AND NOT App:vim").matches(mail));
    EXPECT_TRUE(rule("body: \"abc then\"").matches(mail));
    EXPECT_TRUE(rule(R"(body:"say \"hi\"")").matches(Fields{{}, QStringLiteral("say \"hi\""), {}, {}}));
    EXPECT_TRUE(rule(R"(body:"a\\d")").matches(Fields{{}, QStringLiteral("a7"), {}, {}}));
    // A pattern without quotes ends at a parenthesis that it does not open.
    EXPECT_TRUE(rule("(title:hel(l)o)").matches(mail));
    // \w is Unicode, as in kitty's Python re.
    EXPECT_TRUE(rule("title:^\\w+$").matches(Fields{QStringLiteral("übersicht"), {}, {}, {}}));
    // Rules that do not parse, each for its own reason.
    const std::pair<const char*, const char*> bad[] = {
        {"", "the rule ends where a term should be"},
        {"titl:x", "\"titl\" is not a field. Use title, body, app or type"},
        {"title:", "\"title\" has no pattern"},
        {"title: x", "\"title\" has no pattern"},
        {"title:(", "\"(\" is not a regular expression"},
        {"(title:x", "a parenthesis is not closed"},
        {"title:x)", "unexpected text after the rule"},
        {"title:x and", "the rule ends where a term should be"},
        {"hello", "\"hello\" is not a term"},
        {"title:\"open", "a quote is not closed"},
        {"not", "the rule ends where a term should be"},
    };
    for (const auto& [text, reason] : bad) {
        QString error;
        EXPECT_FALSE(NotificationFilter::parse(QString::fromUtf8(text), &error)) << text;
        EXPECT_TRUE(error.contains(QLatin1String(reason))) << text << ": " << error.toStdString();
    }
    // Parentheses nest at most 32 deep; not, and and or do not nest, so a
    // long chain of them parses and matches without a deep recursion.
    const auto nested = [](int depth) {
        return QString(depth, QLatin1Char('(')) + QStringLiteral("title:x") + QString(depth, QLatin1Char(')'));
    };
    QString error;
    EXPECT_TRUE(NotificationFilter::parse(nested(32), &error)) << error.toStdString();
    EXPECT_FALSE(NotificationFilter::parse(nested(33), &error));
    EXPECT_TRUE(error.contains(QLatin1String("nests more than 32 levels"))) << error.toStdString();
    QString nots;
    for (int i = 0; i < 100001; ++i)
        nots += QStringLiteral("not ");
    const auto negated = NotificationFilter::parse(nots + QStringLiteral("title:x"), &error);
    ASSERT_TRUE(negated) << error.toStdString();
    EXPECT_FALSE(negated->matches(Fields{QStringLiteral("x"), {}, {}, {}}));
    EXPECT_TRUE(negated->matches(Fields{QStringLiteral("y"), {}, {}, {}}));
    // Terms without a pattern but two: 100000 patterns would each compile,
    // and take about 250 MiB.
    QStringList terms;
    for (int i = 0; i < 100000; ++i)
        terms << (i == 5 || i == 99999 ? QStringLiteral("title:^x%1$").arg(i) : QStringLiteral("not all"));
    const auto chained =
        NotificationFilter::parse(terms.join(QStringLiteral(" or ")) + QStringLiteral(" and body:z"), &error);
    ASSERT_TRUE(chained) << error.toStdString();
    EXPECT_TRUE(chained->matches(Fields{QStringLiteral("x99999"), QStringLiteral("z"), {}, {}}));
    EXPECT_FALSE(chained->matches(Fields{QStringLiteral("x99999"), QStringLiteral("y"), {}, {}}));
    EXPECT_TRUE(chained->matches(Fields{QStringLiteral("x5"), {}, {}, {}}));

    SettingsStore store(
        write(QStringLiteral("filter.json"), R"({"Notifications": {"filters": ["app:vim", "titl:bad", 3, "  "]}})"));
    ASSERT_EQ(store.settings().notificationFilters.size(), 1u);
    EXPECT_EQ(store.settings().notificationFilters[0].text(), QStringLiteral("app:vim"));
    // The blank rule goes with no problem, as a blank entry of any list.
    EXPECT_EQ(store.problems().size(), 2) << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Notifications.filters has the rule \"titl:bad\"")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Notifications.filters[2] must be a string")));
    EXPECT_TRUE(SettingsStore(write(QStringLiteral("none.json"), "{}")).settings().notificationFilters.empty());
}

TEST(Config, SchemaDefaultsHaveTheirDeclaredTypes)
{
    // PhosphorConfig::Store asserts this in debug builds; release builds would not notice.
    const PhosphorConfig::Schema schema = SettingsStore::schema();
    for (auto group = schema.groups.cbegin(); group != schema.groups.cend(); ++group) {
        for (const auto& key : group.value()) {
            if (!key.defaultValue.isValid() || key.expectedType == QMetaType::UnknownType)
                continue;
            EXPECT_EQ(key.defaultValue.typeId(), int(key.expectedType))
                << (group.key() + QLatin1Char('.') + key.key).toStdString();
        }
    }
}

// ShaderRefs.h names the Shaders keys for the package manifest, the script
// API and the benchmark. A key added to the schema alone would be one that
// they do not know.
TEST(Config, ShaderKeysOfTheSchemaAreTheSharedLists)
{
    const PhosphorConfig::Schema schema = SettingsStore::schema();
    ASSERT_TRUE(schema.groups.contains(QStringLiteral("Shaders")));
    QStringList keys;
    for (const auto& key : schema.groups.value(QStringLiteral("Shaders"))) {
        keys << key.key;
        if (ShaderChainKeys.contains(key.key)) {
            EXPECT_EQ(key.expectedType, QMetaType::QVariantList) << key.key.toStdString();
        } else if (ShaderEventKeys.contains(key.key)) {
            EXPECT_EQ(key.expectedType, QMetaType::QString) << key.key.toStdString();
        }
    }
    QStringList expected = ShaderChainKeys + ShaderEventKeys
        + QStringList{QStringLiteral("params"), QStringLiteral("compute"), QStringLiteral("graphMemory")};
    keys.sort();
    expected.sort();
    EXPECT_EQ(keys, expected);
}

TEST_F(ConfigTest, StructDefaultsAgreeWithTheSchema)
{
    // Every field, read from an empty file, is its struct default: the
    // schema's default and its read of each key agree with Settings.h.
    SettingsStore store(write(QStringLiteral("default.json"), "{}"));
    const Settings& read = store.settings();
    Settings expected;
    // Font.family "" and Font.size 0 come from the desktop.
    for (auto face : {&AfterglowRender::FontSpec::regular, &AfterglowRender::FontSpec::bold,
                      &AfterglowRender::FontSpec::italic, &AfterglowRender::FontSpec::boldItalic}) {
        (expected.font.*face).family = (read.font.*face).family;
    }
    expected.font.sizePoints = read.font.sizePoints;
    // The key modes are built from the bindings, which a default Settings holds unbuilt.
    expected.keyModes = read.keyModes;
    EXPECT_TRUE(read.font == expected.font);
    EXPECT_TRUE(read.terminal == expected.terminal);
    EXPECT_EQ(read.window, expected.window);
    EXPECT_TRUE(read.animation == expected.animation);
    EXPECT_TRUE(read.audio == expected.audio);
    EXPECT_TRUE(read.quickTerminal == expected.quickTerminal);
    EXPECT_TRUE(read.control == expected.control);
    EXPECT_TRUE(read.mux == expected.mux);
    EXPECT_TRUE(read.mcp == expected.mcp);
    EXPECT_TRUE(read.mouse == expected.mouse);
    EXPECT_TRUE(read.links == expected.links);
    EXPECT_TRUE(read.colors == expected.colors);
    EXPECT_EQ(read.shaders, expected.shaders);
    EXPECT_EQ(read.hintPatterns, expected.hintPatterns);
    EXPECT_EQ(read.keybinds, expected.keybinds);
    EXPECT_TRUE(read.modifierRemap == expected.modifierRemap);
    EXPECT_TRUE(read == expected);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, ReloadThatChangesNothingEmitsNothing)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    int changes = 0;
    QObject::connect(&store, &SettingsStore::changed, &store, [&] {
        ++changes;
    });
    store.reload();
    EXPECT_EQ(changes, 0);
    // A write emits once; the watcher's reload of the same file adds nothing.
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    store.reload();
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(store.settings().window.padding, 12);
}

TEST_F(ConfigTest, WriteKeepsAFileThatDoesNotParse)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 10)");
    EXPECT_FALSE(
        store.write(QStringLiteral("Shaders"), QStringLiteral("overview"), QStringLiteral("phosphor-overview")));
    EXPECT_EQ(read(path), QByteArray(R"({"Window": {"padding": 10)"));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("does not parse")));
}

// Started on a file that does not parse, every save used to be refused until
// a restart: the backend's own load had marked the file unreadable, and a
// reload that handed it a good document never ended that refusal.
TEST_F(ConfigTest, AStoreThatStartedOnABrokenFileSavesOnceItIsFixed)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": )");
    SettingsStore store(path);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("does not parse")));
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    store.reload();
    EXPECT_TRUE(store.problems().isEmpty());
    EXPECT_EQ(store.settings().window.padding, 9);
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    const QJsonObject file = QJsonDocument::fromJson(read(path)).object();
    EXPECT_EQ(file.value(QStringLiteral("Window")).toObject().value(QStringLiteral("padding")).toInt(), 12);
}

// Another program can still have the settings that the file held. So an empty file counts as one that cannot be read.
TEST_F(ConfigTest, AnEmptyFileAtTheStartTakesNoSave)
{
    const QString path = write(QStringLiteral("config.json"), "\n");
    SettingsStore store(path);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("is empty. Using the defaults, with Scripts.enabled")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_FALSE(store.settings().control.enabled);
    EXPECT_EQ(store.settings().window.padding, WindowSettings{}.padding);
    EXPECT_FALSE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    EXPECT_EQ(read(path), QByteArray("\n"));
    // Without the file, the defaults count, and a save makes it.
    ASSERT_TRUE(QFile::remove(path));
    store.reload();
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(store.settings().scripts);
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    const QJsonObject file = QJsonDocument::fromJson(read(path)).object();
    EXPECT_EQ(file.value(QStringLiteral("Window")).toObject().value(QStringLiteral("padding")).toInt(), 12);
}

TEST_F(ConfigTest, WriteKeepsEditsNotReloadedYetAndLeavesOverridesOut)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Font": {"size": 15}})");
    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Window.initialRows=40")));
    SettingsStore store(path, overrides);
    // Saved within the watcher's debounce: not reloaded yet.
    write(QStringLiteral("config.json"), R"({"Font": {"size": 16}})");
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 9));
    const QJsonObject file = QJsonDocument::fromJson(read(path)).object();
    EXPECT_EQ(file.value(QStringLiteral("Font")).toObject().value(QStringLiteral("size")).toInt(), 16);
    EXPECT_EQ(file.value(QStringLiteral("Window")).toObject().value(QStringLiteral("padding")).toInt(), 9);
    EXPECT_FALSE(file.value(QStringLiteral("Window")).toObject().contains(QStringLiteral("initialRows")));
    EXPECT_EQ(store.settings().window.initialRows, 40);
    EXPECT_FLOAT_EQ(store.settings().font.sizePoints, 16.0f);
}

TEST_F(ConfigTest, PersistedReadsTheFileWithoutOverrides)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Shaders": {"window": ["bloom"]}})");
    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral(R"(Shaders.window=["crt"])")));
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Window.padding=30")));
    SettingsStore store(path, overrides);
    EXPECT_EQ(store.settings().shaders.window, QStringList{QStringLiteral("crt")});
    EXPECT_EQ(store.persisted(QStringLiteral("Shaders"), QStringLiteral("window")).toStringList(),
              QStringList{QStringLiteral("bloom")});
    // Not in the file: the default, not the override.
    EXPECT_EQ(store.persisted(QStringLiteral("Window"), QStringLiteral("padding")).toInt(), WindowSettings{}.padding);
    EXPECT_FALSE(store.persisted(QStringLiteral("Window"), QStringLiteral("nosuchkey")).isValid());
}

TEST_F(ConfigTest, WriteRefusesUndeclaredKeys)
{
    const QString path = write(QStringLiteral("config.json"), "{}");
    SettingsStore store(path);
    EXPECT_FALSE(store.write(QStringLiteral("Font"), QStringLiteral("sise"), 14));
    EXPECT_EQ(read(path), QByteArray("{}"));
}

TEST_F(ConfigTest, ReloadKeepsSettingsUnlessTheFileIsGone)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    write(QStringLiteral("config.json"), "[]");
    store.reload();
    EXPECT_EQ(store.settings().window.padding, 9);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("JSON object")));
    // A later write must not turn the file into one key.
    EXPECT_FALSE(store.write(QStringLiteral("Window"), QStringLiteral("initialRows"), 40));
    EXPECT_EQ(read(path), QByteArray("[]"));
    // Deleted: the defaults.
    ASSERT_TRUE(QFile::remove(path));
    store.reload();
    EXPECT_EQ(store.settings().window.padding, WindowSettings{}.padding);
    EXPECT_TRUE(store.problems().isEmpty());
}

TEST_F(ConfigTest, EnsureFileCreatesAnEmptyPrivateFileOnce)
{
    const OpenUmask umask;
    const QString path = m_home.filePath(QStringLiteral("fresh/config.json"));
    SettingsStore store(path);
    const Settings before = store.settings();
    ASSERT_FALSE(QFile::exists(path));
    // Open Config needs a file for the editor to open.
    ASSERT_TRUE(store.ensureFile());
    ASSERT_TRUE(QFile::exists(path));
    const auto others =
        QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther;
    EXPECT_EQ(QFile::permissions(path) & others, QFileDevice::Permissions{});
    EXPECT_TRUE(QJsonDocument::fromJson(read(path)).object().isEmpty());
    store.reload();
    EXPECT_TRUE(store.settings() == before);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    // An existing file is left as it is.
    write(QStringLiteral("fresh/config.json"), R"({"Window": {"padding": 9}})");
    ASSERT_TRUE(store.ensureFile());
    EXPECT_EQ(read(path), QByteArray(R"({"Window": {"padding": 9}})"));
}

// A file that cannot be made, where its directory cannot be made: no file
// for the editor, no write, and the settings stay.
TEST_F(ConfigTest, EnsureFileAndWriteFailWhereNoFileCanBeMade)
{
    if (::geteuid() == 0)
        GTEST_SKIP() << "root writes anyway";
    const QString locked = m_home.filePath(QStringLiteral("unwritable"));
    ASSERT_TRUE(QDir().mkpath(locked));
    const QString path = locked + QStringLiteral("/sub/config.json");
    SettingsStore store(path);
    const Settings before = store.settings();
    ASSERT_TRUE(QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    const bool ensured = store.ensureFile();
    const bool written = store.write(QStringLiteral("Window"), QStringLiteral("padding"), 9);
    QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    EXPECT_FALSE(ensured);
    EXPECT_FALSE(written);
    EXPECT_FALSE(QFile::exists(path));
    EXPECT_TRUE(store.settings() == before);
}

// Scripts.enabled and Control.enabled fail closed in read() for a value that
// is no boolean, and persisted() gives the value that read() takes.
TEST_F(ConfigTest, PersistedSwitchesFailClosedAsTheyRead)
{
    SettingsStore store(
        write(QStringLiteral("switches.json"), R"({"Control": {"enabled": "maybe"}, "Scripts": "off"})"));
    EXPECT_FALSE(store.settings().control.enabled);
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_EQ(store.persisted(QStringLiteral("Control"), QStringLiteral("enabled")), QVariant(false));
    EXPECT_EQ(store.persisted(QStringLiteral("Scripts"), QStringLiteral("enabled")), QVariant(false));
    SettingsStore plain(write(QStringLiteral("switches-on.json"), "{}"));
    EXPECT_EQ(plain.persisted(QStringLiteral("Control"), QStringLiteral("enabled")), QVariant(true));
}

TEST_F(ConfigTest, ThemeEditsApplyWhileTheConfigDoesNotParse)
{
    const QString theme = write(QStringLiteral("theme.json"), R"({"foreground": "#445566"})");
    const QString config =
        write(QStringLiteral("config.json"),
              QJsonDocument(QJsonObject{{QStringLiteral("Colors"), QJsonObject{{QStringLiteral("theme"), theme}}},
                                        {QStringLiteral("Window"), QJsonObject{{QStringLiteral("padding"), 9}}}})
                  .toJson());
    SettingsStore store(config);
    ASSERT_TRUE(same(store.settings().terminal.defaultForeground, {0x44, 0x55, 0x66}));
    write(QStringLiteral("config.json"), "{ \"Window\": ");
    store.reload();
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("does not parse")));
    // The last good config stays, and its theme still follows its file.
    write(QStringLiteral("theme.json"), R"({"foreground": "#778899"})");
    store.reload();
    EXPECT_TRUE(same(store.settings().terminal.defaultForeground, {0x77, 0x88, 0x99}));
    EXPECT_EQ(store.settings().window.padding, 9);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("does not parse")));
}

TEST_F(ConfigTest, BuildTreeThemesComeBeforeTheDataDirectories)
{
    // An installed copy in ~/.local/share must not shadow the checkout's
    // theme that a build-tree binary is testing. This test runs from the
    // build tree.
    ASSERT_TRUE(QDir().mkpath(m_home.filePath(QStringLiteral("data-home/phosphor-works/afterglow/themes"))));
    write(QStringLiteral("data-home/phosphor-works/afterglow/themes/nord.json"),
          R"({"background": "#010101", "foreground": "#ffffff"})");
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Colors": {"theme": "nord"}})"));
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {0x2e, 0x34, 0x40}));
    const QStringList dirs = Themes::searchDirs();
    ASSERT_GE(dirs.size(), 3);
    // The user's own config directory still comes first.
    EXPECT_EQ(dirs.first(), m_home.path() + QStringLiteral("/phosphor-works/afterglow/themes"));
}

TEST_F(ConfigTest, FirstRunWritesNoFile)
{
    const QString path = m_home.filePath(QStringLiteral("fresh/config.json"));
    SettingsStore store(path);
    // No file means every default; a later change of a default reaches the user.
    EXPECT_FALSE(QFile::exists(path));
    // Nor a directory: the first write makes both.
    EXPECT_FALSE(QFileInfo::exists(m_home.filePath(QStringLiteral("fresh"))));
    SettingsStore empty(write(QStringLiteral("empty.json"), "{}"));
    EXPECT_TRUE(store.settings() == empty.settings());
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, FirstWriteCreatesAPrivateFileWithOnlyThatKey)
{
    const OpenUmask umask;
    const QString path = m_home.filePath(QStringLiteral("fresh/config.json"));
    SettingsStore store(path);
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 11));
    ASSERT_TRUE(QFile::exists(path));
    const auto others =
        QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther;
    EXPECT_EQ(QFile::permissions(path) & others, QFileDevice::Permissions{});
    const QJsonObject file = QJsonDocument::fromJson(read(path)).object();
    // The changed key, and the schema version PhosphorConfig stamps on every file.
    EXPECT_EQ(file.keys(), (QStringList{QStringLiteral("Window"), QStringLiteral("_version")}));
    EXPECT_EQ(file.value(QStringLiteral("Window")).toObject(), (QJsonObject{{QStringLiteral("padding"), 11}}));
    EXPECT_EQ(store.settings().window.padding, 11);
    // A later save keeps the mode.
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    EXPECT_EQ(QFile::permissions(path) & others, QFileDevice::Permissions{});
}

TEST_F(ConfigTest, ValuesOfTheWrongTypeAreReported)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({
        "Window": {"blur": "maybe", "paneTitles": "yes"},
        "Terminal": {"scrollback": "lots", "scrollLines": "7", "term": "  "},
        "Font": {"size": "12pt", "gamma": "1.5"},
        "Colors": {"background": 123}
    })"));
    const QStringList problems = store.problems();
    EXPECT_TRUE(mentions(problems, QStringLiteral("Window.blur must be true or false")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Terminal.scrollback must be a whole number")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Font.size must be a number")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Colors.background must be a string")));
    // What PhosphorConfig reads as the type is fine.
    EXPECT_FALSE(mentions(problems, QStringLiteral("Window.paneTitles")));
    EXPECT_FALSE(mentions(problems, QStringLiteral("Terminal.scrollLines")));
    EXPECT_FALSE(mentions(problems, QStringLiteral("Font.gamma")));
    EXPECT_EQ(store.settings().scrollLines, 7);
    // An empty TERM would reach every program.
    EXPECT_EQ(store.settings().term, Settings{}.term);
}

TEST_F(ConfigTest, HintPatternsThatDoNotCompileAreReported)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Hints": {"patterns": [
        {"pattern": "(unclosed", "action": "copy"},
        {"pattern": "[a-z]+", "action": "copy"}
    ]}})"));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Hints.patterns[0]: the pattern does not compile")));
    ASSERT_EQ(store.settings().hintPatterns.size(), 1);
    EXPECT_EQ(store.settings().hintPatterns.first().toMap().value(QStringLiteral("pattern")).toString(),
              QStringLiteral("[a-z]+"));
}

TEST_F(ConfigTest, TheSettingsPageTakesThePatternsThatTheTerminalTakes)
{
    const auto nested = [](int depth) {
        return QString(depth, QLatin1Char('(')) + QLatin1Char('a') + QString(depth, QLatin1Char(')'));
    };
    // A character outside the first plane is one character of the limit.
    const QString wide = QString::fromUcs4(U"\U0001F600");
    const QList<std::pair<QString, bool>> patterns{{QStringLiteral("[a-z]+"), true},
                                                   {QStringLiteral("(a"), false},
                                                   {QStringLiteral("(?<=a+)b"), false},
                                                   {QString(4096, QLatin1Char('a')), true},
                                                   {QString(4097, QLatin1Char('a')), false},
                                                   {wide.repeated(4096), true},
                                                   {nested(64), true},
                                                   {nested(65), false},
                                                   {QStringLiteral("\\(").repeated(70), true},
                                                   {QStringLiteral("\\p{L}+"), true}};
    for (const auto& [pattern, isGood] : patterns) {
        const QByteArray text =
            QJsonDocument(QJsonObject{{QStringLiteral("Hints"),
                                       QJsonObject{{QStringLiteral("patterns"),
                                                    QJsonArray{QJsonObject{{QStringLiteral("pattern"), pattern}}}}}}})
                .toJson();
        SettingsStore store(write(QStringLiteral("config.json"), text));
        EXPECT_EQ(store.settings().hintPatterns.size(), isGood ? 1 : 0) << pattern.left(20).toStdString();
        EXPECT_EQ(SettingRules::patternMistake(pattern).isEmpty(), isGood) << pattern.left(20).toStdString();
    }
}

TEST_F(ConfigTest, AWriteThatCannotBeSavedChangesNothing)
{
    const QString directory = m_home.filePath(QStringLiteral("locked"));
    ASSERT_TRUE(QDir().mkpath(directory));
    const QString path = directory + QStringLiteral("/config.json");
    {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(R"({"Terminal": {"scrollLines": 5}})");
    }
    if (::geteuid() == 0)
        GTEST_SKIP() << "root writes anyway";
    {
        SettingsStore store(path);
        ASSERT_TRUE(QFile::setPermissions(path, QFileDevice::ReadOwner));
        ASSERT_TRUE(QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        const bool written = store.write(QStringLiteral("Terminal"), QStringLiteral("scrollLines"), 9);
        QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        EXPECT_FALSE(written);
        // The settings in use, not the file, which the store left as it was.
        EXPECT_EQ(store.settings().scrollLines, 5);
        // The store closes with the file writable again: it must not save the
        // lost change then, over what the user has in the file.
    }
    EXPECT_TRUE(read(path).contains("\"scrollLines\": 5")) << read(path).toStdString();
}

TEST_F(ConfigTest, AWriteThatCannotBeSavedAppliesWhatTheFileHolds)
{
    const QString directory = m_home.filePath(QStringLiteral("locked"));
    ASSERT_TRUE(QDir().mkpath(directory));
    const QString path = write(QStringLiteral("locked/config.json"), R"({"Terminal": {"scrollLines": 5}})");
    if (::geteuid() == 0)
        GTEST_SKIP() << "root writes anyway";
    SettingsStore store(path);
    QStringList published;
    QObject::connect(&store, &SettingsStore::problemsChanged, &store, [&](const QStringList& problems) {
        published << problems.join(QLatin1Char('\n'));
    });
    // Saved within the watcher's debounce: the write reads it first.
    write(QStringLiteral("locked/config.json"),
          R"({"Terminal": {"scrollLines": 6}, "Window": {"tabBar": "sometimes"}})");
    ASSERT_TRUE(QFile::setPermissions(path, QFileDevice::ReadOwner));
    ASSERT_TRUE(QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    const bool written = store.write(QStringLiteral("Terminal"), QStringLiteral("scrollLines"), 9);
    QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    EXPECT_FALSE(written);
    // The problems of the file that was read, with its settings.
    EXPECT_EQ(store.settings().scrollLines, 6);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Window.tabBar must be one of")));
    ASSERT_EQ(published.size(), 1);
    EXPECT_EQ(published.first(), store.problems().join(QLatin1Char('\n')));
}

TEST_F(ConfigTest, EnumKeysTakeOnlyTheirChoicesInAnyCase)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Terminal": {"cursorShape": "BAR", "bell": "Visual",
                                                                              "copyOnSelect": "none", "clipboardRead": "DENY"}})"));
    const Settings& s = store.settings();
    EXPECT_EQ(s.terminal.cursorShape, AfterglowVt::CursorShape::Bar);
    EXPECT_EQ(s.bell, Settings::Bell::Visual);
    // No aliases: "none" is not a choice, so the default.
    EXPECT_EQ(s.copyOnSelect, Settings::CopyOnSelect::Primary);
    EXPECT_EQ(s.clipboardRead, Settings::Permission::Deny);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.copyOnSelect must be one of")));
}

TEST_F(ConfigTest, MalformedValuesAndUnknownKeysAreReported)
{
    SettingsStore store(
        write(QStringLiteral("config.json"), R"({"Shaders": {"pane": "bloom"}, "Window": {"tabBar": "sometimes"},
        "Colors": {"divider": "nope", "palette": ["#000000", "nope"]}, "Font": {"sise": 3}, "Fonts": {}, "Mouse": 5,
        "Animation": {"cursorCurve": "not-a-curve", "scrollCurve": " spring:30,1 "}, "QuickTerminal": {"curve": 5}})"));
    const QStringList problems = store.problems();
    EXPECT_TRUE(mentions(problems, QStringLiteral("Mouse must be an object")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Animation.cursorCurve is not a curve")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("QuickTerminal.curve must be a string")));
    EXPECT_FALSE(mentions(problems, QStringLiteral("Animation.scrollCurve")));
    EXPECT_EQ(store.settings().animation.cursorCurve, AnimationSettings{}.cursorCurve);
    EXPECT_EQ(store.settings().animation.scrollCurve, QStringLiteral("spring:30,1"));
    EXPECT_EQ(store.settings().quickTerminal.curve, QuickTerminalSettings{}.curve);
    EXPECT_TRUE(mentions(problems, QStringLiteral("Shaders.pane must be a list")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Window.tabBar must be one of")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Colors.divider is not a color")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Colors.palette[1] is not a color")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Unknown setting Font.sise")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Unknown setting group Fonts")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Colors.palette needs 16 colors, not 2")));
    EXPECT_TRUE(store.settings().shaders.pane.isEmpty());
}

TEST_F(ConfigTest, EightDigitColorsAreReportedAndNotUsed)
{
    SettingsStore store(write(QStringLiteral("config.json"),
                              R"({"Colors": {"foreground": "#1e1e2eff", "palette": ["#000000", "#ff0000ff"]}})"));
    const QStringList problems = store.problems();
    EXPECT_TRUE(mentions(problems, QStringLiteral("Colors.foreground is not a color")));
    EXPECT_TRUE(mentions(problems, QStringLiteral("Colors.palette[1] is not a color")));
    EXPECT_TRUE(same(store.settings().terminal.defaultForeground, Settings{}.terminal.defaultForeground));
}

TEST_F(ConfigTest, HintPatternsAreCheckedWhenRead)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Hints": {"patterns": [
        {"pattern": "a+", "action": "copy"},
        {"pattern": ""},
        {"pattern": "b+", "action": "run"},
        {"pattern": "c+", "action": "command", "command": []},
        {"pattern": "d+", "action": "command", "command": ["kate", "{path}"]},
        "e+"]}})"));
    const QVariantList patterns = store.settings().hintPatterns;
    ASSERT_EQ(patterns.size(), 2);
    EXPECT_EQ(patterns[0].toMap().value(QStringLiteral("pattern")).toString(), QStringLiteral("a+"));
    EXPECT_EQ(patterns[1].toMap().value(QStringLiteral("pattern")).toString(), QStringLiteral("d+"));
    for (int i : {1, 2, 3, 5}) {
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Hints.patterns[%1]").arg(i))) << i;
    }

    QJsonArray many;
    for (qsizetype i = 0; i <= MaxHintPatterns; ++i)
        many.append(QJsonObject{{QStringLiteral("pattern"), QStringLiteral("x%1").arg(i)}});
    SettingsStore capped(
        write(QStringLiteral("many.json"),
              QJsonDocument(QJsonObject{{QStringLiteral("Hints"), QJsonObject{{QStringLiteral("patterns"), many}}}})
                  .toJson()));
    EXPECT_EQ(capped.settings().hintPatterns.size(), MaxHintPatterns);
    EXPECT_TRUE(mentions(capped.problems(), QStringLiteral("first %1").arg(MaxHintPatterns)));
    const QString description = SettingsStore::reference()
                                    .value(QStringLiteral("groups"))
                                    .toObject()
                                    .value(QStringLiteral("Hints"))
                                    .toObject()
                                    .value(QStringLiteral("patterns"))
                                    .toObject()
                                    .value(QStringLiteral("description"))
                                    .toString();
    EXPECT_TRUE(description.contains(QStringLiteral("Up to %1 hints").arg(MaxHintPatterns)))
        << description.toStdString();
    EXPECT_TRUE(description.contains(QStringLiteral("1 to %1 arguments").arg(MaxHintCommandArguments)))
        << description.toStdString();
}

TEST_F(ConfigTest, EnvironmentValuesMustBeStrings)
{
    SettingsStore store(
        write(QStringLiteral("config.json"), R"({"Terminal": {"env": {"EDITOR": "nvim", "N": 5, "Z": null}}})"));
    ASSERT_EQ(store.settings().environment.size(), 1u);
    EXPECT_EQ(store.settings().environment[0].first, "EDITOR");
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.env.N")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.env.Z")));
}

TEST_F(ConfigTest, FamiliesAndShaderReferencesAreTrimmed)
{
    SettingsStore store(write(QStringLiteral("config.json"),
                              R"({"Font": {"family": "Iosevka", "boldFamily": " ", "italicFamily": " Mono "},
                                                                 "Shaders": {"pane": [" bloom", ""]},
                                                                 "Audio": {"inputSource": " auto "}})"));
    const Settings& s = store.settings();
    EXPECT_EQ(s.audio.inputSource, QStringLiteral("auto"));
    EXPECT_EQ(s.font.bold.family, "Iosevka");
    EXPECT_EQ(s.font.italic.family, "Mono");
    EXPECT_EQ(s.shaders.pane, QStringList{QStringLiteral("bloom")});
}

TEST(Overrides, RejectUnknownKeys)
{
    QJsonObject o;
    EXPECT_FALSE(SettingsStore::addOverride(o, QStringLiteral("Font.sise=14")));
    EXPECT_FALSE(SettingsStore::addOverride(o, QStringLiteral("Fonts.size=14")));
    EXPECT_TRUE(o.isEmpty());
}

TEST_F(ConfigTest, RelativeThemePathsStartAtTheConfigDirectory)
{
    QDir().mkpath(m_home.filePath(QStringLiteral("mine")));
    write(QStringLiteral("mine/theme.json"), R"({"foreground": "#010203"})");
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Colors": {"theme": "mine/theme.json"}})"));
    EXPECT_TRUE(same(store.settings().terminal.defaultForeground, {1, 2, 3}));
    EXPECT_EQ(Themes::candidates(QStringLiteral("mine/theme.json"), {}, m_home.path()),
              QStringList{m_home.filePath(QStringLiteral("mine/theme.json"))});
}

TEST_F(ConfigTest, ThemeThatStopsParsingKeepsItsColours)
{
    const QString theme = write(QStringLiteral("theme.json"), R"({"foreground": "#445566"})");
    const QString config =
        write(QStringLiteral("config.json"),
              QJsonDocument(QJsonObject{{QStringLiteral("Colors"),
                                         QJsonObject{{QStringLiteral("theme"), theme},
                                                     {QStringLiteral("foreground"), QStringLiteral("#112233")}}}})
                  .toJson());
    SettingsStore store(config);
    ASSERT_TRUE(same(store.settings().terminal.defaultForeground, {0x44, 0x55, 0x66}));
    write(QStringLiteral("theme.json"), R"({"foreground": )");
    store.reload();
    EXPECT_TRUE(same(store.settings().terminal.defaultForeground, {0x44, 0x55, 0x66}));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Keeping its last colors")));
    // Gone is gone: the config's own colors.
    ASSERT_TRUE(QFile::remove(theme));
    store.reload();
    EXPECT_TRUE(same(store.settings().terminal.defaultForeground, {0x11, 0x22, 0x33}));
}

TEST_F(ConfigTest, ThemeValuesThatAreNotColorsAreNotCalledUnusedKeys)
{
    const QString theme = write(QStringLiteral("theme.json"), R"({"foreground": "#1e1e2eff", "background": "#101010",
                                                                  "palette": ["#000000", "nope"]})");
    SettingsStore store(
        write(QStringLiteral("config.json"),
              QJsonDocument(QJsonObject{{QStringLiteral("Colors"), QJsonObject{{QStringLiteral("theme"), theme}}}})
                  .toJson()));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("values Afterglow cannot use: foreground, palette[1]")));
    EXPECT_FALSE(mentions(store.problems(), QStringLiteral("does not use")));
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, {0x10, 0x10, 0x10}));
}

TEST_F(ConfigTest, JsonThemeWithoutTheJsonExtensionReportsItsKeys)
{
    // The search directories hold a bare "mine" too; the content says it is JSON.
    QDir().mkpath(m_home.path() + QStringLiteral("/themes"));
    write(QStringLiteral("themes/mine"), R"({"foreground": "#445566", "selectionBackgroud": "#111111"})");
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Colors": {"theme": "mine"}})"));
    EXPECT_TRUE(same(store.settings().terminal.defaultForeground, {0x44, 0x55, 0x66}));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("keys Afterglow does not use: selectionBackgroud")));
}

TEST(Themes, JsonKeysMatchInAnyCaseAndAPaletteThatIsNotAListIsInvalid)
{
    QStringList ignored;
    QStringList invalid;
    const auto theme = Themes::parse(R"({"foreground": "#000000", "VisualBellIntensity": 0.25, "palette": "#ffffff"})",
                                     nullptr, &ignored, &invalid);
    ASSERT_TRUE(theme);
    EXPECT_EQ(theme->visualBellIntensity.value_or(-1), 0.25);
    EXPECT_TRUE(ignored.isEmpty());
    EXPECT_EQ(invalid, QStringList{QStringLiteral("palette")});
    EXPECT_TRUE(Themes::isJson("\xEF\xBB\xBF  {}"));
    EXPECT_FALSE(Themes::isJson("foreground = #000000\n"));
}

TEST(Themes, ReadsByteOrderMarksAnyCasePaletteAndReportsIgnoredKeys)
{
    const auto bom = Themes::parse("\xEF\xBB\xBF{\"foreground\": \"#010203\"}");
    ASSERT_TRUE(bom);
    EXPECT_TRUE(bom->foreground == Rgb(1, 2, 3));
    const auto palette = Themes::parse(R"({"Palette": ["#0a0b0c"]})");
    ASSERT_TRUE(palette);
    EXPECT_TRUE(palette->palette[0] == Rgb(0x0a, 0x0b, 0x0c));
    QStringList ignored;
    ASSERT_TRUE(Themes::parse(R"({"foreground": "#000000", "selectionBackgroud": "#111111"})", nullptr, &ignored));
    EXPECT_EQ(ignored, QStringList{QStringLiteral("selectionBackgroud")});
}

TEST(ModifierRemap, ReadsKittysRules)
{
    using M = Qt::KeyboardModifiers;
    // A swap is two rules, which act at once: they do not chain.
    auto remap = ModifierRemap::parse(QStringLiteral("ctrl:super super:ctrl"));
    ASSERT_TRUE(remap);
    EXPECT_EQ(remap->apply(Qt::ControlModifier), M(Qt::MetaModifier));
    EXPECT_EQ(remap->apply(Qt::MetaModifier), M(Qt::ControlModifier));
    EXPECT_EQ(remap->apply(Qt::ControlModifier | Qt::MetaModifier | Qt::ShiftModifier),
              M(Qt::ControlModifier | Qt::MetaModifier | Qt::ShiftModifier));
    // Other flags stay.
    EXPECT_EQ(remap->apply(Qt::ControlModifier | Qt::KeypadModifier), M(Qt::MetaModifier | Qt::KeypadModifier));
    EXPECT_EQ(remap->apply(Qt::ControlModifier | Qt::GroupSwitchModifier),
              M(Qt::MetaModifier | Qt::GroupSwitchModifier));
    // A modifier key reports the one modifier that a rule makes of it, and
    // a modifier that no rule names keeps its key.
    EXPECT_EQ(remap->singleTarget(Qt::ControlModifier), Qt::MetaModifier);
    EXPECT_EQ(remap->singleTarget(Qt::AltModifier), Qt::NoModifier);
    EXPECT_EQ(remap->singleTarget(Qt::KeypadModifier), Qt::NoModifier);
    // A destination of several modifiers, kitty's aliases, any case and any
    // white space, and the last rule for a source wins.
    remap = ModifierRemap::parse(QStringLiteral("  OPT:ctrl+shift\tcmd:alt\u00A0cmd:Control  "));
    ASSERT_TRUE(remap);
    EXPECT_EQ(remap->apply(Qt::AltModifier), M(Qt::ControlModifier | Qt::ShiftModifier));
    EXPECT_EQ(remap->singleTarget(Qt::AltModifier), Qt::NoModifier);
    EXPECT_EQ(remap->apply(Qt::MetaModifier), M(Qt::ControlModifier));
    EXPECT_EQ(remap->apply(Qt::ShiftModifier), M(Qt::ShiftModifier));
    // Kitty's symbols, and a source named twice, which is one modifier.
    remap = ModifierRemap::parse(QStringLiteral("⌘:⌃ ⇧+shift:⌥"));
    ASSERT_TRUE(remap);
    EXPECT_EQ(remap->apply(Qt::MetaModifier), M(Qt::ControlModifier));
    EXPECT_EQ(remap->apply(Qt::ShiftModifier), M(Qt::AltModifier));
    // A destination may keep its source: the key adds a modifier.
    remap = ModifierRemap::parse(QStringLiteral("shift:shift+ctrl"));
    ASSERT_TRUE(remap);
    EXPECT_EQ(remap->apply(Qt::ShiftModifier), M(Qt::ShiftModifier | Qt::ControlModifier));
    EXPECT_EQ(remap->singleTarget(Qt::ShiftModifier), Qt::NoModifier);
    // An empty value remaps nothing.
    remap = ModifierRemap::parse(QStringLiteral(" "));
    ASSERT_TRUE(remap);
    EXPECT_TRUE(remap->isEmpty());
    EXPECT_EQ(remap->apply(Qt::ControlModifier), M(Qt::ControlModifier));
}

TEST(ModifierRemap, RefusesWhatKittyRefusesAndHyperAndMeta)
{
    // Each error names its rule or its name.
    const std::pair<const char*, const char*> refused[] = {
        {"ctrl", "\"ctrl\" has no colon"},
        {"ctrl:", "\"ctrl:\" has a modifier with no name"},
        {":super", "\":super\" has a modifier with no name"},
        {"ctrl:super+", "\"ctrl:super+\" has a modifier with no name"},
        {"ctrl+alt:super", "\"ctrl+alt:super\" has more than one modifier before the colon"},
        {"ctrl:ctrl", "\"ctrl:ctrl\" makes a modifier into itself"},
        {"none:ctrl", "\"none\" is not shift, ctrl, alt or super"},
        {"ctrl:none", "\"none\" is not shift, ctrl, alt or super"},
        {"ctrl:capslock", "\"capslock\" is not shift, ctrl, alt or super"},
        {"kitty_mod:ctrl", "\"kitty_mod\" is not shift, ctrl, alt or super"},
        {"ctrl:super ctrl", "\"ctrl\" has no colon"},
        {"ctrl:alt:shift", "\"alt:shift\" is not shift, ctrl, alt or super"},
        {"hyper:ctrl", "Kitty's hyper is not a modifier of Afterglow"},
        {"ctrl:meta", "Write super for the key that key bindings call Meta"},
    };
    for (const auto& [text, reason] : refused) {
        QString error;
        EXPECT_FALSE(ModifierRemap::parse(QString::fromUtf8(text), &error)) << text;
        EXPECT_TRUE(error.contains(QString::fromUtf8(reason))) << text << ": " << error.toStdString();
    }
}

TEST_F(ConfigTest, RemapModifiersIsReadReloadedAndAnErrorRemapsNothing)
{
    {
        SettingsStore store(write(QStringLiteral("default.json"), "{}"));
        EXPECT_TRUE(store.settings().modifierRemap.isEmpty());
    }
    const QString config =
        write(QStringLiteral("swap.json"), R"({"Keybinds": {"remapModifiers": "ctrl:super super:ctrl"}})");
    SettingsStore store(config);
    EXPECT_EQ(store.settings().modifierRemap.apply(Qt::ControlModifier), Qt::KeyboardModifiers(Qt::MetaModifier));
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    int changes = 0;
    QObject::connect(&store, &SettingsStore::changed, [&](const Settings&) {
        ++changes;
    });
    // A reload applies a new remap, and one with an error keeps it and says why.
    write(QStringLiteral("swap.json"), R"({"Keybinds": {"remapModifiers": "alt:ctrl"}})");
    store.reload();
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(store.settings().modifierRemap.apply(Qt::AltModifier), Qt::KeyboardModifiers(Qt::ControlModifier));
    EXPECT_EQ(store.settings().modifierRemap.apply(Qt::MetaModifier), Qt::KeyboardModifiers(Qt::MetaModifier));
    write(QStringLiteral("swap.json"), R"({"Keybinds": {"remapModifiers": "ctrl:super hyper:alt"}})");
    store.reload();
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(store.settings().modifierRemap.apply(Qt::AltModifier), Qt::KeyboardModifiers(Qt::ControlModifier));
    EXPECT_TRUE(mentions(store.problems(),
                         QStringLiteral("Keybinds.remapModifiers: Kitty's hyper is not a modifier of "
                                        "Afterglow")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST(Keybinds, ExplicitBindingsTakeKeysFromDefaults)
{
    QStringList errors;
    const Keybinds kb = Keybinds::fromMap({{QStringLiteral("split_right"), QStringLiteral("Ctrl+Shift+C")}}, &errors);
    EXPECT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    const QKeyEvent copy = press(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(kb.match(&copy), Action::SplitRight);
    EXPECT_TRUE(kb.bindingsOf(Action::Copy).isEmpty());
    // A text binding wins over a default action too.
    const Keybinds text = Keybinds::fromMap({{QStringLiteral("text:\\x1b\\r"), QStringLiteral("Ctrl+Shift+C")}});
    EXPECT_EQ(text.match(&copy), Action::None);
    EXPECT_EQ(text.matchText(&copy), QByteArray("\x1b\r"));
}

TEST(Keybinds, TwoExplicitBindingsOfOneKeyAreAnError)
{
    QStringList errors;
    const Keybinds kb = Keybinds::fromMap({{QStringLiteral("split_right"), QStringLiteral("Ctrl+Shift+C")},
                                           {QStringLiteral("copy"), QStringLiteral("Ctrl+Shift+C")}},
                                          &errors);
    EXPECT_EQ(errors.size(), 1);
    // The first in key order keeps it.
    const QKeyEvent copy = press(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(kb.match(&copy), Action::Copy);
}

TEST(Keybinds, BindingsMustBeStringsOrLists)
{
    QStringList errors;
    const Keybinds kb = Keybinds::fromMap({{QStringLiteral("copy"), 5}}, &errors);
    EXPECT_EQ(errors.size(), 1);
    EXPECT_TRUE(kb.bindingsOf(Action::Copy).isEmpty());
}

TEST(Keybinds, HexEscapesNeedExactlyTheirDigits)
{
    EXPECT_EQ(Keybinds::unescape(QStringLiteral("\\x41\\u0042")), QByteArray("AB"));
    EXPECT_TRUE(Keybinds::unescape(QStringLiteral("\\u0x41")).isEmpty());
    EXPECT_TRUE(Keybinds::unescape(QStringLiteral("\\x+1")).isEmpty());
    EXPECT_TRUE(Keybinds::unescape(QStringLiteral("\\x 1")).isEmpty());
}

TEST(Keybinds, ShiftTabMatchesBacktab)
{
    // Qt reports Shift+Tab as Backtab.
    const QKeyEvent backtab = press(Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(Keybinds::defaults().match(&backtab), Action::PreviousTab);
}

TEST(Keybinds, ShiftedSymbolsMatchBindingsWithoutShift)
{
    // Ctrl++ on a US layout is Ctrl+Shift+=, which Qt reports as Ctrl+Shift+Plus.
    const Keybinds kb = Keybinds::defaults();
    const QKeyEvent plus = press(Qt::Key_Plus, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(kb.match(&plus), Action::FontBigger);
    const QKeyEvent equalize = press(Qt::Key_Equal, Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
    EXPECT_EQ(kb.match(&equalize), Action::EqualizeSplits);
    // Letters keep their Shift: Ctrl+Shift+A is not Ctrl+A.
    // select_all's default Ctrl+Shift+A would match first, whatever Shift does.
    const Keybinds letters = Keybinds::fromMap(
        {{QStringLiteral("new_tab"), QStringLiteral("Ctrl+A")}, {QStringLiteral("select_all"), QString()}});
    const QKeyEvent shiftA = press(Qt::Key_A, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(letters.match(&shiftA), Action::None);
}

TEST(Keybinds, BindingsOfKeepTheConfigOrder)
{
    const Keybinds kb = Keybinds::fromMap(
        {{QStringLiteral("font_bigger"), QStringList{QStringLiteral("Ctrl+Z"), QStringLiteral("Ctrl+A")}}});
    const QStringList expected{QKeySequence(QStringLiteral("Ctrl+Z")).toString(QKeySequence::NativeText),
                               QKeySequence(QStringLiteral("Ctrl+A")).toString(QKeySequence::NativeText)};
    EXPECT_EQ(kb.bindingsOf(Action::FontBigger), expected);
}

namespace {
KeyModes modesFor(const QVariantMap& bindings, const QVariantMap& tables, const QString& leader, QStringList* errors)
{
    return KeyModes::fromConfig(bindings, tables, leader, 1000, 5000, Keybinds::fromMap(bindings, errors), errors);
}
} // namespace

TEST(KeyModes, TableOutlivesAPrefixThatTimedOut)
{
    QStringList errors;
    const auto modes =
        modesFor({{QStringLiteral("table:resize"), QStringLiteral("Ctrl+Space, R")}},
                 {{QStringLiteral("resize"), QVariantMap{{QStringLiteral("split_right"), QStringLiteral("G, G")}}}}, {},
                 &errors);
    ASSERT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    KeyModes::State state;
    const QKeyEvent leader = press(Qt::Key_Space, Qt::ControlModifier);
    const QKeyEvent r = press(Qt::Key_R);
    const QKeyEvent g = press(Qt::Key_G);
    modes.press(&leader, state, 0);
    modes.press(&r, state, 100);
    EXPECT_TRUE(modes.press(&g, state, 200).consumed);
    EXPECT_EQ(state.deadline, 1200); // the prefix runs out first
    KeyModes::expire(state, 1300);
    EXPECT_TRUE(state.prefix.isEmpty());
    EXPECT_EQ(state.table, QStringLiteral("resize"));
    EXPECT_EQ(state.deadline, 5200);
    modes.press(&g, state, 1400);
    EXPECT_EQ(modes.press(&g, state, 1500).target, QStringLiteral("split_right"));
    EXPECT_EQ(state.table, QStringLiteral("resize"));
}

TEST(KeyModes, ModifierAndLockKeysKeepAPendingSequence)
{
    QStringList errors;
    const auto modes = modesFor({{QStringLiteral("split_right"), QStringLiteral("Leader, E")}}, {},
                                QStringLiteral("Ctrl+Space"), &errors);
    KeyModes::State state;
    const QKeyEvent leader = press(Qt::Key_Space, Qt::ControlModifier);
    modes.press(&leader, state, 0);
    for (int key : {Qt::Key_AltGr, Qt::Key_Super_L, Qt::Key_CapsLock, Qt::Key_NumLock}) {
        const QKeyEvent modifier = press(key);
        EXPECT_TRUE(modes.press(&modifier, state, 10).consumed) << key;
        EXPECT_TRUE(state.active()) << key;
    }
    const QKeyEvent e = press(Qt::Key_E);
    EXPECT_EQ(modes.press(&e, state, 20).target, QStringLiteral("split_right"));
}

TEST(KeyModes, ShiftedSymbolsAndKeypadKeysMatchSequences)
{
    QStringList errors;
    const auto modes = modesFor({{QStringLiteral("split_right"), QStringLiteral("Leader, %")},
                                 {QStringLiteral("split_down"), QStringLiteral("Leader, Num+1")}},
                                {}, QStringLiteral("Ctrl+Space"), &errors);
    EXPECT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    KeyModes::State state;
    const QKeyEvent leader = press(Qt::Key_Space, Qt::ControlModifier);
    const QKeyEvent percent = press(Qt::Key_Percent, Qt::ShiftModifier);
    const QKeyEvent one = press(Qt::Key_1, Qt::KeypadModifier);
    modes.press(&leader, state, 0);
    EXPECT_EQ(modes.press(&percent, state, 10).target, QStringLiteral("split_right"));
    modes.press(&leader, state, 20);
    EXPECT_EQ(modes.press(&one, state, 30).target, QStringLiteral("split_down"));
}

TEST(KeyModes, PopKeyTableOutsideATableIsAnError)
{
    QStringList errors;
    const auto modes = modesFor({{QStringLiteral("pop_key_table"), QStringLiteral("Escape")}}, {}, {}, &errors);
    EXPECT_TRUE(mentions(errors, QStringLiteral("pop_key_table works only inside a key table")));
    KeyModes::State state;
    const QKeyEvent escape = press(Qt::Key_Escape);
    EXPECT_FALSE(modes.press(&escape, state, 0).consumed);
}

TEST(KeyModes, BareLeaderInAnyCaseBindsAnAction)
{
    QStringList errors;
    const auto modes = modesFor({{QStringLiteral("command_palette"), QStringLiteral("leader")},
                                 {QStringLiteral("split_right"), QStringLiteral(" LEADER, E")}},
                                {}, QStringLiteral("Ctrl+B"), &errors);
    // A bare Leader and a Leader sequence share their first key.
    EXPECT_TRUE(mentions(errors, QStringLiteral("ambiguous")));
    QStringList single;
    const auto alone = modesFor({{QStringLiteral("command_palette"), QStringLiteral("Leader")}}, {},
                                QStringLiteral("Ctrl+B"), &single);
    EXPECT_TRUE(single.isEmpty()) << single.join(QLatin1Char('\n')).toStdString();
    KeyModes::State state;
    const QKeyEvent leader = press(Qt::Key_B, Qt::ControlModifier);
    EXPECT_EQ(alone.press(&leader, state, 0).target, QStringLiteral("command_palette"));

    QStringList lower;
    const auto sequence =
        modesFor({{QStringLiteral("split_right"), QStringLiteral(" leader, E")}}, {}, QStringLiteral("Ctrl+B"), &lower);
    EXPECT_TRUE(lower.isEmpty()) << lower.join(QLatin1Char('\n')).toStdString();
    const QKeyEvent e = press(Qt::Key_E);
    sequence.press(&leader, state, 0);
    EXPECT_EQ(sequence.press(&e, state, 10).target, QStringLiteral("split_right"));
    EXPECT_EQ(sequence.bindingsOf(QStringLiteral("split_right")),
              QStringList{QKeySequence(QStringLiteral("Ctrl+B, E")).toString(QKeySequence::NativeText)});
}

TEST(KeyModes, SequencesOfMoreThanFourKeysAreRejected)
{
    QStringList errors;
    modesFor({{QStringLiteral("split_right"), QStringLiteral("Ctrl+A, B, C, D, E")},
              {QStringLiteral("split_down"), QStringLiteral("Ctrl+A, B, C, Ctrl+,")}},
             {}, {}, &errors);
    ASSERT_EQ(errors.size(), 1) << errors.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(errors[0].contains(QStringLiteral("more than 4 keys")));
}

TEST(KeyModes, RootMistakesAreReportedOnce)
{
    for (const QVariantMap& bindings : {QVariantMap{{QStringLiteral("no_such_action"), QStringLiteral("Ctrl+X")}},
                                        QVariantMap{{QStringLiteral("copy"), QStringLiteral("Ctrl+Nope")}},
                                        QVariantMap{{QStringLiteral("text:\\z"), QStringLiteral("Ctrl+Return")}}}) {
        QStringList errors;
        modesFor(bindings, {}, {}, &errors);
        EXPECT_EQ(errors.size(), 1) << errors.join(QLatin1Char('\n')).toStdString();
    }
}

TEST(KeyModes, TablesCanBindEscapeAndHoldingTheirKeyTypesNothing)
{
    QStringList errors;
    const auto modes = modesFor({{QStringLiteral("table:resize"), QStringLiteral("Ctrl+Space, R")}},
                                {{QStringLiteral("resize"),
                                  QVariantMap{{QStringLiteral("split_right"), QStringLiteral("Escape")},
                                              {QStringLiteral("resize_left"), QStringLiteral("H")}}}},
                                {}, &errors);
    ASSERT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    KeyModes::State state;
    const QKeyEvent leader = press(Qt::Key_Space, Qt::ControlModifier);
    const QKeyEvent r = press(Qt::Key_R);
    const QKeyEvent heldR = press(Qt::Key_R, Qt::NoModifier, true);
    const QKeyEvent escape = press(Qt::Key_Escape);
    const QKeyEvent heldH = press(Qt::Key_H, Qt::NoModifier, true);
    modes.press(&leader, state, 0);
    modes.press(&r, state, 10);
    EXPECT_TRUE(modes.press(&heldR, state, 20).consumed);
    EXPECT_EQ(state.table, QStringLiteral("resize"));
    // A held table key repeats its action.
    EXPECT_EQ(modes.press(&heldH, state, 30).target, QStringLiteral("resize_left"));
    EXPECT_EQ(modes.press(&escape, state, 40).target, QStringLiteral("split_right"));
    EXPECT_EQ(state.table, QStringLiteral("resize"));
}

TEST(Keybinds, TheCallerGivesTheKeyOnTheLatinLayout)
{
    // Ctrl+Shift+С on a Russian layout: Qt reports the Cyrillic letter, and
    // the caller, which reads the keymap, gives the Latin c of that key.
    const QKeyEvent cyrillic = press(0x0421, Qt::ControlModifier | Qt::ShiftModifier);
    const Keybinds kb = Keybinds::defaults();
    EXPECT_EQ(kb.match(&cyrillic), Action::None);
    EXPECT_EQ(kb.match(&cyrillic, U'c'), Action::Copy);
    EXPECT_TRUE(Keybinds::combinations(&cyrillic, U'c')
                    .contains(QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_C).toCombined()));
}

TEST(Keybinds, ScriptCommandsBindKeysAndMalformedTargetsAreReported)
{
    QStringList errors;
    const Keybinds kb = Keybinds::fromMap({{QStringLiteral("script:projects.switch"),
                                            QStringList{QStringLiteral("Ctrl+Alt+P"), QStringLiteral("Ctrl+Alt+O")}},
                                           {QStringLiteral("script:projects"), QStringLiteral("Ctrl+Alt+X")},
                                           {QStringLiteral("script:.switch"), QStringLiteral("Ctrl+Alt+Y")},
                                           {QStringLiteral("script:projects."), QStringLiteral("Ctrl+Alt+Z")}},
                                          &errors);
    const QKeyEvent p = press(Qt::Key_P, Qt::ControlModifier | Qt::AltModifier);
    EXPECT_EQ(kb.matchScript(&p), QStringLiteral("projects.switch"));
    EXPECT_EQ(kb.match(&p), Action::None);
    const QStringList expected{QKeySequence(QStringLiteral("Ctrl+Alt+P")).toString(QKeySequence::NativeText),
                               QKeySequence(QStringLiteral("Ctrl+Alt+O")).toString(QKeySequence::NativeText)};
    EXPECT_EQ(kb.bindingsOfScript(QStringLiteral("projects.switch")), expected);
    // A target without a script or a command binds no key.
    for (Qt::Key key : {Qt::Key_X, Qt::Key_Y, Qt::Key_Z}) {
        const QKeyEvent e = press(key, Qt::ControlModifier | Qt::AltModifier);
        EXPECT_TRUE(kb.matchScript(&e).isEmpty()) << key;
        EXPECT_FALSE(kb.isBound(QKeyCombination(Qt::ControlModifier | Qt::AltModifier, key).toCombined())) << key;
    }
    EXPECT_EQ(errors.size(), 3) << errors.join(QLatin1Char('\n')).toStdString();
    for (const char* target : {"script:projects", "script:.switch", "script:projects."}) {
        EXPECT_TRUE(mentions(errors, QStringLiteral("\"%1\" names no script command").arg(QLatin1String(target))))
            << target;
    }
    EXPECT_TRUE(Keybinds::isScriptTarget(QStringLiteral("script:a.b.c")));
    EXPECT_FALSE(Keybinds::isScriptTarget(QStringLiteral("text:a.b")));
}

TEST(KeyModes, AMalformedScriptTargetInATableIsReported)
{
    QStringList errors;
    const auto modes = modesFor({{QStringLiteral("table:run"), QStringLiteral("Ctrl+Space, R")}},
                                {{QStringLiteral("run"),
                                  QVariantMap{{QStringLiteral("script:nodot"), QStringLiteral("N")},
                                              {QStringLiteral("script:a.go"), QStringLiteral("G")}}}},
                                {}, &errors);
    EXPECT_TRUE(mentions(errors, QStringLiteral("\"script:nodot\" names no script command")));
    KeyModes::State state;
    const QKeyEvent space = press(Qt::Key_Space, Qt::ControlModifier);
    const QKeyEvent r = press(Qt::Key_R);
    const QKeyEvent n = press(Qt::Key_N);
    const QKeyEvent g = press(Qt::Key_G);
    modes.press(&space, state, 0);
    modes.press(&r, state, 10);
    EXPECT_EQ(state.table, QStringLiteral("run"));
    EXPECT_TRUE(modes.press(&n, state, 20).target.isEmpty());
    modes.press(&space, state, 30);
    modes.press(&r, state, 40);
    EXPECT_EQ(modes.press(&g, state, 50).target, QStringLiteral("script:a.go"));
}

TEST(KeyModes, ScriptBindingsGiveRootSequencesAndTheChordsOfNestedTables)
{
    QStringList errors;
    const auto modes = modesFor({{QStringLiteral("script:fleet.menu"), QStringLiteral("Leader, F")},
                                 {QStringLiteral("script:fleet.triage"), QStringLiteral("Ctrl+Shift+F")},
                                 {QStringLiteral("table:fleet"), QStringLiteral("Leader, G")}},
                                {{QStringLiteral("fleet"),
                                  QVariantMap{{QStringLiteral("script:fleet.spawn"), QStringLiteral("S")},
                                              {QStringLiteral("table:more"), QStringLiteral("M")}}},
                                 // A table that opens the one that opened it ends the walk.
                                 {QStringLiteral("more"),
                                  QVariantMap{{QStringLiteral("script:fleet.kill"), QStringLiteral("K")},
                                              {QStringLiteral("table:fleet"), QStringLiteral("B")}}}},
                                QStringLiteral("Ctrl+Space"), &errors);
    ASSERT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    auto portable = [](const char* keys) {
        return QKeySequence(QString::fromLatin1(keys)).toString(QKeySequence::PortableText);
    };
    const auto scripts = modes.scriptBindings();
    EXPECT_EQ(scripts.value(QStringLiteral("fleet.menu")), QStringList{portable("Ctrl+Space, F")});
    EXPECT_EQ(scripts.value(QStringLiteral("fleet.spawn")), QStringList{portable("Ctrl+Space, G, S")});
    // Four keys of a table in a table: the chord is text, not one QKeySequence.
    EXPECT_EQ(scripts.value(QStringLiteral("fleet.kill")),
              QStringList{portable("Ctrl+Space, G, M") + QStringLiteral(", ") + portable("K")});
    // A root single key is Keybinds' own (Keybinds::scriptKeys).
    EXPECT_FALSE(scripts.contains(QStringLiteral("fleet.triage")));
    EXPECT_EQ(modes.leader(), portable("Ctrl+Space"));
}

// Two keys that open each table of a chain give 2, 4, 8... chords: the
// count stops at MaxTableChords for each table.
TEST(KeyModes, ScriptBindingsGiveABoundedNumberOfChordsForEachTable)
{
    QStringList errors;
    QVariantMap root{{QStringLiteral("table:t0"), QStringList{QStringLiteral("Ctrl+F1"), QStringLiteral("Ctrl+F2")}}};
    QVariantMap tables;
    constexpr int Depth = 12;
    for (int i = 0; i < Depth; ++i) {
        QVariantMap table{{QStringLiteral("script:fleet.c%1").arg(i), QStringLiteral("X")}};
        if (i + 1 < Depth)
            table.insert(QStringLiteral("table:t%1").arg(i + 1), QStringList{QStringLiteral("A"), QStringLiteral("B")});
        tables.insert(QStringLiteral("t%1").arg(i), table);
    }
    const auto modes = modesFor(root, tables, {}, &errors);
    ASSERT_TRUE(errors.isEmpty()) << errors.join(QLatin1Char('\n')).toStdString();
    const auto scripts = modes.scriptBindings();
    EXPECT_EQ(scripts.value(QStringLiteral("fleet.c0")).size(), 2);
    EXPECT_EQ(scripts.value(QStringLiteral("fleet.c2")).size(), 8);
    for (int i = 3; i < Depth; ++i)
        EXPECT_EQ(scripts.value(QStringLiteral("fleet.c%1").arg(i)).size(), KeyModes::MaxTableChords) << i;
}

TEST(KeyModes, ALeaderThatDoesNotWorkIsOneProblemAndBindsNothing)
{
    const QVariantMap bindings{{QStringLiteral("split_right"), QStringLiteral("Leader, E")},
                               {QStringLiteral("split_down"), QStringLiteral("Leader, O")},
                               {QStringLiteral("command_palette"), QStringLiteral("Leader")}};
    // Ctrl+Shift+C copies by default: a leader there would take the copy key.
    for (const char* leader : {"Ctrl+Nope", "Ctrl+A, B, C, D, E", "Ctrl+Shift+C"}) {
        QStringList errors;
        const auto modes = modesFor(bindings, {}, QString::fromLatin1(leader), &errors);
        ASSERT_EQ(errors.size(), 1) << leader << ": " << errors.join(QLatin1Char('\n')).toStdString();
        EXPECT_TRUE(errors[0].contains(QLatin1String("The bindings that use Leader bind nothing")))
            << errors[0].toStdString();
        EXPECT_TRUE(modes.leader().isEmpty()) << leader;
        EXPECT_TRUE(modes.bindingsOf(QStringLiteral("split_right")).isEmpty()) << leader;
        EXPECT_TRUE(modes.bindingsOf(QStringLiteral("command_palette")).isEmpty()) << leader;
    }
}

TEST_F(ConfigTest, StringSettingsOfAnotherJsonTypeUseTheDefault)
{
    // PhosphorConfig reads false as "false": the pager would run false.
    SettingsStore store(
        write(QStringLiteral("config.json"),
              R"({"Terminal": {"pager": false, "term": 5, "shell": " /bin/zsh "}, "Font": {"family": ["Iosevka"]}})"));
    const Settings defaults;
    EXPECT_EQ(store.settings().pager, defaults.pager);
    EXPECT_EQ(store.settings().term, defaults.term);
    EXPECT_EQ(store.settings().shell, QStringLiteral("/bin/zsh"));
    EXPECT_NE(store.settings().font.regular.family, "[\"Iosevka\"]");
    for (const char* key : {"Terminal.pager", "Terminal.term", "Font.family"}) {
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("%1 must be a string").arg(QLatin1String(key)))) << key;
    }
    EXPECT_FALSE(mentions(store.problems(), QStringLiteral("Terminal.shell")));
    // An override of a string setting is the text as written.
    QJsonObject o;
    ASSERT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Terminal.term=5")));
    ASSERT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Terminal.pager=\"most\"")));
    SettingsStore overridden(store.path(), o);
    EXPECT_EQ(overridden.settings().term, QStringLiteral("5"));
    EXPECT_EQ(overridden.settings().pager, QStringLiteral("most"));
    // The override replaces the file's false, so the file's problem is gone.
    EXPECT_FALSE(mentions(overridden.problems(), QStringLiteral("Terminal.pager")));
}

TEST_F(ConfigTest, ListEntriesThatAreNotStringsAreReported)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Font": {"features": ["-liga", 5]},
        "Links": {"schemes": ["HTTPS:", {}]}, "Shaders": {"pane": [true, "bloom"]}})"));
    EXPECT_EQ(store.settings().font.features, (std::vector<std::string>{"-liga"}));
    EXPECT_EQ(store.settings().links.schemes, QStringList{QStringLiteral("https")});
    EXPECT_EQ(store.settings().shaders.pane, QStringList{QStringLiteral("bloom")});
    for (const char* entry : {"Font.features[1]", "Links.schemes[1]", "Shaders.pane[0]"}) {
        EXPECT_TRUE(mentions(store.problems(), QStringLiteral("%1 must be a string").arg(QLatin1String(entry))))
            << entry;
    }
}

TEST_F(ConfigTest, PaletteSizeAndOutOfRangeNumbersAreReported)
{
    QJsonArray seventeen;
    for (int i = 0; i < 17; ++i)
        seventeen.append(QStringLiteral("#000000"));
    SettingsStore store(write(
        QStringLiteral("config.json"),
        QJsonDocument(QJsonObject{{QStringLiteral("Colors"), QJsonObject{{QStringLiteral("palette"), seventeen}}},
                                  {QStringLiteral("Terminal"), QJsonObject{{QStringLiteral("scrollback"), 1e12}}}})
            .toJson()));
    EXPECT_TRUE(mentions(store.problems(),
                         QStringLiteral("Colors.palette needs 16 colors, not 17. Afterglow uses the first 16")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.scrollback must be a whole number from 0 to ")));
    EXPECT_EQ(store.settings().terminal.maxScrollback, Settings{}.terminal.maxScrollback);
    SettingsStore one(write(QStringLiteral("one.json"), R"({"Colors": {"palette": ["#ff0000"]}})"));
    EXPECT_TRUE(
        mentions(one.problems(), QStringLiteral("Colors.palette needs 16 colors, not 1. The others use the default")));
    EXPECT_TRUE(same(one.settings().terminal.basePalette[0], {0xff, 0x00, 0x00}));
}

TEST_F(ConfigTest, AReloadPublishesItsProblemsOnce)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    write(QStringLiteral("config.json"), "{ not json");
    store.reload();
    ASSERT_EQ(store.problems().size(), 1);
    QList<QStringList> published;
    QObject::connect(&store, &SettingsStore::problemsChanged, &store, [&published](const QStringList& problems) {
        published.append(problems);
    });
    // The parse problem goes and an unknown key comes in the same reload:
    // one signal with both changes, not one with the file's half first.
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 9, "nope": 1}})");
    store.reload();
    ASSERT_EQ(published.size(), 1);
    EXPECT_EQ(published.first(), store.problems());
    EXPECT_TRUE(mentions(published.first(), QStringLiteral("Unknown setting Window.nope")));
    // A reload that keeps the same problems publishes nothing.
    store.reload();
    EXPECT_EQ(published.size(), 1);
}

namespace {
/// The messages about mistakes in the files of a store.
struct MistakeMessages
{
    explicit MistakeMessages(SettingsStore& store)
    {
        QObject::connect(&store, &SettingsStore::mistakeFound, &store, [this](const QString& message) {
            texts << message;
        });
    }
    /// The one message that came, or all of them.
    QString take(qsizetype count = 1)
    {
        waitUntil([this, count] {
            return texts.size() >= count;
        });
        return QStringList(std::exchange(texts, {})).join(QLatin1Char('\n'));
    }
    /// The messages after the store had the time to read a good file.
    QString takeLate()
    {
        QElapsedTimer timer;
        timer.start();
        waitUntil([&timer] {
            return timer.elapsed() > 400;
        });
        return QStringList(std::exchange(texts, {})).join(QLatin1Char('\n'));
    }
    QStringList texts;
};

QJsonObject jsonOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}
} // namespace

// The user must learn of each save that has a mistake, also when it is the mistake of the save before.
TEST_F(ConfigTest, EachFaultySaveIsTold)
{
    const auto app = watchApplication();
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    MistakeMessages messages(store);
    const QString missing = QStringLiteral("config.json, line 1: a comma is missing. Keeping the current settings.");
    for (int save = 0; save < 2; ++save) {
        write(QStringLiteral("config.json"), "{\"Window\": {\"padding\": 8}\n \"Font\": {}}");
        EXPECT_TRUE(waitUntil([&messages] {
            return messages.texts.size() == 1;
        }));
        EXPECT_EQ(messages.take(), missing);
        EXPECT_EQ(store.settings().window.padding, 9);
    }
    // An editor that empties the file before it writes it makes no mistake.
    write(QStringLiteral("config.json"), "");
    QElapsedTimer timer;
    timer.start();
    waitUntil([&timer] {
        return timer.elapsed() > 300;
    });
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 7}})");
    EXPECT_TRUE(waitUntil([&store] {
        return store.settings().window.padding == 7;
    }));
    EXPECT_EQ(messages.takeLate(), QString());
}

TEST_F(ConfigTest, AWrongValueKeepsTheOneInUse)
{
    const auto app = watchApplication();
    const QString path = write(QStringLiteral("config.json"),
                               R"({"Window": {"padding": 9, "workingDirectory": "/tmp", "tabBar": "never"}})");
    SettingsStore store(path);
    MistakeMessages messages(store);
    // Each other change counts.
    write(QStringLiteral("config.json"),
          R"({"Window": {"padding": "wide", "workingDirectory": "/tmp", "tabBar": "never", "initialRows": 31}})");
    EXPECT_EQ(
        messages.take(),
        QStringLiteral("config.json: Window.padding must be a whole number from 0 to 200. Keeping the current value."));
    EXPECT_EQ(store.settings().window.padding, 9);
    EXPECT_EQ(store.settings().window.initialRows, 31);
    EXPECT_EQ(store.persisted(QStringLiteral("Window"), QStringLiteral("padding")).toInt(), 9);
    // A write of another setting leaves the wrong entry in the file, and gives no second message.
    EXPECT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("initialRows"), 32));
    EXPECT_EQ(messages.takeLate(), QString());
    EXPECT_EQ(jsonOf(path)[QStringLiteral("Window")][QStringLiteral("padding")], QStringLiteral("wide"));
    EXPECT_EQ(store.settings().window.padding, 9);
    // A save of the user tells it again, with the others.
    write(QStringLiteral("config.json"),
          R"({"Window": {"padding": "wide", "workingDirectory": "tmp", "tabBar": "no"}})");
    const QString several = messages.take();
    EXPECT_TRUE(several.startsWith(QStringLiteral("config.json: Window."))) << several.toStdString();
    EXPECT_TRUE(several.endsWith(QStringLiteral(". 2 more mistakes. Keeping the current values.")))
        << several.toStdString();
    EXPECT_EQ(store.settings().window.padding, 9);
    EXPECT_EQ(store.settings().window.workingDirectory, QStringLiteral("/tmp"));
    EXPECT_EQ(store.settings().window.tabBar, WindowSettings::TabBar::Never);
    // A change of the setting in Afterglow replaces the wrong entry.
    EXPECT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    EXPECT_EQ(store.settings().window.padding, 12);
    EXPECT_EQ(jsonOf(path)[QStringLiteral("Window")][QStringLiteral("padding")], 12);
    EXPECT_EQ(messages.takeLate(), QString());
    // A value that the user takes out is the default.
    write(QStringLiteral("config.json"), "{}");
    EXPECT_TRUE(waitUntil([&store] {
        return store.settings().window.padding == WindowSettings{}.padding;
    }));
    EXPECT_EQ(messages.takeLate(), QString());
}

// Each check that is more than a check of the type.
TEST_F(ConfigTest, AWrongTextKeepsTheOneInUse)
{
    const struct
    {
        const char* group;
        const char* key;
        const char* good;
        const char* wrong;
        const char* reason;
    } cases[] = {
        {"Terminal", "downloadDirectory", R"("/tmp/got")", R"("got")",
         "Terminal.downloadDirectory \"got\" must be an absolute path, ~, or start with ~/"},
        {"Terminal", "bellSound", R"("default")", R"("bell.oga")",
         "Terminal.bellSound \"bell.oga\" must be an absolute path, start with ~/, or be default"},
        {"Terminal", "bellSound", R"("/tmp/bell.oga")", R"(":bell.oga")",
         "Terminal.bellSound \":bell.oga\" must be an absolute path, start with ~/, or be default"},
        {"Window", "workingDirectory", R"("home")", R"("src")",
         "Window.workingDirectory \"src\" must be an absolute path, ~, or start with ~/"},
        {"Window", "profile", R"("work")", R"("a b")",
         "Window.profile \"a b\" is no profile name: a profile name has 1 to 64 letters, digits, underscores or "
         "hyphens"},
        {"Mouse", "commandOutputModifier", R"("alt")", R"("meh")",
         "Mouse.commandOutputModifier \"meh\" must be ctrl, shift, alt or super, or some of them joined with +"},
        {"Links", "searchUrl", R"("https://a.example/%s")", R"("a.example")",
         "Links.searchUrl \"a.example\" must be a URL with a scheme and %s for the text"},
        {"Links", "openFilesWith", R"(["edit"])", R"([1])", "Links.openFilesWith must be a list of 1 to "},
        {"QuickTerminal", "shortcut", R"("Meta+F1")", R"("Meta+Nothing")",
         "QuickTerminal.shortcut \"Meta+Nothing\" is not a key combination"},
        {"Keybinds", "remapModifiers", R"("alt:ctrl")", R"("alt")",
         "Keybinds.remapModifiers: \"alt\" has no colon between a modifier and what it becomes"},
        {"Terminal", "env", R"({"A": "1"})", R"("A=1")", "Terminal.env must be an object"},
        {"Colors", "background", R"("#102030")", R"("dusk")", "Colors.background is not a color"},
    };
    for (const auto& c : cases) {
        const auto file = [&c](const char* value) {
            return QStringLiteral(R"({"%1": {"%2": %3}})")
                .arg(QLatin1String(c.group), QLatin1String(c.key), QLatin1String(value))
                .toUtf8();
        };
        SettingsStore store(write(QStringLiteral("text.json"), file(c.good)));
        ASSERT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
        const Settings good = store.settings();
        const QVariant persisted = store.persisted(QLatin1String(c.group), QLatin1String(c.key));
        write(QStringLiteral("text.json"), file(c.wrong));
        store.reload();
        EXPECT_TRUE(store.settings() == good) << c.key;
        EXPECT_EQ(store.persisted(QLatin1String(c.group), QLatin1String(c.key)), persisted) << c.key;
        EXPECT_TRUE(mentions(store.problems(), QString::fromUtf8(c.reason)))
            << store.problems().join(QLatin1Char('\n')).toStdString();
        EXPECT_TRUE(store.partProblems().isEmpty()) << c.key;
        // At the start there is no value from before, so the default counts.
        SettingsStore fresh(store.path());
        SettingsStore none(write(QStringLiteral("none.json"), "{}"));
        EXPECT_TRUE(fresh.settings() == none.settings()) << c.key;
    }
}

TEST_F(ConfigTest, AMistakeAtTheStartUsesTheDefaults)
{
    const auto app = watchApplication();
    SettingsStore value(write(QStringLiteral("value.json"), R"({"Window": {"padding": "wide"}})"));
    MistakeMessages ofValue(value);
    SettingsStore broken(write(QStringLiteral("broken.json"), "{"));
    MistakeMessages ofBroken(broken);
    SettingsStore empty(write(QStringLiteral("empty.json"), ""));
    MistakeMessages ofEmpty(empty);
    EXPECT_EQ(ofValue.take(),
              QStringLiteral("value.json: Window.padding must be a whole number from 0 to 200. Using the default."));
    EXPECT_EQ(ofBroken.take(), QStringLiteral("broken.json, line 1: a closing } is missing. Using the defaults."));
    const QString text = ofEmpty.take();
    EXPECT_TRUE(text.startsWith(QStringLiteral("empty.json"))) << text.toStdString();
    EXPECT_TRUE(text.endsWith(QStringLiteral(". Using the defaults."))) << text.toStdString();
    // The next one has settings from before.
    write(QStringLiteral("broken.json"), "[");
    EXPECT_TRUE(ofBroken.take().endsWith(QStringLiteral("Keeping the current settings.")));
}

TEST_F(ConfigTest, AFileThatTheUserRemovesIsNoMistake)
{
    const auto app = watchApplication();
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    MistakeMessages messages(store);
    ASSERT_TRUE(QFile::remove(path));
    EXPECT_TRUE(waitUntil([&store] {
        return store.settings().window.padding == WindowSettings{}.padding;
    }));
    EXPECT_EQ(messages.takeLate(), QString());
}

// The store reads 12.7 as 12, so a write of 12 would leave the fraction.
TEST_F(ConfigTest, AWriteReplacesAWrongNumberInTheFile)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 12.7}})");
    SettingsStore store(path);
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    EXPECT_EQ(store.settings().window.padding, 12);
    EXPECT_EQ(jsonOf(path)[QStringLiteral("Window")][QStringLiteral("padding")], 12);
    EXPECT_FALSE(mentions(store.problems(), QStringLiteral("Window.padding")));

    // The default needs no entry, and leaves no empty group.
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 12.7}, "Font": {"size": 15}})");
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), WindowSettings{}.padding));
    EXPECT_EQ(store.settings().window.padding, WindowSettings{}.padding);
    EXPECT_FALSE(jsonOf(path).contains(QStringLiteral("Window")));
    EXPECT_EQ(jsonOf(path)[QStringLiteral("Font")][QStringLiteral("size")], 15);
}

// The wrong number stays when the file cannot be written, also after a later write.
TEST_F(ConfigTest, AWriteThatFailsKeepsTheWrongNumber)
{
    if (::geteuid() == 0)
        GTEST_SKIP() << "root writes anyway";
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("locked")));
    const QString path = write(QStringLiteral("locked/config.json"), R"({"Window": {"padding": 12.7}})");
    const QString directory = QFileInfo(path).path();
    SettingsStore store(path);
    ASSERT_TRUE(QFile::setPermissions(path, QFileDevice::ReadOwner));
    ASSERT_TRUE(QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    const bool written = store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12);
    QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    EXPECT_FALSE(written);
    EXPECT_EQ(store.settings().window.padding, WindowSettings{}.padding);
    ASSERT_TRUE(store.write(QStringLiteral("Font"), QStringLiteral("size"), 15));
    EXPECT_EQ(jsonOf(path)[QStringLiteral("Window")][QStringLiteral("padding")], 12.7);
}

// A group that is no object is one mistake. Scripts and the control socket still turn off.
TEST_F(ConfigTest, AWrongGroupKeepsItsValues)
{
    const auto app = watchApplication();
    const QString path = write(QStringLiteral("config.json"),
                               R"({"Window": {"padding": 9, "initialRows": 31}, "Scripts": {"cpuBudget": 20}})");
    SettingsStore store(path);
    const auto before = store.settings().scriptCpuBudget;
    ASSERT_EQ(before, 20);
    MistakeMessages messages(store);
    write(QStringLiteral("config.json"), R"({"Window": 5, "Scripts": 5})");
    const QStringList both = {
        QStringLiteral("config.json: Window must be an object of settings. Keeping the current value."),
        QStringLiteral("config.json: Scripts must be an object of settings. It is off now.")};
    EXPECT_EQ(messages.take(2), both.join(QLatin1Char('\n')));
    EXPECT_EQ(store.settings().window.padding, 9);
    EXPECT_EQ(store.settings().window.initialRows, 31);
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_EQ(store.settings().scriptCpuBudget, before);
    EXPECT_TRUE(store.partProblems().isEmpty());
    EXPECT_EQ(store.persisted(QStringLiteral("Window"), QStringLiteral("initialRows")).toInt(), 31);
    // A write makes it an object. The other values in use stay, and so does what is off.
    EXPECT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    EXPECT_EQ(store.settings().window.initialRows, 31);
    EXPECT_TRUE(store.write(QStringLiteral("Scripts"), QStringLiteral("commandTimeout"), 8));
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_EQ(store.settings().scriptCpuBudget, before);
    EXPECT_EQ(jsonOf(path)[QStringLiteral("Scripts")][QStringLiteral("cpuBudget")], 20);
}

// A wrong value turns them off, and each save says so.
TEST_F(ConfigTest, AWrongSwitchIsToldEachTime)
{
    const auto app = watchApplication();
    SettingsStore store(write(QStringLiteral("config.json"), "{}"));
    MistakeMessages messages(store);
    ASSERT_TRUE(store.settings().scripts);
    for (int save = 0; save < 2; ++save) {
        write(QStringLiteral("config.json"),
              QStringLiteral(R"({"Scripts": {"enabled": "maybe"}, "Window": {"padding": %1}})").arg(8 + save).toUtf8());
        EXPECT_EQ(messages.take(),
                  QStringLiteral("config.json: Scripts.enabled must be true or false. It is off now."));
        EXPECT_FALSE(store.settings().scripts);
    }
}

// The command line lies over the file, but the file still has its mistake.
TEST_F(ConfigTest, AMistakeUnderAnOverrideIsTold)
{
    const auto app = watchApplication();
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Window.padding=20")));
    SettingsStore store(path, overrides);
    MistakeMessages messages(store);
    write(QStringLiteral("config.json"), R"({"Window": {"padding": "wide"}})");
    EXPECT_EQ(
        messages.take(),
        QStringLiteral("config.json: Window.padding must be a whole number from 0 to 200. Keeping the current value."));
    EXPECT_EQ(store.settings().window.padding, 20);
    EXPECT_EQ(store.persisted(QStringLiteral("Window"), QStringLiteral("padding")).toInt(), 9);
    EXPECT_EQ(store.problems(), QStringList());
    // It replaces no other value of the group.
    write(QStringLiteral("config.json"), R"({"Window": {"padding": "wide", "initialRows": "many"}})");
    EXPECT_NE(messages.take(), QString());
    EXPECT_EQ(store.problems(), QStringList{QStringLiteral("Window.initialRows must be a whole number from 4 to 500")});
}

// The problem list names a switch one time when the file and the command line are wrong.
TEST_F(ConfigTest, AWrongSwitchUnderAWrongOverrideIsListedOnce)
{
    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Scripts.enabled=maybe")));
    const SettingsStore store(write(QStringLiteral("config.json"), R"({"Scripts": {"enabled": "x"}})"), overrides);
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_EQ(store.problems(), QStringList{QStringLiteral("Scripts.enabled must be true or false. It is off now")});
}

// With no value from before, a wrong value of a profile gives the one of the config file, also after a change there.
TEST_F(ConfigTest, AWrongValueOfANewProfileFollowsTheConfigFile)
{
    const auto app = watchApplication();
    for (const char* first : {R"({"Window": {"padding": 9}})", "{}"}) {
        SettingsStore base(write(QStringLiteral("config.json"), first));
        ASSERT_TRUE(QDir().mkpath(base.profilesDirectory()));
        QFile file(base.profilePath(QStringLiteral("work")));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly) && file.write(R"({"Window": {"padding": "wide"}})") > 0);
        file.close();
        const auto work = base.profileStore(QStringLiteral("work"));
        EXPECT_EQ(work->settings().window.padding, base.settings().window.padding);
        write(QStringLiteral("config.json"), R"({"Window": {"padding": 12}})");
        EXPECT_TRUE(waitUntil([&work] {
            return work->settings().window.padding == 12;
        }));
        EXPECT_EQ(work->persisted(QStringLiteral("Window"), QStringLiteral("padding")).toInt(), 12);
    }
}

// A write that changes nothing must not take the message of the next save.
TEST_F(ConfigTest, AReloadOfTheUserTellsAgain)
{
    const auto app = watchApplication();
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    MistakeMessages messages(store);
    const QByteArray wrong = R"({"Window": {"padding": "wide", "initialRows": 31}})";
    const QString text =
        QStringLiteral("config.json: Window.padding must be a whole number from 0 to 200. Keeping the current value.");
    write(QStringLiteral("config.json"), wrong);
    EXPECT_EQ(messages.take(), text);
    EXPECT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("initialRows"), 31));
    EXPECT_EQ(messages.takeLate(), QString());
    store.reloadAndTell();
    EXPECT_EQ(messages.takeLate(), text);
    EXPECT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("initialRows"), 31));
    write(QStringLiteral("config.json"), read(path));
    EXPECT_EQ(messages.take(), text);
}

// Afterglow writes a setting directly after a save of the user, so one event comes for both.
TEST_F(ConfigTest, AWriteDoesNotHideTheSaveOfTheUser)
{
    const auto app = watchApplication();
    const auto wrong = [](int columns) {
        return QStringLiteral(R"({"Window": {"padding": "wide", "initialColumns": %1}})").arg(columns).toUtf8();
    };
    SettingsStore base(write(QStringLiteral("config.json"), "{}"));
    ASSERT_TRUE(QDir().mkpath(base.profilesDirectory()));
    const auto writeProfile = [&base](const QByteArray& text) {
        QFile file(base.profilePath(QStringLiteral("work")));
        return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
    };
    ASSERT_TRUE(writeProfile("{}"));
    const auto work = base.profileStore(QStringLiteral("work"));
    MistakeMessages messages(base);
    write(QStringLiteral("config.json"), wrong(90));
    EXPECT_NE(messages.take(), QString());
    write(QStringLiteral("config.json"), wrong(91));
    EXPECT_TRUE(base.write(QStringLiteral("Window"), QStringLiteral("initialRows"), 31));
    EXPECT_TRUE(base.write(QStringLiteral("Window"), QStringLiteral("initialRows"), 32));
    EXPECT_TRUE(messages.take().startsWith(QStringLiteral("config.json: ")));
    ASSERT_TRUE(writeProfile(wrong(90)));
    EXPECT_NE(messages.take(), QString());
    ASSERT_TRUE(writeProfile(wrong(91)));
    EXPECT_TRUE(work->write(QStringLiteral("Window"), QStringLiteral("initialRows"), 33));
    EXPECT_TRUE(messages.take().startsWith(QStringLiteral("work.json: ")));
}

// An editor can remove the file before it writes it. A new theme in that time must not give the defaults.
TEST_F(ConfigTest, AChangeOfTheThemeDoesNotReadTheSettingsFile)
{
    const auto app = watchApplication();
    ASSERT_TRUE(QDir().mkpath(m_home.filePath(QStringLiteral("themes"))));
    write(QStringLiteral("themes/mine.json"), R"({"background": "#101010"})");
    const QString path =
        write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}, "Colors": {"theme": "mine"}})");
    SettingsStore store(path);
    ASSERT_TRUE(QFile::remove(path));
    write(QStringLiteral("themes/mine.json"), R"({"background": "#202020"})");
    EXPECT_TRUE(waitUntil([&store] {
        return store.settings().terminal.defaultBackground.r == 0x20;
    }));
    EXPECT_EQ(store.settings().window.padding, 9);
}

// The write of a package starts from the values that the windows use.
TEST_F(ConfigTest, AWrongGroupOfAProfileKeepsItsPackages)
{
    const auto app = watchApplication();
    SettingsStore base(write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})"));
    MistakeMessages messages(base);
    ASSERT_TRUE(QDir().mkpath(base.profilesDirectory()));
    const QString path = base.profilePath(QStringLiteral("work"));
    const auto profile = [&path](const QByteArray& text) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
    };
    ASSERT_TRUE(profile(R"({"Scripts": {"packages": {"a": {"enabled": false}}}, "Window": {"padding": "wide"}})"));
    const auto work = base.profileStore(QStringLiteral("work"));
    EXPECT_EQ(messages.take(),
              QStringLiteral("work.json: Window.padding must be a whole number from 0 to 200. Using the default."));
    // The default of a profile is the value of the configuration file.
    EXPECT_EQ(work->settings().window.padding, 9);
    ASSERT_TRUE(profile(R"({"Scripts": 5, "Window": 5})"));
    // The value from before is wrong too, and it is not in the file any more.
    EXPECT_EQ(messages.take(),
              QStringLiteral(
                  "work.json: Scripts must be an object of settings. 1 more mistake. Keeping the current values."));
    EXPECT_EQ(work->settings().window.padding, 9);
    EXPECT_TRUE(
        work->persisted(QStringLiteral("Scripts"), QStringLiteral("packages")).toMap().contains(QStringLiteral("a")));
    EXPECT_TRUE(work->setPackageEnabled(QStringLiteral("c"), true, {}, true));
    const QJsonObject packages =
        jsonOf(path)[QStringLiteral("Scripts")].toObject()[QStringLiteral("packages")].toObject();
    EXPECT_EQ(packages.keys(), (QStringList{QStringLiteral("a"), QStringLiteral("c")}));
}

TEST_F(ConfigTest, AMistakeInAProfileNamesItsFile)
{
    const auto app = watchApplication();
    SettingsStore base(write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})"));
    MistakeMessages messages(base);
    ASSERT_TRUE(QDir().mkpath(base.profilesDirectory()));
    const auto profile = [&base](const QByteArray& text) {
        QFile file(base.profilePath(QStringLiteral("work")));
        return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
    };
    ASSERT_TRUE(profile(R"({"Window": {"padding": 20, "initialRows": 31}, "Font": {"size": 15}})"));
    const auto work = base.profileStore(QStringLiteral("work"));
    ASSERT_TRUE(work);
    ASSERT_TRUE(profile(R"({"Window": {"padding": "wide", "initialRows": 32}, "Font": 5})"));
    EXPECT_EQ(
        messages.take(),
        QStringLiteral("work.json: Font must be an object of settings. 1 more mistake. Keeping the current values."));
    EXPECT_EQ(work->settings().window.padding, 20);
    EXPECT_EQ(work->settings().window.initialRows, 32);
    EXPECT_FLOAT_EQ(work->settings().font.sizePoints, 15.0f);
    ASSERT_TRUE(profile("{"));
    EXPECT_EQ(messages.take(),
              QStringLiteral("work.json, line 1: a closing } is missing. Keeping the current settings."));
    // A wrong value of the config file is told one time, and keeps the value in the profile too.
    ASSERT_TRUE(profile("{}"));
    EXPECT_TRUE(waitUntil([&work] {
        return work->settings().window.padding == 9;
    }));
    write(QStringLiteral("config.json"), R"({"Window": {"padding": "wide"}})");
    EXPECT_EQ(
        messages.take(),
        QStringLiteral("config.json: Window.padding must be a whole number from 0 to 200. Keeping the current value."));
    EXPECT_EQ(messages.takeLate(), QString());
    EXPECT_EQ(work->settings().window.padding, 9);
    EXPECT_FALSE(mentions(work->problems(), QStringLiteral("padding")));
}

// While the session is locked, a message waits. A mistake that is gone at the unlock gets none.
TEST_F(ConfigTest, AMessageWaitsForTheUnlock)
{
    const auto app = watchApplication();
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    MistakeMessages messages(store);
    store.setMessagesHeld(true);
    write(QStringLiteral("config.json"), R"({"Window": {"padding": "wide", "initialRows": 31}})");
    EXPECT_TRUE(waitUntil([&store] {
        return store.settings().window.initialRows == 31;
    }));
    EXPECT_EQ(messages.takeLate(), QString());
    store.setMessagesHeld(false);
    EXPECT_EQ(
        messages.take(),
        QStringLiteral("config.json: Window.padding must be a whole number from 0 to 200. Keeping the current value."));
    store.setMessagesHeld(true);
    write(QStringLiteral("config.json"), R"({"Window": {"padding": "wide", "initialRows": 32}})");
    EXPECT_TRUE(waitUntil([&store] {
        return store.settings().window.initialRows == 32;
    }));
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 8}})");
    EXPECT_TRUE(waitUntil([&store] {
        return store.settings().window.padding == 8;
    }));
    store.setMessagesHeld(false);
    EXPECT_EQ(messages.takeLate(), QString());
}

// The parts that do not count wait too, and a window that opened meanwhile shows them then.
TEST_F(ConfigTest, TheProblemsWaitForTheUnlock)
{
    const auto app = watchApplication();
    SettingsStore store(write(QStringLiteral("config.json"), "{}"));
    QList<QStringList> published;
    QObject::connect(&store, &SettingsStore::problemsChanged, &store, [&published](const QStringList& problems) {
        published << problems;
    });
    store.setMessagesHeld(true);
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 8, "nothing": 1}})");
    EXPECT_TRUE(waitUntil([&store] {
        return store.settings().window.padding == 8;
    }));
    EXPECT_TRUE(published.isEmpty());
    EXPECT_TRUE(mentions(store.partProblems(), QStringLiteral("Window.nothing")));
    store.setMessagesHeld(false);
    ASSERT_EQ(published.size(), 1);
    EXPECT_TRUE(mentions(published.first(), QStringLiteral("Window.nothing")));
}

namespace {
int g_configWarnings = 0;
QtMessageHandler g_previousHandler = nullptr;
void countConfigWarnings(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    if (type == QtWarningMsg && context.category && qstrcmp(context.category, "afterglow.config") == 0)
        ++g_configWarnings;
    if (g_previousHandler)
        g_previousHandler(type, context, message);
}
QLoggingCategory::CategoryFilter g_previousFilter = nullptr;
/// QT_LOGGING_RULES from the environment ("afterglow.*=false") would
/// silence the warnings that the test counts.
void enableConfigWarnings(QLoggingCategory* category)
{
    if (g_previousFilter)
        g_previousFilter(category);
    if (qstrcmp(category->categoryName(), "afterglow.config") == 0)
        category->setEnabled(QtWarningMsg, true);
}
} // namespace

TEST_F(ConfigTest, AProblemIsLoggedWhenItAppears)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"nope": 1}})");
    g_configWarnings = 0;
    g_previousFilter = QLoggingCategory::installFilter(enableConfigWarnings);
    g_previousHandler = qInstallMessageHandler(countConfigWarnings);
    {
        SettingsStore store(path);
        store.reload();
        store.reload();
        write(QStringLiteral("config.json"), "{ not json");
        store.reload();
        store.reload();
    }
    qInstallMessageHandler(g_previousHandler);
    QLoggingCategory::installFilter(g_previousFilter);
    // The unknown key once, the parse problem once.
    EXPECT_EQ(g_configWarnings, 2);
}

TEST_F(ConfigTest, ThemeDirectoriesThatDoNotExistYetAreWatched)
{
    // A theme saved into ~/.local/share/phosphor-works/afterglow/themes, made after the
    // start, must reload: the watch lists the directory before it exists.
    const QString dir = m_home.filePath(QStringLiteral("data-home/phosphor-works/afterglow/themes"));
    ASSERT_FALSE(QFileInfo::exists(dir));
    const auto app = watchApplication();
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Colors": {"theme": "later"}})"));
    EXPECT_TRUE(store.watchedPaths().contains(dir + QStringLiteral("/later.json")));
    EXPECT_TRUE(Themes::searchDirs().contains(dir));
    // Listed is not enough: the directory and the theme come, and it applies.
    ASSERT_TRUE(QDir().mkpath(dir));
    write(QStringLiteral("data-home/phosphor-works/afterglow/themes/later.json"), R"({"foreground": "#405060"})");
    EXPECT_TRUE(waitUntil([&] {
        return same(store.settings().terminal.defaultForeground, {0x40, 0x50, 0x60});
    }));
    EXPECT_FALSE(mentions(store.problems(), QStringLiteral("not found")));
}

TEST_F(ConfigTest, EverySettingReachesTheSettings)
{
    // A key in the schema that read() forgets would take any value and do
    // nothing. Each key gets a valid value other than its default.
    const QString path = write(QStringLiteral("config.json"), "{}");
    const Settings defaults = SettingsStore(path).settings();
    const QJsonObject reference = SettingsStore::reference().value(QStringLiteral("groups")).toObject();
    const PhosphorConfig::Schema schema = SettingsStore::schema();
    for (auto group = schema.groups.cbegin(); group != schema.groups.cend(); ++group) {
        for (const auto& def : group.value()) {
            const QString name = group.key() + QLatin1Char('.') + def.key;
            const QJsonObject entry = reference.value(group.key()).toObject().value(def.key).toObject();
            const QJsonValue current = QJsonValue::fromVariant(def.defaultValue);
            QJsonValue value;
            if (!def.choices.isEmpty()) {
                for (const auto& choice : def.choices) {
                    if (choice.value != def.defaultValue)
                        value = QJsonValue::fromVariant(choice.value);
                }
            } else if (def.expectedType == QMetaType::Bool) {
                value = !def.defaultValue.toBool();
            } else if (def.expectedType == QMetaType::Int || def.expectedType == QMetaType::Double) {
                const QJsonValue low = entry.value(QStringLiteral("minimum"));
                value = low == current ? entry.value(QStringLiteral("maximum")) : low;
            } else if (name == QLatin1String("Colors.theme")) {
                value = QStringLiteral("nord");
            } else if (name == QLatin1String("Colors.palette")) {
                QJsonArray palette;
                for (int i = 0; i < 16; ++i)
                    palette.append(QStringLiteral("#123456"));
                value = palette;
            } else if ((group.key() == QLatin1String("Colors") && def.expectedType == QMetaType::QString)
                       || name == QLatin1String("Mux.agentColor")) {
                value = QStringLiteral("#123456");
            } else if (def.key.endsWith(QLatin1String("Curve")) || name == QLatin1String("QuickTerminal.curve")) {
                value = QStringLiteral("spring:30,1");
            } else if (name == QLatin1String("Links.searchUrl")) {
                value = QStringLiteral("https://example.org/?q=%s");
            } else if (name == QLatin1String("Scripts.packages")) {
                value = QJsonObject{{QStringLiteral("agent-fleet"), QJsonObject{{QStringLiteral("enabled"), true}}}};
            } else if (name == QLatin1String("Hints.alphabet")) {
                value = QStringLiteral("qwer");
            } else if (name == QLatin1String("Font.features")) {
                value = QJsonArray{QStringLiteral("ss01")};
            } else if (name == QLatin1String("QuickTerminal.shortcut")) {
                value = QStringLiteral("Meta+F12");
            } else if (name == QLatin1String("Font.symbolMap")) {
                value = QJsonObject{{QStringLiteral("U+E000"), QStringLiteral("Afterglow Test")}};
            } else if (name == QLatin1String("Hints.patterns")) {
                value = QJsonArray{QJsonObject{{QStringLiteral("pattern"), QStringLiteral("x+")},
                                               {QStringLiteral("action"), QStringLiteral("open")}}};
            } else if (name == QLatin1String("Keybinds.bindings")) {
                value = QJsonObject{{QStringLiteral("new_tab"), QStringLiteral("Ctrl+Alt+F12")}};
            } else if (name == QLatin1String("Keybinds.leader")) {
                value = QStringLiteral("Ctrl+Alt+F11");
            } else if (name == QLatin1String("Keybinds.tables")) {
                value = QJsonObject{
                    {QStringLiteral("resize"), QJsonObject{{QStringLiteral("resize_left"), QStringLiteral("H")}}}};
            } else if (name == QLatin1String("Terminal.shellIntegration")) {
                value = QStringLiteral("no-title no-sudo");
            } else if (name == QLatin1String("Keybinds.remapModifiers")) {
                value = QStringLiteral("ctrl:super super:ctrl");
            } else if (name == QLatin1String("Shaders.params")) {
                value = QJsonObject{{QStringLiteral("bloom"), QJsonObject{{QStringLiteral("strength"), 0.5}}}};
            } else if (name == QLatin1String("Scripts.config")) {
                value =
                    QJsonObject{{QStringLiteral("agent-fleet"), QJsonObject{{QStringLiteral("sidebar_width"), 36}}}};
            } else if (name == QLatin1String("Mouse.commandOutputModifier")) {
                value = QStringLiteral("alt");
            } else if (name == QLatin1String("Window.workingDirectory")
                       || name == QLatin1String("Terminal.downloadDirectory")
                       || name == QLatin1String("Terminal.bellSound")) {
                value = QStringLiteral("~/afterglow-test");
            } else if (name == QLatin1String("Mux.updateEnvironment")) {
                value = QJsonArray{QStringLiteral("TEST_VARIABLE")};
            } else if (name == QLatin1String("Scripts.packageIndexes")) {
                value =
                    QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("mine")},
                                           {QStringLiteral("url"), QStringLiteral("https://example.org/index.json")}}};
            } else if (name == QLatin1String("Notifications.filters")) {
                value = QJsonArray{QStringLiteral("app:afterglow-test")};
            } else if (name == QLatin1String("Privacy.maskChar")) {
                value = QStringLiteral("*");
            } else if (name == QLatin1String("Privacy.presets")) {
                value = QJsonArray{QStringLiteral("email")};
            } else if (def.expectedType == QMetaType::QVariantMap) {
                // Not AFTERGLOW_: Afterglow keeps those names for itself.
                value = QJsonObject{{QStringLiteral("TEST_VARIABLE"), QStringLiteral("1")}};
            } else if (def.expectedType == QMetaType::QVariantList) {
                value = QJsonArray{QStringLiteral("afterglow-test")};
            } else {
                value = QStringLiteral("afterglow-test");
            }
            if (value.isUndefined()) {
                ADD_FAILURE() << name.toStdString() << " has no test value";
                continue;
            }
            SettingsStore store(path, QJsonObject{{group.key(), QJsonObject{{def.key, value}}}});
            EXPECT_FALSE(store.settings() == defaults) << name.toStdString();
            // A value that a check refused would reach the settings as the
            // default, or as the part that passed, and prove nothing.
            EXPECT_TRUE(store.problems().isEmpty())
                << name.toStdString() << ": " << store.problems().join(QLatin1Char('\n')).toStdString();
        }
    }
}

TEST_F(ConfigTest, AStringKeyOfAnotherJsonTypeIsReportedBeforeItsOwnCheck)
{
    // PhosphorConfig would read true as "true", four distinct letters.
    SettingsStore store(
        write(QStringLiteral("config.json"), R"({"Hints": {"alphabet": true}, "Terminal": {"bell": 1}})"));
    EXPECT_EQ(store.settings().hintAlphabet, Settings{}.hintAlphabet);
    EXPECT_EQ(store.settings().bell, Settings{}.bell);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Hints.alphabet must be a string")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.bell must be a string")));
}

TEST_F(ConfigTest, ListsAndMapsOfAnotherJsonTypeUseTheDefault)
{
    // PhosphorConfig reads them as empty, or as the JSON that a string holds.
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Font": {"features": "[\"ss01\"]"},
        "Links": {"schemes": 5}, "Hints": {"patterns": {}}, "Terminal": {"env": "{\"A\": \"1\"}"}})"));
    const Settings defaults;
    EXPECT_EQ(store.settings().font.features, defaults.font.features);
    EXPECT_EQ(store.settings().links.schemes, defaults.links.schemes);
    EXPECT_EQ(store.settings().hintPatterns, defaults.hintPatterns);
    EXPECT_TRUE(store.settings().environment.empty());
    for (const char* key : {"Font.features must be a list", "Links.schemes must be a list",
                            "Hints.patterns must be a list", "Terminal.env must be an object"}) {
        EXPECT_TRUE(mentions(store.problems(), QString::fromLatin1(key))) << key;
    }
    // An override of the wrong type gives way to the default too, not to the file.
    const QString path = write(QStringLiteral("links.json"), R"({"Links": {"schemes": ["gopher"]}})");
    QJsonObject o;
    ASSERT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Links.schemes=https")));
    SettingsStore overridden(path, o);
    EXPECT_EQ(overridden.settings().links.schemes, defaults.links.schemes);
    EXPECT_TRUE(mentions(overridden.problems(), QStringLiteral("Links.schemes must be a list")));
}

TEST_F(ConfigTest, NumbersThatTheValidatorsReplaceAreReported)
{
    SettingsStore store(
        write(QStringLiteral("config.json"),
              R"({"Font": {"gamma": "nan", "cellHeight": "inf"}, "Terminal": {"scrollback": "99999999999"}})"));
    EXPECT_FLOAT_EQ(store.settings().font.gamma, Settings{}.font.gamma);
    EXPECT_FLOAT_EQ(store.settings().font.cellHeightScale, Settings{}.font.cellHeightScale);
    EXPECT_EQ(store.settings().terminal.maxScrollback, Settings{}.terminal.maxScrollback);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Font.gamma must be a number")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Font.cellHeight must be a number")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.scrollback must be a whole number from 0 to ")));
}

TEST_F(ConfigTest, ProblemsComeInTheOrderOfTheSchema)
{
    SettingsStore store(
        write(QStringLiteral("config.json"),
              R"({"Window": {"blur": "x"}, "Terminal": {"cursorBlink": "x"}, "Animation": {"cursor": "x"}})"));
    const QStringList problems = store.problems();
    ASSERT_EQ(problems.size(), 3) << problems.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(problems[0].startsWith(QLatin1String("Animation.cursor")));
    EXPECT_TRUE(problems[1].startsWith(QLatin1String("Terminal.cursorBlink")));
    EXPECT_TRUE(problems[2].startsWith(QLatin1String("Window.blur")));
}

TEST_F(ConfigTest, EnumValuesAreTrimmed)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Terminal": {"cursorShape": " bar "}})"));
    EXPECT_EQ(store.settings().terminal.cursorShape, AfterglowVt::CursorShape::Bar);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, TransparentIsNotAColor)
{
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("transparent")));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("Transparent")));
    // No X11 name is transparent, in any spelling.
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("trans parent")));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral(" Transparent\t")));
    EXPECT_FALSE(Themes::isColorName(QStringLiteral("none")));
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Colors": {"background": "transparent"}})"));
    EXPECT_TRUE(same(store.settings().terminal.defaultBackground, Settings{}.terminal.defaultBackground));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Colors.background is not a color")));
}

TEST_F(ConfigTest, FontFeaturesAndSymbolFamiliesAreChecked)
{
    SettingsStore store(
        write(QStringLiteral("config.json"), R"({"Font": {"features": ["liga", "cv01=2", "not-a-feature"],
        "symbolMap": {"U+E000": 5, "U+E001": "Symbols"}}})"));
    EXPECT_EQ(store.settings().font.features, (std::vector<std::string>{"liga", "cv01=2"}));
    EXPECT_TRUE(
        mentions(store.problems(), QStringLiteral("Font.features: \"not-a-feature\" is not an OpenType feature")));
    ASSERT_EQ(store.settings().font.symbolMap.size(), 1u);
    EXPECT_EQ(store.settings().font.symbolMap[0].family, "Symbols");
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Font.symbolMap: ignoring U+E000")));
}

TEST_F(ConfigTest, QuickTerminalShortcutIsTrimmedAndChecked)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"QuickTerminal": {"shortcut": " Meta+F12 "}})"));
    EXPECT_EQ(store.settings().quickTerminal.shortcut, QStringLiteral("Meta+F12"));
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    write(QStringLiteral("config.json"), R"({"QuickTerminal": {"shortcut": "Meta+Nothing"}})");
    store.reload();
    // A wrong value keeps the one in use.
    EXPECT_EQ(store.settings().quickTerminal.shortcut, QStringLiteral("Meta+F12"));
    EXPECT_TRUE(
        mentions(store.problems(), QStringLiteral("QuickTerminal.shortcut \"Meta+Nothing\" is not a key combination")));
    write(QStringLiteral("config.json"), R"({"QuickTerminal": {"shortcut": " "}})");
    store.reload();
    EXPECT_TRUE(store.settings().quickTerminal.shortcut.isEmpty());
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, AHintCommandNeedsAProgram)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Hints": {"patterns": [
        {"pattern": "a+", "action": "command", "command": [" ", "{match}"]},
        {"pattern": "b+", "action": "command", "command": ["{match}"]},
        {"pattern": "c+"}
    ]}})"));
    EXPECT_TRUE(mentions(store.problems(),
                         QStringLiteral("Hints.patterns[0]: the first argument of command must name a program")));
    ASSERT_EQ(store.settings().hintPatterns.size(), 2);
    EXPECT_EQ(store.settings().hintPatterns[0].toMap().value(QStringLiteral("pattern")).toString(),
              QStringLiteral("b+"));
    // Without an action, a hint copies.
    EXPECT_EQ(store.settings().hintPatterns[1].toMap().value(QStringLiteral("pattern")).toString(),
              QStringLiteral("c+"));
}

TEST_F(ConfigTest, EnvironmentWithANulIsRefused)
{
    // An override carries the NULs without a JSON parser in between.
    const QJsonObject env{{QStringLiteral("CUT"), QString(QStringLiteral("a") + QChar(u'\0') + QStringLiteral("b"))},
                          {QString(QStringLiteral("BAD") + QChar(u'\0') + QStringLiteral("NAME")), QStringLiteral("1")},
                          {QStringLiteral("KEPT"), QStringLiteral("1")}};
    SettingsStore store(write(QStringLiteral("config.json"), "{}"),
                        QJsonObject{{QStringLiteral("Terminal"), QJsonObject{{QStringLiteral("env"), env}}}});
    ASSERT_EQ(store.settings().environment.size(), 1u);
    EXPECT_EQ(store.settings().environment[0].first, "KEPT");
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.env.CUT must not hold a NUL character")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("is not a variable name")));
}

TEST_F(ConfigTest, AnOverrideReplacesAMapAsAWhole)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Terminal": {"env": {"A": "1", "B": "2"}},
        "Shaders": {"params": {"bloom": {"strength": 0.5}, "crt": {"curve": 1}}}})");
    QJsonObject o;
    ASSERT_TRUE(SettingsStore::addOverride(o, QStringLiteral(R"(Terminal.env={"C": "3"})")));
    ASSERT_TRUE(SettingsStore::addOverride(o, QStringLiteral(R"(Shaders.params={"bloom": {"radius": 2}})")));
    SettingsStore store(path, o);
    ASSERT_EQ(store.settings().environment.size(), 1u);
    EXPECT_EQ(store.settings().environment[0], (std::pair<std::string, std::string>{"C", "3"}));
    const QVariantMap params = store.settings().shaderParams;
    EXPECT_EQ(params.keys(), QStringList{QStringLiteral("bloom")});
    EXPECT_EQ(params.value(QStringLiteral("bloom")).toMap().keys(), QStringList{QStringLiteral("radius")});
    // The file keeps its own maps.
    EXPECT_EQ(store.persisted(QStringLiteral("Terminal"), QStringLiteral("env")).toMap().size(), 2);
}

TEST_F(ConfigTest, PersistedReadsAnEditThatIsNotReloadedYet)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Shaders": {"window": ["bloom"]}})");
    SettingsStore store(path);
    // Saved within the watcher's debounce: a chain built on the old file
    // would drop the new pack when it is written.
    write(QStringLiteral("config.json"), R"({"Shaders": {"window": ["bloom", "crt"]}})");
    EXPECT_EQ(store.persisted(QStringLiteral("Shaders"), QStringLiteral("window")).toStringList(),
              (QStringList{QStringLiteral("bloom"), QStringLiteral("crt")}));
    // Emptied to white space after it held settings: a save in progress, as
    // loadFile() takes it, so the last document stands.
    write(QStringLiteral("config.json"), " \n");
    EXPECT_EQ(store.persisted(QStringLiteral("Shaders"), QStringLiteral("window")).toStringList(),
              QStringList{QStringLiteral("bloom")});
    // Deleted: the default.
    ASSERT_TRUE(QFile::remove(path));
    EXPECT_TRUE(store.persisted(QStringLiteral("Shaders"), QStringLiteral("window")).toList().isEmpty());
}

// An editor that saves in place empties the file, then writes it. The
// settings must not flash to the defaults between the two, and a save in the
// meantime must not replace the file that is being written.
TEST_F(ConfigTest, AFileThatAnEditorEmptiesKeepsItsSettingsUntilItsTextComes)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    int changes = 0;
    QObject::connect(&store, &SettingsStore::changed, &store, [&] {
        ++changes;
    });
    write(QStringLiteral("config.json"), "");
    store.reload();
    EXPECT_EQ(store.settings().window.padding, 9);
    EXPECT_EQ(changes, 0);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("is empty")));
    EXPECT_FALSE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    EXPECT_TRUE(read(path).isEmpty());
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 11}})");
    store.reload();
    EXPECT_EQ(store.settings().window.padding, 11);
    EXPECT_TRUE(store.problems().isEmpty());
    // Deleted, the file is every default.
    ASSERT_TRUE(QFile::remove(path));
    store.reload();
    EXPECT_EQ(store.settings().window.padding, WindowSettings{}.padding);
}

TEST_F(ConfigTest, AWriteRemakesAConfigDirectoryThatWasRemoved)
{
    const QString directory = m_home.filePath(QStringLiteral("gone"));
    ASSERT_TRUE(QDir().mkpath(directory));
    const QString path = write(QStringLiteral("gone/config.json"), R"({"Window": {"padding": 9}})");
    SettingsStore store(path);
    ASSERT_TRUE(QDir(directory).removeRecursively());
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 11));
    EXPECT_EQ(QJsonDocument::fromJson(read(path)).object().value(QStringLiteral("Window")).toObject(),
              (QJsonObject{{QStringLiteral("padding"), 11}}));
}

// An empty file kept the settings while the backend's own last read was {}:
// a file that stopped parsing next fell back to that, every default, and
// turned scripts back on.
TEST_F(ConfigTest, AFileThatStopsParsingAfterAnEmptySaveKeepsTheSettings)
{
    const QString path =
        write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}, "Scripts": {"enabled": false}})");
    SettingsStore store(path);
    write(QStringLiteral("config.json"), "");
    store.reload();
    ASSERT_EQ(store.settings().window.padding, 9);
    write(QStringLiteral("config.json"), R"({"Window": )");
    store.reload();
    EXPECT_EQ(store.settings().window.padding, 9);
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("does not parse")));
    // The file still cannot be replaced.
    EXPECT_FALSE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    EXPECT_EQ(read(path), QByteArray(R"({"Window": )"));
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 11}})");
    store.reload();
    EXPECT_EQ(store.settings().window.padding, 11);
    EXPECT_TRUE(store.settings().scripts);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
}

// No file at the start, then one that does not parse, then an empty one. The
// backend refuses each write until the text comes, so the user must see why.
TEST_F(ConfigTest, AnEmptyFileAfterOneThatDoesNotParseIsAProblem)
{
    const QString path = m_home.filePath(QStringLiteral("config.json"));
    SettingsStore store(path);
    ASSERT_TRUE(store.problems().isEmpty());
    write(QStringLiteral("config.json"), R"({"Window": )");
    store.reload();
    ASSERT_TRUE(mentions(store.problems(), QStringLiteral("does not parse")));
    write(QStringLiteral("config.json"), "");
    store.reload();
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("is empty")));
    EXPECT_FALSE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    EXPECT_TRUE(read(path).isEmpty());
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 11}})");
    store.reload();
    EXPECT_EQ(store.settings().window.padding, 11);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
}

// Also when the file held no setting before.
TEST_F(ConfigTest, AnEmptiedFileThatHeldOnlyTheVersionTakesNoSave)
{
    const QString path = write(QStringLiteral("config.json"), "{}");
    SettingsStore store(path);
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 12));
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), WindowSettings{}.padding));
    ASSERT_EQ(QJsonDocument::fromJson(read(path)).object().keys(), QStringList{QStringLiteral("_version")});
    write(QStringLiteral("config.json"), "\n");
    store.reload();
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("is empty. Keeping the current settings")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(store.settings().scripts);
    EXPECT_FALSE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 13));
    EXPECT_EQ(read(path), QByteArray("\n"));
}

// The file may turn scripts and the control socket off: one that cannot be
// read at the start must not turn them on.
TEST_F(ConfigTest, AFileThatCannotBeReadAtTheStartKeepsScriptsAndControlOff)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Scripts": {"enabled": false}, )");
    SettingsStore store(path);
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_FALSE(store.settings().control.enabled);
    EXPECT_EQ(store.settings().window.padding, WindowSettings{}.padding);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("with Scripts.enabled and Control.enabled off")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    // The command line is the user's word, and wins.
    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Scripts.enabled=true")));
    SettingsStore overridden(path, overrides);
    EXPECT_TRUE(overridden.settings().scripts);
    EXPECT_FALSE(overridden.settings().control.enabled);
    // One that is no boolean says nothing: it must not read as the default on.
    QJsonObject unclear;
    ASSERT_TRUE(SettingsStore::addOverride(unclear, QStringLiteral("Scripts.enabled=maybe")));
    ASSERT_TRUE(SettingsStore::addOverride(unclear, QStringLiteral("Control.enabled=2")));
    SettingsStore unclearStore(path, unclear);
    EXPECT_FALSE(unclearStore.settings().scripts);
    EXPECT_FALSE(unclearStore.settings().control.enabled);
    // It is off now, so the text must not say that it uses the default.
    EXPECT_TRUE(
        mentions(unclearStore.problems(), QStringLiteral("Scripts.enabled must be true or false. It is off now")))
        << unclearStore.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_FALSE(
        mentions(unclearStore.problems(), QStringLiteral("Scripts.enabled must be true or false. Using the default")));
    // An editor that saves in place empties the file first: its text may
    // still turn them off.
    write(QStringLiteral("config.json"), "");
    store.reload();
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_FALSE(store.settings().control.enabled);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("is empty. Using the defaults, with Scripts.enabled")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    // It was read: only a file that holds a JSON object, or no file, ends the wait.
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("until it holds a JSON object. Delete it for the defaults")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_FALSE(mentions(store.problems(), QStringLiteral("does not parse")));
    // The text of an unclear override fits the empty file as well.
    unclearStore.reload();
    EXPECT_FALSE(unclearStore.settings().scripts);
    EXPECT_TRUE(
        mentions(unclearStore.problems(), QStringLiteral("Scripts.enabled must be true or false. It is off now")))
        << unclearStore.problems().join(QLatin1Char('\n')).toStdString();
    // Text that parses but holds no object keeps them off.
    write(QStringLiteral("config.json"), "[]");
    store.reload();
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_FALSE(store.settings().control.enabled);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("does not hold a JSON object")))
        << store.problems().join(QLatin1Char('\n')).toStdString();
    // An empty object ends the wait.
    write(QStringLiteral("config.json"), "{}");
    store.reload();
    EXPECT_TRUE(store.settings().scripts);
    EXPECT_TRUE(store.settings().control.enabled);
    // Repaired: the file's own values.
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 9}})");
    store.reload();
    EXPECT_TRUE(store.settings().scripts);
    EXPECT_TRUE(store.settings().control.enabled);
    EXPECT_EQ(store.settings().window.padding, 9);
    // Broken again later: the settings in use stay.
    write(QStringLiteral("config.json"), "{");
    store.reload();
    EXPECT_TRUE(store.settings().scripts);
    EXPECT_TRUE(store.settings().control.enabled);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Keeping the current settings")));
}

TEST_F(ConfigTest, PersistedReadsAValueAsReadDoes)
{
    const QString path = write(QStringLiteral("config.json"), R"({
        "Shaders": {"window": "bloom", "pane": [" crt ", 5, "bloom"]},
        "Window": {"padding": 6.7}
    })");
    SettingsStore store(path);
    // A string where a list belongs is the default for read(), and so here.
    EXPECT_TRUE(store.settings().shaders.window.isEmpty());
    const QVariant window = store.persisted(QStringLiteral("Shaders"), QStringLiteral("window"));
    EXPECT_EQ(window.typeId(), QMetaType::QVariantList);
    EXPECT_TRUE(window.toList().isEmpty());
    // An integer key drops the fraction, as read() does, and does not round.
    EXPECT_EQ(store.settings().window.padding, 6);
    EXPECT_EQ(store.persisted(QStringLiteral("Window"), QStringLiteral("padding")).toInt(), 6);
    // A list keeps what the file holds: the caller skips what read() skips.
    const QVariantList pane = store.persisted(QStringLiteral("Shaders"), QStringLiteral("pane")).toList();
    ASSERT_EQ(pane.size(), 3);
    EXPECT_NE(pane[1].typeId(), QMetaType::QString);
    EXPECT_EQ(store.settings().shaders.pane, (QStringList{QStringLiteral("crt"), QStringLiteral("bloom")}));
}

TEST_F(ConfigTest, ShaderParamsOfAReferenceMustBeAnObject)
{
    SettingsStore store(write(QStringLiteral("config.json"),
                              R"({"Shaders": {"params": {"bloom": {"strength": 0.5}, "crt": 3, "glow": [1]}}})"));
    const QVariantMap params = store.settings().shaderParams;
    EXPECT_TRUE(params.contains(QStringLiteral("bloom")));
    EXPECT_FALSE(params.contains(QStringLiteral("crt")));
    EXPECT_FALSE(params.contains(QStringLiteral("glow")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Shaders.params.crt must be an object")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Shaders.params.glow must be an object")));
}

TEST_F(ConfigTest, AFileTransferPasswordInAFileOthersCanReadIsReported)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Terminal": {"fileTransferPassword": "secret"}})");
    ASSERT_TRUE(QFile::setPermissions(
        path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther));
    SettingsStore store(path);
    EXPECT_EQ(store.settings().fileTransferPassword, QStringLiteral("secret"));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("other users can read it")));
    ASSERT_TRUE(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
    store.reload();
    EXPECT_FALSE(mentions(store.problems(), QStringLiteral("other users can read it")));
    // A password on the command line is not in the file.
    const QString open = write(QStringLiteral("open.json"), "{}");
    ASSERT_TRUE(QFile::setPermissions(open, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadOther));
    QJsonObject overrides;
    ASSERT_TRUE(SettingsStore::addOverride(overrides, QStringLiteral("Terminal.fileTransferPassword=secret")));
    EXPECT_FALSE(mentions(SettingsStore(open, overrides).problems(), QStringLiteral("other users can read it")));
}

TEST_F(ConfigTest, EnvironmentNamesThatSettingsOrAfterglowSetAreNotUsed)
{
    SettingsStore store(write(QStringLiteral("config.json"), R"({"Terminal": {"env": {
        "TERM": "dumb", "AFTERGLOW_SSH_TERMINFO": "fallback", "AFTERGLOW_SOCKET": "/tmp/x", "AFTERGLOW_OVERLAY": "1",
        "AFTERGLOW_SESSION": "work", "EDITOR": "nvim", "AFTERGLOW_MINE": "x", "AFTERGLOW_ORIGINAL_ENV_SET": "1",
        "AFTERGLOW_BASH_INJECT": "1", "AFTERGLOW_SHELL_INTEGRATION": "0"}}})"));
    using Environment = std::vector<std::pair<std::string, std::string>>;
    // AFTERGLOW_SHELL_INTEGRATION=0 turns shell integration off: the user's
    // own name of the prefix, as docs/INPUT.md says.
    EXPECT_EQ(store.settings().environment, (Environment{{"AFTERGLOW_SHELL_INTEGRATION", "0"}, {"EDITOR", "nvim"}}));
    // The other names of the prefix are Afterglow's, as for
    // Mux.updateEnvironment: shell integration and the daemon set, read and
    // remove them for each pane.
    for (const char* name : {"AFTERGLOW_MINE", "AFTERGLOW_ORIGINAL_ENV_SET", "AFTERGLOW_BASH_INJECT"}) {
        EXPECT_TRUE(mentions(store.problems(),
                             QStringLiteral("Terminal.env.%1 is not used. Afterglow keeps the names that start with "
                                            "AFTERGLOW_ for itself")
                                 .arg(QLatin1String(name))))
            << name;
    }
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.env.TERM is not used. Use Terminal.term")));
    EXPECT_TRUE(mentions(store.problems(),
                         QStringLiteral("Terminal.env.AFTERGLOW_SSH_TERMINFO is not used. Use Terminal.sshTerminfo")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Terminal.env.AFTERGLOW_SOCKET is not used")));
    // Afterglow sets AFTERGLOW_OVERLAY only for an overlay's program and
    // AFTERGLOW_SESSION only in a pane of a mux session, and removes them in
    // other panes: a value here would make a window pane claim an overlay
    // (afterglow ssh reads it) or a mux session.
    EXPECT_TRUE(mentions(store.problems(),
                         QStringLiteral("Terminal.env.AFTERGLOW_OVERLAY is not used. Afterglow sets it for the "
                                        "program of an overlay and removes it for other panes")));
    EXPECT_TRUE(mentions(store.problems(),
                         QStringLiteral("Terminal.env.AFTERGLOW_SESSION is not used. Afterglow sets it for each "
                                        "pane of a mux session")));
}

TEST_F(ConfigTest, TheDividerWithoutAThemeFollowsTheConfigColors)
{
    SettingsStore light(
        write(QStringLiteral("light.json"), R"({"Colors": {"background": "#ffffff", "foreground": "#000000"}})"));
    EXPECT_EQ(light.settings().window.dividerColor,
              AfterglowRender::packRgba(Themes::derivedDivider({0xff, 0xff, 0xff}, {0x00, 0x00, 0x00})));
    SettingsStore defaults(write(QStringLiteral("defaults.json"), "{}"));
    EXPECT_EQ(defaults.settings().window.dividerColor, WindowSettings{}.dividerColor);
    SettingsStore set(
        write(QStringLiteral("set.json"), R"({"Colors": {"divider": "#ff0000", "background": "#ffffff"}})"));
    EXPECT_EQ(set.settings().window.dividerColor, AfterglowRender::packRgba(0xff, 0x00, 0x00));
}

TEST_F(ConfigTest, AConfigLinkWhoseTargetIsGoneIsCreatedAtTheTarget)
{
    const auto app = watchApplication();
    const OpenUmask umask;
    const QString target = m_home.filePath(QStringLiteral("dotfiles/afterglow.json"));
    const QString link = m_home.filePath(QStringLiteral("linked/config.json"));
    ASSERT_TRUE(QDir().mkpath(QFileInfo(link).absolutePath()));
    ASSERT_TRUE(QFile::link(target, link));
    SettingsStore store(link);
    // PhosphorConfig cannot open the link, so it counts as a file that
    // cannot be read: the target may turn scripts and control off.
    EXPECT_FALSE(store.settings().scripts);
    EXPECT_FALSE(store.settings().control.enabled);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("cannot be read")));
    MistakeMessages messages(store);
    const QString told = messages.take();
    EXPECT_TRUE(told.startsWith(QStringLiteral("config.json: "))
                && told.endsWith(QStringLiteral("Using the defaults.")))
        << told.toStdString();
    ASSERT_TRUE(store.ensureFile());
    EXPECT_TRUE(QFileInfo(link).isSymLink());
    EXPECT_TRUE(QFile::exists(target));
    const auto others =
        QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther;
    EXPECT_EQ(QFile::permissions(target) & others, QFileDevice::Permissions{});
    ASSERT_TRUE(store.write(QStringLiteral("Window"), QStringLiteral("padding"), 11));
    // The save goes through the link: it stays a link.
    EXPECT_TRUE(QFileInfo(link).isSymLink());
    EXPECT_TRUE(store.settings().scripts);
    EXPECT_TRUE(store.problems().isEmpty()) << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_EQ(QJsonDocument::fromJson(read(target)).object().value(QStringLiteral("Window")).toObject(),
              (QJsonObject{{QStringLiteral("padding"), 11}}));
}

// The watch of a link went with its target to the link's directory: a
// target made again in its own directory was never seen.
TEST_F(ConfigTest, AConfigLinkWhoseTargetComesBackReloads)
{
    const auto app = watchApplication();
    ASSERT_TRUE(QDir().mkpath(m_home.filePath(QStringLiteral("dotfiles"))));
    const QString target = write(QStringLiteral("dotfiles/config.json"), R"({"Window": {"padding": 9}})");
    const QString link = m_home.filePath(QStringLiteral("linked/config.json"));
    ASSERT_TRUE(QDir().mkpath(QFileInfo(link).absolutePath()));
    ASSERT_TRUE(QFile::link(target, link));
    SettingsStore store(link);
    ASSERT_EQ(store.settings().window.padding, 9);
    MistakeMessages messages(store);
    // A link without a target cannot be read (PhosphorConfig opens it), so
    // the settings stay until the target comes back.
    ASSERT_TRUE(QFile::remove(target));
    EXPECT_TRUE(waitUntil([&] {
        return mentions(store.problems(), QStringLiteral("cannot be read"));
    }));
    EXPECT_EQ(store.settings().window.padding, 9);
    EXPECT_TRUE(messages.take().endsWith(QStringLiteral("Keeping the current settings.")));
    write(QStringLiteral("dotfiles/config.json"), R"({"Window": {"padding": 12}})");
    EXPECT_TRUE(waitUntil([&] {
        return store.settings().window.padding == 12;
    }));
}

// Dotfile managers (Home Manager, stow, chezmoi) switch the link, or a
// linked directory above the file, to a new target.
TEST_F(ConfigTest, AConfigLinkOrALinkedDirectoryThatIsRetargetedReloads)
{
    const auto app = watchApplication();
    for (const char* dir : {"one", "two", "three"})
        ASSERT_TRUE(QDir().mkpath(m_home.filePath(QString::fromLatin1(dir))));
    write(QStringLiteral("one/config.json"), R"({"Window": {"padding": 9}})");
    write(QStringLiteral("two/config.json"), R"({"Window": {"padding": 12}})");
    write(QStringLiteral("three/config.json"), R"({"Window": {"padding": 15}})");
    // linked -> one, and config.json -> linked/config.json.
    const QString linked = m_home.filePath(QStringLiteral("linked"));
    const QString link = m_home.filePath(QStringLiteral("config.json"));
    ASSERT_TRUE(QFile::link(m_home.filePath(QStringLiteral("one")), linked));
    ASSERT_TRUE(QFile::link(linked + QStringLiteral("/config.json"), link));
    SettingsStore store(link);
    ASSERT_EQ(store.settings().window.padding, 9);
    // As the tools switch a link: a new one renamed over the old.
    const auto retarget = [&](const QString& path, const QString& target) {
        const QString next = path + QStringLiteral(".next");
        ASSERT_TRUE(QFile::link(target, next));
        ASSERT_EQ(::rename(QFile::encodeName(next).constData(), QFile::encodeName(path).constData()), 0);
    };
    // A failed ASSERT in the lambda returns from the lambda only.
    ASSERT_NO_FATAL_FAILURE(retarget(linked, m_home.filePath(QStringLiteral("two"))));
    EXPECT_TRUE(waitUntil([&] {
        return store.settings().window.padding == 12;
    }));
    ASSERT_NO_FATAL_FAILURE(retarget(link, m_home.filePath(QStringLiteral("three/config.json"))));
    EXPECT_TRUE(waitUntil([&] {
        return store.settings().window.padding == 15;
    }));
    // The new target is watched: an edit of it reloads.
    write(QStringLiteral("three/config.json"), R"({"Window": {"padding": 18}})");
    EXPECT_TRUE(waitUntil([&] {
        return store.settings().window.padding == 18;
    }));
}

// afterglow --config DIR/config.json takes DIR/themes, as it takes DIR/scripts.
TEST_F(ConfigTest, ThemesComeFromBesideTheConfigFile)
{
    ASSERT_TRUE(QDir().mkpath(m_home.filePath(QStringLiteral("elsewhere/themes"))));
    ASSERT_TRUE(QDir().mkpath(m_home.filePath(QStringLiteral("phosphor-works/afterglow/themes"))));
    write(QStringLiteral("elsewhere/themes/mine.json"), R"({"foreground": "#102030"})");
    write(QStringLiteral("phosphor-works/afterglow/themes/mine.json"), R"({"foreground": "#405060"})");
    SettingsStore elsewhere(write(QStringLiteral("elsewhere/config.json"), R"({"Colors": {"theme": "mine"}})"));
    EXPECT_TRUE(same(elsewhere.settings().terminal.defaultForeground, {0x10, 0x20, 0x30}));
    const QStringList dirs = Themes::searchDirs(m_home.filePath(QStringLiteral("elsewhere")));
    EXPECT_EQ(dirs.first(), m_home.filePath(QStringLiteral("elsewhere/themes")));
    EXPECT_FALSE(dirs.contains(m_home.filePath(QStringLiteral("phosphor-works/afterglow/themes"))));
    // The default config file has the user's own directory.
    SettingsStore usual(
        write(QStringLiteral("phosphor-works/afterglow/config.json"), R"({"Colors": {"theme": "mine"}})"));
    EXPECT_TRUE(same(usual.settings().terminal.defaultForeground, {0x40, 0x50, 0x60}));
}

TEST_F(ConfigTest, ARelativeWorkingDirectoryIsReported)
{
    SettingsStore relative(write(QStringLiteral("relative.json"), R"({"Window": {"workingDirectory": "projects"}})"));
    EXPECT_EQ(relative.settings().window.workingDirectory, QStringLiteral("inherit"));
    EXPECT_TRUE(mentions(relative.problems(), QStringLiteral("must be an absolute path, ~, or start with ~/")));
    for (const char* value : {"~/projects", "/srv/projects", "home", "~"}) {
        SettingsStore store(
            write(QStringLiteral("dir.json"), QByteArray(R"({"Window": {"workingDirectory": ")") + value + "\"}}"));
        EXPECT_EQ(store.settings().window.workingDirectory, QString::fromLatin1(value));
        EXPECT_TRUE(store.problems().isEmpty()) << value;
    }
}

TEST_F(ConfigTest, ScriptCpuBudgetRemoteReadTextAndAgentSessionsHaveDefaultsOverridesAndRanges)
{
    const auto path = write(QStringLiteral("cpu.json"), "{}");
    const Settings defaults = SettingsStore(path).settings();
    EXPECT_EQ(defaults.scriptCpuBudget, ScriptHost::DefaultCpuBudgetMs);
    EXPECT_FALSE(defaults.control.allowRemoteReadText);
    EXPECT_EQ(ScriptHost::CommandLimits{}.remoteReadText, defaults.control.allowRemoteReadText);
    // An agent session gives its clients the text of its panes: off unless asked for.
    EXPECT_FALSE(defaults.scriptsAllowAgentSessions);
    // The official package index by default. An entry that breaks a rule is
    // left out, and the others stay.
    ASSERT_EQ(defaults.scriptPackageIndexes.size(), 1);
    EXPECT_EQ(defaults.scriptPackageIndexes[0].name, QStringLiteral("official"));
    EXPECT_EQ(defaults.scriptPackageIndexes[0].url, Settings::OfficialPackageIndexUrl);
    {
        SettingsStore store(
            path,
            QJsonObject{
                {QStringLiteral("Scripts"),
                 QJsonObject{
                     {QStringLiteral("packageIndexes"),
                      QJsonArray{
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("mine")},
                                      {QStringLiteral("url"), QStringLiteral("https://example.org/index.json")}},
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("Bad")},
                                      {QStringLiteral("url"), QStringLiteral("https://example.org/x.json")}},
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("mine")},
                                      {QStringLiteral("url"), QStringLiteral("https://example.org/y.json")}},
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("plain")},
                                      {QStringLiteral("url"), QStringLiteral("http://example.org/z.json")}},
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("again")},
                                      {QStringLiteral("url"), QStringLiteral("https://example.org/index.json")}},
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("-x")},
                                      {QStringLiteral("url"), QStringLiteral("https://example.org/w.json")}}}}}}});
        ASSERT_EQ(store.settings().scriptPackageIndexes.size(), 1);
        EXPECT_EQ(store.settings().scriptPackageIndexes[0].name, QStringLiteral("mine"));
        ASSERT_EQ(store.problems().size(), 5) << store.problems().join(QLatin1Char('\n')).toStdString();
        // Each problem names the setting and its entry.
        for (const QString& name : {QStringLiteral("Bad"), QStringLiteral("mine"), QStringLiteral("plain"),
                                    QStringLiteral("again"), QStringLiteral("-x")})
            EXPECT_EQ(store.problems().filter(name).size() >= 1, true) << name.toStdString();
        for (const QString& problem : store.problems())
            EXPECT_TRUE(problem.contains(QLatin1String("Scripts.packageIndexes"))) << problem.toStdString();
    }
    const Settings set =
        SettingsStore(
            path,
            QJsonObject{{QStringLiteral("Scripts"),
                         QJsonObject{{QStringLiteral("cpuBudget"), 100}, {QStringLiteral("allowAgentSessions"), true}}},
                        {QStringLiteral("Control"), QJsonObject{{QStringLiteral("allowRemoteReadText"), true}}}})
            .settings();
    EXPECT_EQ(set.scriptCpuBudget, 100);
    EXPECT_TRUE(set.control.allowRemoteReadText);
    EXPECT_TRUE(set.scriptsAllowAgentSessions);
    EXPECT_EQ(
        SettingsStore(path, QJsonObject{{QStringLiteral("Scripts"), QJsonObject{{QStringLiteral("cpuBudget"), 10}}}})
            .settings()
            .scriptCpuBudget,
        10);
    EXPECT_EQ(
        SettingsStore(path, QJsonObject{{QStringLiteral("Scripts"), QJsonObject{{QStringLiteral("cpuBudget"), 1000}}}})
            .settings()
            .scriptCpuBudget,
        1000);
}

// Scripts.packages: an entry is an object with enabled true or false. The
// others are problems, and name nothing.
TEST_F(ConfigTest, ScriptsPackagesTurnPackagesOnAndOff)
{
    SettingsStore none(write(QStringLiteral("none.json"), "{}"));
    EXPECT_TRUE(none.settings().scriptPackages.isEmpty());
    SettingsStore store(write(QStringLiteral("packages.json"), R"({"Scripts": {"packages": {
        "agent-fleet": {"enabled": true}, "tab-line": {"enabled": false},
        "yes": {"enabled": "yes"}, "bare": true}}})"));
    const QHash<QString, bool> expected{{QStringLiteral("agent-fleet"), true}, {QStringLiteral("tab-line"), false}};
    EXPECT_EQ(store.settings().scriptPackages, expected);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Scripts.packages.yes.enabled must be true or false")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Scripts.packages.bare must be an object")));
}

// Scripts.packages.<id>.permissions: the approved permissions, a list of
// names. Another value approves nothing, with a problem.
TEST_F(ConfigTest, ScriptsPackagesKeepTheApprovedPermissions)
{
    SettingsStore store(write(QStringLiteral("approved.json"), R"({"Scripts": {"packages": {
        "agent-fleet": {"enabled": true, "permissions": ["terminal.read", "mux"]},
        "text": {"enabled": true, "permissions": "process"},
        "mixed": {"enabled": true, "permissions": ["mux", 1]}}}})"));
    const QHash<QString, QStringList> expected{
        {QStringLiteral("agent-fleet"), {QStringLiteral("terminal.read"), QStringLiteral("mux")}}};
    EXPECT_EQ(store.settings().scriptPackagePermissions, expected);
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Scripts.packages.text.permissions must be a list")));
    EXPECT_TRUE(mentions(store.problems(), QStringLiteral("Scripts.packages.mixed.permissions must be a list")));

    // A Turn On writes them beside enabled, and keeps the other fields.
    ASSERT_TRUE(store.setPackageEnabled(QStringLiteral("mixed"), false));
    ASSERT_TRUE(store.setPackageEnabled(QStringLiteral("new"), true, QStringList{QStringLiteral("process")}));
    EXPECT_FALSE(store.settings().scriptPackages.value(QStringLiteral("mixed"), true));
    EXPECT_EQ(store.settings().scriptPackagePermissions.value(QStringLiteral("new")),
              QStringList{QStringLiteral("process")});
    EXPECT_EQ(store.settings().scriptPackagePermissions.value(QStringLiteral("agent-fleet")),
              (QStringList{QStringLiteral("terminal.read"), QStringLiteral("mux")}));
}

TEST_F(ConfigTest, ScriptsConfigKeepsObjectEntriesAndIgnoresTheRestWithAProblem)
{
    const QString big = QString(int(Settings::MaxScriptConfigBytes), QLatin1Char('x'));
    const QJsonObject config{
        {QStringLiteral("agent-fleet"),
         QJsonObject{{QStringLiteral("sidebar_width"), 36},
                     {QStringLiteral("leader_label"), QStringLiteral("SPC")},
                     {QStringLiteral("pulses"), QJsonValue::Null},
                     {QStringLiteral("hidden"), QJsonArray{QStringLiteral("a"), QStringLiteral("b")}}}},
        {QStringLiteral("number"), 123},
        {QStringLiteral("list"), QJsonArray{1, 2}},
        {QStringLiteral("large"), QJsonObject{{QStringLiteral("text"), big}}}};
    SettingsStore store(
        write(QStringLiteral("scripts_config.json"),
              QJsonDocument(QJsonObject{{QStringLiteral("Scripts"), QJsonObject{{QStringLiteral("config"), config}}}})
                  .toJson()));
    const QVariantMap configs = store.settings().scriptConfigs;
    EXPECT_EQ(configs.keys(), QStringList{QStringLiteral("agent-fleet")});
    const QVariantMap fleet = configs.value(QStringLiteral("agent-fleet")).toMap();
    EXPECT_EQ(fleet.value(QStringLiteral("sidebar_width")).toInt(), 36);
    EXPECT_EQ(fleet.value(QStringLiteral("leader_label")).toString(), QStringLiteral("SPC"));
    // An option can be a list: only an entry must be an object.
    EXPECT_EQ(fleet.value(QStringLiteral("hidden")).toStringList(),
              (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    // A null option would hide the package's own value: it goes.
    EXPECT_FALSE(fleet.contains(QStringLiteral("pulses")));
    for (const char* problem : {"Scripts.config.number must be an object of option values. Ignoring it",
                                "Scripts.config.list must be an object of option values. Ignoring it",
                                "Scripts.config.agent-fleet.pulses is null. Ignoring it",
                                "Scripts.config.large has more than 64 KiB of JSON. Ignoring it"})
        EXPECT_TRUE(mentions(store.problems(), QString::fromLatin1(problem)))
            << problem << "\n"
            << store.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_EQ(store.problems().size(), 4) << store.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, ScriptsConfigFollowsTheFileAndAnOverrideReplacesIt)
{
    const auto app = watchApplication();
    const auto entry = [](const char* id, int width) {
        return QJsonDocument(QJsonObject{{QStringLiteral("Scripts"),
                                          QJsonObject{{QStringLiteral("config"),
                                                       QJsonObject{{QString::fromLatin1(id),
                                                                    QJsonObject{{QStringLiteral("width"), width}}}}}}}})
            .toJson();
    };
    const QString path = write(QStringLiteral("config.json"), entry("one", 1));
    SettingsStore store(path);
    EXPECT_EQ(store.settings().scriptConfigs.value(QStringLiteral("one")).toMap().value(QStringLiteral("width")), 1);
    write(QStringLiteral("config.json"), entry("two", 2));
    EXPECT_TRUE(waitUntil([&] {
        return store.settings().scriptConfigs.keys() == QStringList{QStringLiteral("two")};
    }));
    // -o Scripts.config={...} replaces the file's entries, as for any object setting.
    QJsonObject o;
    ASSERT_TRUE(SettingsStore::addOverride(o, QStringLiteral("Scripts.config={\"three\":{\"width\":3}}")));
    SettingsStore overridden(path, o);
    EXPECT_EQ(overridden.settings().scriptConfigs.keys(), QStringList{QStringLiteral("three")});
    EXPECT_TRUE(overridden.problems().isEmpty()) << overridden.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, TheKeybindSnapshotHasEachChordOfAScriptCommandOnceInPortableText)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Keybinds": {
        "leader": "ctrl+space",
        "bindings": {"script:a.go": ["Ctrl+Alt+G", "Leader, G", "Ctrl+Alt+H"], "table:t": "Leader, T",
                     "script:b.other": "Ctrl+Alt+O"},
        "tables": {"t": {"script:a.go": "G"}}}})");
    const Settings settings = SettingsStore(path).settings();
    const ScriptHost::KeybindSnapshot snapshot = keybindSnapshot(settings);
    auto portable = [](const char* keys) {
        return QKeySequence(QString::fromLatin1(keys)).toString(QKeySequence::PortableText);
    };
    EXPECT_EQ(snapshot.leader, portable("Ctrl+Space"));
    // The single keys first, then the sequences and the chords of the tables.
    EXPECT_EQ(snapshot.scripts.value(QStringLiteral("a.go")),
              (QStringList{portable("Ctrl+Alt+G"), portable("Ctrl+Alt+H"), portable("Ctrl+Space, G"),
                           portable("Ctrl+Space, T, G")}));
    EXPECT_EQ(snapshot.scripts.value(QStringLiteral("b.other")), QStringList{portable("Ctrl+Alt+O")});
}

// Profiles (profiles/NAME.json beside the config file).

namespace {

/// Whether @p list names @p group.@p key, or the whole group.
bool names(const QStringList& list, const QString& group, const QString& key)
{
    return list.contains(group + QLatin1Char('.') + key) || list.contains(group + QStringLiteral(".*"));
}

} // namespace

// Each key of the schema is in exactly one of the two classes, and each entry
// of the lists names a key or a group of the schema. A new key without a
// class fails here.
TEST(Profiles, EachKeyIsInExactlyOneScope)
{
    const PhosphorConfig::Schema schema = SettingsStore::schema();
    const QJsonObject groups = SettingsStore::reference().value(QStringLiteral("groups")).toObject();
    for (auto group = schema.groups.cbegin(); group != schema.groups.cend(); ++group) {
        for (const PhosphorConfig::KeyDef& key : group.value()) {
            const bool window = names(SettingsStore::windowScopeKeys(), group.key(), key.key);
            const bool app = names(SettingsStore::appScopeKeys(), group.key(), key.key);
            EXPECT_NE(window, app) << (group.key() + QLatin1Char('.') + key.key).toStdString();
            const QString scope = groups.value(group.key())
                                      .toObject()
                                      .value(key.key)
                                      .toObject()
                                      .value(QStringLiteral("scope"))
                                      .toString();
            EXPECT_EQ(scope, app ? QStringLiteral("app") : QStringLiteral("window"))
                << (group.key() + QLatin1Char('.') + key.key).toStdString();
            EXPECT_EQ(SettingsStore::scopeOf(group.key(), key.key) == SettingsStore::Scope::App, app);
        }
    }
    QStringList entries = SettingsStore::windowScopeKeys() + SettingsStore::appScopeKeys();
    for (const QString& entry : entries) {
        const qsizetype dot = entry.indexOf(QLatin1Char('.'));
        ASSERT_GT(dot, 0) << entry.toStdString();
        const QString group = entry.left(dot), key = entry.mid(dot + 1);
        EXPECT_TRUE(schema.groups.contains(group)) << entry.toStdString();
        if (key != QLatin1String("*")) {
            EXPECT_NE(schema.findKey(group, key), nullptr) << entry.toStdString();
        }
    }
    EXPECT_TRUE(SettingsStore::profileCanSet(QStringLiteral("Scripts"), QStringLiteral("packages")));
    EXPECT_TRUE(SettingsStore::profileCanSet(QStringLiteral("Scripts"), QStringLiteral("config")));
    EXPECT_FALSE(SettingsStore::profileCanSet(QStringLiteral("Scripts"), QStringLiteral("enabled")));
    EXPECT_TRUE(SettingsStore::profileCanSet(QStringLiteral("Font"), QStringLiteral("size")));
    EXPECT_TRUE(SettingsStore::profileCanSet(QStringLiteral("Font"), QStringLiteral("family")));
    EXPECT_TRUE(SettingsStore::profileCanSet(QStringLiteral("Font"), QStringLiteral("symbolMap")));
    EXPECT_FALSE(SettingsStore::profileCanSet(QStringLiteral("Window"), QStringLiteral("profile")));
    EXPECT_TRUE(SettingsStore::profileCanSet(QStringLiteral("Window"), QStringLiteral("padding")));
}

TEST(Profiles, NamesAreThoseOfProjects)
{
    for (const char* good : {"work", "a", "Dark_2", "x-y"})
        EXPECT_TRUE(SettingsStore::validProfileName(QLatin1String(good))) << good;
    for (const char* bad : {"", "a b", "../x", "a.json", "a/b", "ä"})
        EXPECT_FALSE(SettingsStore::validProfileName(QString::fromUtf8(bad))) << bad;
    EXPECT_TRUE(SettingsStore::validProfileName(QString(SettingsStore::MaxProfileName, QLatin1Char('a'))));
    EXPECT_FALSE(SettingsStore::validProfileName(QString(SettingsStore::MaxProfileName + 1, QLatin1Char('a'))));
}

// Base, then profile, then -o: a profile overlays the base as -o does, and -o
// wins over both. A map in the profile replaces the base map whole.
TEST_F(ConfigTest, AProfileOverlaysTheBaseAndOverridesWin)
{
    const QString path = write(QStringLiteral("config.json"),
                               R"({"Window": {"padding": 4, "blur": true}, "Colors": {"foreground": "#111111"},
                                   "Terminal": {"env": {"A": "1", "B": "2"}}, "Font": {"size": 12}})");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/work.json"),
          R"({"Window": {"padding": 20, "blur": false}, "Colors": {"foreground": "#222222"},
              "Terminal": {"env": {"C": "3"}}, "Font": {"size": 15}})");
    SettingsStore base(path, QJsonObject{{QStringLiteral("Window"), QJsonObject{{QStringLiteral("padding"), 30}}}});
    const std::shared_ptr<SettingsStore> work = base.profileStore(QStringLiteral("work"));
    ASSERT_TRUE(work);
    EXPECT_EQ(work->profile(), QStringLiteral("work"));
    EXPECT_EQ(&work->base(), &base);
    EXPECT_TRUE(work->problems().isEmpty()) << work->problems().join(QLatin1Char('\n')).toStdString();
    const Settings& s = work->settings();
    EXPECT_EQ(s.window.padding, 30);
    EXPECT_FALSE(s.window.blur);
    EXPECT_TRUE(same(s.terminal.defaultForeground, {0x22, 0x22, 0x22}));
    EXPECT_EQ(s.font.sizePoints, 15.0F);
    ASSERT_EQ(s.environment.size(), 1u);
    EXPECT_EQ(s.environment[0].first, "C");
    // The base keeps its own values, with -o.
    EXPECT_EQ(base.settings().window.padding, 30);
    EXPECT_TRUE(base.settings().window.blur);
    EXPECT_TRUE(same(base.settings().terminal.defaultForeground, {0x11, 0x11, 0x11}));
    EXPECT_EQ(base.settings().environment.size(), 2u);
    // Windows with the same profile share one store, and the base has no
    // store for no profile.
    EXPECT_EQ(base.profileStore(QStringLiteral("work")), work);
    EXPECT_FALSE(base.profileStore(QString()));
    EXPECT_FALSE(work->profileStore(QStringLiteral("work")));
}

// An app-wide key and the permissions of a package are ignored, and the
// problem list names each one.
TEST_F(ConfigTest, AProfileIgnoresAppWideKeysAndPermissions)
{
    const QString path = write(
        QStringLiteral("config.json"),
        R"({"Font": {"family": "Base Mono"}, "Scripts": {"packages": {"a": {"enabled": true, "permissions": ["ui"]}}}})");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/p.json"),
          R"({"Control": {"enabled": false}, "Font": {"family": "Other Mono", "size": 14},
              "Scripts": {"config": {"x": {"n": 2}}, "cpuBudget": 10,
                          "packages": {"a": {"enabled": false}, "b": {"enabled": true, "permissions": ["exec"]}}},
              "Window": {"profile": "q", "nosuch": 1}, "Nosuch": {}})");
    SettingsStore base(path);
    const auto p = base.profileStore(QStringLiteral("p"));
    ASSERT_TRUE(p);
    const QStringList problems = p->problems();
    for (const char* text : {"Profile p sets Control.enabled, which has one value for all windows",
                             "Profile p sets Scripts.cpuBudget, which has one value for all windows",
                             "Profile p sets Window.profile, which has one value for all windows",
                             "Profile p sets Scripts.packages.b.permissions. Only the config file approves permissions",
                             "Profile p: unknown setting Window.nosuch", "Profile p: unknown setting group Nosuch"})
        EXPECT_TRUE(mentions(problems, QLatin1String(text))) << text << '\n'
                                                             << problems.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(p->settings().control.enabled);
    // The Font keys are the window's.
    EXPECT_FALSE(mentions(problems, QStringLiteral("Font.")));
    EXPECT_EQ(p->settings().font.regular.family, std::string("Other Mono"));
    EXPECT_EQ(p->settings().font.bold.family, std::string("Other Mono"));
    EXPECT_EQ(p->settings().font.sizePoints, 14.0F);
    EXPECT_EQ(base.settings().font.regular.family, std::string("Base Mono"));
    EXPECT_EQ(p->settings().scriptCpuBudget, base.settings().scriptCpuBudget);
    // The packages and their config are the window's. The permissions are
    // those of the config file alone.
    EXPECT_FALSE(mentions(problems, QStringLiteral("Scripts.config")));
    EXPECT_EQ(p->settings().scriptConfigs, (QVariantMap{{QStringLiteral("x"), QVariantMap{{QStringLiteral("n"), 2}}}}));
    EXPECT_EQ(p->settings().scriptPackages,
              (QHash<QString, bool>{{QStringLiteral("a"), false}, {QStringLiteral("b"), true}}));
    EXPECT_EQ(p->settings().scriptPackagePermissions,
              (QHash<QString, QStringList>{{QStringLiteral("a"), {QStringLiteral("ui")}}}));
    // The base reports none of them.
    EXPECT_FALSE(mentions(base.problems(), QStringLiteral("Profile")));
}

// A value that the profile brings and that is not valid names the profile.
TEST_F(ConfigTest, AProfilesBadValueNamesTheProfile)
{
    const QString path = write(QStringLiteral("config.json"), "{}");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/p.json"), R"({"Window": {"padding": "wide"}})");
    SettingsStore base(path);
    const auto p = base.profileStore(QStringLiteral("p"));
    ASSERT_TRUE(p);
    EXPECT_TRUE(mentions(p->problems(), QStringLiteral("Profile p: ")))
        << p->problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_EQ(p->settings().window.padding, WindowSettings{}.padding);
}

// A package turned on for a profile: enabled goes to the profile file, which
// starts from the states of the config file, and the permissions go to the
// config file. Without inProfile, a profile that does not set
// Scripts.packages writes the config file.
TEST_F(ConfigTest, APackageOfAProfileIsOnInTheProfileAndApprovedInTheConfigFile)
{
    const QString path =
        write(QStringLiteral("config.json"),
              R"({"Scripts": {"packages": {"a": {"enabled": true, "permissions": ["ui"]}, "c": {"enabled": false}}}})");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/p.json"), "{}");
    write(QStringLiteral("profiles/q.json"), "{}");
    SettingsStore base(path);
    const auto p = base.profileStore(QStringLiteral("p"));
    const auto q = base.profileStore(QStringLiteral("q"));
    ASSERT_TRUE(p && q);
    ASSERT_TRUE(p->setPackageEnabled(QStringLiteral("b"), true, QStringList{QStringLiteral("exec")}, true));
    const QJsonObject profile =
        QJsonDocument::fromJson(read(m_home.filePath(QStringLiteral("profiles/p.json")))).object();
    EXPECT_EQ(profile.value(QStringLiteral("Scripts")).toObject().value(QStringLiteral("packages")).toObject(),
              QJsonObject({{QStringLiteral("a"), QJsonObject{{QStringLiteral("enabled"), true}}},
                           {QStringLiteral("b"), QJsonObject{{QStringLiteral("enabled"), true}}},
                           {QStringLiteral("c"), QJsonObject{{QStringLiteral("enabled"), false}}}}));
    // The config file approves b, and does not turn it on.
    const QJsonObject packages = QJsonDocument::fromJson(read(path))
                                     .object()
                                     .value(QStringLiteral("Scripts"))
                                     .toObject()
                                     .value(QStringLiteral("packages"))
                                     .toObject();
    EXPECT_EQ(packages.value(QStringLiteral("b")).toObject(),
              QJsonObject({{QStringLiteral("permissions"), QJsonArray{QStringLiteral("exec")}}}));
    EXPECT_FALSE(base.settings().scriptPackages.contains(QStringLiteral("b")));
    EXPECT_FALSE(mentions(base.problems(), QStringLiteral("Scripts.packages")));
    EXPECT_TRUE(p->settings().scriptPackages.value(QStringLiteral("b")));
    EXPECT_EQ(p->settings().scriptPackagePermissions.value(QStringLiteral("b")), QStringList{QStringLiteral("exec")});
    // Now the profile sets the key: a change of p goes to its file.
    ASSERT_TRUE(p->setPackageEnabled(QStringLiteral("a"), false));
    EXPECT_FALSE(p->settings().scriptPackages.value(QStringLiteral("a")));
    EXPECT_TRUE(base.settings().scriptPackages.value(QStringLiteral("a")));
    // q does not set it: Packages… in a window of q writes the config file.
    ASSERT_TRUE(q->setPackageEnabled(QStringLiteral("c"), true));
    EXPECT_TRUE(base.settings().scriptPackages.value(QStringLiteral("c")));
    EXPECT_TRUE(q->settings().scriptPackages.value(QStringLiteral("c")));
    EXPECT_FALSE(p->settings().scriptPackages.value(QStringLiteral("c")));
    EXPECT_FALSE(QJsonDocument::fromJson(read(m_home.filePath(QStringLiteral("profiles/q.json"))))
                     .object()
                     .contains(QStringLiteral("Scripts")));
}

// setPackageEnabled reads the profile file as it is now: an edit that no
// reload has read yet stays, and decides where enabled goes. A profile file
// that does not parse refuses before the config file takes the approval.
TEST_F(ConfigTest, APackageWriteOfAProfileKeepsEditsAndRefusesABrokenFile)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Scripts": {"packages": {"a": {"enabled": true}}}})");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/p.json"), "{}");
    SettingsStore base(path);
    const auto p = base.profileStore(QStringLiteral("p"));
    ASSERT_TRUE(p);
    // No reload reads this edit before the write.
    write(QStringLiteral("profiles/p.json"),
          R"({"Window": {"padding": 9}, "Scripts": {"packages": {"x": {"enabled": "yes", "note": 1}}}})");
    ASSERT_TRUE(p->setPackageEnabled(QStringLiteral("b"), true));
    const QJsonObject profile =
        QJsonDocument::fromJson(read(m_home.filePath(QStringLiteral("profiles/p.json")))).object();
    EXPECT_EQ(profile.value(QStringLiteral("Window")).toObject().value(QStringLiteral("padding")).toInt(), 9);
    EXPECT_EQ(
        profile.value(QStringLiteral("Scripts")).toObject().value(QStringLiteral("packages")).toObject(),
        QJsonObject({{QStringLiteral("x"),
                      QJsonObject{{QStringLiteral("enabled"), QStringLiteral("yes")}, {QStringLiteral("note"), 1}}},
                     {QStringLiteral("b"), QJsonObject{{QStringLiteral("enabled"), true}}}}));
    EXPECT_FALSE(base.settings().scriptPackages.contains(QStringLiteral("b")));

    // An entry that held only permissions goes with the next write.
    write(QStringLiteral("profiles/p.json"), R"({"Scripts": {"packages": {"x": {"permissions": ["exec"]}}}})");
    ASSERT_TRUE(p->setPackageEnabled(QStringLiteral("b"), false));
    EXPECT_EQ(QJsonDocument::fromJson(read(m_home.filePath(QStringLiteral("profiles/p.json"))))
                  .object()
                  .value(QStringLiteral("Scripts"))
                  .toObject()
                  .value(QStringLiteral("packages"))
                  .toObject(),
              QJsonObject({{QStringLiteral("b"), QJsonObject{{QStringLiteral("enabled"), false}}}}));
    // An empty file takes no write, also when it never held settings.
    write(QStringLiteral("profiles/t.json"), "");
    const auto t = base.profileStore(QStringLiteral("t"));
    ASSERT_TRUE(t);
    EXPECT_TRUE(mentions(t->problems(), QStringLiteral("is empty")));
    EXPECT_FALSE(t->setPackageEnabled(QStringLiteral("b"), true, {}, true));
    EXPECT_FALSE(t->settings().scriptPackages.contains(QStringLiteral("b")));
    EXPECT_TRUE(read(m_home.filePath(QStringLiteral("profiles/t.json"))).isEmpty());

    // An empty file after one that does not parse takes none, and says why.
    write(QStringLiteral("profiles/u.json"), "{}");
    const auto u = base.profileStore(QStringLiteral("u"));
    ASSERT_TRUE(u);
    write(QStringLiteral("profiles/u.json"), "{not json");
    u->reload();
    EXPECT_TRUE(mentions(u->problems(), QStringLiteral("does not parse")));
    write(QStringLiteral("profiles/u.json"), "");
    u->reload();
    EXPECT_TRUE(mentions(u->problems(), QStringLiteral("is empty")));
    EXPECT_FALSE(u->setPackageEnabled(QStringLiteral("b"), true, {}, true));

    write(QStringLiteral("profiles/p.json"), "{not json");
    const QByteArray before = read(path);
    EXPECT_FALSE(p->setPackageEnabled(QStringLiteral("c"), true, QStringList{QStringLiteral("exec")}, true));
    EXPECT_EQ(read(path), before);
}

// An entry that sets neither enabled nor permissions is a problem. In a
// profile, an entry that held only permissions has the one problem of its
// permissions.
TEST_F(ConfigTest, AnEntryOfScriptsPackagesWithNoFieldIsAProblem)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Scripts": {"packages": {"a": {"enable": true}}}})");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/p.json"), R"({"Scripts": {"packages": {"b": {"permissions": ["exec"]}}}})");
    SettingsStore base(path);
    EXPECT_TRUE(mentions(base.problems(), QStringLiteral("Scripts.packages.a sets neither enabled nor permissions")));
    const auto p = base.profileStore(QStringLiteral("p"));
    ASSERT_TRUE(p);
    EXPECT_TRUE(mentions(p->problems(), QStringLiteral("Profile p sets Scripts.packages.b.permissions")));
    EXPECT_FALSE(mentions(p->problems(), QStringLiteral("Scripts.packages.b sets neither")));
    // A profile that does not set the key: the problem is the config
    // file's, which reports it once, not as one of the profile.
    write(QStringLiteral("profiles/q.json"), "{}");
    const auto q = base.profileStore(QStringLiteral("q"));
    ASSERT_TRUE(q);
    EXPECT_FALSE(mentions(q->problems(), QStringLiteral("Scripts.packages.a sets no enabled")));
}

// ctl scripts lists the packages that a profile with no open window turns
// on, unless an instance still serves the profile in its unload delay.
TEST_F(ConfigTest, APackageOfAProfileWithNoWindowHasANoWindowRow)
{
    const QString path = write(QStringLiteral("config.json"), "{}");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/p.json"),
          R"({"Scripts": {"packages": {"on": {"enabled": true}, "off": {"enabled": false}, "left": {"enabled": true},
            "typo": {"enabled": true}, "loose": {"enabled": true}}}})");
    write(QStringLiteral("profiles/q.json"), R"({"Scripts": {"packages": {"on": {"enabled": true}}}})");
    SettingsStore base(path);
    // left still runs for p in its unload delay, and the config file's
    // instance of base runs.
    write(QStringLiteral("profiles/r.json"), R"({"Scripts": {"packages": {"base": {"enabled": true}}}})");
    // on is a package that is off in the config file. No script has typo.
    // loose is a single-file script, which a profile does not turn on.
    const QVariantList hostRows{QVariantMap{{QStringLiteral("id"), QStringLiteral("on")},
                                            {QStringLiteral("status"), QStringLiteral("available")}},
                                QVariantMap{{QStringLiteral("id"), QStringLiteral("loose")},
                                            {QStringLiteral("path"), QStringLiteral("/s/loose.luau")},
                                            {QStringLiteral("status"), QStringLiteral("off")}},
                                QVariantMap{{QStringLiteral("id"), QStringLiteral("left")},
                                            {QStringLiteral("scope"), QStringLiteral("ab")},
                                            {QStringLiteral("profiles"), QStringList{QStringLiteral("p")}}},
                                QVariantMap{{QStringLiteral("id"), QStringLiteral("base")},
                                            {QStringLiteral("scope"), QString()},
                                            {QStringLiteral("profiles"), QStringList{QString()}}}};
    const QVariantList rows = noWindowRows(hostRows, {QStringLiteral("q")}, base);
    ASSERT_EQ(rows.size(), 2);
    const QVariantMap row = rows[0].toMap();
    EXPECT_EQ(row.value(QStringLiteral("id")).toString(), QStringLiteral("on"));
    EXPECT_EQ(row.value(QStringLiteral("status")).toString(), QStringLiteral("no-window"));
    EXPECT_EQ(row.value(QStringLiteral("profiles")).toStringList(), QStringList{QStringLiteral("p")});
    EXPECT_EQ(rows[1].toMap().value(QStringLiteral("id")).toString(), QStringLiteral("typo"));
    EXPECT_EQ(rows[1].toMap().value(QStringLiteral("status")).toString(), QStringLiteral("unused-package"));
}

// A profile without a file gives the base config and a problem entry, and the
// windows take the profile when its file appears. A file that does not parse
// keeps the last good values. A change of the base reaches the profile.
TEST_F(ConfigTest, AProfileFollowsItsFileAndTheBase)
{
    const auto app = watchApplication();
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 4}})");
    SettingsStore base(path);
    const auto p = base.profileStore(QStringLiteral("late"));
    ASSERT_TRUE(p);
    EXPECT_TRUE(mentions(p->problems(), QStringLiteral("Profile late has no file")));
    EXPECT_EQ(p->settings().window.padding, 4);
    int changes = 0;
    QObject::connect(p.get(), &SettingsStore::changed, p.get(), [&] {
        ++changes;
    });
    // The profiles directory and the file appear.
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/late.json"), R"({"Window": {"padding": 16}})");
    ASSERT_TRUE(waitUntil([&] {
        return p->settings().window.padding == 16;
    }));
    EXPECT_TRUE(p->problems().isEmpty()) << p->problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_GE(changes, 1);
    // The base changes a key that the profile leaves alone.
    write(QStringLiteral("config.json"), R"({"Window": {"padding": 4, "blur": true}})");
    ASSERT_TRUE(waitUntil([&] {
        return p->settings().window.blur;
    }));
    EXPECT_EQ(p->settings().window.padding, 16);
    // A file that does not parse keeps the last good values.
    write(QStringLiteral("profiles/late.json"), R"({"Window": {"padding": 18)");
    ASSERT_TRUE(waitUntil([&] {
        return mentions(p->problems(), QStringLiteral("Keeping the last settings of profile late"));
    }));
    EXPECT_EQ(p->settings().window.padding, 16);
    // So does the empty file of an editor that saves in place.
    write(QStringLiteral("profiles/late.json"), "");
    p->reload();
    EXPECT_EQ(p->settings().window.padding, 16);
    write(QStringLiteral("profiles/late.json"), R"({"Window": {"padding": 18}})");
    ASSERT_TRUE(waitUntil([&] {
        return p->settings().window.padding == 18;
    }));
    // A reload of the base reads the profiles too.
    write(QStringLiteral("profiles/late.json"), R"({"Window": {"padding": 19}})");
    base.reload();
    EXPECT_EQ(p->settings().window.padding, 19);
}

// A write goes to the file that gives the key for the window: the profile
// file when it sets the key, else the config file.
TEST_F(ConfigTest, AProfileWritesToTheFileThatGivesTheKey)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": 4}})");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    const QString file = write(QStringLiteral("profiles/w.json"), R"({"Colors": {"theme": "nord"}})");
    SettingsStore base(path);
    const auto w = base.profileStore(QStringLiteral("w"));
    ASSERT_TRUE(w);
    EXPECT_EQ(w->writePath(QStringLiteral("Colors"), QStringLiteral("theme")), file);
    EXPECT_EQ(w->writePath(QStringLiteral("Window"), QStringLiteral("padding")), path);
    EXPECT_EQ(w->writePath(QStringLiteral("Control"), QStringLiteral("enabled")), path);
    EXPECT_EQ(base.writePath(QStringLiteral("Colors"), QStringLiteral("theme")), path);
    ASSERT_TRUE(w->write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("dracula")));
    ASSERT_TRUE(w->write(QStringLiteral("Window"), QStringLiteral("padding"), 9));
    const QJsonObject profile = QJsonDocument::fromJson(read(file)).object();
    const QJsonObject config = QJsonDocument::fromJson(read(path)).object();
    EXPECT_EQ(profile.value(QStringLiteral("Colors")).toObject().value(QStringLiteral("theme")).toString(),
              QStringLiteral("dracula"));
    EXPECT_FALSE(profile.contains(QStringLiteral("Window")));
    EXPECT_EQ(config.value(QStringLiteral("Window")).toObject().value(QStringLiteral("padding")).toInt(), 9);
    EXPECT_FALSE(config.contains(QStringLiteral("Colors")));
    EXPECT_EQ(w->settings().window.padding, 9);
    EXPECT_EQ(base.settings().window.padding, 9);
    EXPECT_EQ(w->persisted(QStringLiteral("Colors"), QStringLiteral("theme")).toString(), QStringLiteral("dracula"));
    EXPECT_EQ(w->persisted(QStringLiteral("Window"), QStringLiteral("padding")).toInt(), 9);
    EXPECT_TRUE(base.persisted(QStringLiteral("Colors"), QStringLiteral("theme")).toString().isEmpty());
    // The value goes through the validator of the key, as in the config file.
    write(QStringLiteral("profiles/w.json"), R"({"Colors": {"theme": "dracula", "minimumContrast": 2}})");
    w->reload();
    ASSERT_TRUE(w->write(QStringLiteral("Colors"), QStringLiteral("minimumContrast"), 500.0));
    EXPECT_EQ(QJsonDocument::fromJson(read(file))
                  .object()
                  .value(QStringLiteral("Colors"))
                  .toObject()
                  .value(QStringLiteral("minimumContrast"))
                  .toDouble(),
              21.0);
    // A profile file that does not parse takes no write.
    write(QStringLiteral("profiles/w.json"), R"({"Colors": )");
    EXPECT_FALSE(w->write(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord")));
    EXPECT_EQ(read(file), QByteArray(R"({"Colors": )"));
}

// Open Profile File makes the file of a profile that has none.
TEST_F(ConfigTest, OpenProfileFileMakesAPrivateFile)
{
    const OpenUmask umask;
    const QString path = write(QStringLiteral("config.json"), "{}");
    SettingsStore base(path);
    EXPECT_FALSE(base.ensureProfileFile());
    const auto p = base.profileStore(QStringLiteral("new"));
    ASSERT_TRUE(p);
    ASSERT_TRUE(p->ensureProfileFile());
    const QString file = base.profilePath(QStringLiteral("new"));
    EXPECT_EQ(file, m_home.path() + QStringLiteral("/profiles/new.json"));
    QFileInfo info(file);
    ASSERT_TRUE(info.isFile());
    EXPECT_EQ(info.permissions() & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
    EXPECT_EQ(QJsonDocument::fromJson(read(file)).object(), QJsonObject());
}

// The profile names, and the message of a launch with a profile that has
// no file.
TEST_F(ConfigTest, ListsTheProfilesAndRefusesAMissingOne)
{
    const QString path = write(QStringLiteral("config.json"), "{}");
    SettingsStore base(path);
    EXPECT_TRUE(base.profileNames().isEmpty());
    EXPECT_EQ(base.profileLaunchProblem(QStringLiteral("x")),
              QStringLiteral("no profile x: %1 holds no profiles").arg(base.profilesDirectory()));
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/work.json"), "{}");
    write(QStringLiteral("profiles/dark.json"), "{}");
    write(QStringLiteral("profiles/bad name.json"), "{}");
    write(QStringLiteral("profiles/notes.txt"), "");
    // The suffix is .json in lowercase, as the path of a profile has it.
    write(QStringLiteral("profiles/Upper.JSON"), "{}");
    ASSERT_TRUE(QFile::link(m_home.path() + QStringLiteral("/profiles/work.json"),
                            m_home.path() + QStringLiteral("/profiles/linked.json")));
    EXPECT_EQ(base.profileNames(),
              (QStringList{QStringLiteral("dark"), QStringLiteral("linked"), QStringLiteral("work")}));
    EXPECT_TRUE(base.profileLaunchProblem(QStringLiteral("work")).isEmpty());
    EXPECT_TRUE(base.profileLaunchProblem(QStringLiteral("linked")).isEmpty());
    EXPECT_EQ(base.profileLaunchProblem(QStringLiteral("x")),
              QStringLiteral("no profile x. The profiles are: dark, linked, work"));
    EXPECT_FALSE(base.profileLaunchProblem(QStringLiteral("../config")).isEmpty());
    // No store for a name that is not valid, so no path outside profiles/.
    EXPECT_FALSE(base.profileStore(QStringLiteral("../config")));
    EXPECT_FALSE(base.profileStore(QStringLiteral("Upper.JSON")));
}

// afterglow profile new and New Profile… make a private file with an empty
// JSON object, or a copy of another profile, and never replace what is there.
TEST_F(ConfigTest, CreatesAProfileAndNeverReplacesOne)
{
    const OpenUmask umask;
    const QString path = write(QStringLiteral("config.json"), "{}");
    SettingsStore base(path);
    const QString rule = QStringLiteral("a profile name has 1 to 64 letters, digits, underscores or hyphens");
    for (const QString& bad : {QString(), QStringLiteral("../config"), QStringLiteral("a b"), QStringLiteral("a.json"),
                               QString(65, QLatin1Char('x'))})
        EXPECT_EQ(ProfileFiles::create(base, bad), rule) << bad.toStdString();
    EXPECT_FALSE(QFileInfo::exists(base.profilesDirectory()));
    // The directory comes with the first profile.
    ASSERT_EQ(ProfileFiles::create(base, QString(64, QLatin1Char('x'))), QString());
    ASSERT_EQ(ProfileFiles::create(base, QStringLiteral("work_2-b")), QString());
    const QString file = base.profilePath(QStringLiteral("work_2-b"));
    EXPECT_EQ(read(file), QByteArray("{}\n"));
    EXPECT_EQ(QFileInfo(file).permissions() & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
    EXPECT_EQ(base.profileNames(), (QStringList{QStringLiteral("work_2-b"), QString(64, QLatin1Char('x'))}));
    // The new profile is a valid one: no problem entry.
    const auto store = base.profileStore(QStringLiteral("work_2-b"));
    ASSERT_TRUE(store);
    EXPECT_TRUE(store->problems().isEmpty()) << store->problems().join(QLatin1Char('\n')).toStdString();

    // No overwrite: a file, a link whose target is gone, or a directory.
    write(QStringLiteral("profiles/kept.json"), R"({"Window": {"padding": 3}})");
    EXPECT_EQ(ProfileFiles::create(base, QStringLiteral("kept")),
              QStringLiteral("profile kept exists: %1").arg(base.profilePath(QStringLiteral("kept"))));
    EXPECT_EQ(read(base.profilePath(QStringLiteral("kept"))), QByteArray(R"({"Window": {"padding": 3}})"));
    ASSERT_TRUE(
        QFile::link(m_home.filePath(QStringLiteral("gone.json")), base.profilePath(QStringLiteral("dangling"))));
    EXPECT_EQ(ProfileFiles::create(base, QStringLiteral("dangling")),
              QStringLiteral("profile dangling exists: %1").arg(base.profilePath(QStringLiteral("dangling"))));
    EXPECT_FALSE(QFileInfo::exists(m_home.filePath(QStringLiteral("gone.json"))));
    ASSERT_TRUE(QDir(base.profilesDirectory()).mkdir(QStringLiteral("dir.json")));
    EXPECT_EQ(ProfileFiles::create(base, QStringLiteral("dir")),
              QStringLiteral("profile dir exists: %1").arg(base.profilePath(QStringLiteral("dir"))));

    // A copy has the bytes of the other profile, private too.
    ASSERT_EQ(ProfileFiles::create(base, QStringLiteral("copy"), QStringLiteral("kept")), QString());
    EXPECT_EQ(read(base.profilePath(QStringLiteral("copy"))), QByteArray(R"({"Window": {"padding": 3}})"));
    EXPECT_EQ(QFileInfo(base.profilePath(QStringLiteral("copy"))).permissions() & (QFile::ReadGroup | QFile::ReadOther),
              QFile::Permissions());
    // Through a link, the file that it names.
    ASSERT_TRUE(QFile::link(base.profilePath(QStringLiteral("kept")), base.profilePath(QStringLiteral("linked"))));
    ASSERT_EQ(ProfileFiles::create(base, QStringLiteral("fromlink"), QStringLiteral("linked")), QString());
    EXPECT_FALSE(QFileInfo(base.profilePath(QStringLiteral("fromlink"))).isSymLink());
    EXPECT_EQ(read(base.profilePath(QStringLiteral("fromlink"))), QByteArray(R"({"Window": {"padding": 3}})"));
    // A copy of a profile with no file, or of a file that is no JSON object, makes nothing.
    EXPECT_EQ(ProfileFiles::create(base, QStringLiteral("other"), QStringLiteral("nothing")),
              QStringLiteral("cannot copy nothing: ") + base.profileLaunchProblem(QStringLiteral("nothing")));
    EXPECT_EQ(ProfileFiles::create(base, QStringLiteral("other"), QStringLiteral("a b")),
              QStringLiteral("cannot copy a b: ") + rule);
    write(QStringLiteral("profiles/broken.json"), R"({"Window": )");
    EXPECT_TRUE(
        ProfileFiles::create(base, QStringLiteral("other"), QStringLiteral("broken"))
            .startsWith(base.profilePath(QStringLiteral("broken")) + QStringLiteral(" does not hold a JSON object")));
    write(QStringLiteral("profiles/list.json"), "[]");
    EXPECT_EQ(ProfileFiles::create(base, QStringLiteral("other"), QStringLiteral("list")),
              base.profilePath(QStringLiteral("list")) + QStringLiteral(" does not hold a JSON object"));
    EXPECT_FALSE(QFileInfo::exists(base.profilePath(QStringLiteral("other"))));
    // An empty or white-space file holds no setting, as after a touch: its copy is an empty object.
    write(QStringLiteral("profiles/touched.json"), "");
    write(QStringLiteral("profiles/spaces.json"), " \n");
    ASSERT_EQ(ProfileFiles::create(base, QStringLiteral("fromtouched"), QStringLiteral("touched")), QString());
    ASSERT_EQ(ProfileFiles::create(base, QStringLiteral("fromspaces"), QStringLiteral("spaces")), QString());
    EXPECT_TRUE(QFileInfo(base.profilePath(QStringLiteral("fromtouched"))).isFile());
    EXPECT_EQ(read(base.profilePath(QStringLiteral("fromtouched"))), QByteArray("{}\n"));
    EXPECT_EQ(read(base.profilePath(QStringLiteral("fromspaces"))), QByteArray("{}\n"));
    // No temporary file stays behind.
    EXPECT_TRUE(
        QDir(base.profilesDirectory()).entryList({QStringLiteral(".new-*")}, QDir::Files | QDir::Hidden).isEmpty());
}

// afterglow profile remove and Remove Profile… remove the file of a profile,
// and a link alone, never the file that it names.
TEST_F(ConfigTest, RemovesAProfile)
{
    const QString path = write(QStringLiteral("config.json"), "{}");
    SettingsStore base(path);
    EXPECT_EQ(ProfileFiles::remove(base, QStringLiteral("../config")),
              QStringLiteral("a profile name has 1 to 64 letters, digits, underscores or hyphens"));
    EXPECT_EQ(ProfileFiles::remove(base, QStringLiteral("none")), base.profileLaunchProblem(QStringLiteral("none")));
    ASSERT_TRUE(QFileInfo::exists(path));
    ASSERT_EQ(ProfileFiles::create(base, QStringLiteral("work")), QString());
    ASSERT_EQ(ProfileFiles::create(base, QStringLiteral("play")), QString());
    ASSERT_TRUE(QFile::link(base.profilePath(QStringLiteral("work")), base.profilePath(QStringLiteral("linked"))));
    ASSERT_TRUE(
        QFile::link(m_home.filePath(QStringLiteral("gone.json")), base.profilePath(QStringLiteral("dangling"))));
    for (const QString& name : {QStringLiteral("work"), QStringLiteral("linked"), QStringLiteral("dangling")})
        EXPECT_TRUE(ProfileFiles::removable(base, name)) << name.toStdString();
    EXPECT_FALSE(ProfileFiles::removable(base, QStringLiteral("none")));
    EXPECT_FALSE(ProfileFiles::removable(base, QStringLiteral("../config")));
    ASSERT_EQ(ProfileFiles::remove(base, QStringLiteral("linked")), QString());
    EXPECT_TRUE(QFileInfo(base.profilePath(QStringLiteral("work"))).isFile());
    ASSERT_EQ(ProfileFiles::remove(base, QStringLiteral("dangling")), QString());
    EXPECT_FALSE(QFileInfo(base.profilePath(QStringLiteral("dangling"))).isSymLink());
    ASSERT_EQ(ProfileFiles::remove(base, QStringLiteral("work")), QString());
    EXPECT_EQ(base.profileNames(), QStringList{QStringLiteral("play")});
    // The keys that still name a profile, which both ways of removing report.
    EXPECT_TRUE(ProfileFiles::keysNaming(base, QStringLiteral("work")).isEmpty());
    write(QStringLiteral("config.json"), R"({"Window": {"profile": "work"}, "QuickTerminal": {"profile": "work"}})");
    base.reload();
    EXPECT_EQ(ProfileFiles::keysNaming(base, QStringLiteral("work")),
              (QStringList{QStringLiteral("Window.profile"), QStringLiteral("QuickTerminal.profile")}));
    const auto playStore = base.profileStore(QStringLiteral("play"));
    ASSERT_TRUE(playStore);
    EXPECT_EQ(ProfileFiles::keysNaming(*playStore, QStringLiteral("work")).size(), 2);
    // A command-line override is in no file: it names no key.
    const SettingsStore overridden(
        base.path(),
        QJsonObject{{QStringLiteral("Window"), QJsonObject{{QStringLiteral("profile"), QStringLiteral("play")}}}});
    EXPECT_EQ(overridden.settings().window.profile, QStringLiteral("play"));
    EXPECT_TRUE(ProfileFiles::keysNaming(overridden, QStringLiteral("play")).isEmpty());
    EXPECT_EQ(ProfileFiles::remove(base, QStringLiteral("work")),
              QStringLiteral("no profile work. The profiles are: play"));
    // A directory with the name of a profile file is no profile.
    ASSERT_TRUE(QDir(base.profilesDirectory()).mkdir(QStringLiteral("dir.json")));
    EXPECT_FALSE(ProfileFiles::removable(base, QStringLiteral("dir")));
    EXPECT_EQ(ProfileFiles::remove(base, QStringLiteral("dir")),
              QStringLiteral("no profile dir. The profiles are: play"));
    EXPECT_TRUE(QFileInfo(base.profilesDirectory() + QStringLiteral("/dir.json")).isDir());
}

// A fix in the config file that changes no setting still takes its problem
// away from the profiles.
TEST_F(ConfigTest, AProfileDropsAProblemOfTheBaseThatIsGone)
{
    const QString path = write(QStringLiteral("config.json"), R"({"Window": {"padding": "wide"}})");
    ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
    write(QStringLiteral("profiles/p.json"), R"({"Colors": {"theme": "nord"}})");
    SettingsStore base(path);
    const auto p = base.profileStore(QStringLiteral("p"));
    ASSERT_TRUE(p);
    EXPECT_TRUE(mentions(base.problems(), QStringLiteral("padding")));
    EXPECT_FALSE(mentions(p->problems(), QStringLiteral("padding")));
    // The default value: the settings of the base do not change.
    write(QStringLiteral("config.json"),
          QStringLiteral(R"({"Window": {"padding": %1}})").arg(WindowSettings{}.padding).toUtf8());
    base.reload();
    EXPECT_FALSE(mentions(base.problems(), QStringLiteral("padding")));
    EXPECT_FALSE(mentions(p->problems(), QStringLiteral("padding")))
        << p->problems().join(QLatin1Char('\n')).toStdString();
}

// Window.profile and QuickTerminal.profile take a profile name.
TEST_F(ConfigTest, ReadsTheProfilesOfNewWindowsAndTheQuickTerminal)
{
    SettingsStore store(write(QStringLiteral("config.json"),
                              R"({"Window": {"profile": "work"}, "QuickTerminal": {"profile": "drop-down"}})"));
    EXPECT_EQ(store.settings().window.profile, QStringLiteral("work"));
    EXPECT_EQ(store.settings().quickTerminal.profile, QStringLiteral("drop-down"));
    SettingsStore bad(write(QStringLiteral("bad.json"), R"({"Window": {"profile": "a/b"}})"));
    EXPECT_TRUE(bad.settings().window.profile.isEmpty());
    EXPECT_TRUE(mentions(bad.problems(), QStringLiteral("Window.profile")))
        << bad.problems().join(QLatin1Char('\n')).toStdString();
}

TEST_F(ConfigTest, ReadsPrivacySettingsAndReportsInvalidPatternsAndPresets)
{
    const SettingsStore defaults(m_home.filePath(QStringLiteral("missing.json")));
    EXPECT_FALSE(defaults.settings().privacy.enabled);
    EXPECT_EQ(defaults.settings().privacy.mode, AfterglowRender::RedactionMode::Block);
    EXPECT_EQ(defaults.settings().privacy.maskChar, QStringLiteral("\u2022"));
    EXPECT_TRUE(defaults.settings().privacy.patterns.isEmpty());
    EXPECT_EQ(defaults.settings().privacy.presets,
              (QStringList{QStringLiteral("username"), QStringLiteral("home"), QStringLiteral("email"),
                           QStringLiteral("ip"), QStringLiteral("tokens")}));
    EXPECT_TRUE(defaults.settings().privacy.redactTitles);
    EXPECT_TRUE(defaults.settings().privacy.redactChrome);

    const QString path = write(QStringLiteral("privacy.json"), R"({
        "Privacy": {
            "enabled": true,
            "mode": "blur",
            "maskChar": "*",
            "patterns": ["SECRET-[0-9]+", "[unclosed"],
            "presets": ["email", "bogus", "IP"],
            "redactTitles": false,
            "redactChrome": false
        }
    })");
    const SettingsStore configured(path);
    EXPECT_TRUE(configured.settings().privacy.enabled);
    EXPECT_EQ(configured.settings().privacy.mode, AfterglowRender::RedactionMode::Blur);
    EXPECT_EQ(configured.settings().privacy.maskChar, QStringLiteral("*"));
    EXPECT_EQ(configured.settings().privacy.patterns, (QStringList{QStringLiteral("SECRET-[0-9]+")}));
    EXPECT_EQ(configured.settings().privacy.presets, (QStringList{QStringLiteral("email"), QStringLiteral("ip")}));
    EXPECT_FALSE(configured.settings().privacy.redactTitles);
    EXPECT_FALSE(configured.settings().privacy.redactChrome);
    EXPECT_TRUE(mentions(configured.problems(), QStringLiteral("Privacy.patterns")))
        << configured.problems().join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(mentions(configured.problems(), QStringLiteral("Privacy.presets")))
        << configured.problems().join(QLatin1Char('\n')).toStdString();

    const SettingsStore fallback(
        write(QStringLiteral("privacy-bad-mode.json"), R"({"Privacy": {"mode": "pixelate"}})"));
    EXPECT_EQ(fallback.settings().privacy.mode, AfterglowRender::RedactionMode::Block);
    EXPECT_TRUE(mentions(fallback.problems(), QStringLiteral("Privacy.mode must be one of")))
        << fallback.problems().join(QLatin1Char('\n')).toStdString();

    // maskChar edge cases: empty falls back silently; whitespace, control, zero-width/bidi format,
    // and multi-codepoint strings report a problem and fall back; non-BMP visible scalars work.
    {
        const SettingsStore emptyMask(
            write(QStringLiteral("privacy-empty-mask.json"), R"({"Privacy": {"maskChar": ""}})"));
        EXPECT_EQ(emptyMask.settings().privacy.maskChar, QStringLiteral("\u2022"));
        EXPECT_TRUE(emptyMask.problems().isEmpty()) << emptyMask.problems().join(QLatin1Char('\n')).toStdString();

        for (const char* badJson : {R"({"Privacy": {"maskChar": " "}})", R"({"Privacy": {"maskChar": "\n"}})",
                                    R"({"Privacy": {"maskChar": "\u200B"}})", R"({"Privacy": {"maskChar": "\u202E"}})",
                                    R"({"Privacy": {"maskChar": "ab"}})"}) {
            const SettingsStore badMask(write(QStringLiteral("privacy-bad-mask.json"), badJson));
            EXPECT_EQ(badMask.settings().privacy.maskChar, QStringLiteral("\u2022")) << badJson;
            EXPECT_TRUE(mentions(badMask.problems(), QStringLiteral("Privacy.maskChar must be one visible character")))
                << badJson << ": " << badMask.problems().join(QLatin1Char('\n')).toStdString();
        }

        // Non-BMP single scalar (U+1F512 LOCK) is valid and preserved across surrogate pair encoding.
        const SettingsStore emojiMask(
            write(QStringLiteral("privacy-emoji-mask.json"), R"({"Privacy": {"maskChar": "\uD83D\uDD12"}})"));
        EXPECT_EQ(emojiMask.settings().privacy.maskChar, QStringLiteral("\U0001F512"));
        EXPECT_TRUE(emojiMask.problems().isEmpty()) << emojiMask.problems().join(QLatin1Char('\n')).toStdString();
    }

    // patterns preserves significant leading/trailing whitespace and reports empty or non-string entries.
    {
        const SettingsStore wsPatterns(write(QStringLiteral("privacy-patterns-ws.json"),
                                             R"({"Privacy": {"patterns": [" secret ", "", 42, "token"]}})"));
        EXPECT_EQ(wsPatterns.settings().privacy.patterns,
                  (QStringList{QStringLiteral(" secret "), QStringLiteral("token")}));
        EXPECT_TRUE(mentions(wsPatterns.problems(), QStringLiteral("empty pattern")))
            << wsPatterns.problems().join(QLatin1Char('\n')).toStdString();
        EXPECT_TRUE(mentions(wsPatterns.problems(), QStringLiteral("must be strings")))
            << wsPatterns.problems().join(QLatin1Char('\n')).toStdString();
    }

    // patterns caps accepted entries at MaxRedactionPatterns and reports truncation once.
    {
        QJsonArray many;
        for (int i = 0; i < AfterglowRender::MaxRedactionPatterns + 4; ++i)
            many.append(QStringLiteral("PAT_%1").arg(i));
        const QByteArray json =
            QJsonDocument(QJsonObject{{QStringLiteral("Privacy"), QJsonObject{{QStringLiteral("patterns"), many}}}})
                .toJson();
        const SettingsStore capped(write(QStringLiteral("privacy-patterns-cap.json"), json));
        EXPECT_EQ(capped.settings().privacy.patterns.size(), AfterglowRender::MaxRedactionPatterns);
        EXPECT_EQ(capped.settings().privacy.patterns.first(), QStringLiteral("PAT_0"));
        EXPECT_EQ(capped.settings().privacy.patterns.last(),
                  QStringLiteral("PAT_%1").arg(AfterglowRender::MaxRedactionPatterns - 1));
        EXPECT_TRUE(mentions(capped.problems(), QStringLiteral("Privacy.patterns takes at most")))
            << capped.problems().join(QLatin1Char('\n')).toStdString();
        EXPECT_EQ(capped.problems().size(), 1);
    }

    // presets supports empty list [] and deduplicates case-insensitively.
    {
        const SettingsStore noPresets(
            write(QStringLiteral("privacy-empty-presets.json"), R"({"Privacy": {"presets": []}})"));
        EXPECT_TRUE(noPresets.settings().privacy.presets.isEmpty());
        EXPECT_TRUE(noPresets.problems().isEmpty()) << noPresets.problems().join(QLatin1Char('\n')).toStdString();

        const SettingsStore dupPresets(
            write(QStringLiteral("privacy-dup-presets.json"), R"({"Privacy": {"presets": ["Email", "email", "IP"]}})"));
        EXPECT_EQ(dupPresets.settings().privacy.presets, (QStringList{QStringLiteral("email"), QStringLiteral("ip")}));
        EXPECT_TRUE(dupPresets.problems().isEmpty()) << dupPresets.problems().join(QLatin1Char('\n')).toStdString();
    }

    // Live reload() and CLI -o overrides update Privacy settings cleanly.
    {
        const QString reloadPath = write(QStringLiteral("privacy-reload.json"), R"({"Privacy": {"mode": "block"}})");
        QJsonObject cliOverrides;
        ASSERT_TRUE(SettingsStore::addOverride(cliOverrides, QStringLiteral("Privacy.maskChar=#")));
        SettingsStore store(reloadPath, cliOverrides);
        EXPECT_EQ(store.settings().privacy.mode, AfterglowRender::RedactionMode::Block);
        EXPECT_EQ(store.settings().privacy.maskChar, QStringLiteral("#"));

        write(QStringLiteral("privacy-reload.json"), R"({"Privacy": {"enabled": true, "mode": "mask"}})");
        store.reload();
        EXPECT_TRUE(store.settings().privacy.enabled);
        EXPECT_EQ(store.settings().privacy.mode, AfterglowRender::RedactionMode::Mask);
        EXPECT_EQ(store.settings().privacy.maskChar, QStringLiteral("#"));
    }

    // Profile layer overrides base config file Privacy settings.
    {
        const QString basePath = write(QStringLiteral("privacy-base.json"), R"({"Privacy": {"mode": "block"}})");
        ASSERT_TRUE(QDir(m_home.path()).mkpath(QStringLiteral("profiles")));
        write(QStringLiteral("profiles/safe.json"), R"({"Privacy": {"enabled": true, "mode": "blur"}})");
        SettingsStore base(basePath);
        const auto layered = base.profileStore(QStringLiteral("safe"));
        ASSERT_NE(layered, nullptr);
        EXPECT_TRUE(layered->settings().privacy.enabled);
        EXPECT_EQ(layered->settings().privacy.mode, AfterglowRender::RedactionMode::Blur);
        EXPECT_TRUE(layered->problems().isEmpty()) << layered->problems().join(QLatin1Char('\n')).toStdString();
    }

    EXPECT_EQ(Keybinds::token(Action::ToggleRedaction), QStringLiteral("toggle_redaction"));
    EXPECT_EQ(Keybinds::fromToken(QStringLiteral("toggle_redaction")), Action::ToggleRedaction);
    EXPECT_EQ(Keybinds::title(Action::ToggleRedaction), QStringLiteral("Redaction Mode"));
    EXPECT_TRUE(Keybinds::reachesThisComputer(Action::ToggleRedaction));
    EXPECT_EQ(Keybinds::token(Action::ToggleRedactionBar), QStringLiteral("toggle_redaction_bar"));
    EXPECT_EQ(Keybinds::fromToken(QStringLiteral("toggle_redaction_bar")), Action::ToggleRedactionBar);
    EXPECT_EQ(Keybinds::title(Action::ToggleRedactionBar), QStringLiteral("Redaction Bar"));
    EXPECT_TRUE(Keybinds::reachesThisComputer(Action::ToggleRedactionBar));
}
