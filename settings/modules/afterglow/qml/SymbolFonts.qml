// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The fonts for ranges of characters, such as U+E000-U+F8FF. The setting has the font of each range.
//
// The setting gets the characters of a row when they are correct and no other row has them. Else it has those from
// before the user went into the field, and a new row is only on the page.
Item {
    id: root

    required property AfterglowPage page
    readonly property var _setting: page.controller.values[header.anchor]

    function _write(ranges: var): void {
        page.controller.values[header.anchor] = ranges;
    }
    function _add(family: string): void {
        ranges.append({
            "family": family,
            "stored": "",
            "kept": "",
            "typed": ""
        });
        Qt.callLater(() => {
            const row = rows.itemAt(rows.count - 1);
            row.focusField();
            column.forceLayout();
            page.reveal(row);
        });
    }
    function _type(index: int, text: string): void {
        ranges.setProperty(index, "typed", text);
        const old = ranges.get(index).stored;
        const next = _problem(index, text) === "" ? text.trim() : ranges.get(index).kept;
        if (next === old)
            return;
        // The setting can have a value that Afterglow does not read, and it moves as it is.
        const changed = Object.assign({}, _setting);
        if (next !== "")
            changed[next] = old === "" ? ranges.get(index).family : changed[old];
        if (old !== "")
            delete changed[old];
        ranges.setProperty(index, "stored", next);
        _write(changed);
    }
    function _remove(index: int): void {
        const old = ranges.get(index).stored;
        ranges.remove(index);
        if (old !== "") {
            const changed = Object.assign({}, _setting);
            delete changed[old];
            _write(changed);
        }
        Qt.callLater(() => {
            const row = rows.itemAt(Math.min(index, rows.count - 1));
            if (row)
                row.focusRemove();
            else
                add.forceActiveFocus(Qt.OtherFocusReason);
        });
    }
    function _problem(index: int, text: string): string {
        const characters = page.controller.characterRanges(text);
        if (characters === "")
            return qsTr("Enter characters such as %1").arg("U+E000-U+F8FF");
        const own = ranges.get(index)?.stored;
        const isTaken = Object.keys(_setting).some(key => key !== own && page.controller.characterRanges(key) === characters);
        return isTaken ? qsTr("These characters have a font already") : "";
    }
    // A different writer changed the setting, or the page did not show it yet.
    function _syncRows(): void {
        const shown = {};
        for (let i = 0; i < ranges.count; ++i) {
            const row = ranges.get(i);
            if (row.stored !== "")
                shown[row.stored] = row.family;
        }
        const stored = Object.keys(_setting);
        if (stored.length === Object.keys(shown).length && stored.every(key => shown[key] === String(_setting[key])))
            return;
        ranges.clear();
        stored.forEach(key => ranges.append({
                "family": String(_setting[key]),
                "stored": key,
                "kept": key,
                "typed": key
            }));
    }

    width: parent ? parent.width : 0
    implicitHeight: Math.max(column.implicitHeight, menu.menuBottom)
    on_SettingChanged: _syncRows()
    Component.onCompleted: _syncRows()

    ListModel {
        id: ranges
    }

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
            anchor: "fontSymbolMap"
            text: qsTr("Symbol fonts")

            Style.Button {
                id: add

                objectName: "addSymbolFont"
                text: qsTr("Add")
                Accessible.name: qsTr("%1, %2").arg(header.text).arg(text)
                onClicked: menu.openAt(add, header.text, fonts.families.map(font => ({
                            "id": font.value,
                            "label": font.text
                        })), family => root._add(family))
            }
        }

        Repeater {
            id: rows

            model: ranges

            Column {
                id: row

                required property int index
                required property string family
                required property string typed

                function focusField(): void {
                    field.forceActiveFocus(Qt.OtherFocusReason);
                }
                function focusRemove(): void {
                    remove.forceActiveFocus(Qt.OtherFocusReason);
                }

                objectName: "symbols-" + index
                width: column.width

                // A row has no line above it as the first item of its parent.
                Item {}

                SettingRow {
                    text: row.family

                    Row {
                        spacing: Metrics.space8

                        Style.TextField {
                            id: field

                            width: 230
                            height: Metrics.controlHeight
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.typed
                            placeholderText: "U+E000-U+F8FF"
                            // Not while the user types.
                            errorText: activeFocus ? "" : root._problem(row.index, text)
                            Accessible.name: qsTr("Characters of %1").arg(row.family)
                            onActiveFocusChanged: if (activeFocus)
                                ranges.setProperty(row.index, "kept", ranges.get(row.index).stored)
                            onTextEdited: root._type(row.index, text)
                        }

                        Style.Button {
                            id: remove

                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Remove")
                            Accessible.name: qsTr("%1, %2").arg(text).arg(row.family)
                            onClicked: root._remove(row.index)
                        }
                    }
                }

                // The room for the message, which shows below the field.
                Item {
                    width: 1
                    height: field.errorText === "" ? 0 : Metrics.controlHeight
                }
            }
        }
    }

    ListMenu {
        id: menu

        objectName: "symbolMenu"
        page: root.page
        rows: 10
    }
}
