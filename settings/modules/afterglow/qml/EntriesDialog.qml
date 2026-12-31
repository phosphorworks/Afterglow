// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// A list of entries, one line each, that the user changes as a whole. "Save" takes the list when no entry has a
// mistake. The owner gives the lines, each an EntryLine, and `problems`, which has the mistake of each entry by the name
// of its part. An entry has one at a time, because the boxes with the reasons would lie on each other.
PageDialog {
    id: root

    property var entries: []
    required property var problems
    // The entries that are not finished yet. They are no mistake, but "Save" waits for them.
    property bool isComplete: true
    required property var blank
    required property string addText
    required property string emptyText
    required property string emptyIcon
    property int limit: 1000
    property alias line: lines.delegate
    readonly property alias list: list
    // A new line takes the keyboard.
    property bool isAdding: false
    // "Save" without a change writes nothing.
    property bool isChanged: false

    // A line for `own`, an entry of the file, or an empty object for a new one. `parts` is what the fields show.
    function lineOf(own: var, parts: var): var {
        return Object.assign({
            "own": own,
            "shown": parts
        }, parts);
    }
    // The entry of the file for a line. One that the user did not change stays as it is. Else each part that it has gets
    // the value of the dialog, because the terminal does not take a part of a wrong type. `mainPart` is the part that an
    // entry without parts gives, and `valueOf` the value of a part for the file.
    function written(entry: var, mainPart: string, valueOf: var): var {
        const isChanged = part => entry[part] !== entry.shown[part];
        const names = Object.keys(entry.shown);
        if (!names.some(isChanged))
            return entry.own;
        const parts = entry.own && typeof entry.own === "object" ? Object.assign({}, entry.own) : {
            [mainPart]: entry.own
        };
        names.filter(part => isChanged(part) || parts[part] !== undefined).forEach(part => parts[part] = valueOf(part));
        return parts;
    }

    function show(list: var): void {
        isAdding = false;
        isChanged = false;
        entries = list;
        open();
    }

    function add(): void {
        isAdding = true;
        isChanged = true;
        entries = entries.concat([blank]);
    }

    function change(index: int, part: var): void {
        isChanged = true;
        entries = entries.map((entry, i) => i === index ? Object.assign({}, entry, part) : entry);
    }

    function remove(index: int): void {
        isAdding = false;
        isChanged = true;
        entries = entries.filter((entry, i) => i !== index);
        // The button goes with its line, so the keys go on at the next one.
        if (entries.length > 0)
            lines.itemAt(Math.min(index, entries.length - 1)).focusRemove();
        else
            first.forceActiveFocus(Qt.TabFocusReason);
    }

    cardWidth: 640
    acceptText: qsTr("Save")
    acceptEnabled: isComplete && problems.every(problem => Object.keys(problem).length === 0)

    EmptyState {
        width: parent.width
        visible: root.entries.length === 0
        iconName: root.emptyIcon
        text: root.emptyText

        Style.Button {
            id: first

            objectName: "addFirstEntry"
            text: root.addText
            onClicked: root.add()
        }
    }

    Column {
        width: parent.width
        visible: root.entries.length > 0
        spacing: Metrics.space8

        DialogList {
            id: list

            maximumHeight: root.listHeight
            spacing: Metrics.space8

            // A number, so that a change of an entry keeps its line and the keyboard in it.
            Repeater {
                id: lines

                model: root.entries.length
            }
        }

        Style.Button {
            objectName: "addEntry"
            enabled: root.entries.length < root.limit
            text: root.addText
            onClicked: root.add()
        }
    }
}
