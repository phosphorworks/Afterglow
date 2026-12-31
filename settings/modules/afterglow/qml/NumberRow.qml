// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// A small whole number in a box.
PageRow {
    id: root

    required property int from
    required property int to
    property int stepSize: 1
    property string suffix

    NumberBox {
        lowest: root.from
        highest: root.to
        stepSize: root.stepSize
        number: root.value
        suffix: root.suffix
        Accessible.name: root.label
        onWritten: number => root.write(number)
    }
}
