// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Templates as T
import Phosphor.Style as Style
import "Steps.js" as Steps

// A slider for `number`, which can lie between two steps or above `highest`. The slider shows it as it is, and the range
// grows. It does not become smaller again while the slider exists, because the handle would move under the pointer.
// Only an action of the user calls written().
Style.Slider {
    id: root

    required property real number
    required property real lowest
    required property real highest
    // The word for a place in place of its number, or no text.
    property var word: number => ""
    // Whether a place can have a word.
    property bool hasWords: false
    property real _highest: highest
    // The text of format() is only for what the slider cannot show: a word, or more digits than `decimals`.
    readonly property bool _isPlain: !hasWords && Number(value.toFixed(decimals)) === Steps.exact(value)

    signal written(number: real)

    // The number without its unit. The slider shows the unit after it.
    function _format(number: real): string {
        return word(number) || Steps.text(number, locale, decimals);
    }

    from: lowest
    to: _highest
    snapMode: T.Slider.SnapAlways
    value: number
    format: _isPlain ? null : _format
    formatIsNumber: number => word(number) === ""
    // A screen reader reads the number of the slider.
    Accessible.description: word(value)

    onNumberChanged: {
        if (number > _highest)
            _highest = Math.ceil(number);
        // The slider limits its value to its range, and the range can come after the value.
        value = Qt.binding(() => root.number);
    }
    onMoved: {
        const next = Steps.onStep(value, number, lowest, stepSize);
        written(next);
        value = Qt.binding(() => root.number);
    }
}
