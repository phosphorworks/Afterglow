// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design
import Phosphor.Settings

// A page of Afterglow: its sections in one column, as wide as a page of the settings app. The host gives `controller`,
// which has the values, and `settingsApp`. Each row and section registers its anchors here for the search.
SettingsFlickable {
    id: root

    required property QtObject controller
    required property QtObject settingsApp
    default property alias sections: column.data

    // Scrolls down until `to` shows, but keeps `from` in view. The two are heights in an item of the page.
    function showItem(item: Item, from: real, to: real): void {
        const y = item.mapToItem(contentItem, 0, 0).y;
        contentY = Math.max(contentY, Math.min(y + to - height, y + from, contentHeight - height));
    }

    // Scrolls the shortest way that shows all of `item`.
    function reveal(item: Item): void {
        const y = item.mapToItem(contentItem, 0, 0).y;
        contentY = Math.min(y, Math.max(contentY, y + item.height - height));
    }

    // The host has a margin around the page already.
    pageMargin: 0
    naturalContentHeight: column.height

    Column {
        id: column

        x: root.centeredContentX
        width: root.centeredContentWidth
        spacing: Metrics.gapSection
    }
}
