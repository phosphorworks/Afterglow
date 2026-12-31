.pragma library

// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Qt names a family of two foundries "Name [Foundry]" for each of them. Fontconfig, which Afterglow asks, knows only
// "Name".
function withoutFoundries(options) {
    const seen = new Set();
    return options.map(option => {
        const name = option.value.replace(/ \[[^\[\]]*\]$/, "");
        return name === option.value ? option : {
            "value": name,
            "text": option.text.replace(option.value, name)
        };
    }).filter(option => !seen.has(option.value) && seen.add(option.value));
}
