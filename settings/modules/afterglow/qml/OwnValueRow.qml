// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Settings

// A setting with some known values, { value, text } in `options`, that also takes a value of the user. The last item of
// the list, `ownText`, opens a field for it. `problem` gives the reason why a text is no value.
PageRow {
    id: root

    required property var options
    property alias ownText: list.ownText
    property alias problem: list.problem
    // The value as a text, and the value of a text, for a setting that has something else in the file.
    property string shown: value
    property var valueOf: text => text

    OwnValueList {
        id: list

        label: root.label
        options: root.options
        value: root.shown
        onEdited: text => root.write(root.valueOf(text))
    }
}
