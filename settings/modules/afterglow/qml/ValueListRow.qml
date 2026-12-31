// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// A setting with more choices than fit side by side.
PageRow {
    id: root

    required property var options

    ValueList {
        options: root.options
        value: root.value
        maximumWidth: root.width * 0.6
        Accessible.name: root.label
        onPicked: picked => root.write(picked)
    }
}
