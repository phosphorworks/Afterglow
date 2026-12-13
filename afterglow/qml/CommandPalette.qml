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
        });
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

    Scrim {
        controller: commandPalette.controller
        onDismissed: commandPalette.controller.paletteOpen = false
    }

    Surface {
        id: panel
        anchors.centerIn: parent
        width: Math.max(0, Math.min(544, parent.width - 2 * Metrics.space16))
        height: Math.max(0, Math.min(palette.implicitHeight + 2 * padding, parent.height - 2 * Metrics.space16))
        padding: Metrics.pad
        radius: Metrics.radiusSurface
        clip: true

        Palette {
            id: palette
            width: parent.width
            height: parent.height
            placeholderText: qsTr("Type a command")
            model: commandPalette.matches
            onActivated: index => commandPalette.run(index)
            onDismissed: commandPalette.controller.paletteOpen = false
        }
    }
}
