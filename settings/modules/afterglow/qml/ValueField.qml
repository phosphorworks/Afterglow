// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The text field of `row`. A text that is no value for the setting shows `reason`, and the setting keeps its last
// value. The field shows that value again after Escape, and when the user leaves it.
Style.TextField {
    id: root

    required property PageRow row
    property string reason

    function _showValue(): void {
        if (text !== row.value)
            text = row.value;
    }

    width: 230
    height: Metrics.controlHeight
    text: row.value
    // The settings do not take a wrong value.
    errorText: text === row.value ? "" : reason
    Accessible.name: row.label
    Accessible.description: errorText
    onTextEdited: row.write(text)
    onActiveFocusChanged: {
        if (!activeFocus)
            _showValue();
    }
    Keys.onEscapePressed: event => {
        event.accepted = text !== row.value;
        _showValue();
    }

    // The user replaced the binding of the text.
    Connections {
        target: root.row

        function onValueChanged(): void {
            root._showValue();
        }
    }
}
