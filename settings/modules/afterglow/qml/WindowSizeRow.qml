// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The size of a new window. The row has two settings, and its reset button resets both.
SettingRow {
    id: root

    required property AfterglowPage page
    readonly property list<string> _settings: ["windowInitialColumns", "windowInitialRows"]

    text: qsTr("Size")
    modified: _settings.some(anchor => page.controller.customized.includes(anchor))
    onReset: page.controller.resetAnchors(_settings)
    Component.onCompleted: _settings.forEach(anchor => page.registerSearchAnchor(anchor, root))

    Row {
        spacing: Metrics.space8

        NumberBox {
            objectName: "columns"
            lowest: 10
            highest: 1000
            number: root.page.controller.values["windowInitialColumns"]
            suffix: qsTr("columns")
            Accessible.name: qsTr("%1, %2").arg(root.text).arg(qsTr("Columns"))
            onWritten: number => root.page.controller.values["windowInitialColumns"] = number
        }

        NumberBox {
            objectName: "rows"
            lowest: 4
            highest: 500
            number: root.page.controller.values["windowInitialRows"]
            suffix: qsTr("rows")
            Accessible.name: qsTr("%1, %2").arg(root.text).arg(qsTr("Rows"))
            onWritten: number => root.page.controller.values["windowInitialRows"] = number
        }
    }
}
