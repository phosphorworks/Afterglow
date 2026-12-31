// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Dialogs

// The folder dialog of the desktop, made at the first use. `picked` has the path of a folder on this computer.
Loader {
    id: root

    required property AfterglowPage page
    required property string title

    signal picked(string path)

    // Starts at the folder `path`, or at the home folder when there is none.
    function open(path: string): void {
        active = true;
        const dialog = item as FolderDialog;
        dialog.currentFolder = page.controller.folderUrl(path);
        dialog.open();
    }

    active: false
    visible: false
    sourceComponent: FolderDialog {
        objectName: "folderDialog"
        title: root.title
        onAccepted: {
            const path = root.page.controller.folderPath(selectedFolder);
            if (path !== "")
                root.picked(path);
        }
    }
}
