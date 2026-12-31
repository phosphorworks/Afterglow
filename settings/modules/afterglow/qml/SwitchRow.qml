// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Style as Style

// A setting that is on or off. `onValue` and `offValue` are for a setting with two words. `isOn` is for one that has
// more words, which the switch shows as on or off.
PageRow {
    id: root

    property var onValue: true
    property var offValue: false
    property bool isOn: value === onValue

    Style.Switch {
        checked: root.isOn
        Accessible.name: root.label
        onToggled: {
            root.write(checked ? root.onValue : root.offValue);
            checked = Qt.binding(() => root.isOn);
        }
    }
}
