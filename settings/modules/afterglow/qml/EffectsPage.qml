// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The effects over the parts of the terminal, the ones that run while something opens or closes, and the motion.
AfterglowPage {
    id: root

    PageSection {
        id: effects

        page: root
        anchorIds: ["shaders"]
        text: qsTr("Effects")

        SettingGroup {
            width: parent.width

            EffectRow {
                page: root
                anchor: "shadersPane"
                group: effects.text
                text: qsTr("Panes")
                place: "pane"
                isChain: true
            }

            EffectRow {
                page: root
                anchor: "shadersText"
                group: effects.text
                text: qsTr("Text")
                place: "text"
                isChain: true
            }

            EffectRow {
                page: root
                anchor: "shadersBackground"
                group: effects.text
                text: qsTr("Background")
                place: "background"
                isChain: true
            }

            EffectRow {
                page: root
                anchor: "shadersCursor"
                group: effects.text
                text: qsTr("Cursor")
                place: "cursor"
                isChain: true
            }

            EffectRow {
                page: root
                anchor: "shadersWindow"
                group: effects.text
                text: qsTr("Window")
                place: "window"
                isChain: true
            }

            EditRow {
                page: root
                anchor: "shadersParams"
                text: qsTr("Effect parameters")
                onEdit: parameters.edit()
            }
        }
    }

    PageSection {
        id: transitions

        page: root
        anchorIds: ["transitions"]
        text: qsTr("Transitions")

        SettingGroup {
            width: parent.width

            EffectRow {
                page: root
                anchor: "shadersTabTransition"
                group: transitions.text
                text: qsTr("Tabs")
                place: "tabTransition"
            }

            EffectRow {
                page: root
                anchor: "shadersPaneEffects"
                group: transitions.text
                text: qsTr("Panes")
                place: "paneEffects"
            }

            EffectRow {
                page: root
                anchor: "shadersOverview"
                group: transitions.text
                text: qsTr("Overview")
                place: "overview"
            }

            EffectRow {
                page: root
                anchor: "shadersOverlayTransition"
                group: transitions.text
                text: qsTr("Overlays")
                place: "overlayTransition"
            }
        }
    }

    PageSection {
        page: root
        anchorIds: ["motion"]
        text: qsTr("Motion")

        SettingGroup {
            width: parent.width

            MoreRows {
                id: cursor

                page: root
                anchor: "cursorMotion"
                text: qsTr("Cursor")

                SwitchRow {
                    page: root
                    anchor: "animationCursor"
                    group: cursor.text
                    text: qsTr("Animation")
                }
            }

            MoreRows {
                id: scroll

                page: root
                anchor: "scrollMotion"
                text: qsTr("Scroll")

                SwitchRow {
                    page: root
                    anchor: "animationScroll"
                    group: scroll.text
                    text: qsTr("Animation")
                }
            }

            MoreRows {
                id: panes

                page: root
                anchor: "paneMotion"
                text: qsTr("Panes")

                SwitchRow {
                    page: root
                    anchor: "animationSplits"
                    group: panes.text
                    text: qsTr("Animation")
                }
            }

            MoreRows {
                id: paneEffects

                page: root
                anchor: "paneEffectMotion"
                text: qsTr("Pane effects")

                SliderRow {
                    page: root
                    anchor: "animationPaneEffectDuration"
                    group: paneEffects.text
                    text: qsTr("Open and close duration")
                    from: 16
                    to: 5000
                    stepSize: 10
                    suffix: "ms"
                }

                SliderRow {
                    page: root
                    anchor: "animationContextDuration"
                    group: paneEffects.text
                    text: qsTr("Host change duration")
                    from: 16
                    to: 5000
                    stepSize: 10
                    suffix: "ms"
                }
            }
        }
    }

    EffectParametersDialog {
        id: parameters

        page: root
    }
}
