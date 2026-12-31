// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// A color of the terminal. Without a color of the user it is automatic, and the button shows `automaticColor`. The
// reset button of the row makes it automatic again.
PageRow {
    id: root

    required property color automaticColor
    // A theme gives this color also when its file has none, so the row says so and is disabled.
    property bool givenByTheme: false
    readonly property bool _isAutomatic: root.value === "" || !root.modified

    enabled: !(givenByTheme && page.controller.themeHasColors)

    Row {
        spacing: Metrics.space12

        Loader {
            anchors.verticalCenter: parent.verticalCenter
            active: root.givenByTheme
            visible: active && root.page.controller.themeHasColors
            sourceComponent: ThemeNote {
                page: root.page
            }
        }

        ColorButton {
            id: button

            // The user opened the picker of an automatic color.
            property bool _isPicking: false

            text: root.label
            alpha: false
            automatic: root._isAutomatic && !_isPicking
            color: root._isAutomatic ? root.automaticColor : root.page.controller.hexColor(root.value)
            // The button opens no picker while it is automatic.
            onClicked: {
                if (automatic) {
                    _isPicking = true;
                    click();
                }
            }
            // Later, because a press that closes the picker must not find an automatic color here and open it again.
            onOpenChanged: Qt.callLater(() => _isPicking = open)
            onEdited: {
                root.page.controller.setColor(root.anchor, color.toString());
                color = Qt.binding(() => root._isAutomatic ? root.automaticColor : root.page.controller.hexColor(root.value));
            }
        }
    }
}
