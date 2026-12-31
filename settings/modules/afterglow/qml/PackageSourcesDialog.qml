// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The addresses where Afterglow finds script packages, in their order.
EntriesDialog {
    id: root

    required property AfterglowPage page

    // `list` is the value of the setting. An entry that the user does not change stays as it is, also a wrong one.
    function edit(list: var): void {
        show(Array.from(list).map(entry => {
            const parts = entry && typeof entry === "object" ? entry : {
                "url": entry
            };
            return lineOf(entry, {
                "name": String(parts.name ?? ""),
                "url": String(parts.url ?? "")
            });
        }));
    }

    title: qsTr("Package sources")
    addText: qsTr("Add source")
    emptyText: qsTr("No package sources")
    emptyIcon: "package"
    blank: lineOf({}, {
        "name": "",
        "url": ""
    })
    isComplete: entries.every(entry => entry.name !== "" && entry.url !== "")
    problems: entries.map((entry, i) => {
        const problem = {};
        const before = entries.slice(0, i);
        if (entry.name !== "" && !page.controller.isSourceName(entry.name))
            problem.name = qsTr("Use 1 to 32 of a-z, 0-9 and -");
        else if (entry.name !== "" && before.some(other => other.name === entry.name))
            problem.name = qsTr("%1 is in the list").arg(entry.name);
        else if (entry.url !== "" && !page.controller.isSourceAddress(entry.url))
            problem.url = qsTr("Use an address that starts with https: or file:");
        else if (entry.url !== "" && before.some(other => other.url === entry.url))
            problem.url = qsTr("The address is in the list");
        return problem;
    })

    line: EntryLine {
        id: line

        dialog: root
        removeText: qsTr("Remove source %1").arg(index + 1)

        EntryField {
            id: name

            objectName: "sourceName" + line.index
            line: line
            part: "name"
            isFirst: true
            width: 120
            font.family: Metrics.fontUi
            placeholderText: qsTr("Name")
            Accessible.name: qsTr("Name of source %1").arg(line.index + 1)
        }

        EntryField {
            objectName: "sourceAddress" + line.index
            line: line
            part: "url"
            width: line.room - name.width - Metrics.space8
            placeholderText: qsTr("Address of index.json")
            Accessible.name: qsTr("Address of source %1").arg(line.index + 1)
        }
    }

    onAccepted: {
        if (isChanged)
            page.controller.values["scriptsPackageIndexes"] = entries.map(entry => written(entry, "url", part => entry[part]));
    }
}
