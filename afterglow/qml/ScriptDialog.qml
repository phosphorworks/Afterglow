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
    readonly property var matches: {
        const needle = selectPalette.query.toLowerCase();
        const items = controller.scriptDialog.items || [];
        return items.map((item, index) => {
            const text = (item.title || "").toLowerCase();
            let at = 0;
            let score = 0;
            for (let i = 0; i < needle.length; ++i) {
                const next = text.indexOf(needle[i], at);
                if (next < 0)
                    return null;
                score += next - at;
                at = next + 1;
            }
            return {
                entry: {
                    id: item.id,
                    text: item.title || "",
                    detail: item.detail || "",
                    icon: item.icon || "",
                    tone: dialog.paletteTone(item.tone || "")
                },
                score: score,
                index: index
            };
        }).filter(entry => entry !== null).sort((a, b) => a.score - b.score || a.index - b.index).map(entry => entry.entry);
    }

    // The word of the Palette for the tone of a script, or no word.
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
        if (selector)
            selectPalette.takeFocus();
        else
            input.forceActiveFocus();
    }

    Scrim {
        controller: dialog.controller
        onDismissed: dialog.controller.answerScriptDialog(false, "")
    }

    // Script select list: same surface as the command palette.
    Surface {
        visible: dialog.selector
        anchors.centerIn: parent
        width: Math.max(0, Math.min(544, parent.width - 2 * Metrics.space16))
        height: Math.max(0, Math.min(selectPalette.implicitHeight + selectNote.space + 2 * padding, parent.height - 2 * Metrics.space16))
        padding: Metrics.pad
        radius: Metrics.radiusSurface
        clip: true

        Palette {
            id: selectPalette

            width: parent.width
            height: parent.height - selectNote.space
            placeholderText: dialog.controller.scriptDialog.title || qsTr("Filter choices")
            model: dialog.matches
            onQueryChanged: current = 0
            onActivated: index => {
                if (index >= 0 && index < dialog.matches.length)
                    dialog.controller.answerScriptDialog(true, dialog.matches[index].id);
            }
            onDismissed: dialog.controller.answerScriptDialog(false, "")
        }

        DialogNote {
            id: selectNote

            anchors.bottom: parent.bottom
            width: parent.width
            text: dialog.note
        }
    }

    // Script text prompt.
    DialogCard {
        id: inputCard

        visible: !dialog.selector
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(parent.height * 0.14)
        width: Math.min(460, parent.width - 2 * Metrics.space16)
        title: dialog.controller.scriptDialog.title || qsTr("Script")
        acceptText: qsTr("Accept")
        rejectText: qsTr("Cancel")
        defaultAnswer: "accept"
        onAccepted: dialog.controller.answerScriptDialog(true, input.text)
        onRejected: dialog.controller.answerScriptDialog(false, "")

        QQC.TextField {
            id: input

            width: parent.width
            maximumLength: 4096
            placeholderText: qsTr("Enter text")
            Accessible.name: dialog.controller.scriptDialog.title || placeholderText
            Accessible.description: dialog.note
            selectByMouse: true
            onAccepted: dialog.controller.answerScriptDialog(true, text)
            Keys.onEscapePressed: dialog.controller.answerScriptDialog(false, "")
        }

        DialogNote {
            width: parent.width
            text: dialog.note
        }
    }

    // The note of the script: plain text, muted, on as many lines as it needs.
    component DialogNote: Text {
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
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
}
