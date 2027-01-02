// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// The duration of a motion. A spring has none, so the row shows only for another curve.
SliderRow {
    required property CurveRow curve

    text: qsTr("Duration")
    visible: !curve.isSpring
    from: 16
    to: 5000
    stepSize: 10
    suffix: "ms"
}
