// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// Release notes dialog, opened from the update toast or the command palette.
Item {
    id: dialog

    required property QtObject controller
    readonly property var spec: controller.whatsNewDialog

    // Called by Chrome.qml when this is the topmost open overlay.
    function takeFocus(): void {
        card.forceActiveFocus();
    }

    DialogScrim {
        shown: true
        panels: [card]
        onDismissed: dialog.controller.closeWhatsNew()
    }

    DialogCard {
        id: card

        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.min(Math.round(parent.height * 0.08), Math.max(Metrics.space16, Math.round((parent.height - height) / 2)))
        width: Math.max(0, Math.min(600, parent.width - 2 * Metrics.space16))
        title: qsTr("What is new")
        acceptText: qsTr("Close")
        rejectText: ""
        defaultAnswer: "accept"
        onAccepted: dialog.controller.closeWhatsNew()
        onRejected: dialog.controller.closeWhatsNew()

        // The card has the focus after the dialog opens, so the release notes get the keys that scroll them from it.
        Keys.forwardTo: [notes]

        Item {
            width: parent.width
            height: notes.height

            // Keep Return/Enter inside the search field from closing the dialog.
            // Issue links handle Return/Enter on themselves before propagation.
            // Not in the release notes: they also get the keys of the card, where Return closes the dialog.
            Keys.onReturnPressed: event => {
                event.accepted = true;
            }
            Keys.onEnterPressed: event => {
                event.accepted = true;
            }

            ReleaseNotes {
                id: notes

                width: parent.width
                height: failed ? Math.max(Metrics.listRowHeight, 2 * Metrics.lineBody + 2 * Metrics.space12) : Math.max(0, Math.min(420, dialog.height - 220))
                releases: dialog.spec.releases || []
                failed: dialog.spec.failed === true
                onIssueActivated: number => dialog.controller.openWhatsNewIssue(number)
            }
        }
    }
}
