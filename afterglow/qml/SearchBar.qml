// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

FindBar {
    id: bar

    required property QtObject controller
    property Item editor: null

    width: Math.min(460, parent ? parent.width - 2 * Metrics.space8 : 460)
    count: controller.searchState.count ?? 0
    index: controller.searchState.index ?? 0
    busy: controller.searchState.busy === true
    stale: controller.searchState.stale === true

    QQC.ContextMenu.menu: QQC.Menu {
        QQC.MenuItem {
            text: qsTr("Cut")
            iconName: "copy"
            enabled: bar.editor && bar.editor.selectedText.length > 0
            onTriggered: bar.editor.cut()
        }
        QQC.MenuItem {
            text: qsTr("Copy")
            iconName: "copy"
            enabled: bar.editor && bar.editor.selectedText.length > 0
            onTriggered: bar.editor.copy()
        }
        QQC.MenuItem {
            text: qsTr("Paste")
            iconName: "paste"
            enabled: bar.editor && bar.editor.canPaste
            onTriggered: bar.editor.paste()
        }
        QQC.MenuSeparator {}
        QQC.MenuItem {
            text: qsTr("Select All")
            iconName: "selectAll"
            enabled: bar.editor && bar.editor.length > 0
            onTriggered: bar.editor.selectAll()
        }
    }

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
                editor = children[i];
                editor.selectByMouse = true;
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
