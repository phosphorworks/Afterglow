// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

Item {
    id: commandPalette

    required property QtObject controller

    readonly property var matches: {
        const words = palette.query.toLowerCase().split(/\s+/).filter(w => w.length > 0);
        if (words.length === 0)
            return controller.actions;
        return controller.actions.filter(a => {
            const t = (a.title || a.text || "").toLowerCase();
            return words.every(w => t.includes(w));
        }).map(a => {
            // The characters of each word where it first shows in the title.
            const title = a.title || a.text || "";
            const t = title.toLowerCase();
            const seen = new Set();
            if (t.length === title.length) {
                for (const w of words) {
                    const at = t.indexOf(w);
                    if (at >= 0) {
                        for (let i = 0; i < w.length; ++i)
                            seen.add(at + i);
                    }
                }
            }
            return Object.assign({}, a, {
                marks: Array.from(seen).sort((x, y) => x - y)
            });
        });
    }

    // The command that the typed text means: the one with that name, else the first whose name starts with it,
    // else the first. The list keeps its order. A script command also has its name without the script's id.
    readonly property int bestMatch: {
        const plain = text => text.toLowerCase().replace(/…\s*$/, "").trim().replace(/\s+/g, " ");
        const typed = plain(palette.query);
        const names = matches.map(a => [plain(a.title || a.text || ""), plain(a.name || "")]);
        const exact = names.findIndex(of => of.includes(typed));
        return Math.max(0, exact >= 0 ? exact : names.findIndex(of => of.some(name => name.startsWith(typed))));
    }

    function syncVisibility() {
        if (visible) {
            palette.query = "";
            palette.current = 0;
        }
    }

    function takeFocus() {
        palette.takeFocus();
    }

    onVisibleChanged: syncVisibility()
    Component.onCompleted: Qt.callLater(syncVisibility)

    function run(index: int) {
        if (index >= 0 && index < matches.length)
            controller.runAction(matches[index].id);
    }

    DialogScrim {
        id: scrim

        shown: commandPalette.visible
        panels: [panel]
        onDismissed: commandPalette.controller.paletteOpen = false
    }

    // The same surface as the launcher of the shell.
    Surface {
        id: panel
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(parent.height * 0.1)
        width: Math.max(0, Math.min(520, parent.width - 2 * Metrics.space16))
        height: Math.max(0, Math.min(palette.implicitHeight + 2 * padding, parent.height - y - Metrics.space16))
        color: Theme.card
        clip: true

        Palette {
            id: palette
            width: parent.width
            height: parent.height
            rows: 6
            placeholderText: qsTr("Command")
            accessibleName: qsTr("Command palette")
            model: commandPalette.matches
            bestMatch: commandPalette.bestMatch
            onActivated: index => commandPalette.run(index)
            onDismissed: commandPalette.controller.paletteOpen = false
        }

        // The click that closes the menu of the field does not run a command.
        MouseArea {
            anchors.fill: palette
            enabled: scrim.popupOpen
        }
    }
}
