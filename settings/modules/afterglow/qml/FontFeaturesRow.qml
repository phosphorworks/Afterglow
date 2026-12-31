// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Settings

// The codes of the font features that are on. Without ligatures, the row stays only for the other codes.
SettingRow {
    id: root

    required property LigaturesRow ligatures
    readonly property var _codes: ligatures.active
    readonly property var _defaults: ligatures.isOn ? ["calt", "liga"] : []

    function _edit(codes: var): void {
        const added = codes.length > _codes.length ? ligatures.read(codes[codes.length - 1]) : null;
        // A new code for ligatures replaces the one that the list has. When it turns them off, for example "-liga", it
        // only takes that one out.
        const isLast = index => index === codes.length - 1;
        _write(added === null ? codes : codes.filter((code, index) => isLast(index) ? added.isOn : ligatures.read(code)?.name !== added.name));
    }
    // The keys go on at the switch when the row goes away.
    function _write(codes: var): void {
        ligatures.write(codes);
        if (!visible)
            ligatures.focusSwitch();
    }

    objectName: "fontFeatures"
    text: qsTr("Font features")
    visible: _codes.length > 0
    modified: [..._codes].sort().join() !== _defaults.join()
    onReset: _write(_defaults)

    ChipList {
        label: root.text
        values: root._codes
        problem: code => root.ligatures.page.controller.fontFeature(code).name ? "" : qsTr("Use a code such as ss01 or cv01=2")
        onEdited: codes => root._edit(codes)
    }
}
