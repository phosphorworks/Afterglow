// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The terminal that slides in from an edge of the screen.
AfterglowPage {
    id: root

    PageSection {
        page: root
        anchorIds: ["quickTerminal"]
        text: qsTr("Quick terminal")

        SettingGroup {
            width: parent.width

            ChoiceRow {
                page: root
                anchor: "quickTerminalPosition"
                text: qsTr("Screen edge")
                options: [
                    {
                        "value": "top",
                        "text": qsTr("Top")
                    },
                    {
                        "value": "bottom",
                        "text": qsTr("Bottom")
                    }
                ]
            }

            SliderRow {
                page: root
                anchor: "quickTerminalHeight"
                text: qsTr("Height")
                from: 10
                to: 100
                unitSize: 0.01
                suffix: "%"
            }

            ProfileRow {
                page: root
                anchor: "quickTerminalProfile"
                text: qsTr("Profile")
            }

            SwitchRow {
                page: root
                anchor: "quickTerminalAnimate"
                text: qsTr("Animation")
            }
        }
    }
}
