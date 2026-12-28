// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

// Asks before a paste that holds a line end when the program has no
// bracketed paste, because the shell then runs each line as it arrives.
// Return pastes only while the card itself has the focus: a focused button
// answers for itself, and Return in the preview does nothing.
Item {
    id: confirm

    required property QtObject controller

    // Called by Chrome.qml when this is the topmost open overlay.
    function takeFocus(): void {
        card.forceActiveFocus();
    }

    DialogScrim {
        shown: confirm.visible
        panels: [card]
        onDismissed: confirm.controller.answerPaste(false)
    }

    DialogCard {
        id: card

        anchors.centerIn: parent
        width: Math.min(520, parent.width - 2 * Metrics.space16)
        title: confirm.controller.pasteLines === 1 ? qsTr("Paste 1 line?") : qsTr("Paste %1 lines?").arg(confirm.controller.pasteLines)
        text: qsTr("The program does not expect a paste, so each line runs when it arrives.")
        acceptText: qsTr("Paste")
        rejectText: qsTr("Cancel")
        defaultAnswer: "accept"
        onAccepted: confirm.controller.answerPaste(true)
        onRejected: confirm.controller.answerPaste(false)

        Rectangle {
            width: parent.width
            height: Math.min(Math.max(preview.implicitHeight, Metrics.listRowHeight), 160)
            radius: Metrics.radiusControl
            color: Theme.field
            clip: true

            QQC.ScrollView {
                anchors.fill: parent
                clip: true

                QQC.TextArea {
                    id: preview

                    width: parent.width
                    text: confirm.controller.pastePreview
                    textFormat: TextEdit.PlainText
                    font.family: Metrics.fontMono
                    font.pixelSize: Metrics.textLabel
                    font.weight: Metrics.weightBody
                    color: Theme.text
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.NoWrap
                    padding: Metrics.space10
                    background: null
                    // The menu of the design, as in the other fields.
                    QQC.ContextMenu.menu: null
                    QQC.ContextMenu.onRequested: position => previewMenu.open(position)
                    Keys.onReturnPressed: event => {
                        event.accepted = true;
                    }
                    Keys.onEnterPressed: event => {
                        event.accepted = true;
                    }

                    FieldMenu {
                        id: previewMenu

                        editor: preview
                    }
                }
            }
        }

        InlineMessage {
            width: parent.width
            visible: confirm.controller.pasteHiddenBytes > 0
            text: confirm.controller.pasteHiddenBytes === 1 ? qsTr("The preview leaves out 1 more byte.") : qsTr("The preview leaves out %1 more bytes.").arg(confirm.controller.pasteHiddenBytes)
        }
    }
}
