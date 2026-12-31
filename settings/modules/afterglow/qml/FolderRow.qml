// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Dialogs

// The folder where a new shell starts. The file can have a path of the user, and the row shows it as it is, also when
// the folder does not exist.
PageRow {
    id: root

    readonly property string _path: root.value === "" ? "inherit" : root.value

    function _select(): void {
        loader.active = true;
        const dialog = loader.item as FolderDialog;
        dialog.currentFolder = root.page.controller.folderUrl(root._path);
        dialog.open();
    }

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
                root._select();
            else
                root.write(picked);
        }
    }

    // Made at the first use.
    Loader {
        id: loader

        active: false
        visible: false
        sourceComponent: FolderDialog {
            objectName: "folderDialog"
            title: root.text
            onAccepted: {
                const path = root.page.controller.folderPath(selectedFolder);
                if (path !== "")
                    root.write(path);
            }
        }
    }
}
