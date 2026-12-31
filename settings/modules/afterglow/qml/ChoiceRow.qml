// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// `options` has the values of the setting and their texts. A value that is none of them leaves each option off.
PageRow {
    id: root

    required property var options

    Segmented {
        label: root.label
        options: root.options
        value: root.value
        onPicked: picked => {
            root.write(picked);
            value = Qt.binding(() => root.value);
        }
    }
}
