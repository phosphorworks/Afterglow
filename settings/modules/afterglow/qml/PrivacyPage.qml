// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import Phosphor.Design

// Persistent privacy redaction settings for Afterglow in Facet. Configures all
// Privacy.* settings: startup state, redaction style, mask character, built-in
// presets, title and chrome scope, and up to 256 custom PCRE2 patterns.
Flickable {
    id: root

    required property QtObject controller
    required property QtObject settingsApp

    function revealAnchor(anchor: string): void {
        let target = null;
        if (anchor === "enabled")
            target = enabledRow;
        else if (anchor === "mode")
            target = modeRow;
        else if (anchor === "maskChar")
            target = maskCharRow;
        else if (anchor === "presets")
            target = presetsSection;
        else if (anchor === "redactTitles")
            target = redactTitlesRow;
        else if (anchor === "redactChrome")
            target = redactChromeRow;
        else if (anchor === "patterns")
            target = patternsSection;
        if (!target)
            return;
        Qt.callLater(() => {
            if (!root || !target || !contentColumn)
                return;
            const pos = target.mapToItem(contentColumn, 0, 0);
            const maxY = Math.max(0, root.contentHeight - root.height);
            root.contentY = Math.max(0, Math.min(maxY, pos.y - Metrics.space16));
        });
    }

    clip: true
    boundsBehavior: Flickable.StopAtBounds
    contentWidth: width
    contentHeight: contentColumn.implicitHeight + Metrics.space16
    ScrollBar.vertical: ScrollBar {}

    Column {
        id: contentColumn

        width: parent.width
        spacing: Metrics.gapSection

        // Live style preview above the settings. Shows how Block, Blur and Mask
        // hide matches on a terminal line.
        Rectangle {
            id: previewCard
            objectName: "privacyPreviewCard"

            width: Math.min(parent.width, Metrics.pageWidth)
            implicitHeight: previewCol.implicitHeight + 2 * Metrics.space12
            clip: true
            radius: Metrics.radiusCard
            color: Theme.surface
            border.width: Metrics.lineWidth
            border.color: Theme.line

            Column {
                id: previewCol

                x: Metrics.padCard
                y: Metrics.space12
                width: parent.width - 2 * Metrics.padCard
                spacing: Metrics.space4

                Row {
                    spacing: 0

                    Text {
                        text: "❯ "
                        textFormat: Text.PlainText
                        color: Theme.accent
                        font.family: Metrics.fontMono
                        font.pixelSize: Metrics.textLabel
                        font.weight: Metrics.weightBody
                    }

                    Text {
                        text: "ssh "
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.family: Metrics.fontMono
                        font.pixelSize: Metrics.textLabel
                        font.weight: Metrics.weightBody
                    }

                    RedactedSample {
                        sample: "alex"
                        style: root.controller.mode
                        maskChar: root.controller.maskChar
                    }

                    Text {
                        text: "@"
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.family: Metrics.fontMono
                        font.pixelSize: Metrics.textLabel
                        font.weight: Metrics.weightBody
                    }

                    RedactedSample {
                        sample: "10.0.4.12"
                        style: root.controller.mode
                        maskChar: root.controller.maskChar
                    }
                }

                Row {
                    spacing: 0

                    Text {
                        text: "API_TOKEN="
                        textFormat: Text.PlainText
                        color: Theme.muted
                        font.family: Metrics.fontMono
                        font.pixelSize: Metrics.textLabel
                        font.weight: Metrics.weightBody
                    }

                    RedactedSample {
                        sample: "sk-demo-9482a7c1"
                        style: root.controller.mode
                        maskChar: root.controller.maskChar
                    }

                    Text {
                        text: "  ticket="
                        textFormat: Text.PlainText
                        color: Theme.muted
                        font.family: Metrics.fontMono
                        font.pixelSize: Metrics.textLabel
                        font.weight: Metrics.weightBody
                    }

                    RedactedSample {
                        sample: "ACME-482190"
                        style: root.controller.mode
                        maskChar: root.controller.maskChar
                    }
                }
            }
        }

        SettingSection {
            width: Math.min(parent.width, Metrics.pageWidth)
            text: qsTr("Redaction")

            SettingGroup {
                width: parent.width

                SettingRow {
                    id: enabledRow
                    objectName: "privacyEnabledRow"

                    text: qsTr("Start windows with redaction")
                    modified: root.controller.enabledModified
                    onReset: root.controller.resetField("enabled")

                    Switch {
                        objectName: "privacyEnabledSwitch"
                        checked: root.controller.enabled
                        Accessible.name: enabledRow.text
                        onToggled: root.controller.enabled = checked
                    }
                }

                SettingRow {
                    id: modeRow
                    objectName: "privacyModeRow"

                    text: qsTr("Style")
                    modified: root.controller.modeModified
                    onReset: root.controller.resetField("mode")

                    Segmented {
                        id: modeSegmented
                        objectName: "privacyModeSegmented"
                        label: modeRow.text
                        options: [
                            {
                                "value": "block",
                                "text": qsTr("Block")
                            },
                            {
                                "value": "blur",
                                "text": qsTr("Blur")
                            },
                            {
                                "value": "mask",
                                "text": qsTr("Mask")
                            }
                        ]
                        onPicked: pickedValue => root.controller.mode = String(pickedValue)

                        Binding {
                            target: modeSegmented
                            property: "value"
                            value: root.controller.mode
                            restoreMode: Binding.RestoreNone
                        }
                    }
                }

                SettingRow {
                    id: maskCharRow
                    objectName: "privacyMaskCharRow"

                    text: qsTr("Mask character")
                    enabled: root.controller.mode === "mask"
                    modified: root.controller.maskCharModified
                    onReset: {
                        root.controller.resetField("maskChar");
                        maskCharField.text = root.controller.maskChar;
                    }

                    TextField {
                        id: maskCharField
                        objectName: "privacyMaskCharField"

                        width: 64
                        height: Metrics.controlHeight
                        horizontalAlignment: Text.AlignHCenter
                        font.family: Metrics.fontMono
                        maximumLength: 2
                        placeholderText: "•"
                        Accessible.name: maskCharRow.text
                        onTextEdited: {
                            if (root.controller.isValidMaskChar(text))
                                root.controller.maskChar = text;
                        }

                        Binding {
                            target: maskCharField
                            property: "text"
                            value: root.controller.maskChar
                            when: !maskCharField.activeFocus
                            restoreMode: Binding.RestoreNone
                        }

                        Connections {
                            target: root.controller
                            function onInlineEditsReset(): void {
                                maskCharField.text = root.controller.maskChar;
                            }
                        }
                    }
                }
            }
        }

        SettingSection {
            id: presetsSection

            width: Math.min(parent.width, Metrics.pageWidth)
            text: qsTr("Built-in rules")

            SettingGroup {
                width: parent.width

                SettingRow {
                    id: usernameRow

                    text: qsTr("User name")
                    modified: root.controller.presetUsernameModified
                    onReset: root.controller.resetField("presetUsername")

                    Switch {
                        objectName: "presetUsernameSwitch"
                        checked: root.controller.presetUsername
                        Accessible.name: usernameRow.text
                        onToggled: root.controller.presetUsername = checked
                    }
                }

                SettingRow {
                    id: homeRow

                    text: qsTr("Home folder")
                    modified: root.controller.presetHomeModified
                    onReset: root.controller.resetField("presetHome")

                    Switch {
                        objectName: "presetHomeSwitch"
                        checked: root.controller.presetHome
                        Accessible.name: homeRow.text
                        onToggled: root.controller.presetHome = checked
                    }
                }

                SettingRow {
                    id: emailRow

                    text: qsTr("Email addresses")
                    modified: root.controller.presetEmailModified
                    onReset: root.controller.resetField("presetEmail")

                    Switch {
                        objectName: "presetEmailSwitch"
                        checked: root.controller.presetEmail
                        Accessible.name: emailRow.text
                        onToggled: root.controller.presetEmail = checked
                    }
                }

                SettingRow {
                    id: ipRow

                    text: qsTr("IP addresses")
                    modified: root.controller.presetIpModified
                    onReset: root.controller.resetField("presetIp")

                    Switch {
                        objectName: "presetIpSwitch"
                        checked: root.controller.presetIp
                        Accessible.name: ipRow.text
                        onToggled: root.controller.presetIp = checked
                    }
                }

                SettingRow {
                    id: tokensRow

                    text: qsTr("Tokens and keys")
                    modified: root.controller.presetTokensModified
                    onReset: root.controller.resetField("presetTokens")

                    Switch {
                        objectName: "presetTokensSwitch"
                        checked: root.controller.presetTokens
                        Accessible.name: tokensRow.text
                        onToggled: root.controller.presetTokens = checked
                    }
                }
            }
        }

        SettingSection {
            width: Math.min(parent.width, Metrics.pageWidth)
            text: qsTr("Scope")

            SettingGroup {
                width: parent.width

                SettingRow {
                    id: redactTitlesRow

                    text: qsTr("Window titles and tabs")
                    modified: root.controller.redactTitlesModified
                    onReset: root.controller.resetField("redactTitles")

                    Switch {
                        objectName: "redactTitlesSwitch"
                        checked: root.controller.redactTitles
                        Accessible.name: redactTitlesRow.text
                        onToggled: root.controller.redactTitles = checked
                    }
                }

                SettingRow {
                    id: redactChromeRow

                    text: qsTr("Script docks")
                    modified: root.controller.redactChromeModified
                    onReset: root.controller.resetField("redactChrome")

                    Switch {
                        objectName: "redactChromeSwitch"
                        checked: root.controller.redactChrome
                        Accessible.name: redactChromeRow.text
                        onToggled: root.controller.redactChrome = checked
                    }
                }
            }
        }

        // Persistent PCRE2 regular expressions (`Privacy.patterns`, up to 256).
        // Users edit or remove saved patterns inline and add new ones with
        // immediate validation feedback.
        SettingSection {
            id: patternsSection

            width: Math.min(parent.width, Metrics.pageWidth)
            text: qsTr("Custom patterns")

            trailing: Chip {
                objectName: "patternCountChip"
                text: qsTr("%1 of %2").arg(root.controller.patternCount).arg(root.controller.maxPatterns)
            }

            SettingGroup {
                width: parent.width

                Repeater {
                    id: patternRepeater
                    model: root.controller.patterns

                    Item {
                        id: patternRow

                        required property int index
                        required property string modelData
                        property string rowError: ""

                        width: parent.width
                        implicitHeight: Math.max(Metrics.rowHeight, Metrics.controlHeight + 2 * Metrics.space8)

                        Rectangle {
                            width: parent.width
                            height: Metrics.lineWidth
                            color: Theme.line
                            visible: patternRow.index > 0
                        }

                        TextField {
                            id: editField
                            objectName: "patternEditField"

                            anchors.left: parent.left
                            anchors.right: removePattern.left
                            anchors.rightMargin: Metrics.space8
                            anchors.verticalCenter: parent.verticalCenter
                            height: Metrics.controlHeight
                            font.family: Metrics.fontMono
                            text: patternRow.modelData
                            Accessible.name: qsTr("Custom pattern %1").arg(patternRow.index + 1)
                            Accessible.description: patternRow.rowError
                            onTextEdited: {
                                patternRow.rowError = root.controller.validatePattern(text);
                                root.controller.setRowEditError(patternRow.index, patternRow.rowError);
                            }
                            onAccepted: {
                                if (root.controller.updatePattern(patternRow.index, text))
                                    patternRow.rowError = "";
                                else
                                    patternRow.rowError = root.controller.validatePattern(text);
                            }
                            onEditingFinished: {
                                if (text === patternRow.modelData) {
                                    patternRow.rowError = "";
                                    root.controller.setRowEditError(patternRow.index, "");
                                    return;
                                }
                                if (root.controller.updatePattern(patternRow.index, text)) {
                                    patternRow.rowError = "";
                                } else {
                                    patternRow.rowError = root.controller.validatePattern(text);
                                }
                            }

                            Connections {
                                target: root.controller
                                function onInlineEditsReset(): void {
                                    editField.text = patternRow.modelData;
                                    patternRow.rowError = "";
                                }
                            }

                            Rectangle {
                                anchors.fill: parent
                                visible: patternRow.rowError !== ""
                                radius: parent.background && parent.background.radius !== undefined ? parent.background.radius : Metrics.radiusControl + 2
                                color: "transparent"
                                border.width: Metrics.focusWidth
                                border.color: Theme.danger
                            }
                        }

                        IconButton {
                            id: removePattern

                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            iconName: "close"
                            text: qsTr("Remove pattern %1").arg(patternRow.index + 1)
                            onClicked: root.controller.removePattern(patternRow.index)
                        }
                    }
                }

                Item {
                    width: parent.width
                    implicitHeight: Math.max(Metrics.rowHeight, Metrics.controlHeight + 2 * Metrics.space8)

                    Rectangle {
                        width: parent.width
                        height: Metrics.lineWidth
                        color: Theme.line
                        visible: root.controller.patternCount > 0
                    }

                    TextField {
                        id: newPattern
                        objectName: "newPatternField"

                        anchors.left: parent.left
                        anchors.right: addPattern.left
                        anchors.rightMargin: Metrics.space8
                        anchors.verticalCenter: parent.verticalCenter
                        height: Metrics.controlHeight
                        font.family: Metrics.fontMono
                        enabled: root.controller.canAddPattern
                        text: root.controller.draftPattern
                        placeholderText: qsTr("Regular expression")
                        Accessible.name: qsTr("New custom pattern")
                        Accessible.description: root.controller.draftError
                        onTextEdited: root.controller.draftPattern = text
                        onAccepted: {
                            if (root.controller.canAddPattern && root.controller.draftValid)
                                root.controller.addPattern(text);
                        }

                        Rectangle {
                            anchors.fill: parent
                            visible: root.controller.draftError !== ""
                            radius: parent.background && parent.background.radius !== undefined ? parent.background.radius : Metrics.radiusControl + 2
                            color: "transparent"
                            border.width: Metrics.focusWidth
                            border.color: Theme.danger
                        }
                    }

                    Button {
                        id: addPattern
                        objectName: "addPatternButton"

                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        enabled: root.controller.canAddPattern && root.controller.draftValid
                        text: qsTr("Add")
                        Accessible.name: qsTr("Add custom pattern")
                        onClicked: root.controller.addPattern(newPattern.text)
                    }
                }
            }

            InlineMessage {
                id: patternErrorMessage
                objectName: "patternErrorMessage"

                width: parent.width
                visible: root.controller.patternError !== ""
                kind: "error"
                text: root.controller.patternError
            }
        }
    }

    // One redacted span in the live preview card. Preserves the exact character
    // width of the hidden text in Block, Blur and Mask styles.
    component RedactedSample: Item {
        id: span

        required property string sample
        required property string style
        property string maskChar: "•"

        readonly property int _cells: Math.max(2, Math.ceil(span.sample.length / 2))

        implicitWidth: measure.implicitWidth
        implicitHeight: measure.implicitHeight

        Text {
            id: measure

            text: span.style === "mask" ? span.maskChar.repeat(span.sample.length) : span.sample
            textFormat: Text.PlainText
            color: span.style === "mask" ? Theme.accent : "transparent"
            font.family: Metrics.fontMono
            font.pixelSize: Metrics.textLabel
            font.weight: span.style === "mask" ? Metrics.weightStrongMono : Metrics.weightBody
        }

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: Metrics.space2
            anchors.bottomMargin: Metrics.space2
            visible: span.style === "block"
            radius: Metrics.space2
            color: Theme.muted
        }

        Row {
            id: blurRow

            anchors.fill: parent
            anchors.topMargin: Metrics.space2
            anchors.bottomMargin: Metrics.space2
            visible: span.style === "blur"
            spacing: Metrics.lineWidth
            clip: true

            Repeater {
                model: span._cells

                Rectangle {
                    required property int index

                    width: Math.max(Metrics.space6, (blurRow.width - (span._cells - 1) * blurRow.spacing) / span._cells)
                    height: blurRow.height
                    radius: Metrics.space2
                    color: index % 2 === 0 ? Theme.tint(Theme.muted, 0.55) : Theme.tint(Theme.muted, 0.32)
                }
            }
        }
    }
}
