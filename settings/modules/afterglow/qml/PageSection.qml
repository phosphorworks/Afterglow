// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// A section of a page that the search can find. `anchors` is a name of Item already, so its anchors are `anchorIds`.
SettingSection {
    id: root

    required property AfterglowPage page
    required property list<string> anchorIds

    Component.onCompleted: anchorIds.forEach(anchorId => page.registerSearchAnchor(anchorId, root))
}
