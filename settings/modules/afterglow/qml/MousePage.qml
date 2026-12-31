// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The mouse and the touchpad in the terminal, and its links.
AfterglowPage {
    id: root

    PageSection {
        page: root
        anchorIds: ["mouse"]
        text: qsTr("Mouse")

        SettingGroup {
            width: parent.width

            ChoiceRow {
                page: root
                anchor: "mouseRightClick"
                text: qsTr("Right-click action")
                options: [
                    {
                        "value": "menu",
                        "text": qsTr("Menu")
                    },
                    {
                        "value": "paste",
                        "text": qsTr("Paste")
                    },
                    {
                        "value": "copy-or-paste",
                        "text": qsTr("Copy or paste")
                    },
                    {
                        "value": "extend",
                        "text": qsTr("Extend selection")
                    }
                ]
            }

            ChoiceRow {
                page: root
                anchor: "mouseMiddleClick"
                text: qsTr("Middle-click paste")
                options: [
                    {
                        "value": "primary",
                        "text": qsTr("Primary selection")
                    },
                    {
                        "value": "clipboard",
                        "text": qsTr("Clipboard")
                    },
                    {
                        "value": "none",
                        "text": qsTr("Off")
                    }
                ]
            }

            SwitchRow {
                page: root
                anchor: "mouseClickMovesCursor"
                text: qsTr("Click to move cursor")
            }

            SwitchRow {
                page: root
                anchor: "mouseDragSelection"
                text: qsTr("Drag selected text")
            }

            // Not on each desktop, see shownEntries().
            Repeater {
                model: root.controller.values.terminalHideMouseWhileTyping === undefined ? 0 : 1

                SwitchRow {
                    page: root
                    anchor: "terminalHideMouseWhileTyping"
                    text: qsTr("Hide pointer while typing")
                }
            }

            ChoiceRow {
                page: root
                anchor: "mouseCommandOutputClick"
                text: qsTr("Right-click on command output")
                options: [
                    {
                        "value": "pager",
                        "text": qsTr("Open in pager")
                    },
                    {
                        "value": "select",
                        "text": qsTr("Select")
                    },
                    {
                        "value": "none",
                        "text": qsTr("Do nothing")
                    }
                ]
            }

            FieldRow {
                page: root
                anchor: "terminalWordSeparators"
                text: qsTr("Word separators")
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["scroll"]
        text: qsTr("Scroll")

        SettingGroup {
            width: parent.width

            SliderRow {
                page: root
                anchor: "terminalScrollLines"
                text: qsTr("Lines per wheel step")
                from: 1
                to: 50
                suffix: qsTr("lines")
            }

            // A negative speed scrolls the other way.
            SliderRow {
                page: root
                anchor: "mouseTouchScrollMultiplier"
                text: qsTr("Touchpad scroll speed")
                from: -1000
                to: 1000
                stepSize: 10
                unitSize: 0.01
                suffix: "%"
            }

            SliderRow {
                page: root
                anchor: "mouseMomentumScroll"
                text: qsTr("Scroll momentum")
                from: 0
                to: 100
                unitSize: 0.01
                suffix: "%"
                offText: qsTr("Off")
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["links"]
        text: qsTr("Links")

        SettingGroup {
            width: parent.width

            SwitchRow {
                page: root
                anchor: "linksDetectUrls"
                text: qsTr("Detect web addresses")
            }

            SwitchRow {
                page: root
                anchor: "linksDetectPaths"
                text: qsTr("Detect file paths")
            }

            ValueListRow {
                page: root
                anchor: "linksModifier"
                text: qsTr("Key to open links")
                options: [
                    {
                        "value": "ctrl",
                        "text": qsTr("Ctrl")
                    },
                    {
                        "value": "shift",
                        "text": qsTr("Shift")
                    },
                    {
                        "value": "alt",
                        "text": qsTr("Alt")
                    },
                    {
                        "value": "super",
                        "text": qsTr("Meta")
                    },
                    {
                        "value": "none",
                        "text": qsTr("None")
                    }
                ]
            }

            MoreRows {
                id: more

                page: root
                anchor: "linkHints"
                text: qsTr("Link hints")

                FieldRow {
                    page: root
                    anchor: "hintsAlphabet"
                    text: qsTr("Letters")
                    group: more.text
                    errorText: qsTr("Use two or more letters, each one time")
                }
            }
        }
    }
}
