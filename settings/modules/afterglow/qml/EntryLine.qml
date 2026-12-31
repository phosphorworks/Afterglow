// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// A line of an EntriesDialog: the fields of its entry, and the button that removes it.
Column {
    id: root

    required property int index
    required property EntriesDialog dialog
    required property string removeText
    readonly property var entry: dialog.entries[index] ?? dialog.blank
    readonly property var problems: dialog.problems[index] ?? {}
    // The box with the reason of a mistake is over the dialog, and the list does not cut it.
    readonly property bool isInView: dialog.list.shows(y, height)
    // The room for the fields and the spaces between them.
    readonly property real room: width - remove.width - Metrics.space8
    default property alias fields: fields.data

    function focusRemove(): void {
        remove.forceActiveFocus(Qt.TabFocusReason);
    }

    width: parent?.width ?? 0

    Row {
        spacing: Metrics.space8

        Row {
            id: fields

            spacing: Metrics.space8
        }

        IconButton {
            id: remove

            objectName: "removeEntry" + root.index
            anchors.verticalCenter: parent.verticalCenter
            iconName: "close"
            text: root.removeText
            onClicked: root.dialog.remove(root.index)
        }
    }

    // The place for the box of a field with the cause of a mistake.
    Item {
        width: 1
        height: Metrics.controlHeight + Metrics.space8
        visible: Object.keys(root.problems).length > 0
    }
}
