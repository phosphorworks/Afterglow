// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The rules for the notifications of programs that Afterglow does not show. A rule is too long for a chip, so each one
// is a row. "Add" opens a field in the last row.
SettingGroup {
    id: root

    required property AfterglowPage page
    readonly property var _rules: Array.from(page.controller.values[last.anchor] ?? [])
    property bool _adding: false

    function _add(): void {
        const rule = field.text.trim();
        if (rule === "") {
            _close();
            return;
        }
        field.errorText = _rules.includes(rule) ? qsTr("The rule is in the list") : page.controller.notificationRuleMistake(rule);
        if (field.errorText !== "") {
            field.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        const next = _rules.concat([rule]);
        _close();
        last.write(next);
    }

    function _close(): void {
        _adding = false;
        field.clear();
        field.errorText = "";
        add.forceActiveFocus(Qt.TabFocusReason);
    }

    width: parent?.width ?? 0

    Repeater {
        model: root._rules

        SettingRow {
            id: rule

            required property int index
            required property var modelData

            objectName: "notificationRule" + index
            // An entry of the file that is no text is not a rule. It shows, so that the user can remove it.
            text: typeof modelData === "object" ? JSON.stringify(modelData) : String(modelData)

            IconButton {
                objectName: "notificationRuleRemove" + rule.index
                iconName: "close"
                text: qsTr("Remove %1").arg(rule.text)
                onClicked: {
                    // The button goes with its row, so the keys go on at "Add".
                    add.forceActiveFocus(Qt.TabFocusReason);
                    last.write(root._rules.filter((other, i) => i !== rule.index));
                }
            }
        }
    }

    PageRow {
        id: last

        page: root.page
        anchor: "notificationsFilters"
        text: qsTr("Blocked notifications")

        Row {
            spacing: Metrics.space8

            Style.TextField {
                id: field

                objectName: "notificationRuleField"
                anchors.verticalCenter: parent.verticalCenter
                // The label keeps some room in a narrow window.
                width: Math.max(80, Math.min(320, last.width - 96 - cancel.width - add.width - 2 * parent.spacing - Metrics.space16 - (last.modified ? Metrics.controlHeight + Metrics.space8 : 0)))
                height: Metrics.controlHeight
                visible: root._adding
                font.family: Metrics.fontMono
                placeholderText: "title:\"Build finished\""
                Accessible.name: add.Accessible.name
                onTextEdited: errorText = ""
                onAccepted: root._add()
                Keys.onEscapePressed: root._close()
            }

            IconButton {
                id: cancel

                anchors.verticalCenter: parent.verticalCenter
                visible: root._adding
                iconName: "close"
                text: qsTr("Cancel")
                onClicked: root._close()
            }

            Style.Button {
                id: add

                objectName: "notificationRuleAdd"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Add")
                Accessible.name: qsTr("Add to %1").arg(last.text)
                onClicked: {
                    if (root._adding) {
                        root._add();
                        return;
                    }
                    root._adding = true;
                    field.forceActiveFocus(Qt.TabFocusReason);
                }
            }
        }
    }
}
