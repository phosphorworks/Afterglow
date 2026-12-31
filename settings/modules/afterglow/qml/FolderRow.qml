// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// The folder where a new shell starts. The file can have a path of the user, and the row shows it as it is, also when
// the folder does not exist.
PageRow {
    id: root

    readonly property string _path: root.value === "" ? "inherit" : root.value

    ValueList {
        options: [
            {
                "value": "inherit",
                "text": qsTr("Same as current pane")
            },
            {
                "value": "home",
                "text": qsTr("Home")
            },
            {
                "value": null,
                "text": qsTr("Select folder…")
            }
        ]
        value: root._path
        maximumWidth: root.width * 0.6
        Accessible.name: root.label
        // The end of a path tells more than its middle.
        Component.onCompleted: (contentItem as Text).elide = Text.ElideMiddle
        onPicked: picked => {
            if (picked === null)
                picker.open(root._path);
            else
                root.write(picked);
        }
    }

    FolderPicker {
        id: picker

        page: root.page
        title: root.text
        onPicked: path => root.write(path)
    }
}
