// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// A setting with the modifier keys to hold, for example "ctrl+shift". A click on the keys starts the capture, and the
// keys that the user holds and releases become the value. Escape stops the capture.
PageRow {
    id: root

    readonly property var _modifiers: [
        {
            "word": "ctrl",
            "text": qsTr("Ctrl"),
            "key": Qt.Key_Control,
            "flag": Qt.ControlModifier
        },
        {
            "word": "shift",
            "text": qsTr("Shift"),
            "key": Qt.Key_Shift,
            "flag": Qt.ShiftModifier
        },
        {
            "word": "alt",
            "text": qsTr("Alt"),
            "key": Qt.Key_Alt,
            "flag": Qt.AltModifier
        },
        {
            "word": "super",
            "text": qsTr("Meta"),
            "key": Qt.Key_Meta,
            "flag": Qt.MetaModifier
        }
    ]
    readonly property var _words: String(value).toLowerCase().split("+").map(word => word.trim())

    TriggerList {
        id: list

        // Whether the last key that went down is no modifier.
        property bool isOtherKey: false
        // How the keys got the focus, so that the focus ring stays with the keyboard.
        property int reason: Qt.OtherFocusReason

        function _isModifier(key: int): bool {
            return [Qt.Key_Control, Qt.Key_Shift, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_Super_L, Qt.Key_Super_R].includes(key);
        }
        function stop(): void {
            capturing = -1;
            nextItemInFocusChain().forceActiveFocus(reason);
        }

        label: root.label
        maximum: 1
        triggers: [root._modifiers.filter(modifier => root._words.includes(modifier.word)).map(modifier => modifier.text)]
        onChangeRequested: index => {
            isOtherKey = false;
            reason = Window.activeFocusItem?.focusReason ?? Qt.OtherFocusReason;
            capturing = index;
            forceActiveFocus(Qt.OtherFocusReason);
        }
        onActiveFocusChanged: {
            if (!activeFocus)
                capturing = -1;
            else if (capturing < 0)
                // The window is active again. The list has no focus ring and takes no key, so the keys get the focus.
                stop();
        }

        Keys.onPressed: event => {
            if (capturing < 0) {
                // A held Escape that stopped the capture must not also close what the row is in.
                event.accepted = event.isAutoRepeat && event.key === Qt.Key_Escape;
                return;
            }
            event.accepted = true;
            if (event.key === Qt.Key_Escape) {
                stop();
                return;
            }
            isOtherKey = !_isModifier(event.key);
        }
        // The keyboard still holds all keys at a release, and Qt takes out the one of the event. That one is wrong for
        // Alt after Shift, which many layouts give the key Meta. To put it back gives the real keys for each layout.
        Keys.onReleased: event => {
            if (capturing < 0)
                return;
            event.accepted = true;
            if (!_isModifier(event.key) || isOtherKey)
                return;
            const all = event.modifiers ^ (root._modifiers.find(modifier => modifier.key === event.key)?.flag ?? 0);
            const taken = root._modifiers.filter(modifier => all & modifier.flag);
            if (taken.length === 0)
                return;
            root.write(taken.map(modifier => modifier.word).join("+"));
            stop();
        }
    }
}
