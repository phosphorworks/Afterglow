// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Templates as T
import Phosphor.Design

// The slim in-window Redaction bar of Afterglow. Provides temporary
// screen-sharing controls (live window toggle, one-off PCRE2 regex patterns
// with inline validation, clear temporary rules and a Facet Privacy settings
// shortcut) without duplicating persistent Facet Privacy settings.
Rectangle {
    id: root

    required property QtObject controller
    property bool docked: true

    readonly property bool active: controller.redactionActive
    readonly property int presetCount: controller.redactionPresetCount
    readonly property int savedCount: controller.redactionSavedCount
    readonly property list<string> temporaryPatterns: controller.temporaryRedactionPatterns
    readonly property string errorText: controller.redactionDraftError
    readonly property bool _hasError: errorText !== ""
    readonly property bool _hasTemporary: temporaryPatterns.length > 0
    readonly property int _totalRules: presetCount + savedCount + temporaryPatterns.length
    readonly property bool _compact: width < 680
    readonly property string _summaryText: {
        if (_compact)
            return _totalRules === 1 ? qsTr("1 rule") : qsTr("%1 rules").arg(_totalRules);
        const parts = [];
        if (presetCount > 0)
            parts.push(presetCount === 1 ? qsTr("1 preset") : qsTr("%1 presets").arg(presetCount));
        if (savedCount > 0)
            parts.push(qsTr("%1 saved").arg(savedCount));
        if (temporaryPatterns.length > 0)
            parts.push(qsTr("%1 temporary").arg(temporaryPatterns.length));
        return parts.length > 0 ? parts.join(" · ") : qsTr("No rules");
    }

    function takeFocus(): void {
        quickField.forceActiveFocus();
        quickField.selectAll();
    }

    function _submitPattern(): void {
        if (root.controller.redactionDraftValid && root.controller.addTemporaryRedactionPattern(quickField.text))
            quickField.forceActiveFocus();
    }

    function _removePattern(index: int): void {
        root.controller.removeTemporaryRedactionPattern(index);
        Qt.callLater(() => {
            if (root.visible)
                quickField.forceActiveFocus();
        });
    }

    function _clearPatterns(): void {
        root.controller.clearTemporaryRedactionPatterns();
        Qt.callLater(() => {
            if (root.visible)
                quickField.forceActiveFocus();
        });
    }

    implicitWidth: 760
    implicitHeight: contentCol.implicitHeight + 2 * Metrics.space6
    radius: docked ? 0 : Metrics.radiusCard
    // The bar sits inside the terminal window, where no compositor blur exists behind it.
    color: Theme.card
    border.width: docked ? 0 : Metrics.lineWidth
    border.color: Theme.line

    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Redaction")

    Keys.onEscapePressed: event => {
        root.controller.redactionBarOpen = false;
        event.accepted = true;
    }

    // Active edge marker so live redaction is unmistakable during screen sharing.
    Rectangle {
        objectName: "redactionActiveEdge"
        visible: root.active
        x: root.docked ? 0 : Metrics.space4
        y: root.docked ? 0 : Metrics.space8
        width: Metrics.markerWidth
        height: root.docked ? parent.height : Math.max(Metrics.space12, parent.height - 2 * Metrics.space8)
        radius: root.docked ? 0 : width / 2
        color: Theme.accent
    }

    Column {
        id: contentCol

        x: Metrics.space12
        y: Metrics.space6
        width: parent.width - 2 * Metrics.space12
        spacing: Metrics.space6

        // Primary slim row: live toggle pill, active rule summary, quick
        // temporary regex input, Facet settings shortcut and close button.
        Item {
            id: primaryRow

            width: parent.width
            implicitHeight: Metrics.controlHeight

            Row {
                id: leftGroup

                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                spacing: Metrics.space6

                T.AbstractButton {
                    id: togglePill
                    objectName: "redactionTogglePill"

                    readonly property real _pillHeight: Math.max(Metrics.controlHeight - Metrics.space4, toggleContent.implicitHeight + 2 * Metrics.space4)
                    readonly property real _inset: Math.max(0, (Metrics.targetMin - _pillHeight) / 2)
                    readonly property color _ink: checked ? Theme.ink : enabled && hovered ? Theme.text : Theme.muted

                    anchors.verticalCenter: parent.verticalCenter
                    implicitWidth: Math.max(Metrics.targetMin, toggleContent.implicitWidth + 2 * Metrics.space10)
                    implicitHeight: Math.max(Metrics.targetMin, _pillHeight)
                    padding: 0
                    topInset: _inset
                    bottomInset: _inset
                    checkable: true
                    checked: root.active
                    hoverEnabled: true
                    scale: down ? Metrics.pressScale : 1
                    opacity: Theme.disabledOpacity(togglePill)
                    Keys.forwardTo: HeldKeys
                    onToggled: root.controller.toggleRedactionActive(checked)

                    Accessible.role: Accessible.CheckBox
                    Accessible.name: qsTr("Redaction")

                    Behavior on scale {
                        SnapSpring {
                            epsilon: 0.002
                        }
                    }

                    contentItem: Item {
                        Row {
                            id: toggleContent

                            anchors.centerIn: parent
                            spacing: Metrics.space6

                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "eyeOff"
                                size: Metrics.iconSmall
                                color: togglePill._ink

                                Behavior on color {
                                    Tint {}
                                }
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Redaction")
                                textFormat: Text.PlainText
                                color: togglePill._ink
                                font.family: Metrics.fontUi
                                font.pixelSize: Metrics.textLabel
                                font.weight: Metrics.weightStrong

                                Behavior on color {
                                    Tint {}
                                }
                            }
                        }
                    }

                    background: Rectangle {
                        radius: height / 2
                        color: togglePill.checked ? Theme.accent : togglePill.enabled && togglePill.hovered ? Theme.track : Theme.field
                        border.width: Metrics.lineWidth
                        border.color: togglePill.checked ? Theme.accent : Theme.line

                        Behavior on color {
                            Tint {}
                        }

                        Behavior on border.color {
                            Tint {}
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: parent.radius
                            color: togglePill.checked && togglePill.enabled && togglePill.hovered ? Theme.hover : "transparent"

                            Behavior on color {
                                Tint {}
                            }
                        }

                        FocusRing {
                            target: togglePill
                            around: parent.radius
                        }
                    }
                }

                Chip {
                    objectName: "redactionSummaryChip"
                    anchors.verticalCenter: parent.verticalCenter
                    text: root._summaryText
                    tone: root.active ? "accent" : "neutral"
                }
            }

            Item {
                anchors.left: leftGroup.right
                anchors.leftMargin: Metrics.space10
                anchors.right: rightGroup.left
                anchors.rightMargin: Metrics.space8
                anchors.verticalCenter: parent.verticalCenter
                height: Metrics.controlHeight

                QQC.TextField {
                    id: quickField
                    objectName: "redactionPatternField"

                    anchors.left: parent.left
                    anchors.right: addButton.left
                    anchors.rightMargin: Metrics.space4
                    anchors.verticalCenter: parent.verticalCenter
                    height: Metrics.controlHeight
                    font.family: Metrics.fontMono
                    selectByMouse: true
                    text: root.controller.redactionDraft
                    placeholderText: qsTr("Temporary pattern")
                    Accessible.name: qsTr("Temporary regular expression")
                    Accessible.description: root._hasError ? root.errorText : ""
                    onTextEdited: root.controller.redactionDraft = text
                    onAccepted: root._submitPattern()
                    Keys.onEscapePressed: event => {
                        root.controller.redactionBarOpen = false;
                        event.accepted = true;
                    }

                    Rectangle {
                        anchors.fill: parent
                        visible: root._hasError
                        radius: parent.background && parent.background.radius !== undefined ? parent.background.radius : Metrics.radiusControl + 2
                        color: "transparent"
                        border.width: Metrics.focusWidth
                        border.color: Theme.danger
                    }
                }

                IconButton {
                    id: addButton
                    objectName: "redactionAddButton"

                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: root.controller.redactionDraftValid
                    iconName: "plus"
                    text: qsTr("Add temporary pattern")
                    onClicked: root._submitPattern()
                }
            }

            Row {
                id: rightGroup

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: Metrics.space4

                QQC.Button {
                    objectName: "redactionSettingsButton"
                    anchors.verticalCenter: parent.verticalCenter
                    flat: true
                    text: qsTr("Settings")
                    Accessible.name: qsTr("Privacy settings in Facet")
                    onClicked: root.controller.openPrivacySettings()
                }

                IconButton {
                    objectName: "redactionCloseButton"
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "close"
                    text: qsTr("Hide redaction bar")
                    onClicked: root.controller.redactionBarOpen = false
                }
            }
        }

        // Inline validation message for an invalid temporary regular expression.
        Rectangle {
            objectName: "redactionErrorBanner"
            visible: root._hasError
            width: parent.width
            implicitHeight: Math.max(Metrics.space24, errorTextItem.implicitHeight + 2 * Metrics.space4)
            radius: Metrics.radiusControl
            color: Theme.tint(Theme.danger, 0.14)

            Accessible.role: Accessible.AlertMessage
            Accessible.name: root.errorText

            Icon {
                id: errorIcon

                x: Metrics.space8
                anchors.verticalCenter: parent.verticalCenter
                name: "warning"
                size: Metrics.iconSmall
                color: Theme.danger
            }

            Text {
                id: errorTextItem

                anchors.left: errorIcon.right
                anchors.leftMargin: Metrics.space6
                anchors.right: parent.right
                anchors.rightMargin: Metrics.space8
                anchors.verticalCenter: parent.verticalCenter
                text: root.errorText
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.text
                font.family: Metrics.fontUi
                font.pixelSize: Metrics.textCaption
                font.weight: Metrics.weightBody
            }
        }

        // Active temporary pattern chips for this window session, removable individually or together.
        Item {
            objectName: "redactionChipsRow"
            visible: root._hasTemporary
            width: parent.width
            implicitHeight: Math.max(chipsFlow.implicitHeight, clearButton.implicitHeight)

            Flow {
                id: chipsFlow

                anchors.left: parent.left
                anchors.right: clearButton.left
                anchors.rightMargin: Metrics.space8
                anchors.verticalCenter: parent.verticalCenter
                spacing: Metrics.space6

                Repeater {
                    id: chipRepeater
                    model: root.temporaryPatterns

                    Rectangle {
                        id: chipPill
                        objectName: "redactionTempChip"

                        required property int index
                        required property string modelData

                        implicitWidth: Metrics.space8 + chipText.implicitWidth + Metrics.space4 + Metrics.space16 + Metrics.space4
                        implicitHeight: Math.max(Metrics.lineCaption + 2 * Metrics.space4, chipText.implicitHeight + 2 * Metrics.space2)
                        width: Math.min(implicitWidth, Math.max(Metrics.space32, chipsFlow.width))
                        radius: height / 2
                        color: Theme.track
                        border.width: Metrics.lineWidth
                        border.color: Theme.line

                        Text {
                            id: chipText

                            x: Metrics.space8
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, Math.max(0, chipPill.width - (Metrics.space8 + Metrics.space4 + Metrics.space16 + Metrics.space4)))
                            elide: Text.ElideRight
                            text: chipPill.modelData
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.family: Metrics.fontMono
                            font.pixelSize: Metrics.textCaption
                            font.weight: Metrics.weightBody
                        }

                        T.AbstractButton {
                            id: chipRemove
                            objectName: "redactionTempChipRemove"

                            readonly property real _plate: Metrics.space16
                            readonly property real _inset: Math.max(0, (Metrics.targetMin - _plate) / 2)

                            anchors.right: parent.right
                            anchors.rightMargin: Metrics.space4 - _inset
                            anchors.verticalCenter: parent.verticalCenter
                            width: Metrics.targetMin
                            height: Metrics.targetMin
                            padding: 0
                            topInset: _inset
                            bottomInset: _inset
                            leftInset: _inset
                            rightInset: _inset
                            hoverEnabled: true
                            scale: down ? Metrics.pressScaleSmall : 1
                            opacity: Theme.disabledOpacity(chipRemove)
                            Keys.forwardTo: HeldKeys
                            onClicked: root._removePattern(chipPill.index)

                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Remove temporary pattern %1").arg(chipPill.modelData)

                            Behavior on scale {
                                SnapSpring {
                                    epsilon: 0.002
                                }
                            }

                            contentItem: Item {
                                Icon {
                                    anchors.centerIn: parent
                                    name: "close"
                                    size: Metrics.space12
                                    color: (chipRemove.enabled && chipRemove.hovered) || chipRemove.down ? Theme.text : Theme.muted

                                    Behavior on color {
                                        Tint {}
                                    }
                                }
                            }

                            background: Rectangle {
                                radius: height / 2
                                color: chipRemove.enabled && chipRemove.hovered ? Theme.hover : "transparent"

                                Behavior on color {
                                    Tint {}
                                }

                                FocusRing {
                                    target: chipRemove
                                    around: parent.radius
                                }
                            }
                        }
                    }
                }
            }

            QQC.Button {
                id: clearButton
                objectName: "redactionClearButton"

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                flat: true
                text: qsTr("Clear all")
                Accessible.name: qsTr("Clear all temporary patterns")
                onClicked: root._clearPatterns()
            }
        }
    }

    // Bottom hairline when docked between the tab bar and the terminal panes.
    Rectangle {
        visible: root.docked
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Metrics.lineWidth
        color: Theme.line
    }
}
