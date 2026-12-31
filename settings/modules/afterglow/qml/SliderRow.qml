// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import "Steps.js" as Steps

// A number on a slider. `unitSize` is the size in the file of 1 on the slider: 0.01 for percent of a factor.
//
// The file can hold a number between two steps or above `to`, and the slider shows it as it is (NumberSlider).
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
    // The word for 0, when 0 is not the lowest place.
    property string zeroText
    readonly property real _shown: {
        const number = Steps.exact(root.value / unitSize);
        return offText !== "" && (root.value <= offValue || number < from) ? from : number;
    }

    // The word that a place has in place of its number.
    function _word(number: real): string {
        return number === from && offText !== "" ? offText : number === 0 ? zeroText : "";
    }

    NumberSlider {
        lowest: root.from
        highest: root.to
        stepSize: root.stepSize
        decimals: root.decimals
        suffix: root.suffix
        number: root._shown
        hasWords: root.offText !== "" || root.zeroText !== ""
        word: root._word
        Accessible.name: root.label
        onWritten: number => root.write(root.offText !== "" && number === root.from ? root.offValue : Steps.exact(number * root.unitSize))
    }
}
