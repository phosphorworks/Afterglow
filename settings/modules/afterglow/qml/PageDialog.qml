// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Templates as T
import Phosphor.Design

// A question or a list over the settings app. Its content goes into a card with an answer that `accepted` tells. Each
// answer closes the dialog.
T.Popup {
    id: root

    property alias title: card.title
    property alias text: card.text
    property alias acceptText: card.acceptText
    property alias acceptEnabled: card.acceptEnabled
    property alias rejectText: card.rejectText
    property alias defaultAnswer: card.defaultAnswer
    // What a screen reader reads after `text`, when the content is a part of the question.
    property string details
    default property alias content: card.content
    property int cardWidth: 440
    // The most height that a list in the card can have, so that the buttons stay in the window.
    readonly property real listHeight: Math.max(Metrics.rowHeight * 3, (parent?.height ?? 0) - 240)

    signal accepted

    modal: true
    dim: true
    focus: true
    padding: 0
    closePolicy: T.Popup.CloseOnEscape
    parent: T.Overlay.overlay
    anchors.centerIn: T.Overlay.overlay
    width: Math.min(cardWidth, Math.max(280, (parent?.width ?? 0) - 2 * Metrics.pageMargin))
    height: card.implicitHeight

    onOpened: {
        if (!card.activeFocus)
            card.forceActiveFocus();
    }

    background: Item {}

    T.Overlay.modal: Rectangle {
        color: Theme.shade
    }

    contentItem: DialogCard {
        id: card

        width: root.width
        Accessible.description: [text, root.details].filter(part => part !== "").join(" ")
        rejectText: qsTr("Cancel")
        onAccepted: {
            root.accepted();
            root.close();
        }
        onRejected: root.close()
    }
}
