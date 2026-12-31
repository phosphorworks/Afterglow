// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Style as Style
import "Steps.js" as Steps

// A small whole number in a box. The file can hold a fraction or a number outside the range, and the box shows it as it
// is.
PageRow {
    id: root

    required property int from
    required property int to
    property string suffix
    // The box counts in whole numbers, and a screen reader reads its count.
    readonly property int _whole: Math.floor(root.value)
    // What the user typed since the last change. It is empty for a step.
    property string _typed

    onValueChanged: _typed = ""

    Style.SpinBox {
        id: box

        from: Math.min(root.from, root._whole)
        to: Math.max(root.to, root._whole)
        value: root._whole
        suffix: root.suffix
        Accessible.name: root.label
        textFromValue: {
            const exact = root.value;
            const whole = root._whole;
            return (number, locale) => Steps.text(number === whole ? exact : number, locale, 0);
        }
        // A text that is no number changes nothing.
        valueFromText: text => /^\d+$/.test(text) ? Math.min(Number(text), root.to) : value
        validator: RegularExpressionValidator {
            regularExpression: /\d{1,6}/
        }
        onValueModified: {
            // One step down from a fraction is the whole number below it.
            const next = root._typed === "" && value < root._whole && root.value > root._whole ? root._whole : value;
            root.write(Math.max(root.from, next));
            value = Qt.binding(() => root._whole);
        }

        Connections {
            target: box.contentItem

            function onTextEdited(): void {
                root._typed = box.contentItem.text;
            }
            // The count of the box is the same for 2.5 and a typed 2.
            function onEditingFinished(): void {
                if (root._typed !== "" && Number(root._typed) === root._whole && root.value !== root._whole)
                    root.write(Math.max(root.from, root._whole));
            }
        }
    }
}
