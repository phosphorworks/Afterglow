// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

// The dimmed backdrop behind a dialog. A left click beside the panels dismisses
// the dialog. A click on a panel that no control takes, and each other button,
// does nothing: a click on a title must not drop a typed text. A click that closes
// the menu of a text field only closes the menu.
Scrim {
    id: scrim

    // The surfaces of the dialog, which lie above this backdrop.
    required property list<Item> panels
    // A popup shows, for example the menu of a text field. Qt closes it before the press beside it comes to the
    // item below, so this stays true for that press.
    property bool popupOpen: false

    function popupIsClosed(): void {
        popupOpen = beside.QQC.Overlay.overlay?.visible ?? false;
    }

    anchors.fill: parent
    dismissOnClick: false
    // The dialog has the focus, and answers Escape.
    dismissOnEscape: false

    MouseArea {
        id: beside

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
        onPressed: mouse => pressedBeside = !scrim.popupOpen && isBeside(mouse.x, mouse.y)
        onClicked: mouse => {
            if (pressedBeside && isBeside(mouse.x, mouse.y))
                scrim.dismissed();
        }
    }

    Connections {
        target: beside.QQC.Overlay.overlay
        function onVisibleChanged(): void {
            if (beside.QQC.Overlay.overlay.visible)
                scrim.popupOpen = true;
            else
                Qt.callLater(scrim.popupIsClosed);
        }
    }
}
