// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// A field of an EntryLine for the part `part` of its entry.
Style.TextField {
    id: root

    required property EntryLine line
    required property string part
    // Whether the field takes the keyboard when the user adds the line.
    property bool isFirst: false

    height: Metrics.controlHeight
    font.family: Metrics.fontMono
    text: line.entry[part]
    errorText: line.isInView ? line.problems[part] ?? "" : ""
    onTextEdited: line.dialog.change(line.index, {
        [part]: text
    })
    Component.onCompleted: {
        // A long text starts at its start.
        cursorPosition = 0;
        if (isFirst && line.dialog.isAdding)
            forceActiveFocus(Qt.TabFocusReason);
    }
}
