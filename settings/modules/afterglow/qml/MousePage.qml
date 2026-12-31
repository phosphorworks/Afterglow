// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Settings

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

            ModifierRow {
                page: root
                anchor: "mouseCommandOutputModifier"
                text: qsTr("Key for command output click")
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

            OwnValueRow {
                page: root
                anchor: "linksOpenWith"
                text: qsTr("Open links in")
                options: [
                    {
                        "value": "",
                        "text": qsTr("Follow desktop")
                    },
                    {
                        "value": "firefox",
                        "text": qsTr("Firefox")
                    }
                ]
                ownText: qsTr("Command…")
                problem: text => root.controller.commandWords(text)[0]?.trim() ? "" : qsTr("Enter a command")
            }

            OwnValueRow {
                page: root
                anchor: "linksOpenFilesWith"
                text: qsTr("Open files in")
                options: [
                    {
                        "value": "",
                        "text": qsTr("Follow desktop")
                    },
                    {
                        "value": "kate --line {line} {file}",
                        "text": qsTr("Kate")
                    }
                ]
                ownText: qsTr("Command…")
                shown: root.controller.commandText(value)
                valueOf: text => root.controller.commandWords(text)
                // Afterglow adds the address of a link to a command, but not the path of a file.
                problem: text => !text.includes("{file}") ? qsTr("Add {file} for the path of the file") : !root.controller.takes(anchor, root.controller.commandWords(text)) ? qsTr("Enter a program with 31 arguments or fewer") : ""
            }

            OwnValueRow {
                page: root
                anchor: "linksSearchUrl"
                text: qsTr("Web search engine")
                options: [
                    {
                        "value": "https://duckduckgo.com/?q=%s",
                        "text": qsTr("DuckDuckGo")
                    },
                    {
                        "value": "https://www.startpage.com/do/search?query=%s",
                        "text": qsTr("Startpage")
                    }
                ]
                ownText: qsTr("Custom address…")
                // An empty address in the file takes the search out of the menu.
                problem: text => text.trim() !== "" && root.controller.takes(anchor, text) ? "" : qsTr("Use an address with %s for the text")
            }

            PageRow {
                id: schemes

                page: root
                anchor: "linksSchemes"
                text: qsTr("Link types to open directly")

                ChipList {
                    label: schemes.label
                    values: schemes.value
                    // The default types fit on one line. The reset button of a changed list needs some of that room.
                    maximumWidth: schemes.width * (schemes.modified ? 0.6 : 0.69)
                    problem: text => {
                        const type = root.controller.linkType(text);
                        const isKnown = Array.from(values).some(value => root.controller.linkType(String(value)) === type);
                        return type === "" ? qsTr("Use a type such as https") : isKnown ? qsTr("%1 is in the list").arg(type) : "";
                    }
                    onEdited: values => schemes.write(values)
                }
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

                EditRow {
                    page: root
                    anchor: "hintsPatterns"
                    text: qsTr("Patterns")
                    group: more.text
                    onEdit: patterns.edit(value)
                }
            }
        }
    }

    HintPatternsDialog {
        id: patterns

        page: root
    }
}
