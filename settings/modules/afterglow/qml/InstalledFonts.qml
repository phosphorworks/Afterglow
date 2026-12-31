// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import org.phosphor.control as PhosphorControl
import "Fonts.js" as Fonts

// The installed fonts, with the names that Afterglow finds them by: `families`, each { value, text }.
//
// Only fonts that Afterglow can draw are in it, and for text only the ones with letters. `storedValue` and the entry
// of `defaultText` are always in it.
PhosphorControl.FontFamilies {
    id: root

    required property var controller
    property bool isForText: false
    readonly property var families: {
        // Before `options`, which changes with it: at the start, the read of a property can set it.
        const stored = root.storedValue;
        const usable = new Set(root.controller.drawableFonts(root.isForText));
        return Fonts.withoutFoundries(root.options).filter(font => ["", stored].includes(font.value) || usable.has(font.value));
    }
}
