// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The path of a folder, or of a file with `isFile`, as a text or from the dialog of the desktop. `placeholder` tells
// what an empty path does.
PageRow {
    id: root

    property alias placeholder: field.placeholderText
    property alias isFile: picker.isFile

    Row {
        spacing: Metrics.space8

        ValueField {
            id: field

            anchors.verticalCenter: parent.verticalCenter
            row: root
            reason: qsTr("Use a path that starts with / or ~/")
        }

        Style.Button {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Browse")
            Accessible.name: qsTr("%1, %2").arg(text).arg(root.label)
            onClicked: picker.open(root.value)
        }
    }

    PathPicker {
        id: picker

        page: root.page
        title: root.text
        onPicked: path => root.write(path)
    }
}
