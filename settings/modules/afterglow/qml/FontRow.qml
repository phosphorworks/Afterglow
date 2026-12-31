// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// A font with characters of one width. `emptyText` is the choice for no font of its own. A font that is not installed
// stays in the list with its name.
PageRow {
    id: root

    required property string emptyText

    InstalledFonts {
        id: fonts

        controller: root.page.controller
        isForText: true
        fixedWidthOnly: true
        defaultText: root.emptyText
        storedValue: root.value
    }

    ValueList {
        options: fonts.families
        value: root.value
        maximumWidth: root.width * 0.6
        Accessible.name: root.label
        onPicked: picked => root.write(picked)
    }
}
