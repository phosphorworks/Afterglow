// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The sessions that programs run in, and the badge of a session that an agent made.
AfterglowPage {
    id: root

    PageSection {
        page: root
        anchorIds: ["sessions"]
        text: qsTr("Sessions")

        SettingGroup {
            width: parent.width

            ChoiceRow {
                page: root
                anchor: "muxOnClose"
                text: qsTr("When a window closes")
                options: [
                    {
                        "value": "kill",
                        "text": qsTr("End session")
                    },
                    {
                        "value": "detach",
                        "text": qsTr("Keep session running")
                    }
                ]
            }

            SwitchRow {
                page: root
                anchor: "muxSessionInTitle"
                text: qsTr("Session name in title")
            }
        }
    }

    PageSection {
        id: badge

        page: root
        anchorIds: ["agentBadge"]
        text: qsTr("Agent session badge")

        SettingGroup {
            width: parent.width

            // An empty text shows no badge.
            FieldRow {
                page: root
                anchor: "muxAgentLabel"
                group: badge.text
                text: qsTr("Text")
            }

            ColorRow {
                page: root
                anchor: "muxAgentColor"
                group: badge.text
                text: qsTr("Color")
                automaticColor: Theme.purple
            }
        }
    }
}
