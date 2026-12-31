// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Style as Style

// A section with a setting that turns all of it on or off. The switch is beside the heading.
PageSection {
    id: root

    required property string anchor
    readonly property bool _on: page.controller.values[anchor]

    active: _on
    trailing: Style.Switch {
        checked: root._on
        Accessible.name: root.text
        onToggled: {
            root.page.controller.values[root.anchor] = checked;
            checked = Qt.binding(() => root._on);
        }
    }
}
