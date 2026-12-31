// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// Says why a color cannot change: each color of a theme replaces the one here, which stays in the file.
Text {
    required property AfterglowPage page

    text: page.controller.themeHasColors ? qsTr("This theme has its own colors") : ""
    textFormat: Text.PlainText
    color: Theme.muted
    font.family: Metrics.fontUi
    font.pixelSize: Metrics.textLabel
    font.weight: Metrics.weightBody
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    Accessible.ignored: text === ""
}
