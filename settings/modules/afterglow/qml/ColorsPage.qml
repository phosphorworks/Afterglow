// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The theme of the terminal, and the colors that the user has in its place.
AfterglowPage {
    id: root

    PageSection {
        page: root
        anchorIds: ["colors"]
        text: qsTr("Appearance")

        SettingGroup {
            width: parent.width

            ValueListRow {
                page: root
                anchor: "colorsTheme"
                text: qsTr("Theme")
                options: root.controller.themes()
            }

            ChoiceRow {
                page: root
                anchor: "windowColorScheme"
                text: qsTr("Dark mode")
                options: [
                    {
                        "value": "auto",
                        "text": qsTr("Follow desktop")
                    },
                    {
                        "value": "theme",
                        "text": qsTr("Follow theme")
                    },
                    {
                        "value": "dark",
                        "text": qsTr("On")
                    },
                    {
                        "value": "light",
                        "text": qsTr("Off")
                    }
                ]
            }

            SliderRow {
                page: root
                anchor: "colorsMinimumContrast"
                text: qsTr("Minimum contrast")
                from: 1
                to: 21
                stepSize: 0.5
                decimals: 1
                offText: qsTr("Off")
            }

            PageRow {
                id: bold

                page: root
                anchor: "colorsBoldIsBright"
                text: qsTr("Bright colors for bold text")

                Style.Switch {
                    checked: bold.value
                    Accessible.name: bold.label
                    onToggled: {
                        bold.write(checked);
                        checked = Qt.binding(() => bold.value);
                    }
                }
            }

            MoreRows {
                id: custom

                page: root
                anchor: "customColors"
                text: qsTr("Custom colors")

                trailing: Text {
                    text: root.controller.themeHasColors ? qsTr("This theme has its own colors") : ""
                    textFormat: Text.PlainText
                    color: Theme.muted
                    font.family: Metrics.fontUi
                    font.pixelSize: Metrics.textLabel
                    font.weight: Metrics.weightBody
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                    Accessible.ignored: text === ""
                }

                Column {
                    width: parent.width
                    // Each color of a theme replaces the one here, which stays in the file.
                    enabled: !root.controller.themeHasColors

                    ColorRow {
                        page: root
                        anchor: "colorsForeground"
                        group: custom.text
                        text: qsTr("Text")
                        automaticColor: Theme.text
                    }

                    ColorRow {
                        page: root
                        anchor: "colorsBackground"
                        group: custom.text
                        text: qsTr("Background")
                        automaticColor: Theme.surface
                    }

                    ColorRow {
                        page: root
                        anchor: "colorsCursor"
                        group: custom.text
                        text: qsTr("Cursor")
                        automaticColor: Theme.text
                    }

                    ColorRow {
                        page: root
                        anchor: "colorsCursorText"
                        group: custom.text
                        text: qsTr("Text under cursor")
                        automaticColor: Theme.surface
                    }

                    ColorRow {
                        page: root
                        anchor: "colorsSelectionBackground"
                        group: custom.text
                        text: qsTr("Selection")
                        automaticColor: Theme.selected
                    }

                    ColorRow {
                        page: root
                        anchor: "colorsSelectionForeground"
                        group: custom.text
                        text: qsTr("Selected text")
                        automaticColor: Theme.text
                    }

                    ColorRow {
                        page: root
                        anchor: "colorsSearchMatch"
                        group: custom.text
                        text: qsTr("Search result")
                        automaticColor: Theme.warning
                    }

                    ColorRow {
                        page: root
                        anchor: "colorsSearchCurrentMatch"
                        group: custom.text
                        text: qsTr("Current search result")
                        automaticColor: Theme.accent
                    }

                    ColorRow {
                        page: root
                        anchor: "colorsSearchMatchText"
                        group: custom.text
                        text: qsTr("Search result text")
                        automaticColor: Theme.surface
                    }

                    PaletteRow {
                        page: root
                        group: custom.text
                    }
                }
            }
        }
    }
}
