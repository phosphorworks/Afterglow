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

                CurveRow {
                    id: cursorCurve

                    page: root
                    anchor: "animationCursorCurve"
                    group: cursor.text
                    text: qsTr("Curve")
                    title: qsTr("Curve for the cursor")
                    onCustomize: curves.edit(this, cursorDuration.value)
                }

                DurationRow {
                    id: cursorDuration

                    page: root
                    anchor: "animationCursorDuration"
                    group: cursor.text
                    curve: cursorCurve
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

                CurveRow {
                    id: scrollCurve

                    page: root
                    anchor: "animationScrollCurve"
                    group: scroll.text
                    text: qsTr("Curve")
                    title: qsTr("Curve for scrolling")
                    onCustomize: curves.edit(this, scrollDuration.value)
                }

                DurationRow {
                    id: scrollDuration

                    page: root
                    anchor: "animationScrollDuration"
                    group: scroll.text
                    curve: scrollCurve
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

                CurveRow {
                    id: panesCurve

                    page: root
                    anchor: "animationSplitCurve"
                    group: panes.text
                    text: qsTr("Curve")
                    title: qsTr("Curve for panes")
                    onCustomize: curves.edit(this, panesDuration.value)
                }

                DurationRow {
                    id: panesDuration

                    page: root
                    anchor: "animationSplitDuration"
                    group: panes.text
                    curve: panesCurve
                }
            }

            MoreRows {
                id: tabs

                page: root
                anchor: "tabMotion"
                text: qsTr("Tabs")

                CurveRow {
                    id: tabsCurve

                    page: root
                    anchor: "animationTabCurve"
                    group: tabs.text
                    text: qsTr("Curve")
                    title: qsTr("Curve for tabs")
                    onCustomize: curves.edit(this, tabsDuration.value)
                }

                DurationRow {
                    id: tabsDuration

                    page: root
                    anchor: "animationTabDuration"
                    group: tabs.text
                    curve: tabsCurve
                }
            }

            MoreRows {
                id: overview

                page: root
                anchor: "overviewMotion"
                text: qsTr("Overview")

                CurveRow {
                    id: overviewCurve

                    page: root
                    anchor: "animationOverviewCurve"
                    group: overview.text
                    text: qsTr("Curve")
                    title: qsTr("Curve for the overview")
                    onCustomize: curves.edit(this, overviewDuration.value)
                }

                DurationRow {
                    id: overviewDuration

                    page: root
                    anchor: "animationOverviewDuration"
                    group: overview.text
                    curve: overviewCurve
                }
            }

            MoreRows {
                id: overlays

                page: root
                anchor: "overlayMotion"
                text: qsTr("Overlays")

                CurveRow {
                    id: overlaysCurve

                    page: root
                    anchor: "animationOverlayCurve"
                    group: overlays.text
                    text: qsTr("Curve")
                    title: qsTr("Curve for overlays")
                    onCustomize: curves.edit(this, overlaysDuration.value)
                }

                DurationRow {
                    id: overlaysDuration

                    page: root
                    anchor: "animationOverlayDuration"
                    group: overlays.text
                    curve: overlaysCurve
                }
            }

            MoreRows {
                id: bell

                page: root
                anchor: "bellMotion"
                text: qsTr("Bell")

                CurveRow {
                    id: bellCurve

                    page: root
                    anchor: "animationBellCurve"
                    group: bell.text
                    text: qsTr("Curve")
                    title: qsTr("Curve for the bell")
                    onCustomize: curves.edit(this, bellDuration.value)
                }

                DurationRow {
                    id: bellDuration

                    page: root
                    anchor: "animationBellDuration"
                    group: bell.text
                    curve: bellCurve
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

    CurveEditing {
        id: curves

        page: root
    }

    EffectParametersDialog {
        id: parameters

        page: root
    }
}
