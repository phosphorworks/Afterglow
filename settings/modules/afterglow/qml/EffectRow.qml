// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// The effect at one place of the terminal, or none. `place` is the Shaders key of the row.
//
// The file can hold more than one effect for a place. The row shows their names, and the list stays in the file until
// the user picks an entry.
PageRow {
    id: root

    required property string place
    // Whether the setting is a list.
    property bool isChain: false
    readonly property var _refs: isChain ? value : value === "" ? [] : [value]

    function _nameOf(ref: var): string {
        return page.controller.effects.find(effect => effect.value === ref)?.text ?? String(ref);
    }

    ValueList {
        options: [
            {
                "value": "",
                "text": qsTr("None")
            }
        ].concat(root.page.controller.effects.filter(effect => effect.places.includes(root.place)))
        value: root._refs.length === 0 ? "" : root._refs.length === 1 ? root._refs[0] : null
        otherText: root._refs.map(root._nameOf).join(", ")
        maximumWidth: root.width * 0.6
        Accessible.name: root.label
        onPicked: picked => root.write(!root.isChain ? picked : picked === "" ? [] : [picked])
    }
}
