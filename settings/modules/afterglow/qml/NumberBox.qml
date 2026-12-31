// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Style as Style
import "Steps.js" as Steps

// A whole number in a box. The file can hold a fraction or a number outside the range, and the box shows it as it is.
// `number` is the number of the file, and written() gives the one of the user.
Style.SpinBox {
    id: root

    required property int lowest
    required property int highest
    required property real number
    // The box counts in whole numbers, and a screen reader reads its count.
    readonly property int _whole: Math.floor(number)
    // Whether the next change is a typed number, and not a step.
    property bool _isTyped: false

    signal written(number: real)

    // The number that the user typed, or NaN. The locale can write 10,000 for 10000. A keyboard has only the plain forms
    // of a space and an apostrophe.
    function _read(text: string): real {
        const ofLocale = locale.groupSeparator;
        const separator = /\s/.test(ofLocale) ? "\\s" : /['’]/.test(ofLocale) ? "['’]" : `\\${ofLocale}`;
        // Some locales have digits of their own.
        const zero = locale.zeroDigit.charCodeAt(0);
        const plain = Array.from(text, letter => {
            const digit = letter.charCodeAt(0) - zero;
            return digit >= 0 && digit <= 9 ? String(digit) : letter;
        }).join("");
        const minus = lowest < 0 ? ["-", locale.negativeSign].find(sign => plain.startsWith(sign)) : undefined;
        const digits = plain.slice(minus?.length ?? 0);
        const isNumber = /^\d+$/.test(digits) || new RegExp(`^\\d{1,3}(${separator}\\d{2,3})*${separator}\\d{3}$`).test(digits);
        return isNumber ? Math.min(Number(digits.replace(/\D/g, "")) * (minus ? -1 : 1), to) : NaN;
    }

    // A step down from 1.5 goes to 1, so the count of 1.5 is not the lowest one.
    from: Math.min(lowest, number > lowest && number > _whole ? _whole - 1 : _whole)
    to: Math.max(highest, _whole)
    value: _whole
    textFromValue: {
        const exact = root.number;
        const whole = root._whole;
        return (number, locale) => Steps.text(number === whole ? exact : number, locale, 0);
    }
    // A new fraction does not change the count, and only a new count changes the text.
    onTextFromValueChanged: {
        if (displayText !== textFromValue(value, locale)) {
            value += value < to ? 1 : -1;
            value = Qt.binding(() => root._whole);
        }
    }
    // The box calls this when the user ends the input. A text that is no number changes nothing.
    valueFromText: text => {
        const typed = _read(text);
        const next = isNaN(typed) ? value : Math.max(from, typed);
        _isTyped = next !== value;
        return next;
    }
    validator: RegularExpressionValidator {
        regularExpression: /[^A-Za-z]{1,10}/
    }
    onValueModified: {
        // A step from a number between two steps goes to the next one in its direction. A typed number is exact.
        const step = value > _whole ? stepSize : -stepSize;
        const next = _isTyped ? value : Steps.onStep(number + step, number, lowest, stepSize);
        _isTyped = false;
        written(Math.min(highest, Math.max(lowest, next)));
        value = Qt.binding(() => root._whole);
    }

    Connections {
        target: root.contentItem

        // The count of the box is the same for 2.5 and a typed 2.
        function onEditingFinished(): void {
            if (root._read(root.contentItem.text) === root._whole && root.number !== root._whole)
                root.written(Math.max(root.lowest, root._whole));
        }
    }
}
