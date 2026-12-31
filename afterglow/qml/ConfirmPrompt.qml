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
    readonly property var processes: spec.processes || []

    // Called by Chrome.qml when this is the topmost open overlay.
    function takeFocus(): void {
        card.forceActiveFocus();
    }

    DialogScrim {
        shown: prompt.visible
        panels: [card]
        onDismissed: prompt.controller.answerConfirm(false)
    }

    DialogCard {
        id: card

        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.min(Math.round(parent.height * (prompt.processes.length > 0 ? 0.11 : 0.14)), Math.max(Metrics.space16, (parent.height - height) / 2))
        width: Math.min(prompt.processes.length > 0 ? 460 : 440, parent.width - 2 * Metrics.space16)
        title: prompt.spec.heading || ""
        text: prompt.spec.body || ""
        acceptText: prompt.spec.accept || qsTr("OK")
        rejectText: qsTr("Cancel")
        extraText: prompt.spec.extra || ""
        defaultAnswer: "accept"
        onAccepted: prompt.controller.answerConfirm(true)
        onRejected: prompt.controller.answerConfirm(false)
        onExtraClicked: prompt.controller.answerConfirmExtra()

        // Active command list for scoped single-pane or multi-pane tab close dialogs.
        Rectangle {
            objectName: "confirmProcesses"
            width: parent.width
            height: processCol.implicitHeight + 2 * Metrics.space8
            visible: prompt.processes.length > 0
            radius: Metrics.radiusControl
            color: Theme.field

            Column {
                id: processCol

                x: Metrics.space10
                y: Metrics.space8
                width: parent.width - 2 * Metrics.space10
                spacing: Metrics.space6

                Repeater {
                    model: prompt.processes

                    Item {
                        id: procRow

                        required property var modelData

                        width: parent.width
                        height: Math.max(Metrics.space20, Metrics.lineLabel)

                        Row {
                            anchors.left: parent.left
                            anchors.right: procDetail.left
                            anchors.rightMargin: Metrics.space8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: Metrics.space8
                            clip: true

                            StatusMark {
                                id: procStatus

                                visible: (procRow.modelData.status ?? "") !== ""
                                anchors.verticalCenter: parent.verticalCenter
                                status: procRow.modelData.status ?? ""
                            }

                            Icon {
                                id: procIcon

                                visible: (procRow.modelData.status ?? "") === ""
                                anchors.verticalCenter: parent.verticalCenter
                                name: "terminal"
                                size: Metrics.space12
                                color: Theme.muted
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, Math.max(0, parent.width - (procStatus.visible ? procStatus.width : procIcon.width) - Metrics.space8))
                                maximumLineCount: 1
                                elide: Text.ElideRight
                                text: procRow.modelData.command ?? ""
                                textFormat: Text.PlainText
                                color: procRow.modelData.active === true ? Theme.text : Theme.muted
                                font.family: Metrics.fontMono
                                font.pixelSize: Metrics.textLabel
                                font.weight: procRow.modelData.active === true ? Metrics.weightStrongMono : Metrics.weightBody
                            }
                        }

                        Text {
                            id: procDetail

                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, Math.round(procRow.width * 0.45))
                            maximumLineCount: 1
                            elide: Text.ElideMiddle
                            text: procRow.modelData.detail ?? ""
                            textFormat: Text.PlainText
                            color: Theme.muted
                            font.family: Metrics.fontUi
                            font.pixelSize: Metrics.textCaption
                            font.weight: Metrics.weightBody
                        }
                    }
                }
            }
        }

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
