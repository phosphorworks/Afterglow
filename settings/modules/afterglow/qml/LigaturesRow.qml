// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The two font features that make ligatures, "calt" and "liga". A font has each one on until the setting turns it off, for
// example with "-liga". The switch is off when both are off. The row leaves the other features of the setting as they are.
SettingRow {
    id: root

    required property AfterglowPage page
    readonly property string _setting: "fontFeatures"
    readonly property var _features: Array.from(page.controller.values[_setting])
    readonly property var _names: _features.map(feature => read(feature)?.name)
    // What the font does: each feature that is on, as the setting has it. The last one with a name counts, and "calt" and
    // "liga" are also on when the setting does not have them.
    readonly property var active: ["calt", "liga"].filter(name => !_names.includes(name)).concat(_features.filter((feature, index) => {
        const said = read(feature);
        return said === null || (said.isOn && _names.lastIndexOf(said.name) === index);
    }))
    readonly property bool isOn: active.some(feature => read(feature) !== null)

    // What a feature says about ligatures, or null for a different feature. A feature for a part of the text, such as
    // liga[3:5]=0, is a different one.
    function read(feature: string): var {
        const said = page.controller.fontFeature(feature);
        return said.isForAllText && ["calt", "liga"].includes(said.name) ? said : null;
    }
    // Writes the features that are on. The font has "calt" and "liga" off only with a code for it. These two come first,
    // because a code for all of the text overrides an earlier one for a part of it.
    function write(features: var): void {
        const others = features.filter(feature => read(feature) === null);
        page.controller.values[_setting] = ["calt", "liga"].map(name => features.find(feature => read(feature)?.name === name) ?? "-" + name).concat(others);
    }
    function turn(on: bool): void {
        const others = active.filter(feature => read(feature) === null);
        write(on ? ["calt", "liga"].concat(others) : others);
    }
    function focusSwitch(): void {
        toggle.forceActiveFocus(Qt.TabFocusReason);
    }

    objectName: "ligatures"
    text: qsTr("Ligatures")
    modified: !isOn
    onReset: turn(true)
    Component.onCompleted: page.registerSearchAnchor(_setting, root)

    Style.Switch {
        id: toggle

        checked: root.isOn
        Accessible.name: root.text
        onToggled: {
            root.turn(checked);
            checked = Qt.binding(() => root.isOn);
        }
    }
}
