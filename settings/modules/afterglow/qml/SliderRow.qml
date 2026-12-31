// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Templates as T
import Phosphor.Style as Style
import "Steps.js" as Steps

// A number on a slider. `unitSize` is the size in the file of 1 on the slider: 0.01 for percent of a factor.
//
// The file can hold a number between two steps or above `to`. The slider shows it as it is, and the range grows. It
// does not become smaller again while the page is open, because the handle would move under the pointer.
PageRow {
    id: root

    required property real from
    required property real to
    property real stepSize: 1
    property real unitSize: 1
    property int decimals: 0
    property string suffix
    // The word for the lowest place, which turns the setting off. The file then has `offValue` or less.
    property string offText
    property real offValue: from * unitSize
    readonly property real _shown: offText !== "" && root.value <= offValue ? from : Steps.exact(root.value / unitSize)
    property real _highest: to

    // The number without its unit. The slider shows the unit after it.
    function _format(number: real): string {
        return _isOff(number) ? offText : Steps.text(number, slider.locale, decimals);
    }
    function _isOff(number: real): bool {
        return offText !== "" && number === from;
    }

    on_ShownChanged: {
        _highest = Math.max(_highest, Math.ceil(_shown));
        // The slider limits its value to its range, and the range can come after the value.
        if (slider)
            slider.value = Qt.binding(() => root._shown);
    }

    Style.Slider {
        id: slider

        // The text of the row is only for what the slider cannot show: a word, or more digits than `decimals`.
        readonly property bool _isPlain: root.offText === "" && Number(value.toFixed(root.decimals)) === Steps.exact(value)

        from: root.from
        to: root._highest
        stepSize: root.stepSize
        snapMode: T.Slider.SnapAlways
        value: root._shown
        decimals: root.decimals
        suffix: root.suffix
        format: _isPlain ? null : root._format
        formatIsNumber: number => !root._isOff(number)
        Accessible.name: root.label
        // A screen reader reads the number of the slider.
        Accessible.description: root.offText !== "" && value === root.from ? root.offText : ""
        onMoved: {
            const next = Steps.onStep(value, root._shown, root.from, root.stepSize);
            root.write(root.offText !== "" && next === root.from ? root.offValue : Steps.exact(next * root.unitSize));
            value = Qt.binding(() => root._shown);
        }
    }
}
