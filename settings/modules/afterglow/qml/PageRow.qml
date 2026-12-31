// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// A row for the setting at `anchor`. Its control shows `value`, and calls write() when the user changes it. Nothing
// else writes, so a value that the control cannot show exactly stays in the file as it is.
SettingRow {
    id: root

    required property AfterglowPage page
    required property string anchor
    // The setting that the row is a part of, for a screen reader.
    property string group
    readonly property string label: group === "" ? text : qsTr("%1, %2").arg(group).arg(text)
    readonly property var value: page.controller.values[anchor]

    function write(newValue: var): void {
        page.controller.values[anchor] = newValue;
    }

    accessibleName: label
    modified: page.controller.customized.includes(anchor)
    onReset: page.controller.resetAnchors([anchor])

    Component.onCompleted: page.registerSearchAnchor(anchor, root)
}
