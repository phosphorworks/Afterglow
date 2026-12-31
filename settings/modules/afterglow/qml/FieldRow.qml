// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// A setting with a text. `errorText` is the reason why Afterglow does not take a text.
PageRow {
    id: root

    property string errorText

    ValueField {
        row: root
        reason: root.errorText
    }
}
