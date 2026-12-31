// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The fonts for the characters that the font of the text does not have, the first one first.
Item {
    id: root

    required property AfterglowPage page
    readonly property var _families: page.controller.values[header.anchor]

    function _write(families: var): void {
        page.controller.values[header.anchor] = families;
    }
    // Each change makes new rows, so the control of the user gets the focus again.
    function _focusRow(index: int, onGrip: bool): void {
        Qt.callLater(() => {
            const row = rows.itemAt(Math.min(index, rows.count - 1));
            if (row)
                row.focusOn(onGrip);
            else
                add.forceActiveFocus(Qt.OtherFocusReason);
        });
    }
    function _move(index: int, delta: int): void {
        const to = Math.max(0, Math.min(_families.length - 1, index + delta));
        if (to === index)
            return;
        const next = _families.slice();
        next.splice(to, 0, next.splice(index, 1)[0]);
        _focusRow(to, true);
        _write(next);
    }

    width: parent ? parent.width : 0
    implicitHeight: Math.max(column.implicitHeight, menu.menuBottom)

    InstalledFonts {
        id: fonts

        controller: root.page.controller
    }

    Column {
        id: column

        width: parent.width

        // A row has no line above it as the first item of its parent.
        Item {}

        PageRow {
            id: header

            page: root.page
            anchor: "fontFallbackFamilies"
            text: qsTr("Fallback fonts")

            Style.Button {
                id: add

                objectName: "addFallbackFont"
                text: qsTr("Add")
                Accessible.name: qsTr("%1, %2").arg(header.text).arg(text)
                onClicked: menu.openAt(add, header.text, fonts.families.filter(font => !root._families.includes(font.value)).map(font => ({
                            "id": font.value,
                            "label": font.text
                        })), family => root._write(root._families.concat([family])))
            }
        }

        Repeater {
            id: rows

            model: root._families

            SettingRow {
                id: row

                required property int index
                required property var modelData

                function focusOn(onGrip: bool): void {
                    (onGrip ? grip : remove).forceActiveFocus(Qt.OtherFocusReason);
                }

                objectName: "fallback-" + index
                text: String(modelData)

                Row {
                    spacing: Metrics.space8

                    SortGrip {
                        id: grip

                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Move %1").arg(row.text)
                        onMoved: delta => root._move(row.index, delta)
                    }

                    Style.Button {
                        id: remove

                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Remove")
                        Accessible.name: qsTr("%1, %2").arg(text).arg(row.text)
                        onClicked: {
                            root._focusRow(row.index, false);
                            root._write(root._families.filter((family, at) => at !== row.index));
                        }
                    }
                }
            }
        }
    }

    ListMenu {
        id: menu

        objectName: "fallbackMenu"
        page: root.page
        rows: 10
        lasting: add
    }
}
