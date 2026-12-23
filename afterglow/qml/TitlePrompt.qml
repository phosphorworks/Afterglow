// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

Item {
    id: prompt

    required property QtObject controller

    function syncVisibility(): void {
        if (visible) {
            input.text = controller.titlePrompt.text || "";
            input.selectAll();
        }
    }

    function takeFocus(): void {
        input.forceActiveFocus();
    }

    onVisibleChanged: syncVisibility()
    Component.onCompleted: Qt.callLater(syncVisibility)

    // A second request while the prompt is open (a script renames another
    // tab) changes the target: show that target title, not the old text.
    Connections {
        target: prompt.controller
        function onTitlePromptChanged(): void {
            if (prompt.visible && prompt.controller.titlePrompt.open === true)
                prompt.syncVisibility();
        }
    }

    Scrim {
        anchors.fill: parent
        shown: prompt.visible
        dismissOnEscape: false
        onDismissed: prompt.controller.cancelTitle()
    }

    MouseArea {
        anchors.fill: card
        acceptedButtons: Qt.AllButtons
    }

    DialogCard {
        id: card

        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(parent.height * 0.14)
        width: Math.min(440, parent.width - 2 * Metrics.space16)
        title: prompt.controller.titlePrompt.heading || ""
        acceptText: qsTr("Save")
        rejectText: qsTr("Cancel")
        defaultAnswer: "accept"
        onAccepted: prompt.controller.answerTitle(input.text)
        onRejected: prompt.controller.cancelTitle()

        QQC.TextField {
            id: input

            width: parent.width
            placeholderText: qsTr("Empty follows the program title")
            Accessible.name: prompt.controller.titlePrompt.heading || qsTr("Title")
            selectByMouse: true
            // Never cut the current title, which a script may have set longer.
            maximumLength: Math.max(256, (prompt.controller.titlePrompt.text || "").length)
            onAccepted: prompt.controller.answerTitle(text)
            Keys.onEscapePressed: prompt.controller.cancelTitle()
        }
    }
}
