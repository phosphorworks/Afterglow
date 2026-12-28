// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

FindBar {
    id: bar

    required property QtObject controller

    width: Math.min(460, parent ? parent.width - 2 * Metrics.space8 : 460)
    count: controller.searchState.count ?? 0
    index: controller.searchState.index ?? 0
    busy: controller.searchState.busy === true
    stale: controller.searchState.stale === true

    function syncVisibility() {
        if (visible && query.length > 0) {
            // Closing the bar cleared the matches: search the kept query again.
            bar.controller.search(query, 0);
        }
    }

    onVisibleChanged: syncVisibility()
    onQueryChanged: {
        if (visible)
            bar.controller.search(query, 0);
    }
    onRegexChanged: {
        if (bar.controller.searchRegex !== regex)
            bar.controller.searchRegex = regex;
        if (visible && query.length > 0)
            bar.controller.search(query, 0);
    }
    onNext: bar.controller.search(query, 1)
    onPrevious: bar.controller.search(query, -1)
    onAgain: bar.controller.search(query, 0)
    onClosed: bar.controller.searchOpen = false

    Component.onCompleted: {
        for (let i = 0; i < children.length; ++i) {
            if (children[i].selectByMouse !== undefined) {
                children[i].selectByMouse = true;
                break;
            }
        }
        regex = bar.controller.searchRegex;
        Qt.callLater(syncVisibility);
    }

    Connections {
        target: bar.controller
        function onSearchRegexChanged() {
            if (bar.regex !== bar.controller.searchRegex)
                bar.regex = bar.controller.searchRegex;
        }
    }
}
