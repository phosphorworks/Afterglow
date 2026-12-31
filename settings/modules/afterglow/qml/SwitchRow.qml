// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Style as Style

// A setting that is on or off. `onValue` and `offValue` are for a setting with two words.
PageRow {
    id: root

    property var onValue: true
    property var offValue: false

    Style.Switch {
        checked: root.value === root.onValue
        Accessible.name: root.label
        onToggled: {
            root.write(checked ? root.onValue : root.offValue);
            checked = Qt.binding(() => root.value === root.onValue);
        }
    }
}
