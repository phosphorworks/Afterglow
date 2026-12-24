// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <AfterglowVt/Terminal.h>

#include <QColor>
#include <QVariantMap>

#include <array>
#include <cstdint>
#include <optional>

namespace Afterglow::ThemeRoles {

/// A color with channels from 0 to 255. A derivation keeps the channels
/// unrounded, and a color can go past the range on the way: only its
/// output (hex()) rounds and clamps them.
struct Color
{
    double r = 0;
    double g = 0;
    double b = 0;
    bool operator==(const Color&) const = default;
};

/// The colors of a state: a tinted badge (fg on bg), a solid one (solidFg on
/// solidBg) for a state that needs attention, and the color of its text.
struct StateColors
{
    Color fg;
    Color bg;
    Color solidFg;
    Color solidBg;
    Color text;
};

/// The roles of a window's surfaces, texts and states, from its theme, as the
/// scripts take them (Window.theme.roles). The window chrome takes them
/// through designPalette().
struct Roles
{
    bool dark = true; ///< the background is darker than the foreground
    Color background; ///< the theme's background
    Color foreground; ///< the theme's foreground
    Color sidebarBg;
    Color barBg;
    Color headerBg;
    Color surface;
    Color surfaceHi;
    Color focusedBg; ///< a focused row: the surface with a tint of the accent
    Color hoverBg; ///< a row under the pointer
    Color border;
    Color rule;
    Color text;
    Color textStrong;
    Color textMuted;
    Color textSubtle; ///< a hint: 3 to 1, not 4.5
    Color accent;
    Color accentInk; ///< text and icons on a fill of the accent
    Color accentDim;
    Color accentBg;
    Color violet;
    Color violetBg;
    Color focus; ///< keyboard focus: the cyan of the palette, before designPalette() moves it apart from the accent
    StateColors working;
    StateColors blocked;
    StateColors done;
    StateColors error;
    StateColors idle;
};

/// The least contrast of a text on the surfaces it sits on (WCAG 2), and of a
/// text that only hints, such as a count of hidden tabs.
inline constexpr double TextContrast = 4.5;
inline constexpr double HintContrast = 3.0;
/// The alpha of the accent over a surface in the current row of a list of
/// the window chrome: Theme.selectedAlpha of Phosphor.Design, which
/// NativeWindowTest compares with it. designPalette() keeps the texts
/// readable on these rows too.
inline constexpr double SelectedAlpha = 0.2;
/// The least distance in OKLab of the focus from the accent, so that focus
/// and selection look different: Theme.focusDistance of Phosphor.Design,
/// which NativeWindowTest compares with it.
inline constexpr double FocusDistance = 0.05;
/// The most rounds in which designPalette() moves the accent until it is
/// readable on its own rows. Each round moves the rows by a fifth of the
/// move of the accent, so a few rounds settle it. An accent that has not
/// settled after them becomes white or black.
inline constexpr int MaxAccentRounds = 16;

/// The roles of a theme. The surfaces and the gray texts are mixes of the
/// background and the foreground. The accent, the focus and the states are
/// entries of the palette: the bright ones (8-15) on a dark theme, the normal
/// ones (0-7) on a light theme. A text that is too faint on the surfaces it
/// sits on moves until it is readable: a gray toward the foreground and past
/// it, a hue toward white on a dark theme and toward black on a light one.
/// @p accent, when set, is the accent in place of the blue of the palette.
Roles derive(AfterglowVt::Rgb foreground, AfterglowVt::Rgb background, const std::array<AfterglowVt::Rgb, 16>& palette,
             const std::optional<AfterglowVt::Rgb>& accent = {});

/// The color entry @p index of a palette, moved toward white on a dark
/// @p background and toward black on a light one until it is readable there:
/// TextContrast, and HintContrast for the gray that programs use for hints
/// (bright black on dark, bright white on light). Black on a dark background
/// stays, because programs use it as a ground.
AfterglowVt::Rgb readableEntry(AfterglowVt::Rgb color, std::size_t index, AfterglowVt::Rgb background, bool dark);

/// The way from @p a to @p b at @p t, 0 for @p a and 1 for @p b. A @p t out of
/// 0 to 1 goes past an end.
Color mix(Color a, Color b, double t);
/// The relative luminance of @p c (WCAG 2), 0 to 1. Channels out of 0 to 255
/// count as their nearest end.
double luminance(Color c);
/// The contrast ratio of @p a and @p b (WCAG 2), 1 to 21.
double contrast(Color a, Color b);
/// The distance of @p a and @p b in OKLab: Theme.difference() of
/// Phosphor.Design.
double difference(Color a, Color b);
/// @p c with each channel rounded to a whole number and clamped to 0-255:
/// the color that hex() writes.
Color rounded(Color c);
/// @p c, rounded and clamped, as "#rrggbb" in lowercase.
QString hex(Color c);
/// @p c, rounded and clamped, as hex() writes it.
QColor toQColor(Color c);
Color fromRgb(AfterglowVt::Rgb rgb);

/// The opacity of the layer that fades a pane without the keys, when the user
/// sets none. The palette colors of the default colors keep about 3 to 1 under
/// it. fadeLayer() makes it weaker for a theme with a low contrast.
inline constexpr double DefaultFade = 0.25;

/// The layer that fades a pane without the keys: a color over all of the pane.
struct FadeLayer
{
    std::uint32_t color = 0; ///< RGBA8 in memory order, with an alpha of 0
    double opacity = 0;

    /// The color with the opacity times @p amount as its alpha.
    std::uint32_t at(double amount) const;
    bool operator==(const FadeLayer&) const = default;
};

/// The layer for a pane that shows the packed colors @p background and
/// @p foreground. Its color is @p desktop, the ground behind everything of
/// the chrome. When that is closer to the text than to the background, as with
/// a light chrome over a dark pane, or when there is none yet, it is the
/// background, so that only the text fades.
///
/// Its opacity is @p opacity, exactly. Without one it is DefaultFade, or the
/// most below it that leaves the text a contrast of HintContrast on the
/// background, both under the layer. A text with less contrast than that
/// without a layer does not fade. The contrast is that of an opaque pane.
FadeLayer fadeLayer(std::uint32_t background, std::uint32_t foreground, const std::optional<Color>& desktop,
                    std::optional<double> opacity);

/// The fadeLayer() of one pane, kept until one of its inputs changes: the
/// limit takes a search, and a window asks in each frame.
class PaneFade
{
public:
    const FadeLayer& layer(std::uint32_t background, std::uint32_t foreground, const std::optional<Color>& desktop,
                           std::optional<double> opacity);

private:
    struct Inputs
    {
        std::uint32_t background = 0;
        std::uint32_t foreground = 0;
        std::optional<Color> desktop;
        std::optional<double> opacity;
        bool operator==(const Inputs&) const = default;
    };
    std::optional<Inputs> m_inputs;
    FadeLayer m_layer;
};

/// The roles as scripts get them in Window.theme: "roles", a map of the
/// role names of Agent Fleet's docks (bar_bg, text_muted, accent and the
/// others) to "#rrggbb", and "states", a map of working, blocked, done,
/// error and idle to {fg, bg, solid_fg, solid_bg, text}.
QVariantMap scriptRoles(const Roles& roles);

/// The grounds of the window chrome, as Phosphor.Design's Theme names them.
/// From the desktop to the card, each ground in front is lighter: on a dark
/// theme the grounds go from the background toward the foreground, and on a
/// light theme the card is the background and the others are darker.
struct ChromeGrounds
{
    Color desktop;
    Color sidebar;
    Color surface;
    Color card;
    Color field;
    Color track;
};
ChromeGrounds chromeGrounds(const Roles& roles);

/// The roles under the names of the Phosphor Design palette (the matugen role
/// names, such as surface_container, on_surface and primary, and the Theme
/// names focus, danger, success, warning, line, hover and shade), as the
/// window chrome gives them to Theme.palette. The grounds of chromeGrounds()
/// go to the roles that Theme reads for them in the mode of the theme. The
/// spectrum (brand_stop_0 to brand_stop_3) is the cyan, blue, magenta and red
/// of the theme, and the tertiary role (Theme.target) its magenta. Each value
/// is a "#rrggbb" or, for hover and shade, which lie over other colors, a
/// "#aarrggbb".
///
/// The chrome also shows its texts on the current rows of its lists (the
/// accent at SelectedAlpha over a surface), which the scripts' roles do not
/// have. So the accent moves until it is readable on its own rows, and the
/// texts, the focus and the state texts move until they are readable on
/// these rows too, as hex() writes the colors. The focus also keeps
/// FocusDistance from the accent and from danger, with the rule of Theme's
/// focus: it moves toward the text, then toward far. Only when neither end
/// keeps the distance does it keep the contrast alone. The "dark" key (a
/// bool) gives the mode, so that Theme reads the role names of that mode.
QVariantMap designPalette(const Roles& roles);

/// The alpha of the foreground in the hover role of designPalette(). On a
/// surface up to Roles::surface it gives no more than Roles::hoverBg, the
/// lightest ground that derive() keeps every text readable on.
inline constexpr double HoverAlpha = 0.12;
/// The alpha of the background in the shade role of designPalette(): the
/// shade behind a modal dialog.
inline constexpr double ShadeAlpha = 0.6;

} // namespace Afterglow::ThemeRoles
