// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The terminal that slides in from an edge of the screen.
AfterglowPage {
    id: root

    // The list leaves out an empty name, because an empty value means the primary screen.
    property var screenNames: Application.screens.map(screen => screen.name)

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

            ValueListRow {
                page: root
                anchor: "quickTerminalScreen"
                text: qsTr("Screen")
                options: [
                    {
                        "value": "",
                        "text": qsTr("Primary screen")
                    },
                    {
                        "value": "current",
                        "text": qsTr("Current screen")
                    }
                ].concat(root.screenNames.filter(name => name !== "").map(name => ({
                            "value": name,
                            "text": name
                        })))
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

            CurveRow {
                id: slideCurve

                page: root
                anchor: "quickTerminalCurve"
                text: qsTr("Curve")
                title: qsTr("Curve for the quick terminal")
                onCustomize: curves.edit(this, slideDuration.value)
            }

            DurationRow {
                id: slideDuration

                page: root
                anchor: "quickTerminalDuration"
                curve: slideCurve
            }
        }
    }

    CurveEditing {
        id: curves

        page: root
    }
}
