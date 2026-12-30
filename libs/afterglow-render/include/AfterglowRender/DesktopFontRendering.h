// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <AfterglowRender/FontSet.h>

#include <optional>

namespace AfterglowRender {

/// How the desktop draws text, from the configuration of fontconfig. A value that it does not set is empty.
struct DesktopFontRendering
{
    std::optional<Hinting> hinting;
    std::optional<Antialiasing> antialiasing;
};

/// Reads the configuration files again at each call, so it finds a change that fontconfig itself sees only later. It
/// scans no fonts.
[[nodiscard]] AFTERGLOWRENDER_EXPORT DesktopFontRendering desktopFontRendering();

} // namespace AfterglowRender
