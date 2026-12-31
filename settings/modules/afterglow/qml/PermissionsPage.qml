// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// What programs, other computers and scripts can do.
AfterglowPage {
    id: root

    readonly property var _ask: [
        {
            "value": "allow",
            "text": qsTr("Allow")
        },
        {
            "value": "ask",
            "text": qsTr("Ask")
        },
        {
            "value": "deny",
            "text": qsTr("Deny")
        }
    ]

    PageSection {
        page: root
        anchorIds: ["programs"]
        text: qsTr("Programs in the terminal")

        SettingGroup {
            width: parent.width

            ChoiceRow {
                page: root
                anchor: "terminalClipboardRead"
                text: qsTr("Read clipboard")
                options: root._ask
            }

            ChoiceRow {
                page: root
                anchor: "terminalClipboardWrite"
                text: qsTr("Write clipboard")
                options: root._ask
            }

            ChoiceRow {
                page: root
                anchor: "terminalDownloads"
                text: qsTr("Download files to this computer")
                options: root._ask
            }

            PathRow {
                page: root
                anchor: "terminalDownloadDirectory"
                text: qsTr("Download folder")
                placeholder: qsTr("Downloads")
            }

            ChoiceRow {
                page: root
                anchor: "terminalUploads"
                text: qsTr("Upload files from this computer")
                options: [
                    {
                        "value": "ask",
                        "text": qsTr("Ask")
                    },
                    {
                        "value": "deny",
                        "text": qsTr("Deny")
                    }
                ]
            }

            SwitchRow {
                page: root
                anchor: "terminalSshRemoteCommands"
                text: qsTr("Remote hosts can run script commands")
            }

            SwitchRow {
                page: root
                anchor: "terminalAllowScreenReadback"
                text: qsTr("Read screen contents")
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["images"]
        text: qsTr("Images")

        SettingGroup {
            width: parent.width

            SwitchRow {
                page: root
                anchor: "mediaEnabled"
                text: qsTr("Media socket")
            }

            SwitchRow {
                page: root
                anchor: "mediaSshForward"
                text: qsTr("Media socket over SSH")
            }

            SwitchRow {
                page: root
                anchor: "terminalGraphicsFileTransfer"
                text: qsTr("Images from files")
                onValue: "allow"
                offValue: "deny"
            }
        }
    }

    SwitchSection {
        page: root
        anchorIds: ["notifications", "notificationsEnabled"]
        anchor: "notificationsEnabled"
        text: qsTr("Program notifications")

        BlockedNotifications {
            page: root
        }
    }

    SwitchSection {
        page: root
        anchorIds: ["control", "controlEnabled"]
        anchor: "controlEnabled"
        text: qsTr("Control by other programs")

        SettingGroup {
            width: parent.width

            SwitchRow {
                page: root
                anchor: "controlAllowReadText"
                text: qsTr("Read pane text")
            }

            SwitchRow {
                page: root
                anchor: "controlAllowRemoteReadText"
                text: qsTr("Other computers can read pane text")
            }

            SwitchRow {
                page: root
                anchor: "controlAllowAdopt"
                text: qsTr("Agents can join sessions")
            }
        }
    }

    SwitchSection {
        page: root
        anchorIds: ["scripts", "scriptsEnabled"]
        anchor: "scriptsEnabled"
        text: qsTr("Scripts")

        SettingGroup {
            width: parent.width

            PackageRows {
                page: root
            }

            SwitchRow {
                page: root
                anchor: "scriptsAllowReadText"
                text: qsTr("Scripts can read pane text")
            }

            SwitchRow {
                page: root
                anchor: "scriptsAllowAgentSessions"
                text: qsTr("Scripts can start agent sessions")
            }

            EditRow {
                page: root
                anchor: "scriptsPackageIndexes"
                text: qsTr("Package sources")
                onEdit: sources.edit(value)
            }
        }
    }

    PackageSourcesDialog {
        id: sources

        page: root
    }
}
