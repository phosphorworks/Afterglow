// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

Item {
    id: dialog

    required property QtObject controller
    readonly property bool selector: controller.scriptDialog.kind === "select"
    // A text of the script below the list or the field, for example what an answer does.
    readonly property string note: controller.scriptDialog.note || ""
    // The key hints of a select, in a line below the list: [{ keys, label }].
    readonly property var hints: controller.scriptDialog.hints || []
    // The entry whose actions show in the panel beside the list, or null.
    property var actionsOf: null
    property int actionCurrent: 0
    readonly property var actionItems: actionsOf ? actionsOf.actions.items || [] : []
    readonly property var matches: {
        const needle = selectPalette.query.toLowerCase();
        const items = controller.scriptDialog.items || [];
        return items.map((item, index) => {
            const text = (item.title || "").toLowerCase();
            let at = 0;
            let score = 0;
            const marks = [];
            for (let i = 0; i < needle.length; ++i) {
                const next = text.indexOf(needle[i], at);
                if (next < 0)
                    return null;
                score += next - at;
                marks.push(next);
                at = next + 1;
            }
            return {
                entry: {
                    id: item.id,
                    text: item.title || "",
                    detail: item.detail || "",
                    icon: item.icon || "",
                    tone: dialog.paletteTone(item.tone || ""),
                    // The lower case of a title can have another length: then no marks.
                    marks: text.length === (item.title || "").length ? marks : [],
                    actions: item.actions || null
                },
                score: score,
                index: index
            };
        }).filter(entry => entry !== null).sort((a, b) => a.score - b.score || a.index - b.index).map(entry => entry.entry);
    }

    // The color of the tone of a script.
    function toneColor(tone: string): color {
        switch (dialog.paletteTone(tone)) {
        case "muted":
            return Theme.muted;
        case "accent":
            return Theme.accent;
        case "warning":
            return Theme.warning;
        case "danger":
            return Theme.danger;
        case "success":
            return Theme.success;
        }
        return Theme.text;
    }

    // Answers with the entry at `index` of the list, or opens its actions.
    function choose(index: int): void {
        if (index < 0 || index >= dialog.matches.length)
            return;
        const entry = dialog.matches[index];
        if (entry.actions) {
            dialog.actionCurrent = 0;
            dialog.actionsOf = entry;
            actionsPanel.forceActiveFocus();
        } else
            dialog.controller.answerScriptDialog(true, entry.id, "");
    }

    // Back from the actions to the list.
    function closeActions(): void {
        dialog.actionsOf = null;
        selectPalette.takeFocus();
    }

    // The word of the Palette for the tone of a script, or no word. TerminalWindow::updatePaletteActions maps
    // the tone of a command in the same way.
    function paletteTone(tone: string): string {
        switch (tone) {
        case "muted":
            return "muted";
        case "accent":
            return "accent";
        case "blocked":
            return "warning";
        case "error":
            return "danger";
        case "done":
            return "success";
        }
        return "";
    }

    Component.onCompleted: {
        if (!selector) {
            input.text = controller.scriptDialog.text || "";
            input.selectAll();
        }
    }

    function takeFocus(): void {
        if (selector && actionsOf)
            actionsPanel.forceActiveFocus();
        else if (selector)
            selectPalette.takeFocus();
        else
            input.forceActiveFocus();
    }

    Scrim {
        anchors.fill: parent
        shown: true
        dismissOnEscape: false
        onDismissed: dialog.controller.answerScriptDialog(false, "", "")
    }

    // Script select list: the title above the field, the list, the note and the key hints. The actions of an
    // entry show in a panel beside it.
    Row {
        id: selectRow

        visible: dialog.selector
        anchors.horizontalCenter: parent.horizontalCenter
        // The list stays where it is when the actions open: the row takes its place from the list only.
        y: Math.max(Metrics.space16, Math.round((parent.height - selectSurface.height) / 2))
        spacing: Metrics.gap

        Surface {
            id: selectSurface

            width: Math.max(0, Math.min(dialog.actionsOf ? Metrics.readingWidth : Metrics.pageWidth, dialog.width - 2 * Metrics.space16 - (dialog.actionsOf ? actionsColumn.width + Metrics.gap : 0)))
            height: Math.max(0, Math.min(selectLabel.space + selectPalette.implicitHeight + selectNote.space + selectHints.space + 2 * padding, dialog.height - 2 * Metrics.space16))
            padding: Metrics.pad
            radius: Metrics.radiusSurface
            clip: true

            // A click on the surface outside its rows does not reach the scrim, which cancels the dialog.
            MouseArea {
                anchors.fill: parent
                anchors.margins: -selectSurface.padding
                acceptedButtons: Qt.AllButtons
            }

            // The title of the select: what the list is.
            Text {
                id: selectLabel

                readonly property real space: visible ? implicitHeight + Metrics.space8 : 0

                width: parent.width
                visible: text !== ""
                text: dialog.controller.scriptDialog.title || ""
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: Theme.muted
                font.family: Metrics.fontUi
                font.pixelSize: Metrics.textLabel
                font.weight: Metrics.weightBody
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Palette {
                id: selectPalette

                y: selectLabel.space
                width: parent.width
                height: parent.height - selectLabel.space - selectNote.space - selectHints.space
                placeholderText: qsTr("Type to filter")
                accessibleName: dialog.controller.scriptDialog.title || placeholderText
                marker: true
                model: dialog.matches
                onQueryChanged: {
                    current = 0;
                    dialog.actionsOf = null;
                }
                // The panel shows the actions of the current entry only.
                onCurrentChanged: if (dialog.actionsOf && dialog.matches[current] !== dialog.actionsOf)
                    dialog.actionsOf = null
                onActivated: index => dialog.choose(index)
                onDismissed: dialog.controller.answerScriptDialog(false, "", "")
            }

            // While the actions show, the list does not follow the pointer, so the panel and the list stay in
            // step. A click on the list or the field goes back to the list.
            MouseArea {
                x: selectPalette.x
                y: selectPalette.y
                width: selectPalette.width
                height: selectPalette.height
                visible: dialog.actionsOf !== null
                hoverEnabled: true
                onClicked: dialog.closeActions()
            }

            DialogNote {
                id: selectNote

                anchors.bottom: selectHints.top
                anchors.bottomMargin: selectHints.space > 0 ? Metrics.gap : 0
                width: parent.width
                text: dialog.note
            }

            // The key hints: each key in the accent color, then what it does.
            Row {
                id: selectHints

                readonly property real space: visible ? height + Metrics.gap : 0

                anchors.bottom: parent.bottom
                width: parent.width
                visible: dialog.hints.length > 0
                spacing: Metrics.space16
                clip: true

                Repeater {
                    model: dialog.hints

                    Row {
                        required property var modelData

                        spacing: Metrics.space4

                        Text {
                            text: parent.modelData.keys
                            textFormat: Text.PlainText
                            color: Theme.accent
                            font.family: Metrics.fontUi
                            font.pixelSize: Metrics.textLabel
                            font.weight: Metrics.weightStrong
                        }
                        Text {
                            text: parent.modelData.label
                            textFormat: Text.PlainText
                            color: Theme.muted
                            font.family: Metrics.fontUi
                            font.pixelSize: Metrics.textLabel
                            font.weight: Metrics.weightBody
                        }
                    }
                }
            }
        }

        // The actions of the chosen entry: a title, the actions with a bar at the current one, and the note
        // below the panel. Up and Down move, Return takes, Escape and Left go back to the list.
        Column {
            id: actionsColumn

            visible: dialog.actionsOf !== null
            width: visible ? Math.min(Metrics.sidePanelWidth, Math.max(0, dialog.width / 2 - 2 * Metrics.space16)) : 0
            spacing: Metrics.space8

            Surface {
                id: actionsSurface

                // The panel ends above the bottom of the window, with its note below it. The list scrolls.
                readonly property real most: dialog.height - selectRow.y - Metrics.space16 - (actionsNote.visible ? actionsNote.implicitHeight + actionsColumn.spacing : 0)

                width: parent.width
                height: Math.max(0, Math.min(actionsTitle.height + actionsList.contentHeight + 2 * padding + Metrics.space8, most))
                padding: Metrics.space8
                radius: Metrics.radiusSurface
                clip: true

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -actionsSurface.padding
                    acceptedButtons: Qt.AllButtons
                }

                FocusScope {
                    id: actionsPanel

                    objectName: "scriptDialogActions"
                    width: parent.width
                    height: parent.height
                    Accessible.role: Accessible.List
                    Accessible.name: actionsTitle.text

                    Keys.onUpPressed: dialog.actionCurrent = Math.max(0, dialog.actionCurrent - 1)
                    Keys.onDownPressed: dialog.actionCurrent = Math.min(dialog.actionItems.length - 1, dialog.actionCurrent + 1)
                    // A held Return that opened the panel repeats: only a new press takes an action.
                    Keys.onReturnPressed: event => {
                        if (!event.isAutoRepeat)
                            actionsPanel.take(dialog.actionCurrent);
                    }
                    Keys.onEnterPressed: event => {
                        if (!event.isAutoRepeat)
                            actionsPanel.take(dialog.actionCurrent);
                    }
                    // Escape goes back to the list when it is released. Its repeats while the key is held stay in
                    // the panel, so none of them reaches the field, where Escape clears the text and cancels.
                    property bool escapeDown: false
                    Keys.onEscapePressed: event => {
                        if (!event.isAutoRepeat)
                            actionsPanel.escapeDown = true;
                    }
                    Keys.onReleased: event => {
                        if (event.key !== Qt.Key_Escape || event.isAutoRepeat || !actionsPanel.escapeDown) {
                            event.accepted = false;
                            return;
                        }
                        actionsPanel.escapeDown = false;
                        dialog.closeActions();
                    }
                    Keys.onLeftPressed: dialog.closeActions()
                    // Tab stays in the panel: the list and the panel change only with Left, Escape and Enter.
                    Keys.onTabPressed: event => event.accepted = true
                    Keys.onBacktabPressed: event => event.accepted = true

                    function take(index: int): void {
                        if (dialog.actionsOf && index >= 0 && index < dialog.actionItems.length)
                            dialog.controller.answerScriptDialog(true, dialog.actionsOf.id, dialog.actionItems[index].id);
                    }

                    Text {
                        id: actionsTitle

                        width: parent.width
                        leftPadding: Metrics.padRow
                        bottomPadding: Metrics.space8
                        text: dialog.actionsOf ? dialog.actionsOf.actions.title || dialog.actionsOf.text : ""
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Theme.muted
                        font.family: Metrics.fontUi
                        font.pixelSize: Metrics.textLabel
                        font.weight: Metrics.weightBody
                        Accessible.role: Accessible.Heading
                        Accessible.name: text

                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: Metrics.lineWidth
                            color: Theme.line
                        }
                    }

                    ListView {
                        id: actionsList

                        y: actionsTitle.height + Metrics.space8
                        width: parent.width
                        height: Math.max(0, parent.height - y)
                        clip: true
                        focus: true
                        boundsBehavior: Flickable.StopAtBounds
                        // The keys of the panel move the current action: the list takes none of its own.
                        keyNavigationEnabled: false
                        model: dialog.actionItems
                        currentIndex: dialog.actionCurrent
                        highlightFollowsCurrentItem: false
                        // The current action stays in view.
                        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

                        delegate: Rectangle {
                            id: actionRow

                            required property int index
                            required property var modelData
                            readonly property bool isCurrent: index === dialog.actionCurrent

                            objectName: "scriptDialogAction"
                            width: actionsList.width
                            height: Metrics.listRowHeight
                            radius: Metrics.radiusControl
                            color: isCurrent ? Theme.selected : "transparent"
                            // The current action has the focus, so a screen reader says it when it changes.
                            focus: isCurrent
                            activeFocusOnTab: false
                            Accessible.role: Accessible.ListItem
                            Accessible.name: modelData.title + (modelData.detail ? " " + modelData.detail : "")
                            Accessible.selected: isCurrent

                            Rectangle {
                                objectName: "marker"
                                width: Metrics.markerWidth
                                height: Math.max(0, parent.height - 2 * Metrics.radiusControl)
                                anchors.verticalCenter: parent.verticalCenter
                                radius: width / 2
                                visible: actionRow.isCurrent
                                color: Theme.accent
                            }

                            Row {
                                x: Metrics.padRow
                                width: parent.width - 2 * Metrics.padRow
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: Metrics.space8
                                clip: true

                                Text {
                                    objectName: "actionText"
                                    // A long title ends in an ellipsis, and the detail stays in view.
                                    width: Math.min(implicitWidth, parent.width - (actionDetail.visible ? actionDetail.implicitWidth + parent.spacing : 0))
                                    anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideRight
                                    text: actionRow.modelData.title
                                    textFormat: Text.PlainText
                                    color: dialog.toneColor(actionRow.modelData.tone || "")
                                    font.family: Metrics.fontUi
                                    font.pixelSize: Metrics.textRow
                                    font.weight: Metrics.weightStrong
                                }
                                Text {
                                    id: actionDetail

                                    visible: text !== ""
                                    text: actionRow.modelData.detail || ""
                                    textFormat: Text.PlainText
                                    color: Theme.muted
                                    font.family: Metrics.fontUi
                                    font.pixelSize: Metrics.textLabel
                                    font.weight: Metrics.weightBody
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                onEntered: dialog.actionCurrent = actionRow.index
                                onClicked: actionsPanel.take(actionRow.index)
                            }
                        }
                    }
                }
            }

            DialogNote {
                id: actionsNote

                width: parent.width
                leftPadding: Metrics.space4
                text: dialog.actionsOf ? dialog.actionsOf.actions.note || "" : ""
            }
        }
    }

    // Script text prompt.
    MouseArea {
        anchors.fill: inputCard
        visible: inputCard.visible
        acceptedButtons: Qt.AllButtons
    }

    DialogCard {
        id: inputCard

        visible: !dialog.selector
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(parent.height * 0.14)
        width: Math.min(460, parent.width - 2 * Metrics.space16)
        // The title says what the field takes: a muted label above it, as the select has.
        title: dialog.controller.scriptDialog.title || qsTr("Script")
        titleStyle: "label"
        acceptText: qsTr("Accept")
        rejectText: qsTr("Cancel")
        defaultAnswer: "accept"
        onAccepted: dialog.controller.answerScriptDialog(true, input.text, "")
        onRejected: dialog.controller.answerScriptDialog(false, "", "")

        QQC.TextField {
            id: input

            width: parent.width
            maximumLength: 4096
            placeholderText: qsTr("Enter text")
            Accessible.name: dialog.controller.scriptDialog.title || placeholderText
            Accessible.description: dialog.note
            selectByMouse: true
            onAccepted: dialog.controller.answerScriptDialog(true, text, "")
            Keys.onEscapePressed: dialog.controller.answerScriptDialog(false, "", "")
        }

        DialogNote {
            width: parent.width
            text: dialog.note
        }
    }

    // The note of the script: plain text, muted, on as many lines as it needs.
    component DialogNote: Text {
        // A click on the note does not reach the scrim.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
        }

        // The height that the note takes below the list, with its gap: none without a note.
        readonly property real space: visible ? implicitHeight + Metrics.gap : 0

        visible: text !== ""
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        maximumLineCount: 6
        elide: Text.ElideRight
        color: Theme.muted
        font.family: Metrics.fontUi
        font.pixelSize: Metrics.textLabel
        font.weight: Metrics.weightBody
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
}
