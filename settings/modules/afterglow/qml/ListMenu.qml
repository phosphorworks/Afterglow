// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The menu of a button in or above a list. It opens over the item that it is in, which must be as high as `menuBottom`.
ContextMenu {
    id: root

    required property AfterglowPage page
    // The button that gets the focus back when the user picked an entry. A different one can be gone then.
    property Item lasting: null
    // A menu with more entries scrolls. With 0 it shows all.
    property int rows: 0
    readonly property real menuBottom: visible ? anchorY + _heightOf(Math.min(items.length, rows || items.length)) : 0

    property Item _opener: null
    property var _picked: null
    readonly property int _entryHeight: Metrics.controlHeight + Metrics.space6

    // The menu closed, and the button that opened it cannot take the focus.
    signal focusLost

    // Opens the menu for `source`. `picked` is a function of the ID of an entry.
    function openFor(source: Item, x: real, y: real, name: string, entries: var, picked: var): void {
        _opener = source;
        accessibleName = name;
        _picked = picked;
        open(x, y, entries);
        currentIndex = 0;
        forceActiveFocus();
        _show();
    }
    // The same below `source`, at its right edge.
    function openAt(source: Item, name: string, entries: var, picked: var): void {
        const place = source.mapToItem(parent, source.width, source.height);
        openFor(source, place.x, place.y, name, entries, picked);
    }
    function _heightOf(count: int): real {
        return count * _entryHeight + 2 * Metrics.space6;
    }
    // The list gets higher for the menu, and that can be below the edge of the window.
    function _show(): void {
        if (shown)
            page.showItem(parent, anchorY - Metrics.listRowHeight, menuBottom);
    }

    anchors.fill: parent
    z: 1
    maxHeight: rows > 0 ? _heightOf(rows) : 0
    onTriggered: id => {
        if (_opener !== lasting)
            _opener = null;
        _picked(id);
    }
    onActiveFocusChanged: {
        if (activeFocus)
            return;
        // The window gives the focus back to the button when it is active again.
        if (shown && _opener && !Window.active)
            _opener.focus = true;
        shown = false;
    }
    // The change of the list comes after this signal.
    onClosed: Qt.callLater(() => {
        if (_opener && _opener.enabled && _opener.visible)
            _opener.forceActiveFocus(Qt.OtherFocusReason);
        else
            focusLost();
    })

    // Sees a press in a different part of the page, and takes none. The menu itself takes those in its list.
    Item {
        parent: root.page.contentItem
        anchors.fill: parent
        z: 2
        visible: root.shown

        PointHandler {
            acceptedButtons: Qt.AllButtons
            onActiveChanged: if (active && !root.contains(root.mapFromItem(parent, point.position)))
                root.shown = false
        }
    }

    Connections {
        target: root.page

        function onContentHeightChanged(): void {
            root._show();
        }
    }
}
