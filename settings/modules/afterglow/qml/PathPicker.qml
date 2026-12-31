// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Dialogs

// The dialog of the desktop for a folder, or for a file with `isFile`. It is made at the first use. `picked` has a path
// on this computer.
Loader {
    id: root

    required property AfterglowPage page
    required property string title
    property bool isFile: false

    signal picked(string path)

    // Starts at the folder `path` or at the folder of the file `path`. Without one it starts at the home folder.
    function open(path: string): void {
        active = true;
        if (isFile) {
            const files = item as FileDialog;
            files.currentFolder = page.controller.folderUrl(path.slice(0, path.lastIndexOf("/") + 1));
            files.open();
        } else {
            const folders = item as FolderDialog;
            folders.currentFolder = page.controller.folderUrl(path);
            folders.open();
        }
    }
    function _pick(url: url): void {
        const path = page.controller.localPath(url);
        if (path !== "")
            picked(path);
    }

    active: false
    visible: false
    sourceComponent: isFile ? file : folder

    Component {
        id: file

        FileDialog {
            objectName: "fileDialog"
            title: root.title
            onAccepted: root._pick(selectedFile)
        }
    }

    Component {
        id: folder

        FolderDialog {
            objectName: "folderDialog"
            title: root.title
            onAccepted: root._pick(selectedFolder)
        }
    }
}
