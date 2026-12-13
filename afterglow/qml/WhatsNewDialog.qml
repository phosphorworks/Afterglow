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

    Scrim {
        controller: dialog.controller
        onDismissed: dialog.controller.closeWhatsNew()
    }

    DialogCard {
        id: card

        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(parent.height * 0.08)
        width: Math.min(600, parent.width - 2 * Metrics.space16)
        title: qsTr("What is new")
        acceptText: qsTr("Close")
        rejectText: ""
        defaultAnswer: "accept"
        onAccepted: dialog.controller.closeWhatsNew()
        onRejected: dialog.controller.closeWhatsNew()

        ReleaseNotes {
            width: parent.width
            height: Math.max(160, Math.min(420, dialog.height - 220))
            releases: dialog.spec.releases || []
            failed: dialog.spec.failed === true
            onIssueActivated: number => dialog.controller.openWhatsNewIssue(number)
        }
    }
}
