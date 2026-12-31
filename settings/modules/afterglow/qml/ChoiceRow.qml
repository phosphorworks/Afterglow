// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// `options` has the values of the setting and their texts. A value of the file that is none of them shows as one more
// option, until the user picks a different one.
PageRow {
    id: root

    required property var options

    Segmented {
        label: root.label
        options: root.options.some(option => option.value === root.value) ? root.options : root.options.concat([
            {
                "value": root.value,
                "text": String(root.value)
            }
        ])
        value: root.value
        onPicked: picked => {
            root.write(picked);
            value = Qt.binding(() => root.value);
        }
    }
}
