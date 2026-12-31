// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Style as Style

// A setting that a dialog changes.
PageRow {
    id: root

    signal edit

    Style.Button {
        text: qsTr("Edit")
        Accessible.name: qsTr("%1, %2").arg(root.label).arg(text)
        onClicked: root.edit()
    }
}
