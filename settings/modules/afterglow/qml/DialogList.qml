// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Templates as T
import Phosphor.Design
import Phosphor.Style as Style

// A list in a dialog. A long one scrolls, so the buttons of the dialog stay in view, and so does the control that has
// the keyboard.
Item {
    id: root

    default property alias items: column.data
    property alias spacing: column.spacing
    property real maximumHeight: Infinity
    readonly property bool scrolls: column.height > maximumHeight
    readonly property Item _focusItem: Window.activeFocusItem

    // Whether the part of the list from `y` with the height `length` is in view.
    function shows(y: real, length: real): bool {
        return y >= view.contentY - 1 && y + length <= view.contentY + height + 1;
    }
    function scrollBy(distance: real): void {
        _scrollTo(view.contentY + distance);
    }
    function _scrollTo(y: real): void {
        view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, y));
    }
    function _showFocus(): void {
        let line = _focusItem;
        while (line && line.parent !== column)
            line = line.parent;
        if (!line)
            return;
        // All of its line, when that is not too high.
        const target = line.height <= height ? line : _focusItem;
        const top = target.mapToItem(view.contentItem, 0, 0).y;
        const low = top + target.height + Metrics.space8 - view.height;
        _scrollTo(Math.max(low, Math.min(view.contentY, top - Metrics.space8)));
    }

    width: parent?.width ?? 0
    height: Math.min(column.height, maximumHeight)

    on_FocusItemChanged: _showFocus()

    FocusRing {
        target: root
        around: Metrics.radiusInner
        visible: root.activeFocus
    }

    // The view is larger than the list on each side, because it would cut the focus ring of a control at its edge.
    Flickable {
        id: view

        anchors.fill: parent
        anchors.margins: -Metrics.focusOffset
        contentHeight: column.height + 2 * Metrics.focusOffset
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        // A new line of the list can have the keyboard before the list has its height.
        onContentHeightChanged: root._showFocus()
        onHeightChanged: root._showFocus()

        T.ScrollBar.vertical: Style.ScrollBar {
            parent: root
            x: root.width - width
            height: root.height
            policy: root.scrolls ? T.ScrollBar.AlwaysOn : T.ScrollBar.AlwaysOff
        }

        Column {
            id: column

            x: Metrics.focusOffset
            y: Metrics.focusOffset
            width: root.width - (root.scrolls ? Metrics.space16 : 0)
        }
    }
}
