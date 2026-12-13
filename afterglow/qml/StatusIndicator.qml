// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

// A program's status (OSC 7501, or the progress of OSC 9;4) as a small mark:
// a spinner or progress arc while working, a pulsing dot while blocked on the
// user, a check when done, a cross on error. Where hoverable, hovering shows
// what the program reported.
Item {
    id: root

    // False where the window does not pass the pointer here (the pane titles).
    property bool hoverable: true
    property var status: ({})

    readonly property string state_: status && status.state ? status.state : ""
    readonly property int progress: status && status.progress !== undefined ? status.progress : -1
    readonly property string markStatus: state_ === "error" ? "failed" : state_
    readonly property real markValue: progress >= 0 ? progress / 100 : -1

    visible: state_ !== ""
    implicitWidth: visible ? mark.implicitWidth : 0
    implicitHeight: mark.implicitHeight

    // For screen readers, which cannot see the mark.
    readonly property string description: {
        let words = "";
        if (state_ === "working")
            words = progress >= 0 ? qsTr("Working, %1 percent").arg(progress) : qsTr("Working");
        else if (state_ === "blocked")
            words = qsTr("Waiting for input");
        else if (state_ === "done")
            words = qsTr("Done");
        else if (state_ === "error")
            words = qsTr("Failed");
        const text = status && status.text ? status.text : "";
        return text.length > 0 && words.length > 0 ? words + ". " + text : words;
    }
    Accessible.role: Accessible.Indicator
    Accessible.name: description

    StatusMark {
        id: mark
        anchors.centerIn: parent
        status: root.markStatus
        value: root.markValue
        size: 12
        Accessible.ignored: true
    }

    HoverHandler {
        id: hover
        enabled: root.hoverable
    }

    QQC.ToolTip {
        parent: root
        visible: root.hoverable && hover.hovered && text.length > 0
        text: root.status && root.status.text ? "<span>" + root.status.text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") + "</span>" : ""
    }
}
