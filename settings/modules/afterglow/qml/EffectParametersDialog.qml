// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

pragma ComponentBehavior: Bound

import QtQuick
import Phosphor.Design
import Phosphor.Style as Style

// The parameters of the effects in use, one part for each effect. "Save" writes only what the user changed, so each other
// entry of the file stays as it is.
PageDialog {
    id: root

    required property AfterglowPage page
    property var effects: []
    // The changes of the user by effect and parameter. `undefined` takes a value out of the file.
    property var _edits: ({})

    readonly property var _places: ({
            "pane": qsTr("Panes"),
            "text": qsTr("Text"),
            "background": qsTr("Background"),
            "cursor": qsTr("Cursor"),
            "window": qsTr("Window"),
            "tabTransition": qsTr("Tab transition"),
            "paneEffects": qsTr("Pane transition"),
            "overview": qsTr("Overview"),
            "overlayTransition": qsTr("Overlay transition")
        })

    function edit(): void {
        _edits = {};
        effects = page.controller.effectParameters();
        open();
    }

    function _key(row: var): string {
        return row.ref + "\n" + row.id;
    }
    function _value(row: var): var {
        const key = _key(row);
        return key in _edits ? _edits[key] ?? row.standard : row.value;
    }
    function _isChanged(row: var): bool {
        const key = _key(row);
        return key in _edits ? _edits[key] !== undefined : row.isSet;
    }
    function _change(row: var, value: var): void {
        const isStandard = row.type === "color" && value !== undefined ? Qt.colorEqual(value, row.standard) : value === row.standard;
        _edits = Object.assign({}, _edits, {
            [_key(row)]: isStandard ? undefined : value
        });
    }
    function _reset(effect: var): void {
        const next = Object.assign({}, _edits);
        effect.rows.forEach(row => next[_key(row)] = undefined);
        _edits = next;
    }

    cardWidth: 640
    title: qsTr("Effect parameters")
    acceptText: effects.length > 0 ? qsTr("Save") : qsTr("Close")
    rejectText: effects.length > 0 ? qsTr("Cancel") : ""
    onAccepted: {
        const changed = [];
        effects.forEach(effect => effect.rows.forEach(row => {
                const key = _key(row);
                if (key in _edits)
                    changed.push({
                        "ref": row.ref,
                        "id": row.id,
                        "value": _edits[key]
                    });
            }));
        page.controller.setEffectParameters(changed);
    }

    EmptyState {
        width: parent.width
        visible: root.effects.length === 0
        iconName: "tune"
        text: qsTr("The effects in use have no parameters")
    }

    DialogList {
        visible: root.effects.length > 0
        maximumHeight: Math.min(480, root.listHeight)

        SettingGroup {
            width: parent.width

            Repeater {
                model: root.effects

                ExpandRow {
                    id: effect

                    required property int index
                    required property var modelData

                    objectName: "effect_" + modelData.ref
                    text: modelData.name
                    expanded: index === 0

                    trailing: Row {
                        spacing: Metrics.space8

                        IconButton {
                            objectName: "reset_" + effect.modelData.ref
                            anchors.verticalCenter: parent.verticalCenter
                            visible: effect.modelData.rows.some(row => root._isChanged(row))
                            iconName: "restart"
                            text: qsTr("Reset %1").arg(effect.modelData.name)
                            onClicked: {
                                // The button hides, so the keys go back to the line of the effect. The next control can
                                // be "Cancel".
                                root._reset(effect.modelData);
                                nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason);
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: effect.modelData.places.map(place => root._places[place]).join(", ")
                            color: Theme.muted
                            font.family: Metrics.fontUi
                            font.pixelSize: Metrics.textLabel
                            font.weight: Metrics.weightBody
                        }
                    }

                    Repeater {
                        model: effect.modelData.rows

                        ParamRow {
                            id: param

                            required property var modelData
                            readonly property var value: root._value(modelData)

                            function write(value: var): void {
                                root._change(modelData, value);
                            }

                            objectName: modelData.ref + "." + modelData.id
                            text: modelData.text
                            accessibleName: qsTr("%1, %2").arg(modelData.effect).arg(modelData.text)
                            // The lock belongs to random values, which this dialog does not have.
                            lockable: false
                            modified: root._isChanged(modelData)
                            onReset: write(undefined)

                            Loader {
                                sourceComponent: param.modelData.options.length > 0 ? listField : ({
                                        "bool": switchField,
                                        "color": colorField,
                                        "int": wholeField
                                    })[param.modelData.type] ?? sliderField
                            }

                            Component {
                                id: sliderField

                                NumberSlider {
                                    implicitWidth: 240
                                    lowest: param.modelData.from
                                    highest: param.modelData.to
                                    decimals: param.modelData.decimals
                                    stepSize: Math.pow(10, -decimals)
                                    suffix: param.modelData.unit
                                    number: param.value
                                    Accessible.name: param.accessibleName
                                    onWritten: number => param.write(number)
                                }
                            }

                            Component {
                                id: wholeField

                                NumberBox {
                                    lowest: param.modelData.from
                                    highest: param.modelData.to
                                    number: param.value
                                    suffix: param.modelData.unit
                                    Accessible.name: param.accessibleName
                                    onWritten: number => param.write(number)
                                }
                            }

                            // A whole number whose values have names.
                            Component {
                                id: listField

                                ValueList {
                                    options: param.modelData.options.map((name, index) => ({
                                                "value": param.modelData.from + index,
                                                "text": name
                                            }))
                                    value: param.value
                                    maximumWidth: param.width * 0.6
                                    Accessible.name: param.accessibleName
                                    onPicked: picked => param.write(picked)
                                }
                            }

                            Component {
                                id: switchField

                                Style.Switch {
                                    checked: param.value
                                    Accessible.name: param.accessibleName
                                    onToggled: {
                                        param.write(checked);
                                        checked = Qt.binding(() => param.value);
                                    }
                                }
                            }

                            Component {
                                id: colorField

                                ColorButton {
                                    text: param.accessibleName
                                    color: param.value
                                    onEdited: {
                                        param.write(color.toString());
                                        // The picker sets `color` and removes its binding.
                                        color = Qt.binding(() => param.value);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
