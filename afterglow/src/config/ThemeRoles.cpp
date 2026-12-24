// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ThemeRoles.h"

#include <AfterglowRender/Snapshot.h>

#include <QString>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <vector>

namespace Afterglow::ThemeRoles {

namespace {

// The palette entry of each hue, from 0 to 7.
constexpr int Red = 1;
constexpr int Green = 2;
constexpr int Yellow = 3;
constexpr int Blue = 4;
constexpr int Magenta = 5;
constexpr int Cyan = 6;

constexpr Color White{255, 255, 255};
constexpr Color Black{0, 0, 0};

bool clearer(Color ground, Color a, Color b);

/// Whether @p color has @p least contrast on each of @p grounds.
bool readableOn(Color color, const std::vector<Color>& grounds, double least)
{
    return std::ranges::all_of(grounds, [&](const Color& ground) {
        return contrast(color, ground) >= least;
    });
}

/// @p color, moved toward @p toward by the smallest step of a tenth that
/// gives it @p least contrast on each of @p grounds. @p toward when no step
/// does.
Color readable(Color color, const std::vector<Color>& grounds, double least, Color toward)
{
    for (int step = 0; step <= 10; ++step) {
        const Color c = mix(color, toward, step / 10.0);
        if (readableOn(c, grounds, least))
            return c;
    }
    return toward;
}

/// readable(), for colors as hex() writes them: the contrast holds for the
/// written colors, not only for the unrounded ones.
Color readableWritten(Color color, const std::vector<Color>& grounds, double least, Color toward)
{
    std::vector<Color> written;
    std::ranges::transform(grounds, std::back_inserter(written), rounded);
    for (int step = 0; step <= 10; ++step) {
        const Color c = mix(color, toward, step / 10.0);
        if (readableOn(rounded(c), written, least))
            return c;
    }
    return toward;
}

/// On a fill of @p fill: the background or the foreground, whichever stands
/// out more, then on toward black or white until it is readable.
Color inkOn(Color fill, Color background, Color foreground, bool written)
{
    const Color base = clearer(fill, background, foreground) ? background : foreground;
    const Color toward = clearer(fill, White, Black) ? White : Black;
    return written ? readableWritten(base, {fill}, TextContrast, toward) : readable(base, {fill}, TextContrast, toward);
}

/// Whether @p a has at least the contrast of @p b on @p ground.
bool clearer(Color ground, Color a, Color b)
{
    return contrast(a, ground) >= contrast(b, ground);
}

QVariantMap stateMap(const StateColors& state)
{
    return {{QStringLiteral("fg"), hex(state.fg)},
            {QStringLiteral("bg"), hex(state.bg)},
            {QStringLiteral("solid_fg"), hex(state.solidFg)},
            {QStringLiteral("solid_bg"), hex(state.solidBg)},
            {QStringLiteral("text"), hex(state.text)}};
}

QString hexWithAlpha(Color c, double alpha)
{
    const int a = std::clamp(int(std::lround(alpha * 255)), 0, 255);
    return QStringLiteral("#%1").arg(a, 2, 16, QLatin1Char('0')) + hex(c).mid(1);
}

} // namespace

Color rounded(Color c)
{
    const auto part = [](double v) {
        return std::clamp(std::floor(v + 0.5), 0.0, 255.0);
    };
    return {part(c.r), part(c.g), part(c.b)};
}

QColor toQColor(Color c)
{
    const Color r = rounded(c);
    return QColor::fromRgb(int(r.r), int(r.g), int(r.b));
}

Color fromRgb(AfterglowVt::Rgb rgb)
{
    return {double(rgb.r), double(rgb.g), double(rgb.b)};
}

std::uint32_t FadeLayer::at(double amount) const
{
    return color | (std::uint32_t(std::lround(std::clamp(opacity * amount, 0.0, 1.0) * 255)) << 24);
}

FadeLayer fadeLayer(std::uint32_t background, std::uint32_t foreground, const std::optional<Color>& desktop,
                    std::optional<double> opacity)
{
    const auto unpacked = [](std::uint32_t rgba) {
        return Color{double(rgba & 0xff), double((rgba >> 8) & 0xff), double((rgba >> 16) & 0xff)};
    };
    const Color ground = unpacked(background), text = unpacked(foreground);
    const Color color = desktop && contrast(*desktop, ground) <= contrast(*desktop, text) ? rounded(*desktop) : ground;
    FadeLayer layer{AfterglowRender::packRgba(std::uint8_t(color.r), std::uint8_t(color.g), std::uint8_t(color.b), 0),
                    opacity.value_or(DefaultFade)};
    if (opacity)
        return layer;
    // In the steps of the alpha that the renderer gets, for the colors that
    // it writes.
    const auto readableUnder = [&](double t) {
        return contrast(rounded(mix(ground, color, t)), rounded(mix(text, color, t))) >= HintContrast;
    };
    if (!readableUnder(0)) {
        layer.opacity = 0; // also where the layer would raise the contrast
        return layer;
    }
    for (int alpha = int(std::lround(DefaultFade * 255)); !readableUnder(alpha / 255.0);)
        layer.opacity = --alpha / 255.0;
    return layer;
}

const FadeLayer& PaneFade::layer(std::uint32_t background, std::uint32_t foreground,
                                 const std::optional<Color>& desktop, std::optional<double> opacity)
{
    if (const Inputs inputs{background, foreground, desktop, opacity}; m_inputs != inputs) {
        m_layer = fadeLayer(background, foreground, desktop, opacity);
        m_inputs = inputs;
    }
    return m_layer;
}

Color mix(Color a, Color b, double t)
{
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

namespace {
// An sRGB channel of 0 to 255, linear.
double linearChannel(double v)
{
    const double s = std::clamp(v, 0.0, 255.0) / 255;
    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
}
} // namespace

double luminance(Color c)
{
    return 0.2126 * linearChannel(c.r) + 0.7152 * linearChannel(c.g) + 0.0722 * linearChannel(c.b);
}

double difference(Color a, Color b)
{
    const auto oklab = [](Color c) {
        const double r = linearChannel(c.r), g = linearChannel(c.g), b = linearChannel(c.b);
        const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
        const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
        const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
        return std::array<double, 3>{0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
                                     1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
                                     0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
    };
    const auto x = oklab(a);
    const auto y = oklab(b);
    return std::hypot(x[0] - y[0], x[1] - y[1], x[2] - y[2]);
}

double contrast(Color a, Color b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

QString hex(Color c)
{
    const Color r = rounded(c);
    return QStringLiteral("#%1%2%3")
        .arg(int(r.r), 2, 16, QLatin1Char('0'))
        .arg(int(r.g), 2, 16, QLatin1Char('0'))
        .arg(int(r.b), 2, 16, QLatin1Char('0'));
}

Roles derive(AfterglowVt::Rgb foregroundRgb, AfterglowVt::Rgb backgroundRgb,
             const std::array<AfterglowVt::Rgb, 16>& palette, const std::optional<AfterglowVt::Rgb>& accentRgb)
{
    const Color fg = fromRgb(foregroundRgb);
    const Color bg = fromRgb(backgroundRgb);
    Roles r;
    r.dark = luminance(bg) < luminance(fg);
    r.background = bg;
    r.foreground = fg;
    // The entry of a hue that stands out on the background.
    const auto hue = [&](int normal) {
        return fromRgb(palette[std::size_t(normal + (r.dark ? 8 : 0))]);
    };
    const auto tint = [&](double t) {
        return mix(bg, fg, t);
    };

    r.sidebarBg = tint(0.03);
    r.barBg = tint(0.045);
    r.headerBg = tint(0.07);
    r.surface = tint(0.11);
    r.surfaceHi = tint(0.17);
    r.hoverBg = tint(0.22);
    // A color that is still too faint at the foreground goes on toward white
    // on a dark theme and toward black on a light one. A hue goes there
    // directly: it keeps its hue, which a move toward the foreground of a
    // theme with a gray foreground would take away.
    const Color far = r.dark ? White : Black;
    // The grounds that the texts sit on: the surfaces, the rows under the
    // pointer and, once the accent is known, the focused rows of the docks.
    std::vector<Color> grounds{r.sidebarBg, r.barBg, r.headerBg, r.surface, r.surfaceHi, r.hoverBg};
    const auto hueText = [&](Color c, double least = TextContrast) {
        return readable(c, grounds, least, far);
    };
    const Color rawAccent = accentRgb ? fromRgb(*accentRgb) : hue(Blue);
    r.focusedBg = mix(r.surface, hueText(rawAccent), 0.12);
    grounds.push_back(r.focusedBg);

    // A gray text: toward the foreground, then past it.
    const auto text = [&](Color c, double least = TextContrast) {
        return hueText(readable(c, grounds, least, fg), least);
    };
    // Past the foreground, away from the background.
    r.textStrong = text(mix(fg, bg, -0.15));

    Color accent = hueText(rawAccent);
    Color violet = hueText(hue(Magenta));
    r.accentBg = mix(bg, accent, 0.16);
    r.violetBg = mix(bg, violet, 0.16);
    // The accent and violet texts also sit on their own tints.
    r.accent = readable(accent, {r.accentBg}, TextContrast, far);
    r.violet = readable(violet, {r.violetBg}, TextContrast, far);
    r.accentDim = mix(bg, r.accent, 0.35);
    r.accentInk = inkOn(r.accent, bg, fg, false);
    r.focus = hueText(hue(Cyan));

    const auto state = [&](Color raw) {
        const Color fgColor = hueText(raw);
        const Color tinted = mix(bg, raw, 0.16);
        const bool inkIsBackground = clearer(raw, bg, fg);
        const Color ink = inkIsBackground ? bg : fg;
        const Color other = inkIsBackground ? fg : bg;
        // Toward the other of the two, then on to black or white, away from the ink.
        const Color away = luminance(ink) > luminance(other) ? Black : White;
        Color solid = readable(raw, {ink}, TextContrast, other);
        solid = readable(solid, {ink}, TextContrast, away);
        return StateColors{.fg = readable(fgColor, {tinted}, TextContrast, far),
                           .bg = tinted,
                           .solidFg = ink,
                           .solidBg = solid,
                           .text = fgColor};
    };

    r.textMuted = text(tint(0.65));
    r.textSubtle = text(tint(0.5), HintContrast);
    r.text = text(fg);
    r.border = tint(0.2);
    r.rule = tint(0.13);
    r.working = state(hue(Blue));
    r.blocked = state(hue(Yellow));
    r.done = state(hue(Green));
    r.error = state(hue(Red));
    r.idle = StateColors{.fg = r.textMuted,
                         .bg = r.surface,
                         .solidFg = r.text,
                         .solidBg = r.surfaceHi,
                         .text = r.textSubtle};
    return r;
}

AfterglowVt::Rgb readableEntry(AfterglowVt::Rgb color, std::size_t index, AfterglowVt::Rgb background, bool dark)
{
    if (dark && index == 0)
        return color;
    const double least = index == (dark ? 8 : 15) ? HintContrast : TextContrast;
    const Color c = rounded(readableWritten(fromRgb(color), {fromRgb(background)}, least, dark ? White : Black));
    return {std::uint8_t(c.r), std::uint8_t(c.g), std::uint8_t(c.b)};
}

QVariantMap scriptRoles(const Roles& r)
{
    const QVariantMap roles{{QStringLiteral("bar_bg"), hex(r.barBg)},
                            {QStringLiteral("sidebar_bg"), hex(r.sidebarBg)},
                            {QStringLiteral("header_bg"), hex(r.headerBg)},
                            {QStringLiteral("surface"), hex(r.surface)},
                            {QStringLiteral("surface_hi"), hex(r.surfaceHi)},
                            {QStringLiteral("focused_bg"), hex(r.focusedBg)},
                            {QStringLiteral("hover_bg"), hex(r.hoverBg)},
                            {QStringLiteral("border"), hex(r.border)},
                            {QStringLiteral("rule"), hex(r.rule)},
                            {QStringLiteral("text"), hex(r.text)},
                            {QStringLiteral("text_strong"), hex(r.textStrong)},
                            {QStringLiteral("text_muted"), hex(r.textMuted)},
                            {QStringLiteral("text_subtle"), hex(r.textSubtle)},
                            {QStringLiteral("accent"), hex(r.accent)},
                            {QStringLiteral("accent_ink"), hex(r.accentInk)},
                            {QStringLiteral("accent_dim"), hex(r.accentDim)},
                            {QStringLiteral("accent_bg"), hex(r.accentBg)},
                            {QStringLiteral("focus"), hex(r.focus)},
                            {QStringLiteral("mux_fg"), hex(r.violet)},
                            {QStringLiteral("violet"), hex(r.violet)},
                            {QStringLiteral("mux_bg"), hex(r.violetBg)},
                            {QStringLiteral("danger_bg"), hex(r.error.solidBg)},
                            {QStringLiteral("danger_fg"), hex(r.error.solidFg)}};
    const QVariantMap states{{QStringLiteral("working"), stateMap(r.working)},
                             {QStringLiteral("blocked"), stateMap(r.blocked)},
                             {QStringLiteral("done"), stateMap(r.done)},
                             {QStringLiteral("error"), stateMap(r.error)},
                             {QStringLiteral("idle"), stateMap(r.idle)}};
    return {{QStringLiteral("roles"), roles}, {QStringLiteral("states"), states}};
}

ChromeGrounds chromeGrounds(const Roles& r)
{
    if (r.dark)
        return {r.background, r.sidebarBg, r.barBg, r.headerBg, r.surface, r.surfaceHi};
    // A light theme darkens toward the foreground, so the card, which is in
    // front, is the background itself.
    return {r.surface, r.barBg, r.sidebarBg, r.background, r.headerBg, r.surfaceHi};
}

QVariantMap designPalette(const Roles& r)
{
    const Color far = r.dark ? White : Black;
    const Color fg = r.foreground;
    const Color bg = r.background;
    const ChromeGrounds g = chromeGrounds(r);
    // The current row of a list of the chrome is the accent at SelectedAlpha
    // over the ground of the list, so the texts of the chrome also sit on
    // these rows. A move of the accent moves its rows by a fifth as much,
    // and the accent moves only toward far: the rounds settle.
    const auto rows = [&](Color with) {
        std::vector<Color> made;
        for (const Color& ground : {g.sidebar, g.surface, g.card, g.field})
            made.push_back(mix(rounded(ground), rounded(with), SelectedAlpha));
        return made;
    };
    Color accent = r.accent;
    for (int round = 0; round < MaxAccentRounds; ++round) {
        const Color next = readableWritten(accent, rows(accent), TextContrast, far);
        if (hex(next) == hex(accent))
            break;
        accent = next;
    }
    std::vector<Color> written;
    std::ranges::transform(rows(accent), std::back_inserter(written), rounded);
    if (!readableOn(rounded(accent), written, TextContrast))
        accent = far;
    std::vector<Color> grounds{g.desktop,   g.sidebar, g.surface,   g.card,    g.field,
                               r.surfaceHi, r.hoverBg, r.focusedBg, r.accentBg};
    std::ranges::copy(rows(accent), std::back_inserter(grounds));
    const auto hueText = [&](Color c, double least = TextContrast) {
        return readableWritten(c, grounds, least, far);
    };
    const auto text = [&](Color c) {
        return hueText(readableWritten(c, grounds, TextContrast, fg));
    };
    // The focus: the cyan of the theme, with the rule of Theme's focus. It
    // keeps 3:1 on every ground and is apart from the accent and from the
    // red of danger, so that focus, selection and an error look different.
    // When the cyan fails, it moves toward the text by the smallest step
    // that holds, then toward far. When neither end holds (the accent or
    // the red is the text and far), it keeps the contrast only.
    const Color danger = hueText(r.error.text);
    const Color onSurface = text(r.text);
    std::vector<Color> focusGrounds;
    std::ranges::transform(grounds, std::back_inserter(focusGrounds), rounded);
    const auto apart = [&](Color c) {
        const Color shown = rounded(c);
        return readableOn(shown, focusGrounds, HintContrast) && difference(shown, rounded(accent)) >= FocusDistance
            && difference(shown, rounded(danger)) >= FocusDistance;
    };
    const auto shiftUntil = [&](Color from, Color toward) -> std::optional<Color> {
        if (apart(from))
            return from;
        if (!apart(toward))
            return std::nullopt;
        double low = 0;
        double high = 1;
        for (int step = 0; step < 12; ++step) {
            const double middle = (low + high) / 2;
            (apart(mix(from, toward, middle)) ? high : low) = middle;
        }
        return mix(from, toward, high);
    };
    Color focus = hueText(r.focus, HintContrast);
    if (const auto shifted = shiftUntil(focus, onSurface))
        focus = *shifted;
    else if (const auto towardFar = shiftUntil(focus, far))
        focus = *towardFar;
    // The spectrum: the cyan, blue, magenta and red of the theme, as the
    // brand spectrum is cyan, blue, purple and rose.
    const Color stops[] = {focus, accent, hueText(r.violet, HintContrast), hueText(r.error.text, HintContrast)};
    QVariantMap palette{{QStringLiteral("background"), hex(bg)},
                        {QStringLiteral("surface_variant"), hex(g.track)},
                        {QStringLiteral("primary"), hex(accent)},
                        {QStringLiteral("on_primary"), hex(inkOn(accent, bg, fg, true))},
                        {QStringLiteral("secondary"), hex(focus)},
                        {QStringLiteral("tertiary"), hex(stops[2])},
                        {QStringLiteral("focus"), hex(focus)},
                        {QStringLiteral("danger"), hex(danger)},
                        {QStringLiteral("success"), hex(hueText(r.done.text))},
                        {QStringLiteral("warning"), hex(hueText(r.blocked.text))},
                        {QStringLiteral("on_surface"), hex(onSurface)},
                        {QStringLiteral("on_surface_variant"), hex(text(r.textMuted))},
                        {QStringLiteral("line"), hex(r.border)},
                        {QStringLiteral("hover"), hexWithAlpha(r.foreground, HoverAlpha)},
                        {QStringLiteral("shade"), hexWithAlpha(r.background, ShadeAlpha)}};
    for (int i = 0; i < 4; ++i)
        palette.insert(QStringLiteral("brand_stop_%1").arg(i), hex(stops[i]));
    // The mode of the roles: Theme reads the role names of this mode, also
    // for a mid-gray background that its luminance rule would call dark.
    palette.insert(QStringLiteral("dark"), r.dark);
    // The grounds under the roles that Theme reads in this mode, and the
    // other containers in the order of Material.
    if (r.dark) {
        palette.insert(QStringLiteral("surface_container_low"), hex(g.desktop));
        palette.insert(QStringLiteral("surface_container"), hex(g.sidebar));
        palette.insert(QStringLiteral("surface_container_high"), hex(g.surface));
        palette.insert(QStringLiteral("surface_container_highest"), hex(g.card));
        palette.insert(QStringLiteral("surface_bright"), hex(g.field));
        palette.insert(QStringLiteral("surface"), hex(bg));
        palette.insert(QStringLiteral("surface_dim"), hex(bg));
        palette.insert(QStringLiteral("surface_container_lowest"), hex(bg));
    } else {
        palette.insert(QStringLiteral("surface_dim"), hex(g.desktop));
        palette.insert(QStringLiteral("surface_container_high"), hex(g.sidebar));
        palette.insert(QStringLiteral("surface_container"), hex(g.surface));
        palette.insert(QStringLiteral("surface"), hex(g.card));
        palette.insert(QStringLiteral("surface_container_highest"), hex(g.field));
        palette.insert(QStringLiteral("surface_bright"), hex(g.card));
        palette.insert(QStringLiteral("surface_container_low"), hex(g.card));
        palette.insert(QStringLiteral("surface_container_lowest"), hex(g.card));
    }
    return palette;
}

} // namespace Afterglow::ThemeRoles
