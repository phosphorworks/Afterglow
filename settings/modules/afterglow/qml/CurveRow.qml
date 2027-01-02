// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Settings
import Phosphor.Style as Style

// The curve of a motion: a small picture, its name, and a button that sends `customize`. The page then opens its dialog
// (CurveEditing).
PageRow {
    id: root

    // The title of the dialog.
    required property string title
    readonly property bool isSpring: Curves.isSpring(value)

    signal customize

    Row {
        spacing: Metrics.space12

        CurveEditor {
            readonly property var _spring: Curves.parseSpring(root.value)
            readonly property var _parts: Curves.parseEasing(root.value)
            readonly property real _seconds: 1.3 * Curves.springSettleTime(_spring.omega, _spring.zeta)

            anchors.verticalCenter: parent.verticalCenter
            width: 60
            height: 32
            plain: true
            low: -0.3
            high: 1.4
            samples: root.isSpring ? time => Curves.springAt(_spring.omega, _spring.zeta, time * _seconds) : _parts.family === "bezier" ? null : time => Curves.easingAt(root.value, time)
            x1: _parts.x1 ?? 0
            y1: _parts.y1 ?? 0
            x2: _parts.x2 ?? 1
            y2: _parts.y2 ?? 1
        }

        Text {
            objectName: "curveName"
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, root.width * 0.3)
            text: Curves.label(root.value)
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: root.enabled ? Theme.text : Theme.muted
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textBody
            font.weight: Metrics.weightBody
        }

        Style.Button {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Customize…")
            Accessible.name: qsTr("Customize, %1").arg(root.label)
            onClicked: root.customize()
        }
    }
}
