// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <AfterglowVt/Terminal.h>

#include <QColor>
#include <QVariantMap>

#include <array>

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
    Color focus; ///< keyboard focus: the cyan of the palette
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
Roles derive(AfterglowVt::Rgb foreground, AfterglowVt::Rgb background, const std::array<AfterglowVt::Rgb, 16>& palette);

/// The way from @p a to @p b at @p t, 0 for @p a and 1 for @p b. A @p t out of
/// 0 to 1 goes past an end.
Color mix(Color a, Color b, double t);
/// The relative luminance of @p c (WCAG 2), 0 to 1. Channels out of 0 to 255
/// count as their nearest end.
double luminance(Color c);
/// The contrast ratio of @p a and @p b (WCAG 2), 1 to 21.
double contrast(Color a, Color b);
/// @p c with each channel rounded to a whole number and clamped to 0-255:
/// the color that hex() writes.
Color rounded(Color c);
/// @p c, rounded and clamped, as "#rrggbb" in lowercase.
QString hex(Color c);
/// @p c, rounded and clamped, as hex() writes it.
QColor toQColor(Color c);
Color fromRgb(AfterglowVt::Rgb rgb);

/// The roles as scripts get them in Window.theme: "roles", a map of the
/// role names of Agent Fleet's docks (bar_bg, text_muted, accent and the
/// others) to "#rrggbb", and "states", a map of working, blocked, done,
/// error and idle to {fg, bg, solid_fg, solid_bg, text}.
QVariantMap scriptRoles(const Roles& roles);

/// The roles under the names of the Phosphor Design palette (background,
/// surface_container, on_surface, primary and the others), as the window
/// chrome gives them to Theme.palette. Each value is a "#rrggbb" or, for
/// hover and shade, which lie over other colors, a "#aarrggbb".
///
/// The chrome also shows its texts on the current rows of its lists (the
/// accent at SelectedAlpha over a surface), which the scripts' roles do not
/// have. So the accent moves until it is readable on its own rows, and the
/// texts, the focus and the state texts move until they are readable on
/// these rows too, as hex() writes the colors.
QVariantMap designPalette(const Roles& roles);

/// The alpha of the foreground in the hover role of designPalette(). On a
/// surface up to Roles::surface it gives no more than Roles::hoverBg, the
/// lightest ground that derive() keeps every text readable on.
inline constexpr double HoverAlpha = 0.12;
/// The alpha of the background in the shade role of designPalette(): the
/// shade behind a modal dialog.
inline constexpr double ShadeAlpha = 0.6;

} // namespace Afterglow::ThemeRoles
