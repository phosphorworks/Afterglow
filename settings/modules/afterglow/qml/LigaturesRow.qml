// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The two font features that make ligatures, "calt" and "liga". A font has them on until the setting turns them off with
// "-calt" and "-liga". The setting can have other features, and the row leaves those as they are.
SettingRow {
    id: root

    required property AfterglowPage page
    readonly property string _setting: "fontFeatures"
    readonly property var _features: page.controller.values[_setting]
    readonly property bool _isOn: ["calt", "liga"].every(name => {
        const last = _features.map(feature => _read(feature)).filter(read => read?.name === name).pop();
        return last === undefined || last.isOn;
    })

    // What a feature says about ligatures, in the syntax of HarfBuzz, or null for a different feature. A feature for a
    // part of the text, such as liga[3:5]=0, is a different one.
    function _read(feature: var): var {
        const parts = /^\s*([+-]?)\s*(?:(["'])(calt|liga)\2|(calt|liga)(?![\w]))\s*(?:\[\s*0*\s*:?\s*\])?\s*(?:=?\s*(on|off|\d+))?\s*$/i.exec(feature);
        const name = parts?.[3] ?? parts?.[4];
        if (!name || name !== name.toLowerCase())
            return null;
        const number = (parts[5] ?? (parts[1] === "-" ? "off" : "on")).toLowerCase();
        return {
            "name": name,
            "isOn": number !== "off" && Number(number) !== 0
        };
    }
    function _write(on: bool): void {
        const others = _features.filter(feature => _read(feature) === null);
        page.controller.values[_setting] = on ? ["calt", "liga"].concat(others) : others.concat(["-calt", "-liga"]);
    }

    objectName: "ligatures"
    text: qsTr("Ligatures")
    modified: !_isOn
    onReset: _write(true)
    Component.onCompleted: page.registerSearchAnchor(_setting, root)

    Style.Switch {
        checked: root._isOn
        Accessible.name: root.text
        onToggled: {
            root._write(checked);
            checked = Qt.binding(() => root._isOn);
        }
    }
}
