// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ThemeRoles.h"

#include <AfterglowVt/Terminal.h>

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <array>
#include <optional>

namespace Afterglow {

/// Colors from a theme file. Each one is optional: what a theme leaves out
/// keeps the value from the config, except the divider and the popup border,
/// which a theme without them derives from its own background and foreground
/// (Themes::derivedDivider, Themes::derivedPopupBorder).
struct Theme
{
    std::optional<AfterglowVt::Rgb> foreground;
    std::optional<AfterglowVt::Rgb> background;
    std::optional<AfterglowVt::Rgb> cursor;
    std::optional<AfterglowVt::Rgb> cursorText;
    std::optional<AfterglowVt::Rgb> selectionForeground;
    std::optional<AfterglowVt::Rgb> selectionBackground;
    std::optional<AfterglowVt::Rgb> divider;
    std::optional<AfterglowVt::Rgb> popupBorder; ///< the line around a popup overlay
    std::optional<AfterglowVt::Rgb> focusFrame; ///< the frame around the active pane of a split
    std::optional<AfterglowVt::Rgb> searchMatch;
    std::optional<AfterglowVt::Rgb> searchCurrentMatch;
    std::optional<AfterglowVt::Rgb> searchMatchText;
    std::optional<AfterglowVt::Rgb> visualBell;
    std::optional<double> visualBellIntensity; ///< 0-1
    std::array<std::optional<AfterglowVt::Rgb>, 16> palette;
};

/// The colors that the shell of the session publishes, as Theme of
/// Phosphor.Design gives them.
struct ShellColors
{
    bool dark = true;
    AfterglowVt::Rgb background; ///< Theme.surface: the ground of a window, as in the title bar
    AfterglowVt::Rgb foreground; ///< Theme.text
    AfterglowVt::Rgb accent; ///< Theme.accent
    AfterglowVt::Rgb focus; ///< Theme.focus
    bool operator==(const ShellColors&) const = default;
};

/// Whether the application is a QGuiApplication. qGuiApp is only a cast of
/// the application, so it is set under a QCoreApplication too, which has no
/// platform theme, palette or style hints to ask.
bool hasGuiApplication();

namespace Themes {
/// The color @p numerator / @p denominator of the way from @p from to @p to,
/// for colors that a theme derives from its background and text.
constexpr AfterglowVt::Rgb between(AfterglowVt::Rgb from, AfterglowVt::Rgb to, int numerator, int denominator)
{
    auto part = [&](std::uint8_t a, std::uint8_t b) {
        return std::uint8_t(a + (b - a) * numerator / denominator);
    };
    return {part(from.r, to.r), part(from.g, to.g), part(from.b, to.b)};
}
/// The divider of a theme without one: a fifth of the way from its
/// background to its text, for light and dark themes alike.
constexpr AfterglowVt::Rgb derivedDivider(AfterglowVt::Rgb background, AfterglowVt::Rgb foreground)
{
    return between(background, foreground, 1, 5);
}
/// The popup border of a theme or a config without one: halfway from the
/// background to the text.
constexpr AfterglowVt::Rgb derivedPopupBorder(AfterglowVt::Rgb background, AfterglowVt::Rgb foreground)
{
    return between(background, foreground, 1, 2);
}

/// The frame of the active pane with Afterglow's default colors, which are
/// those of its afterglow-dark theme: the focusFrame of that theme.
AfterglowVt::Rgb defaultFocusFrame();

/// The theme name to use from @p spec: "name", or "light:a,dark:b" to follow
/// the desktop's color scheme (either half may be left out, and either may
/// be a path). A spec without a light: or dark: part is one name or path.
QString pick(const QString& spec, bool dark);

/// Where themes live, most important first: themes in @p configDirectory,
/// the directory of the config file (empty for ~/.config/phosphor-works/afterglow), then the XDG data directories'
/// (from
/// ~/.local/share on), then the bundled ones, then other terminals' themes:
/// Ghostty's (~/.config/ghostty/themes, then ghostty/themes in each XDG data
/// directory), Kitty's (~/.config/kitty/themes) and Konsole's (konsole in
/// each XDG data directory). A build-tree binary puts the checkout's themes
/// before the XDG data directories. The data directories' entries are listed
/// whether they exist or not, so that a watch of them sees a new one.
QStringList searchDirs(const QString& configDirectory = {});

/// Every file that could hold theme @p name, in search order: name.json,
/// name.conf, name.colorscheme and name in each of @p dirs. A name with a
/// slash is one path (~ for the home directory); a relative one is resolved
/// against @p base, the config file's directory.
QStringList candidates(const QString& name, const QStringList& dirs, const QString& base);

/// The first of candidates() that is a file. Empty if none is.
QString locate(const QString& name, const QStringList& dirs, const QString& base = {});

/// The names of the themes in @p dirs, each once, sorted without regard to
/// case: the files whose names end in .json, .conf or .colorscheme, without
/// that ending, and the files with no ending, as Ghostty names its themes.
/// locate() finds each name in @p dirs. Hidden files are left out.
QStringList available(const QStringList& dirs);

/// A color as a setting or a theme writes it, with white space around it
/// or not (AfterglowProto::parseSettingColor): "#rgb", "#rrggbb",
/// "#rrrgggbbb" or "#rrrrggggbbbb" as Qt reads them ("#fff" is white), and
/// otherwise what AfterglowProto::parseColorSpec reads for the escape codes:
/// an X11 color name in any case, "rgb:r/g/b", "rgbi:r/g/b", "oklch(L C H)"
/// or "lab(L a b)". Empty for anything else, and for eight hex digits and
/// "transparent": these colors have no alpha.
std::optional<AfterglowVt::Rgb> rgbFromName(const QString& name);

/// Whether rgbFromName() reads @p name.
bool isColorName(const QString& name);

/// @p rgb as "#rrggbb" in lowercase, as settings, themes and the control
/// calls write a color, and as rgbFromName() reads it back.
QString hexName(AfterglowVt::Rgb rgb);

/// The colors of a window's theme as scripts get them (Window.theme, on_theme_changed):
/// "name" (@p name, empty for none), "foreground" and "background" of @p options as
/// hexName() writes them, "palette", the 16 colors of its base palette from color 0, and
/// "roles" and "states", the roles that ThemeRoles::derive() gives (ThemeRoles::scriptRoles).
QVariantMap scriptColors(const AfterglowVt::TerminalOptions& options, const QString& name);
/// scriptColors() with @p roles, which ThemeRoles::derive() gave for the colors of @p options.
QVariantMap scriptColors(const AfterglowVt::TerminalOptions& options, const QString& name,
                         const ThemeRoles::Roles& roles);

/// Whether @p data is an Afterglow JSON theme rather than a Ghostty, kitty or
/// Konsole one: parse() decides the format by the content, not the file name.
bool isJson(const QByteArray& data);

/// Whether @p data is a Konsole color scheme: INI sections such as [Color0]
/// and [Foreground], each with a Color=r,g,b line.
bool isKonsole(const QByteArray& data);

/// Reads a theme: afterglow's JSON (one object with the color keys
/// foreground, background, cursor, cursorText, selectionForeground,
/// selectionBackground, divider, popupBorder, focusFrame, the highlight colors and
/// palette), a Ghostty theme ("palette = 0=#1d1f21", "cursor-color = ..."), a kitty
/// one ("color0 #1d1f21", "cursor ...") or a Konsole color scheme ([Color0]
/// to [Color7], their Intense forms for 8 to 15, [Foreground] and
/// [Background]; Konsole's faint and intense text colors, wallpaper and
/// opacity have no Afterglow counterpart). nullopt, with @p error set, if it
/// has no colors. Keys it does not use go to @p ignored; keys it uses whose
/// value is not a color (or, for visualBellIntensity, not 0-1; for palette,
/// not an array) go to @p invalid, palette entries as "palette[3]".
std::optional<Theme> parse(const QByteArray& data, QString* error = nullptr, QStringList* ignored = nullptr,
                           QStringList* invalid = nullptr);

/// Whether theme name @p name is "plasma" or "plasma:NAME": colors from the
/// desktop's color scheme over theme NAME. @p base gets NAME, empty for
/// "plasma" alone.
bool isPlasma(const QString& name, QString* base = nullptr);

/// The kdeglobals files that hold the desktop's color scheme and fonts, the system's
/// first and the user's last, which overrides them. The user's is listed even
/// when it does not exist yet, so that a watcher sees it appear. A key, a group
/// or a file that is locked with [$i] keeps its values, as in KDE. A key with
/// [$d] has its default.
QStringList plasmaSources();

/// Whether the desktop of the session is KDE Plasma (XDG_CURRENT_DESKTOP).
bool onPlasma();

/// The desktop color scheme's background, foreground, selection colors and
/// cursor (its accent color, with the background for the text under it):
/// [Colors:View] BackgroundNormal, ForegroundNormal and DecorationFocus and
/// [Colors:Selection] BackgroundNormal and ForegroundNormal from @p sources,
/// later files over earlier ones, as KDE reads them. A color that they do not
/// set comes from the file of the scheme that they name ([General]
/// ColorScheme, color-schemes/NAME.colors in the XDG data directories). A
/// color that no file sets comes from the application palette (Base, Text,
/// Highlight, HighlightedText, Accent), so other desktops get their own
/// colors too.
/// Without a QGuiApplication (afterglow mux new) it stays unset, and the
/// settings keep the theme's. @p readable tells whether the files gave the
/// background and the text.
Theme plasmaColors(const QStringList& sources, bool* readable = nullptr);

/// The family of the interface font of KDE Plasma ([General] font) from
/// @p sources, later files over earlier ones. Empty when no file sets one.
QString plasmaFont(const QStringList& sources);

/// Whether KDE Plasma shows animations: false when [KDE]
/// AnimationDurationFactor in @p sources is 0, later files over earlier ones.
bool plasmaAnimations(const QStringList& sources);

/// The size of the interface font of KDE Plasma ([General] font) in
/// @p sources, in percent of its default of 10 points, later files over
/// earlier ones. 0 when no file gives a size in points.
int plasmaTextScale(const QStringList& sources);

/// The colors of @p shell over the theme @p base, which gives the palette.
/// Each palette entry is readable on the background of the shell
/// (ThemeRoles::readableEntry). The cursor is the focus color, the selection
/// is the selected row of Phosphor.Design, and the frame of the active pane
/// is the accent.
Theme shellTheme(const ShellColors& shell, const Theme& base);
/// Moves each palette entry of @p theme until it is readable on
/// @p background (ThemeRoles::readableEntry). An entry that the theme does
/// not set starts from the built-in palette.
void makePaletteReadable(Theme& theme, AfterglowVt::Rgb background, bool dark);

} // namespace Themes

} // namespace Afterglow
