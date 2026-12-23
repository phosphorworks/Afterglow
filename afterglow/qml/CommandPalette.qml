// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

Item {
    id: commandPalette

    required property QtObject controller

    readonly property var matches: {
        const words = palette.query.toLowerCase().split(/\s+/).filter(w => w.length > 0);
        if (words.length === 0)
            return controller.actions;
        return controller.actions.filter(a => {
            const t = (a.title || a.text || "").toLowerCase();
            return words.every(w => t.includes(w));
        }).map(a => {
            // The characters of each word where it first shows in the title.
            const title = a.title || a.text || "";
            const t = title.toLowerCase();
            const marks = [];
            if (t.length === title.length) {
                for (const w of words) {
                    const at = t.indexOf(w);
                    for (let i = 0; i < w.length; ++i)
                        marks.push(at + i);
                }
            }
            return Object.assign({}, a, {
                marks: marks
            });
        });
    }

    function syncVisibility() {
        if (visible) {
            palette.query = "";
            palette.current = 0;
        }
    }

    function takeFocus() {
        palette.takeFocus();
    }

    onVisibleChanged: syncVisibility()
    Component.onCompleted: Qt.callLater(syncVisibility)

    function run(index: int) {
        if (index >= 0 && index < matches.length)
            controller.runAction(matches[index].id);
    }

    Scrim {
        anchors.fill: parent
        shown: commandPalette.visible
        dismissOnEscape: false
        onDismissed: commandPalette.controller.paletteOpen = false
    }

    Surface {
        id: panel
        anchors.centerIn: parent
        width: Math.max(0, Math.min(544, parent.width - 2 * Metrics.space16))
        height: Math.max(0, Math.min(label.height + Metrics.space8 + palette.implicitHeight + count.space + summary.space + hints.height + Metrics.gap + 2 * padding, parent.height - 2 * Metrics.space16))
        padding: Metrics.pad
        radius: Metrics.radiusSurface
        clip: true

        // A click on the surface outside the rows does not reach the scrim, which closes the palette.
        MouseArea {
            anchors.fill: parent
            anchors.margins: -panel.padding
            acceptedButtons: Qt.AllButtons
        }

        Text {
            id: label
            width: parent.width
            text: qsTr("Command palette")
            textFormat: Text.PlainText
            color: Theme.muted
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textLabel
            font.weight: Metrics.weightBody
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }

        Palette {
            id: palette
            y: label.height + Metrics.space8
            width: parent.width
            height: parent.height - y - count.space - summary.space - hints.height - Metrics.gap
            placeholderText: qsTr("Type a command")
            marker: true
            model: commandPalette.matches
            onActivated: index => commandPalette.run(index)
            onDismissed: commandPalette.controller.paletteOpen = false
        }

        // How many commands match the typed text, while there is text.
        Text {
            id: count

            readonly property real space: visible ? height + Metrics.gap : 0

            anchors.bottom: summary.visible ? summary.top : hints.top
            anchors.bottomMargin: Metrics.gap
            width: parent.width
            visible: palette.query.trim() !== ""
            text: commandPalette.matches.length === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(commandPalette.matches.length)
            textFormat: Text.PlainText
            color: Theme.muted
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textLabel
            font.weight: Metrics.weightStrong
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }

        // What the current command does, when it says so: the summary of a script command.
        Text {
            id: summary

            readonly property real space: visible ? height + Metrics.gap : 0

            anchors.bottom: hints.top
            anchors.bottomMargin: Metrics.gap
            width: parent.width
            visible: text !== ""
            text: {
                const item = commandPalette.matches[palette.current];
                return item ? item.summary || "" : "";
            }
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: Theme.muted
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textLabel
            font.weight: Metrics.weightBody
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }

        // The keys of the palette.
        Row {
            id: hints
            anchors.bottom: parent.bottom
            width: parent.width
            spacing: Metrics.space16
            clip: true

            Repeater {
                model: [
                    {
                        keys: qsTr("↑ ↓"),
                        label: qsTr("move")
                    },
                    {
                        keys: qsTr("enter"),
                        label: qsTr("run")
                    },
                    {
                        keys: qsTr("esc"),
                        label: qsTr("close")
                    }
                ]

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
}
