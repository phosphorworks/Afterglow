// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

Item {
    id: dialog

    required property QtObject controller
    readonly property bool selector: controller.scriptDialog.kind === "select"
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
                    icon: item.icon || ""
                },
                score: score,
                index: index
            };
        }).filter(entry => entry !== null).sort((a, b) => a.score - b.score || a.index - b.index).map(entry => entry.entry);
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
        height: Math.max(0, Math.min(selectPalette.implicitHeight + 2 * padding, parent.height - 2 * Metrics.space16))
        padding: Metrics.pad
        radius: Metrics.radiusSurface
        clip: true

        Palette {
            id: selectPalette

            width: parent.width
            height: parent.height
            placeholderText: dialog.controller.scriptDialog.title || qsTr("Filter choices")
            model: dialog.matches
            onQueryChanged: current = 0
            onActivated: index => {
                if (index >= 0 && index < dialog.matches.length)
                    dialog.controller.answerScriptDialog(true, dialog.matches[index].id);
            }
            onDismissed: dialog.controller.answerScriptDialog(false, "")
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
            selectByMouse: true
            onAccepted: dialog.controller.answerScriptDialog(true, text)
            Keys.onEscapePressed: dialog.controller.answerScriptDialog(false, "")
        }
    }
}
