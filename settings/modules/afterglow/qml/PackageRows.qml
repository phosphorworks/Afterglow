// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The script packages of this computer, each with its switch. One that asks for permissions turns on only after the
// answer to a question.
Column {
    id: root

    required property AfterglowPage page
    readonly property string anchor: "scriptsPackages"

    width: parent?.width ?? 0

    // Without a package there is no row, and then the search shows the group.
    Component.onCompleted: page.registerSearchAnchor(anchor, page.controller.packages.length > 0 ? root : root.parent)

    // A number, so that a change keeps the rows and the keyboard in them.
    Repeater {
        model: root.page.controller.packages.length

        SettingRow {
            id: row

            required property int index
            readonly property var entry: root.page.controller.packages[index] ?? {
                "id": "",
                "name": "",
                "on": false,
                "permissions": []
            }

            objectName: "package_" + entry.id
            text: entry.name

            Style.Switch {
                checked: row.entry.on
                Accessible.name: row.text
                onToggled: {
                    const on = checked;
                    checked = Qt.binding(() => row.entry.on);
                    if (on && row.entry.permissions.length > 0)
                        question.ask(row.entry);
                    else
                        root.page.controller.setPackage(row.entry.id, on, []);
                }
            }
        }
    }

    PackageQuestion {
        id: question

        onAccepted: root.page.controller.setPackage(entry.id, true, entry.permissions.map(permission => permission.name))
    }
}
