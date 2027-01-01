// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import Phosphor.Design

// The question before a script package turns on: its permissions, each with the reason that the package gives. A
// package asks for something, so the safe answer is "Cancel". `entry` is the package as the question shows it, so the
// user approves nothing else.
PageDialog {
    id: root

    property var entry: ({
            "name": "",
            "permissions": [],
            "warnings": []
        })
    readonly property int _newCount: entry.permissions.filter(permission => permission.isNew).length

    function _spoken(permission: var): string {
        return (permission.isNew ? qsTr("%1, new. %2") : qsTr("%1. %2")).arg(permission.text).arg(permission.reason);
    }
    function ask(entry: var): void {
        root.entry = entry;
        open();
    }

    cardWidth: 520
    defaultAnswer: "reject"
    title: qsTr("Turn on %1?").arg(entry.name)
    text: _newCount === 0 ? qsTr("The package asks for these permissions.") : _newCount === 1 ? qsTr("The new version asks for one more permission.") : qsTr("The new version asks for %n more permissions.", "", _newCount)
    acceptText: qsTr("Allow")
    details: entry.permissions.map(permission => _spoken(permission)).concat(entry.warnings).join("\n")

    // A long list scrolls, so the warnings stay in view.
    DialogList {
        id: list

        objectName: "packagePermissions"
        maximumHeight: Math.min(440, root.listHeight - warnings.height)
        spacing: Metrics.space12
        activeFocusOnTab: scrolls
        Accessible.role: Accessible.List
        Accessible.name: root.text
        Keys.onUpPressed: scrollBy(-Metrics.rowHeight)
        Keys.onDownPressed: scrollBy(Metrics.rowHeight)

        Repeater {
            model: root.entry.permissions

            Column {
                id: permission

                required property var modelData

                objectName: "permission_" + modelData.name
                width: parent.width
                spacing: Metrics.space2

                Accessible.role: Accessible.StaticText
                Accessible.name: root._spoken(modelData)

                Row {
                    spacing: Metrics.space8

                    Text {
                        width: Math.min(implicitWidth, permission.width - (fresh.visible ? fresh.width + parent.spacing : 0))
                        wrapMode: Text.Wrap
                        text: permission.modelData.text
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.family: Metrics.fontUi
                        font.pixelSize: Metrics.textBody
                        font.weight: Metrics.weightStrong
                    }

                    Chip {
                        id: fresh

                        anchors.verticalCenter: parent.verticalCenter
                        visible: permission.modelData.isNew
                        text: qsTr("New")
                    }
                }

                Text {
                    width: parent.width
                    text: permission.modelData.reason
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Theme.muted
                    font.family: Metrics.fontUi
                    font.pixelSize: Metrics.textLabel
                    font.weight: Metrics.weightBody
                }
            }
        }
    }

    Column {
        id: warnings

        width: parent.width
        visible: root.entry.warnings.length > 0
        spacing: Metrics.gapLoose

        Repeater {
            model: root.entry.warnings

            InlineMessage {
                required property string modelData

                width: parent.width
                kind: "warning"
                text: modelData
            }
        }
    }
}
