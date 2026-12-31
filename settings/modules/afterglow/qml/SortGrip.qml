// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// The handle of a row that the user sorts. `moved` gives -1 for one row up and 1 for one row down. Alt and an arrow key
// do the same as a drag.
IconButton {
    id: root

    property real _used: 0

    signal moved(delta: int)

    iconName: "grip"
    Accessible.description: qsTr("Alt+Up, Alt+Down")
    Keys.onPressed: event => {
        if (!(event.modifiers & Qt.AltModifier) || (event.key !== Qt.Key_Up && event.key !== Qt.Key_Down))
            return;
        event.accepted = true;
        root.moved(event.key === Qt.Key_Up ? -1 : 1);
    }

    HoverHandler {
        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
    }

    // The row moves when the pointer lets go.
    DragHandler {
        id: drag

        target: null
        xAxis.enabled: false
        onActiveChanged: {
            if (active) {
                root._used = 0;
                return;
            }
            const steps = Math.round(root._used / Metrics.rowHeight);
            if (steps !== 0)
                root.moved(steps);
        }
        onTranslationChanged: if (active)
            root._used = translation.y
    }
}
