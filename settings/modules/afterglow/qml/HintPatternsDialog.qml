// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The regular expressions that find something in the terminal for a link hint, each with what happens to it.
EntriesDialog {
    id: root

    required property AfterglowPage page
    readonly property var words: entries.map(entry => page.controller.commandWords(entry.command))

    // `list` is the value of the setting. An entry that the user does not change stays as it is, also a wrong one.
    function edit(list: var): void {
        show(Array.from(list).map(entry => {
            const parts = entry && typeof entry === "object" ? entry : {
                "pattern": entry
            };
            const command = parts.command ?? [];
            return lineOf(entry, {
                "pattern": String(parts.pattern ?? ""),
                "action": parts.action ?? "copy",
                "command": typeof command === "object" ? page.controller.commandText(Array.from(command).map(String)) : String(command)
            });
        }));
    }

    function values(): var {
        return entries.map((entry, i) => written(entry, "pattern", part => part === "command" ? words[i] : entry[part]));
    }

    title: qsTr("Patterns of link hints")
    addText: qsTr("Add pattern")
    emptyText: qsTr("No patterns")
    emptyIcon: "link"
    limit: page.controller.maxHintPatterns
    // An entry without an action copies.
    blank: lineOf({}, {
        "pattern": "",
        "action": "copy",
        "command": ""
    })
    isComplete: entries.every((entry, i) => entry.pattern !== "" && (entry.action !== "command" || (words[i][0] ?? "").trim() !== ""))
    problems: entries.map((entry, i) => {
        const problem = {};
        const mistake = page.controller.patternMistake(entry.pattern);
        if (mistake !== "")
            problem.pattern = qsTr("The pattern has a mistake: %1").arg(mistake);
        else if (!["copy", "open", "command"].includes(entry.action))
            problem.pattern = qsTr("Select an action");
        else if (i >= limit)
            problem.pattern = qsTr("Use %1 patterns or fewer").arg(limit);
        else if (entry.action === "command" && words[i].length > page.controller.maxCommandWords)
            problem.command = qsTr("Enter a program with 31 arguments or fewer");
        return problem;
    })

    line: EntryLine {
        id: line

        dialog: root
        removeText: qsTr("Remove pattern %1").arg(index + 1)

        EntryField {
            objectName: "pattern" + line.index
            line: line
            part: "pattern"
            isFirst: true
            width: line.room - action.width - Metrics.space8 - (command.visible ? command.width + Metrics.space8 : 0)
            placeholderText: qsTr("Regular expression")
            Accessible.name: qsTr("Pattern %1").arg(line.index + 1)
        }

        ValueList {
            id: action

            objectName: "patternAction" + line.index
            width: 130
            options: [
                {
                    "value": "copy",
                    "text": qsTr("Copy")
                },
                {
                    "value": "open",
                    "text": qsTr("Open")
                },
                {
                    "value": "command",
                    "text": qsTr("Command")
                }
            ]
            value: line.entry.action
            Accessible.name: qsTr("Action of pattern %1").arg(line.index + 1)
            onPicked: picked => root.change(line.index, {
                    "action": picked
                })
        }

        EntryField {
            id: command

            objectName: "patternCommand" + line.index
            visible: line.entry.action === "command"
            line: line
            part: "command"
            width: 150
            placeholderText: qsTr("Command")
            Accessible.name: qsTr("Command of pattern %1").arg(line.index + 1)
        }
    }

    onAccepted: {
        if (isChanged)
            page.controller.values["hintsPatterns"] = values();
    }
}
