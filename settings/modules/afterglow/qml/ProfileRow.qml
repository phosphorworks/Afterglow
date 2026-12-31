// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// A profile, or none. A name without a file shows as it is, because the file can come later.
ValueListRow {
    options: [
        {
            "value": "",
            "text": qsTr("None")
        }
    ].concat(page.controller.profiles.map(name => ({
                "value": name,
                "text": name
            })))
}
