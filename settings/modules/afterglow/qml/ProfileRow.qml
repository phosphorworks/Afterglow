// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// A profile, or none. A name without a file shows as it is, because the file can come later.
PageRow {
    id: root

    // Whether the row also has the button for the files of the profiles.
    property bool canEdit: false
    property bool hasFailed: false

    Row {
        spacing: Metrics.space8

        ValueList {
            anchors.verticalCenter: parent.verticalCenter
            options: [
                {
                    "value": "",
                    "text": qsTr("None")
                }
            ].concat(root.page.controller.profiles.map(name => ({
                        "value": name,
                        "text": name
                    })))
            value: root.value
            maximumWidth: root.width * 0.6
            Accessible.name: root.label
            onPicked: picked => root.write(picked)
        }

        Style.Button {
            objectName: "editProfiles"
            anchors.verticalCenter: parent.verticalCenter
            visible: root.canEdit
            text: qsTr("Edit profiles")
            Accessible.name: qsTr("%1, %2").arg(root.label).arg(text)
            onClicked: root.hasFailed = !root.page.controller.openProfiles()
        }
    }
}
