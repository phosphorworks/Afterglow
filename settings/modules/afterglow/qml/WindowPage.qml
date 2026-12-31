// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The window of the terminal, its tabs and panes, the scrollbar, and how a new window opens.
AfterglowPage {
    id: root

    PageSection {
        page: root
        anchorIds: ["window"]
        text: qsTr("Window")

        SettingGroup {
            width: parent.width

            SliderRow {
                page: root
                anchor: "windowBackgroundOpacity"
                text: qsTr("Background opacity")
                from: 5
                to: 100
                unitSize: 0.01
                suffix: "%"
            }

            // The blur shows only through a background that is not opaque.
            SwitchRow {
                page: root
                anchor: "windowBlur"
                text: qsTr("Background blur")
                enabled: root.controller.values["windowBackgroundOpacity"] < 1
            }

            SwitchRow {
                page: root
                anchor: "windowDecorations"
                text: qsTr("Title bar")
            }

            SliderRow {
                page: root
                anchor: "windowPadding"
                text: qsTr("Padding")
                from: 0
                to: 200
                suffix: "px"
            }

            SwitchRow {
                page: root
                anchor: "windowBalancePadding"
                text: qsTr("Balanced padding")
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["tabs", "panes"]
        text: qsTr("Tabs and panes")

        SettingGroup {
            width: parent.width

            ChoiceRow {
                page: root
                anchor: "windowTabBar"
                text: qsTr("Tab bar")
                options: [
                    {
                        "value": "auto",
                        "text": qsTr("Automatic")
                    },
                    {
                        "value": "always",
                        "text": qsTr("Always")
                    },
                    {
                        "value": "never",
                        "text": qsTr("Never")
                    }
                ]
            }

            SliderRow {
                page: root
                anchor: "windowTabBarHeight"
                text: qsTr("Tab bar height")
                from: 20
                to: 64
                suffix: "px"
            }

            SwitchRow {
                page: root
                anchor: "windowPaneTitles"
                text: qsTr("Pane titles")
            }

            SliderRow {
                page: root
                anchor: "windowFocusFrameWidth"
                text: qsTr("Active pane frame width")
                from: 0
                to: 20
                suffix: "px"
                offText: qsTr("Off")
            }

            // The file has -1, or a fade from 0 to 1.
            SliderRow {
                page: root
                anchor: "colorsUnfocusedDim"
                text: qsTr("Inactive pane dimming")
                from: -1
                to: 100
                unitSize: 0.01
                suffix: "%"
                offText: qsTr("Automatic")
                offValue: -1
                zeroText: qsTr("Off")
            }

            MoreRows {
                id: more

                page: root
                anchor: "colorsAndPopups"
                text: qsTr("Colors and popups")

                ColorRow {
                    page: root
                    anchor: "colorsFocusFrame"
                    text: qsTr("Active pane frame color")
                    group: more.text
                    automaticColor: Theme.accent
                }

                ColorRow {
                    page: root
                    anchor: "colorsDivider"
                    text: qsTr("Pane divider")
                    group: more.text
                    automaticColor: Theme.line
                    givenByTheme: true
                }

                ChoiceRow {
                    page: root
                    anchor: "windowPopupCorners"
                    text: qsTr("Popup corners")
                    group: more.text
                    options: [
                        {
                            "value": "rounded",
                            "text": qsTr("Round")
                        },
                        {
                            "value": "square",
                            "text": qsTr("Square")
                        }
                    ]
                }

                ColorRow {
                    page: root
                    anchor: "colorsPopupBorder"
                    text: qsTr("Popup border")
                    group: more.text
                    automaticColor: Theme.line
                    givenByTheme: true
                }

                SliderRow {
                    page: root
                    anchor: "colorsPopupDim"
                    text: qsTr("Popup background dimming")
                    group: more.text
                    from: 0
                    to: 100
                    unitSize: 0.01
                    suffix: "%"
                    offText: qsTr("Off")
                }
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["scrollbar"]
        text: qsTr("Scrollbar")

        SettingGroup {
            width: parent.width

            ChoiceRow {
                page: root
                anchor: "windowScrollbar"
                text: qsTr("Visibility")
                options: [
                    {
                        "value": "auto",
                        "text": qsTr("Automatic")
                    },
                    {
                        "value": "always",
                        "text": qsTr("Always")
                    },
                    {
                        "value": "never",
                        "text": qsTr("Never")
                    }
                ]
            }

            SliderRow {
                page: root
                anchor: "windowScrollbarWidth"
                text: qsTr("Width")
                from: 4
                to: 48
                suffix: "px"
            }

            // The file has milliseconds.
            SliderRow {
                page: root
                anchor: "windowScrollbarHideDelay"
                text: qsTr("Hide delay")
                from: 0
                to: 60
                stepSize: 0.1
                unitSize: 1000
                decimals: 1
                suffix: "s"
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["newWindows"]
        text: qsTr("New windows")

        SettingGroup {
            width: parent.width

            ChoiceRow {
                page: root
                anchor: "windowStartMode"
                text: qsTr("Open as")
                options: [
                    {
                        "value": "normal",
                        "text": qsTr("Normal")
                    },
                    {
                        "value": "maximized",
                        "text": qsTr("Maximized")
                    },
                    {
                        "value": "fullscreen",
                        "text": qsTr("Fullscreen")
                    }
                ]
            }

            WindowSizeRow {
                page: root
            }

            FolderRow {
                page: root
                anchor: "windowWorkingDirectory"
                text: qsTr("Starting folder")
            }

            ProfileRow {
                id: profile

                page: root
                anchor: "windowProfile"
                text: qsTr("Profile")
                canEdit: true
            }

            InlineMessage {
                objectName: "profilesMessage"
                width: parent.width
                visible: profile.hasFailed
                kind: "error"
                text: qsTr("Could not open the folder with the profiles: %1").arg(root.controller.profilesFolder)
            }

            SwitchRow {
                page: root
                anchor: "windowRestoreAfterLogout"
                text: qsTr("Restore windows after login")
            }

            NumberRow {
                page: root
                anchor: "windowRestoreScrollback"
                text: qsTr("Restored scrollback")
                enabled: root.controller.values["windowRestoreAfterLogout"]
                from: 0
                to: 1000000
                stepSize: 1000
                suffix: qsTr("lines")
            }
        }
    }
}
