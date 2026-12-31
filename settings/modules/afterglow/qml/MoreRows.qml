// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// Settings that few users change. The rows are closed until the user or the search opens them.
ExpandRow {
    id: root

    required property AfterglowPage page
    required property string anchor

    Component.onCompleted: page.registerSearchAnchor(anchor, root)
}
