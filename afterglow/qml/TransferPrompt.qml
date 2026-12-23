// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The question before a file transfer (download, upload, or OSC 5113 file
// read/write). A program in a pane asks, so the safe answer is Deny/Refuse:
// it holds the focus and the accent, and a Return typed for the shell denies.
Item {
    id: prompt

    required property QtObject controller
    readonly property var spec: controller.transferPrompt
    readonly property string kind: spec.kind || ""
    readonly property bool isPaths: kind === "write" || kind === "read"
    readonly property real promptId: spec.id || 0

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

    Connections {
        target: prompt.controller
        function onTransferPromptChanged(): void {
            if (prompt.visible && prompt.spec.open === true)
                Qt.callLater(prompt.takeFocus);
        }
    }

    Scrim {
        anchors.fill: parent
        shown: prompt.visible
        dismissOnEscape: false
        onDismissed: prompt.controller.answerTransferPrompt(prompt.promptId, 0)
    }

    MouseArea {
        anchors.fill: card
        acceptedButtons: Qt.AllButtons
    }

    DialogCard {
        id: card

        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.min(Math.round(parent.height * 0.14), Math.max(Metrics.space16, (parent.height - height) / 2))
        width: Math.min(prompt.isPaths ? 520 : 460, parent.width - 2 * Metrics.space16)
        title: prompt.spec.title || ""
        text: prompt.spec.text || ""
        defaultAnswer: "reject"
        acceptText: prompt.spec.acceptText || ""
        rejectText: prompt.spec.rejectText || qsTr("Deny")
        extraText: prompt.spec.extraText || ""
        onAccepted: prompt.controller.answerTransferPrompt(prompt.promptId, 1)
        onRejected: prompt.controller.answerTransferPrompt(prompt.promptId, 0)
        onExtraClicked: prompt.controller.answerTransferPrompt(prompt.promptId, 2)

        // Download file row: icon, name and size.
        Rectangle {
            width: parent.width
            height: Metrics.listRowHeight
            visible: prompt.kind === "download"
            radius: Metrics.radiusControl
            color: Theme.field

            Icon {
                id: fileIcon

                x: Metrics.space12
                anchors.verticalCenter: parent.verticalCenter
                name: "file"
                size: Metrics.iconSmall
                color: Theme.muted
            }

            Text {
                anchors.left: fileIcon.right
                anchors.leftMargin: Metrics.space8
                anchors.right: fileSize.left
                anchors.rightMargin: Metrics.space8
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                text: prompt.spec.fileName || ""
                color: Theme.text
                font.family: Metrics.fontMono
                font.pixelSize: Metrics.textLabel
                font.weight: Metrics.weightBody
            }

            Text {
                id: fileSize

                anchors.right: parent.right
                anchors.rightMargin: Metrics.space12
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: prompt.spec.fileSize || qsTr("Size not known")
                color: Theme.muted
                font.family: prompt.spec.fileSizeKnown === true ? Metrics.fontMono : Metrics.fontUi
                font.pixelSize: Metrics.textLabel
                font.weight: Metrics.weightBody
            }
        }

        // Download filename collision notice.
        InlineMessage {
            width: parent.width
            visible: prompt.kind === "download" && (prompt.spec.clashNotice || "").length > 0
            text: prompt.spec.clashNotice || ""
        }

        // Upload compressed size limit notice.
        Text {
            width: parent.width
            visible: prompt.kind === "upload" && (prompt.spec.limitNotice || "").length > 0
            textFormat: Text.PlainText
            text: prompt.spec.limitNotice || ""
            wrapMode: Text.Wrap
            color: Theme.muted
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textBody
            font.weight: Metrics.weightBody
            lineHeight: Metrics.lineBody
            lineHeightMode: Text.FixedHeight
        }

        // File transfer path list (scrollable when expanded over many paths).
        Flickable {
            width: parent.width
            height: Math.min(pathList.implicitHeight, 240)
            visible: prompt.isPaths
            contentWidth: width
            contentHeight: pathList.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            PathList {
                id: pathList

                width: parent.width
                model: prompt.spec.paths || []
                more: prompt.spec.more || 0
                moreText: prompt.spec.moreText || ""
                onShowAll: prompt.controller.expandTransferPrompt(prompt.promptId)
            }
        }

        // Directory read notice.
        Text {
            width: parent.width
            visible: prompt.kind === "read" && prompt.spec.hasDirectory === true
            textFormat: Text.PlainText
            text: qsTr("The program can read each file in a folder.")
            wrapMode: Text.Wrap
            color: Theme.muted
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textBody
            font.weight: Metrics.weightBody
            lineHeight: Metrics.lineBody
            lineHeightMode: Text.FixedHeight
        }

        // Remaining / refused files notice.
        InlineMessage {
            width: parent.width
            visible: prompt.isPaths && (prompt.spec.noticeText || "").length > 0
            kind: prompt.spec.noticeKind || "info"
            text: prompt.spec.noticeText || ""
        }
    }
}
