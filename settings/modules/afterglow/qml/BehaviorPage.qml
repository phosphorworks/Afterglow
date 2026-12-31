// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Settings

// The shell, the cursor, the scroll and the bell of the terminal.
AfterglowPage {
    id: root

    PageSection {
        page: root
        anchorIds: ["shell"]
        text: qsTr("Shell")

        SettingGroup {
            width: parent.width

            OwnValueRow {
                page: root
                anchor: "terminalShell"
                text: qsTr("Program")
                options: [
                    {
                        "value": "",
                        "text": qsTr("Account default")
                    },
                    {
                        "value": "bash",
                        "text": "bash"
                    },
                    {
                        "value": "fish",
                        "text": "fish"
                    },
                    {
                        "value": "zsh",
                        "text": "zsh"
                    }
                ]
                ownText: qsTr("Other program…")
                valueOf: text => text.trim()
                // Afterglow runs all of the text as one program. Only a path can have a space, and no part starts with "-".
                problem: text => {
                    const program = text.trim();
                    if (program === "" || /^[^\/]*\s|(^|\s)-/.test(program))
                        return qsTr("Enter a name or a path without options");
                    return program.includes("/") && !program.startsWith("/") ? qsTr("Enter a path that starts with /") : "";
                }
            }

            NumberRow {
                page: root
                anchor: "terminalScrollback"
                text: qsTr("Scrollback")
                from: 0
                to: 1000000
                stepSize: 1000
                suffix: qsTr("lines")
            }

            // The file can turn off parts of the integration, and the rest of it is on then.
            SwitchRow {
                page: root
                anchor: "terminalShellIntegration"
                text: qsTr("Shell integration")
                onValue: "enabled"
                offValue: "disabled"
                isOn: !root.controller.isShellIntegrationOff(value)
            }

            SwitchRow {
                page: root
                anchor: "terminalSshIntegration"
                text: qsTr("SSH integration")
            }

            ChoiceRow {
                page: root
                anchor: "terminalSshTerminfo"
                text: qsTr("Terminal type on new hosts")
                options: [
                    {
                        "value": "install",
                        "text": qsTr("Install")
                    },
                    {
                        "value": "fallback",
                        "text": qsTr("Use known type")
                    }
                ]
            }

            FieldRow {
                page: root
                anchor: "terminalTerm"
                text: qsTr("Terminal type")
            }

            FieldRow {
                page: root
                anchor: "terminalPager"
                text: qsTr("Pager")
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["cursorAndText"]
        text: qsTr("Cursor and text")

        SettingGroup {
            width: parent.width

            ChoiceRow {
                page: root
                anchor: "terminalCursorShape"
                text: qsTr("Cursor shape")
                options: [
                    {
                        "value": "block",
                        "text": qsTr("Block")
                    },
                    {
                        "value": "underline",
                        "text": qsTr("Underline")
                    },
                    {
                        "value": "bar",
                        "text": qsTr("Bar")
                    }
                ]
            }

            SwitchRow {
                page: root
                anchor: "terminalCursorBlink"
                text: qsTr("Blinking cursor")
            }

            MoreRows {
                id: blinkSpeed

                page: root
                anchor: "blinkSpeed"
                text: qsTr("Blink speed")

                SliderRow {
                    page: root
                    anchor: "terminalCursorBlinkInterval"
                    text: qsTr("Cursor")
                    group: blinkSpeed.text
                    from: 100
                    to: 5000
                    stepSize: 10
                    suffix: qsTr("ms")
                }

                SliderRow {
                    page: root
                    anchor: "terminalTextBlinkInterval"
                    text: qsTr("Text")
                    group: blinkSpeed.text
                    from: 100
                    to: 5000
                    stepSize: 10
                    suffix: qsTr("ms")
                }
            }

            ChoiceRow {
                page: root
                anchor: "terminalBidi"
                text: qsTr("Bidirectional text")
                options: [
                    {
                        "value": "off",
                        "text": qsTr("Off")
                    },
                    {
                        "value": "auto",
                        "text": qsTr("Automatic")
                    },
                    {
                        "value": "ltr",
                        "text": qsTr("Left to right")
                    },
                    {
                        "value": "rtl",
                        "text": qsTr("Right to left")
                    }
                ]
            }

            SwitchRow {
                page: root
                anchor: "terminalAmbiguousWide"
                text: qsTr("Wide East Asian characters")
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["scrollCopyClose"]
        text: qsTr("Scroll, copy and close")

        SettingGroup {
            width: parent.width

            SwitchRow {
                page: root
                anchor: "terminalScrollOnInput"
                text: qsTr("Scroll to bottom on input")
            }

            SwitchRow {
                page: root
                anchor: "terminalScrollOnOutput"
                text: qsTr("Scroll to bottom on output")
            }

            ChoiceRow {
                page: root
                anchor: "terminalCopyOnSelect"
                text: qsTr("Copy on select")
                options: [
                    {
                        "value": "primary",
                        "text": qsTr("To primary selection")
                    },
                    {
                        "value": "clipboard",
                        "text": qsTr("To clipboard")
                    },
                    {
                        "value": "off",
                        "text": qsTr("Off")
                    }
                ]
            }

            SwitchRow {
                page: root
                anchor: "terminalConfirmClose"
                text: qsTr("Confirm before closing a running program")
            }

            SwitchRow {
                page: root
                anchor: "terminalConfirmUnsafePaste"
                text: qsTr("Confirm multi-line paste")
            }

            NumberRow {
                page: root
                anchor: "terminalSilenceSeconds"
                text: qsTr("Notification after silence")
                from: 1
                to: 86400
                suffix: qsTr("s")
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["bell"]
        text: qsTr("Bell")

        SettingGroup {
            width: parent.width

            ValueListRow {
                page: root
                anchor: "terminalBell"
                text: qsTr("Style")
                options: [
                    {
                        "value": "desktop",
                        "text": qsTr("Follow desktop")
                    },
                    {
                        "value": "attention",
                        "text": qsTr("Mark window")
                    },
                    {
                        "value": "visual",
                        "text": qsTr("Flash")
                    },
                    {
                        "value": "both",
                        "text": qsTr("Mark and flash")
                    },
                    {
                        "value": "none",
                        "text": qsTr("Off")
                    }
                ]
            }

            PathRow {
                page: root
                anchor: "terminalBellSound"
                text: qsTr("Sound file")
                placeholder: qsTr("No sound")
                isFile: true
            }

            MoreRows {
                id: flash

                page: root
                anchor: "flashAndSound"
                text: qsTr("Flash and sound options")

                // The text color of the window, when the user has no color.
                ColorRow {
                    page: root
                    anchor: "colorsVisualBell"
                    text: qsTr("Flash color")
                    group: flash.text
                    automaticColor: Theme.text
                }

                SliderRow {
                    page: root
                    anchor: "colorsVisualBellIntensity"
                    text: qsTr("Flash opacity")
                    group: flash.text
                    from: 0
                    to: 100
                    unitSize: 0.01
                    suffix: "%"
                }

                SliderRow {
                    page: root
                    anchor: "terminalBellSoundInterval"
                    text: qsTr("Minimum time between sounds")
                    group: flash.text
                    from: 0
                    to: 10000
                    stepSize: 50
                    suffix: qsTr("ms")
                }
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["terminalEnv"]
        text: qsTr("Environment variables")

        PairList {
            pairs: root.controller.values.terminalEnv
            addText: qsTr("Add variable")
            problem: name => !root.controller.isVariableName(name) ? qsTr("Use a name without =") : root.controller.isOwnVariable(name) ? qsTr("Afterglow sets this variable") : ""
            onEdited: pairs => root.controller.values.terminalEnv = pairs
        }
    }
}
