// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// Asks before a program reads or replaces the clipboard (OSC 52 or OSC
// 5522). A program can open this prompt while the user types, so nothing
// here allows on a key typed for the shell: Deny holds the focus, Return
// answers only the button that has it, and "a" counts only when pressed on
// its own.
Item {
    id: prompt

    required property QtObject controller
    readonly property bool canRemember: controller.clipboardPromptName.length > 0

    function focusNamedButton(item: Item, name: string): bool {
        if (!item)
            return false;
        if (item.objectName === name && item.visible) {
            item.forceActiveFocus();
            return true;
        }
        for (let i = 0; i < item.children.length; ++i) {
            if (focusNamedButton(item.children[i], name))
                return true;
        }
        return false;
    }

    // Called by Chrome.qml when this is the topmost open overlay.
    function takeFocus(): void {
        if (!focusNamedButton(card, "reject"))
            card.forceActiveFocus();
    }

    Scrim {
        anchors.fill: parent
        shown: prompt.visible
        dismissOnEscape: false
        onDismissed: prompt.controller.answerClipboard(0)
    }

    MouseArea {
        anchors.fill: card
        acceptedButtons: Qt.AllButtons
    }

    DialogCard {
        id: card

        anchors.centerIn: parent
        width: Math.min(480, parent.width - 2 * Metrics.space16)
        title: qsTr("Allow clipboard access?")
        text: prompt.controller.clipboardPromptText
        defaultAnswer: "reject"
        acceptText: qsTr("Allow once")
        rejectText: qsTr("Deny")
        // The text above already names the program. A plain label keeps a name
        // from the terminal out of the mnemonic and rich text steps.
        extraText: prompt.canRemember ? qsTr("Always allow") : ""
        onAccepted: prompt.controller.answerClipboard(1)
        onRejected: prompt.controller.answerClipboard(0)
        onExtraClicked: prompt.controller.answerClipboard(2)

        // Keeps DialogCard's body column visible when text changes from empty
        // (DialogCard binds body.visible to sentence.visible || children.length > 1).
        Item {
            visible: false
        }

        Keys.onPressed: event => {
            if (event.key === Qt.Key_A && prompt.canRemember && !event.isAutoRepeat && (event.modifiers & ~Qt.KeypadModifier) === Qt.NoModifier) {
                prompt.controller.answerClipboard(2);
                event.accepted = true;
            }
        }
    }
}
