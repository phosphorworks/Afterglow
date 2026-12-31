// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The fonts of the text, and how Afterglow draws them.
AfterglowPage {
    id: root

    PageSection {
        page: root
        anchorIds: ["font"]
        text: qsTr("Font")

        SettingGroup {
            width: parent.width

            FontRow {
                page: root
                anchor: "fontFamily"
                text: qsTr("Family")
                emptyText: qsTr("Follow desktop")
            }

            SliderRow {
                page: root
                anchor: "fontSize"
                text: qsTr("Size")
                from: 3
                to: 96
                suffix: "pt"
                offText: qsTr("Follow desktop")
                offValue: 0
            }

            LigaturesRow {
                id: ligatures

                page: root
            }

            FontFeaturesRow {
                ligatures: ligatures
            }

            MoreRows {
                id: shape

                page: root
                anchor: "fontShape"
                text: qsTr("Weight and shape")

                SliderRow {
                    page: root
                    anchor: "fontWeight"
                    group: shape.text
                    text: qsTr("Text weight")
                    from: 100
                    to: 900
                    stepSize: 100
                }

                SliderRow {
                    page: root
                    anchor: "fontBoldWeight"
                    group: shape.text
                    text: qsTr("Bold text weight")
                    from: 100
                    to: 900
                    stepSize: 100
                }

                SliderRow {
                    page: root
                    anchor: "fontWidth"
                    group: shape.text
                    text: qsTr("Letter width")
                    from: 50
                    to: 200
                    stepSize: 5
                    suffix: "%"
                }

                SliderRow {
                    page: root
                    anchor: "fontItalicSlant"
                    group: shape.text
                    text: qsTr("Italic slant")
                    from: -90
                    to: 90
                    suffix: "°"
                }
            }

            MoreRows {
                id: others

                page: root
                anchor: "otherFonts"
                text: qsTr("Other fonts")

                FontRow {
                    page: root
                    anchor: "fontBoldFamily"
                    group: others.text
                    text: qsTr("Bold text")
                    emptyText: qsTr("Same as text")
                }

                FontRow {
                    page: root
                    anchor: "fontItalicFamily"
                    group: others.text
                    text: qsTr("Italic text")
                    emptyText: qsTr("Same as text")
                }

                FontRow {
                    page: root
                    anchor: "fontBoldItalicFamily"
                    group: others.text
                    text: qsTr("Bold italic text")
                    emptyText: qsTr("Same as text")
                }

                SymbolFonts {
                    page: root
                }

                FallbackFonts {
                    page: root
                }
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["fontRendering"]
        text: qsTr("Rendering")

        SettingGroup {
            width: parent.width

            SliderRow {
                page: root
                anchor: "fontCellHeight"
                text: qsTr("Cell height")
                from: 50
                to: 300
                stepSize: 5
                unitSize: 0.01
                suffix: "%"
            }

            SliderRow {
                page: root
                anchor: "fontCellWidth"
                text: qsTr("Cell width")
                from: 50
                to: 300
                stepSize: 5
                unitSize: 0.01
                suffix: "%"
            }

            ValueListRow {
                page: root
                anchor: "fontAntialiasing"
                text: qsTr("Font smoothing")
                options: [
                    {
                        "value": "desktop",
                        "text": qsTr("Follow desktop")
                    },
                    {
                        "value": "grayscale",
                        "text": qsTr("Grayscale")
                    },
                    {
                        "value": "rgb",
                        "text": qsTr("RGB")
                    },
                    {
                        "value": "bgr",
                        "text": qsTr("BGR")
                    },
                    {
                        "value": "none",
                        "text": qsTr("Off")
                    }
                ]
            }

            ChoiceRow {
                page: root
                anchor: "fontHinting"
                text: qsTr("Hinting")
                options: [
                    {
                        "value": "desktop",
                        "text": qsTr("Follow desktop")
                    },
                    {
                        "value": "none",
                        "text": qsTr("Off")
                    },
                    {
                        "value": "light",
                        "text": qsTr("Light")
                    },
                    {
                        "value": "full",
                        "text": qsTr("Full")
                    }
                ]
            }

            SliderRow {
                page: root
                anchor: "fontGamma"
                text: qsTr("Text gamma")
                from: 50
                to: 300
                stepSize: 5
                unitSize: 0.01
                suffix: "%"
            }

            NumberRow {
                page: root
                anchor: "fontSizeStep"
                text: qsTr("Text size step")
                from: 1
                to: 12
                suffix: "pt"
            }
        }
    }
}
