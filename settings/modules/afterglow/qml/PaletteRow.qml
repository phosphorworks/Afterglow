// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The 16 colors that programs use by their numbers. The button shows them below the row, the bright ones in the second
// line.
Column {
    id: root

    required property AfterglowPage page
    property string group

    width: parent ? parent.width : 0

    // A row has no line above it as the first item of its parent.
    Item {}

    PageRow {
        id: header

        page: root.page
        anchor: "colorsPalette"
        group: root.group
        text: qsTr("16-color palette")

        Style.Button {
            objectName: "changePalette"
            text: qsTr("Change")
            Accessible.name: qsTr("%1, %2").arg(header.text).arg(text)
            Accessible.description: colors.visible ? qsTr("Open") : qsTr("Closed")
            onClicked: {
                colors.visible = !colors.visible;
                if (colors.visible)
                    opening.restart();
            }
        }
    }

    // The page gets higher with a motion, and the colors can be below the edge of the window.
    Timer {
        id: opening

        interval: 1000
    }
    Connections {
        target: root.page
        enabled: opening.running

        function onContentHeightChanged(): void {
            root.page.reveal(root);
        }
    }

    Grid {
        id: colors

        anchors.right: parent.right
        visible: false
        columns: 8
        spacing: Metrics.space8
        bottomPadding: Metrics.space12

        Repeater {
            model: 16

            ColorButton {
                required property int index

                objectName: "palette-" + index
                text: qsTr("Color %1").arg(index)
                alpha: false
                showValue: false
                color: root.page.controller.palette[index]
                onEdited: {
                    root.page.controller.setPaletteColor(index, color.toString());
                    color = Qt.binding(() => root.page.controller.palette[index]);
                }
            }
        }
    }
}
