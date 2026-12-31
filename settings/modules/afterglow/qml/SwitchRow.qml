// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Style as Style

// A setting that is on or off.
PageRow {
    id: root

    Style.Switch {
        checked: root.value
        Accessible.name: root.label
        onToggled: {
            root.write(checked);
            checked = Qt.binding(() => root.value);
        }
    }
}
