// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <AfterglowRender/DesktopFontRendering.h>

#include <fontconfig/fontconfig.h>

#include <memory>

namespace AfterglowRender {

namespace {

template<auto Destroy>
struct Deleter
{
    template<typename T>
    void operator()(T* object) const
    {
        Destroy(object);
    }
};

using Config = std::unique_ptr<FcConfig, Deleter<FcConfigDestroy>>;
using Pattern = std::unique_ptr<FcPattern, Deleter<FcPatternDestroy>>;

} // namespace

DesktopFontRendering desktopFontRendering()
{
    const Config config(FcInitLoadConfig());
    const Pattern wanted(FcPatternCreate());
    const Pattern font(FcPatternCreate());
    if (!config || !wanted || !font) {
        return {};
    }
    FcPatternAddString(wanted.get(), FC_FAMILY, reinterpret_cast<const FcChar8*>("monospace"));
    // No FcDefaultSubstitute(): it gives values that nobody set, such as full hinting.
    FcConfigSubstitute(config.get(), wanted.get(), FcMatchPattern);
    // Desktops write their rules for the found font, so apply those too. The first pass adds many families, and a rule
    // for one of them is not the setting of the desktop. So the font has a name that no rule has.
    FcPatternDel(wanted.get(), FC_FAMILY);
    FcPatternAddString(wanted.get(), FC_FAMILY, reinterpret_cast<const FcChar8*>("Font without a rule"));
    const Pattern used(FcFontRenderPrepare(config.get(), wanted.get(), font.get()));
    if (!used) {
        return {};
    }

    DesktopFontRendering out;
    FcBool on = FcTrue;
    int value = 0;
    if (FcPatternGetInteger(used.get(), FC_HINT_STYLE, 0, &value) == FcResultMatch) {
        out.hinting = value == FC_HINT_NONE ? Hinting::None : value == FC_HINT_SLIGHT ? Hinting::Light : Hinting::Full;
    }
    if (FcPatternGetBool(used.get(), FC_HINTING, 0, &on) == FcResultMatch && !on) {
        out.hinting = Hinting::None;
    }
    // Afterglow has no vertical stripes, so a vertical order gives gray edges.
    if (FcPatternGetInteger(used.get(), FC_RGBA, 0, &value) == FcResultMatch && value != FC_RGBA_UNKNOWN) {
        out.antialiasing = value == FC_RGBA_RGB ? Antialiasing::Rgb
            : value == FC_RGBA_BGR              ? Antialiasing::Bgr
                                                : Antialiasing::Grayscale;
    }
    if (FcPatternGetBool(used.get(), FC_ANTIALIAS, 0, &on) == FcResultMatch && !on) {
        out.antialiasing = Antialiasing::None;
    }
    return out;
}

} // namespace AfterglowRender
