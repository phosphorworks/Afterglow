// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The dimmed backdrop behind a dialog. A left click beside the panels dismisses
// the dialog. A click on a panel that no control takes, and each other button,
// does nothing: a click on a title must not drop a typed text.
Scrim {
    id: scrim

    // The surfaces of the dialog, which lie above this backdrop.
    required property list<Item> panels

    anchors.fill: parent
    dismissOnClick: false
    // The dialog has the focus, and answers Escape.
    dismissOnEscape: false

    MouseArea {
        property bool pressedBeside: false

        function isBeside(x: real, y: real): bool {
            for (const panel of scrim.panels) {
                if (panel.visible && panel.contains(mapToItem(panel, x, y)))
                    return false;
            }
            return true;
        }

        anchors.fill: parent
        // The click has only the position of the release.
        onPressed: mouse => pressedBeside = isBeside(mouse.x, mouse.y)
        onClicked: mouse => {
            if (pressedBeside && isBeside(mouse.x, mouse.y))
                scrim.dismissed();
        }
    }
}
