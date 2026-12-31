// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// A setting with a text. A text that is no value for the setting shows `errorText`, and the setting keeps its
// last value. The field shows that value again after Escape, and when the user leaves it.
PageRow {
    id: root

    property string errorText

    function _showValue(): void {
        if (field.text !== root.value)
            field.text = root.value;
    }

    Style.TextField {
        id: field

        width: 230
        height: Metrics.controlHeight
        text: root.value
        // The settings do not take a wrong value.
        errorText: text === root.value ? "" : root.errorText
        Accessible.name: root.label
        Accessible.description: errorText
        onTextEdited: root.write(text)
        onActiveFocusChanged: {
            if (!activeFocus)
                root._showValue();
        }
        Keys.onEscapePressed: event => {
            event.accepted = text !== root.value;
            root._showValue();
        }

        // The user replaced the binding of the text.
        Connections {
            target: root

            function onValueChanged(): void {
                root._showValue();
            }
        }
    }
}
