// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// Asks to go ahead with something, such as closing a tab with running jobs
// or opening an external link. Return accepts only while the card itself has
// the focus; Return on a focused Cancel button cancels.
Item {
    id: prompt

    required property QtObject controller
    readonly property var spec: controller.confirmPrompt
    readonly property string previewText: spec.preview || ""

    // Called by Chrome.qml when this is the topmost open overlay.
    function takeFocus(): void {
        card.forceActiveFocus();
    }

    Scrim {
        anchors.fill: parent
        shown: prompt.visible
        dismissOnEscape: false
        onDismissed: prompt.controller.answerConfirm(false)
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
        title: prompt.spec.heading || ""
        text: prompt.spec.body || ""
        acceptText: prompt.spec.accept || qsTr("OK")
        rejectText: qsTr("Cancel")
        defaultAnswer: "accept"
        onAccepted: prompt.controller.answerConfirm(true)
        onRejected: prompt.controller.answerConfirm(false)

        Rectangle {
            width: parent.width
            height: preview.implicitHeight + 2 * Metrics.space10
            visible: prompt.previewText.length > 0
            radius: Metrics.radiusControl
            color: Theme.field

            Text {
                id: preview

                x: Metrics.space12
                y: Metrics.space10
                width: parent.width - 2 * Metrics.space12
                text: prompt.previewText
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: Theme.text
                font.family: Metrics.fontMono
                font.pixelSize: Metrics.textLabel
                font.weight: Metrics.weightBody
                lineHeight: Metrics.lineBody
                lineHeightMode: Text.FixedHeight
            }
        }
    }
}
