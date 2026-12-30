// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

// The window chrome, drawn over the terminal into a texture on afterglow's
// GPU device. Transparent everywhere except the tab bar and open overlays.
Item {
    id: root
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Terminal controls")

    required property QtObject controller

    // The "theme" scheme of Window.colorScheme: the roles of the window's
    // terminal theme. Each window has a QML engine of its own, so this Theme
    // is this window's alone.
    readonly property bool followsTheme: root.controller.chromeScheme === "theme"

    // Surfaces drawn inside the terminal window have no compositor blur behind
    // them, so they stay solid. The scheme follows Window.colorScheme.
    Binding {
        target: Theme
        property: "material"
        value: "solid"
        restoreMode: Binding.RestoreNone
    }
    Binding {
        target: Theme
        property: "scheme"
        value: root.followsTheme ? (root.controller.chromeThemeDark ? "dark" : "light") : root.controller.chromeScheme === "auto" ? (Qt.styleHints.colorScheme === Qt.ColorScheme.Light ? "light" : "dark") : root.controller.chromeScheme
        restoreMode: Binding.RestoreNone
    }
    Binding {
        target: Theme
        property: "palette"
        value: root.followsTheme ? root.controller.chromeThemePalette : ({})
        restoreMode: Binding.RestoreNone
    }
    // In the "auto" scheme the chrome follows the shell of the session: its
    // roles, its mode and its focus choice, when a shell publishes them. With
    // no shell it is the built-in palette in the mode of the system. Every
    // other scheme is a choice of the user, and keeps its colors. ChromeLayer
    // sets the same value before it makes the scene, so a window in another
    // scheme never shows the colors of the shell while the scene incubates.
    Binding {
        target: Theme
        property: "followDesktop"
        value: root.controller.chromeScheme === "auto"
        restoreMode: Binding.RestoreNone
    }
    // The font of the shell or of the desktop. For an empty value, Metrics
    // gives its own font.
    Binding {
        target: Metrics
        property: "uiFont"
        value: root.controller.interfaceFont
        restoreMode: Binding.RestoreNone
    }
    // Feed token colors for chrome drawn by the terminal renderer (split
    // dividers, the frame of the active pane, the layer over the other panes
    // and default visual bell).
    Binding {
        target: root.controller
        property: "chromeDividerColor"
        value: Theme.line
    }
    Binding {
        target: root.controller
        property: "chromeAccentColor"
        value: Theme.accent
    }
    Binding {
        target: root.controller
        property: "chromeDesktopColor"
        value: Theme.desktop
    }
    Binding {
        target: root.controller
        property: "chromeBellColor"
        value: Theme.text
    }

    // Where the panes are, in logical pixels: the window less the tab bar
    // and the scripts' docks. The overlays that belong to the panes (the
    // search bar and the badges) keep inside it, off a dock.
    readonly property rect paneArea: root.controller.paneArea.width > 0 ? root.controller.paneArea : Qt.rect(0, tabBar.height, root.width, root.height - tabBar.height)
    readonly property real paneRightInset: Math.max(0, root.width - paneArea.x - paneArea.width)
    readonly property real paneBottomInset: Math.max(0, root.height - paneArea.y - paneArea.height)
    // The bottom badges keep inside the panes. While the overview shows,
    // they keep inside its cards' area instead: the docks that hide in it
    // leave their place to the cards.
    readonly property rect badgeArea: root.controller.overviewShowing && root.controller.overviewArea.width > 0 ? root.controller.overviewArea : paneArea
    readonly property real badgeLeftInset: Math.max(0, badgeArea.x)
    readonly property real badgeRightInset: Math.max(0, root.width - badgeArea.x - badgeArea.width)
    readonly property real badgeBottomInset: Math.max(0, root.height - badgeArea.y - badgeArea.height)
    // The most each bottom badge takes while both show: half of what the
    // three 12 px margins leave, so they never overlap.
    readonly property real badgeShare: Math.max(0, (badgeArea.width - 36) / 2)

    // Called by the host for every pointer event: true if the chrome takes it.
    // The history scrollbar does not take the wheel, so the wheel over it still
    // scrolls the pane or reaches the program.
    // Whether @p x, @p y is on a panel of the open context menu.
    function menuOverPanel(x: real, y: real): bool {
        return contextMenu.visible && contextMenu.overPanel(x, y);
    }
    // A drag from the press that opened the menu ends here: the item under
    // the release runs. True when one ran.
    function menuReleaseAt(x: real, y: real): bool {
        return contextMenu.visible && contextMenu.releaseAt(x, y);
    }

    // Tab insertion slot index (0..tabCount) at logical x in the tab bar.
    function tabDropSlot(x: real): int {
        return tabBar.visible ? tabBar.dropSlotAt(x) : -1;
    }

    function wantsPointer(x: real, y: real, wheel: bool): bool {
        // A popup of Qt Quick Controls is open, such as the edit menu of the
        // search field, which reaches beyond the field: its items take the
        // pointer, and a press elsewhere closes it.
        if (QQC.Overlay.overlay && QQC.Overlay.overlay.visible)
            return true;
        if (scriptDialog.active)
            return true;
        if (contextMenu.visible || titlePrompt.visible || confirmPrompt.visible)
            return true;
        if (tabBar.visible && y < tabBar.height)
            return true;
        if (redactionBar.visible) {
            const p = redactionBar.mapFromItem(root, x, y);
            if (redactionBar.contains(p))
                return true;
        }
        if (commandPalette.visible || pasteConfirm.visible || root.controller.clipboardPromptOpen || transferPrompt.visible || whatsNewDialog.active)
            return true;
        if (updateToast.visible) {
            const p = updateToast.mapFromItem(root, x, y);
            if (updateToast.contains(p))
                return true;
        }
        if (transferCard.visible) {
            const p = transferCard.mapFromItem(root, x, y);
            if (transferCard.contains(p))
                return true;
        }
        for (let i = 0; i < paneHeaderRepeater.count; ++i) {
            const header = paneHeaderRepeater.itemAt(i);
            if (header && header.visible) {
                const p = header.mapFromItem(root, x, y);
                if (header.contains(p))
                    return true;
            }
        }
        if (historyScroll.visible && !wheel) {
            const p = historyScroll.mapFromItem(root, x, y);
            if (historyScroll.contains(p))
                return true;
        }
        if (searchBar.visible) {
            const p = searchBar.mapFromItem(root, x, y);
            return searchBar.contains(p);
        }
        return false;
    }

    // The keyboard belongs to the topmost open overlay, so keys never go to
    // one that another hides. An overlay that opens under another (a program's
    // prompt is open) waits; one that closes hands the focus down. The list
    // is the paint order below, topmost first.
    function restoreFocus(): void {
        const overlays = [transferPrompt, clipboardPrompt, pasteConfirm, confirmPrompt, contextMenu, whatsNewDialog.item, scriptDialog.item, titlePrompt, commandPalette, searchBar, redactionBar];
        for (const overlay of overlays) {
            if (overlay && overlay.visible) {
                // The keys are in it already (Tab reached Cancel): an overlay
                // that changes below must not move them back to the default.
                for (let item = root.Window.activeFocusItem; item; item = item.parent) {
                    if (item === overlay)
                        return;
                }
                overlay.takeFocus();
                return;
            }
        }
    }
    // Later: the overlay sets itself up (and a Loader makes its item) first.
    // A hidden item keeps the active focus, so the walk would find a closed
    // prompt's button when that prompt opens again and leave it there ("Allow
    // once" instead of Deny). So the focus leaves a hidden item first, and a
    // visible focused button keeps it.
    function overlayChanged(): void {
        const focus = root.Window.activeFocusItem;
        if (focus && !focus.visible)
            root.forceActiveFocus();
        Qt.callLater(root.restoreFocus);
    }
    // An overlay can be open before the scene is made, which runs in the
    // background: no visibility change then gives it the keyboard.
    Component.onCompleted: root.overlayChanged()

    // Split labels: a small title in each pane's top-right corner. By count,
    // not by the list: the list changes on every frame of a split animation,
    // and a new list would make every label (and its spinner) again.
    Repeater {
        model: root.controller.paneTitles.length
        delegate: Rectangle {
            required property int index
            readonly property var modelData: root.controller.paneTitles[index] || ({
                    x: 0,
                    y: 0,
                    width: 0,
                    height: 0,
                    title: ""
                })
            // Keep clear of the history scrollbar on the focused pane.
            readonly property real scrollbarSpace: modelData.focused && historyScroll.visible ? historyScroll.width : 0
            x: modelData.x + modelData.width - width - Metrics.space8 - scrollbarSpace
            y: modelData.y + Metrics.space6
            width: Math.min(label.implicitWidth + 2 * Metrics.space8 + (paneStatus.visible ? paneStatus.width + Metrics.space6 : 0) + (paneContextHolder.visible ? paneContextHolder.width + Metrics.space6 : 0), modelData.width * 0.5)
            height: Math.max(24, label.implicitHeight + Metrics.space6)
            radius: height / 2
            color: Theme.card
            border.width: Metrics.lineWidth
            border.color: modelData.focused ? root.controller.focusFrameColor : Theme.line

            StatusIndicator {
                id: paneStatus
                // The window passes the pointer here only for the scrollbar.
                hoverable: false
                status: parent.modelData.status || ({})
                anchors.left: parent.left
                anchors.leftMargin: Metrics.space8
                anchors.verticalCenter: parent.verticalCenter
            }

            Item {
                id: paneContextHolder
                readonly property string kind: parent.modelData.contextKind || ""
                readonly property string text: parent.modelData.context || ""
                visible: text.length > 0
                anchors.left: paneStatus.visible ? paneStatus.right : parent.left
                anchors.leftMargin: paneStatus.visible ? Metrics.space4 : Metrics.space6
                anchors.verticalCenter: parent.verticalCenter
                width: visible ? paneContextChip.implicitWidth * 0.82 : 0
                height: paneContextChip.implicitHeight * 0.82
                Chip {
                    id: paneContextChip
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: paneContextHolder.text
                    tone: paneContextHolder.kind === "elevated" ? "danger" : paneContextHolder.kind === "remote" ? "warning" : "accent"
                    scale: 0.82
                    transformOrigin: Item.Left
                }
            }

            Text {
                id: label
                anchors.left: paneContextHolder.visible ? paneContextHolder.right : paneStatus.visible ? paneStatus.right : parent.left
                anchors.leftMargin: paneContextHolder.visible || paneStatus.visible ? Metrics.space6 : Metrics.space8
                anchors.right: parent.right
                anchors.rightMargin: Metrics.space8
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignHCenter
                text: (parent.modelData.title || "").length > 0 ? parent.modelData.title : qsTr("Shell")
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: parent.modelData.focused ? Theme.text : Theme.muted
                font.family: Metrics.fontUi
                font.pixelSize: Metrics.textLabel
                font.weight: Metrics.weightStrong
            }
        }
    }

    // Optional compact pane header bars above visible panes. Keyed by count so
    // animations keep delegates alive without recreating hover/press state.
    Repeater {
        id: paneHeaderRepeater
        model: root.controller.paneHeaders.length
        delegate: PaneHeaderBar {
            required property int index
            controller: root.controller
            modelData: root.controller.paneHeaders[index] || ({})
        }
    }

    // Source pane outline and detach affordance while dragging a pane.
    Rectangle {
        id: paneDragSourceOverlay
        objectName: "paneDragSource"
        readonly property var spec: root.controller.paneDragSource || ({})
        visible: spec.visible === true && (spec.width || 0) > 0 && (spec.height || 0) > 0
        x: (spec.x || 0) + Metrics.space8
        y: (spec.y || 0) + Metrics.space8
        width: Math.max(0, (spec.width || 0) - 2 * Metrics.space8)
        height: Math.max(0, (spec.height || 0) - 2 * Metrics.space8)
        radius: Metrics.radiusControl
        color: Theme.tint(Theme.target, 0.08)
        border.width: Metrics.focusWidth
        border.color: Theme.target
        enabled: false
        clip: true

        Surface {
            id: detachCard
            objectName: "paneDetachHintCard"
            readonly property real _margin: Metrics.space16
            readonly property real _innerMax: Math.max(0, parent.width - 2 * _margin - 2 * padding)
            readonly property real _textRoom: Math.max(0, _innerMax - detachIcon.width - Metrics.space8)
            readonly property bool _showText: _textRoom > 0
            readonly property real _textWidth: _showText ? Math.min(detachText.implicitWidth, _textRoom) : 0
            readonly property real _contentWidth: detachIcon.width + (_showText ? Metrics.space8 + _textWidth : 0)
            readonly property real _cardHeight: Math.max(detachIcon.height, _showText ? detachText.implicitHeight : 0) + 2 * padding
            visible: paneDragSourceOverlay.spec.showDetachHint === true && parent.width >= detachIcon.width + 2 * padding + 2 * _margin && parent.height >= _cardHeight + 2 * _margin
            anchors.centerIn: parent
            color: Theme.surface
            radius: Metrics.radiusCard
            padding: Metrics.space10
            width: Math.min(_contentWidth, _innerMax) + 2 * padding
            height: _cardHeight
            clip: true

            Row {
                anchors.centerIn: parent
                spacing: Metrics.space8

                Icon {
                    id: detachIcon
                    anchors.verticalCenter: parent.verticalCenter
                    name: "detach"
                    size: Metrics.iconSmall
                    color: Theme.target
                }

                Text {
                    id: detachText
                    anchors.verticalCenter: parent.verticalCenter
                    visible: detachCard._showText
                    width: detachCard._textWidth
                    elide: Text.ElideRight
                    text: qsTr("Drop on tabs to promote, or outside to detach")
                    textFormat: Text.PlainText
                    color: Theme.text
                    font.family: Metrics.fontUi
                    font.pixelSize: Metrics.textLabel
                    font.weight: Metrics.weightStrong
                }
            }
        }
    }

    // Directional split/swap/dock drop target preview in Theme.target.
    Rectangle {
        id: paneDropPreviewOverlay
        objectName: "paneDropPreview"
        readonly property var spec: root.controller.paneDropPreview || ({})
        visible: spec.visible === true && (spec.width || 0) > 0 && (spec.height || 0) > 0
        x: (spec.x || 0) + Metrics.space8
        y: (spec.y || 0) + Metrics.space8
        width: Math.max(0, (spec.width || 0) - 2 * Metrics.space8)
        height: Math.max(0, (spec.height || 0) - 2 * Metrics.space8)
        radius: Metrics.radiusControl
        color: Theme.tint(Theme.target, 0.16)
        border.width: Metrics.focusWidth
        border.color: Theme.target
        enabled: false
        clip: true

        Surface {
            id: dropPill
            objectName: "paneDropPreviewPill"
            readonly property real _margin: Metrics.space8
            readonly property real _innerMax: Math.max(0, parent.width - 2 * _margin - 2 * padding)
            readonly property real _textRoom: Math.max(0, _innerMax - dropPillIcon.width - Metrics.space6)
            readonly property bool _showText: dropPillText.text.length > 0 && _textRoom > 0
            readonly property real _textWidth: _showText ? Math.min(dropPillText.implicitWidth, _textRoom) : 0
            readonly property real _contentWidth: dropPillIcon.width + (_showText ? Metrics.space6 + _textWidth : 0)
            readonly property real _pillHeight: Math.max(dropPillIcon.height, _showText ? dropPillText.implicitHeight : 0) + 2 * padding
            visible: parent.width >= dropPillIcon.width + 2 * padding + 2 * _margin && parent.height >= _pillHeight + 2 * _margin
            anchors.centerIn: parent
            color: Theme.surface
            radius: height / 2
            padding: Metrics.space8
            width: Math.min(_contentWidth, _innerMax) + 2 * padding
            height: _pillHeight
            clip: true

            Row {
                anchors.centerIn: parent
                spacing: Metrics.space6

                Icon {
                    id: dropPillIcon
                    anchors.verticalCenter: parent.verticalCenter
                    name: paneDropPreviewOverlay.spec.icon || "paneRight"
                    size: Metrics.space12
                    color: Theme.target
                }

                Text {
                    id: dropPillText
                    objectName: "paneDropPreviewLabel"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: dropPill._showText
                    width: dropPill._textWidth
                    elide: Text.ElideRight
                    text: paneDropPreviewOverlay.spec.label || ""
                    textFormat: Text.PlainText
                    color: Theme.text
                    font.family: Metrics.fontUi
                    font.pixelSize: Metrics.textCaption
                    font.weight: Metrics.weightStrong
                }
            }
        }
    }

    TabBar {
        id: tabBar
        controller: root.controller
        width: root.width
        height: root.controller.tabBarHeight > 0 ? root.controller.tabBarHeight : 0
        visible: root.controller.tabBarHeight > 0
    }

    RedactionBar {
        id: redactionBar
        objectName: "redactionBar"
        controller: root.controller
        y: tabBar.visible ? tabBar.height : 0
        width: root.width
        visible: root.controller.redactionBarOpen
        onVisibleChanged: root.overlayChanged()
    }

    Binding {
        target: root.controller
        property: "redactionBarHeight"
        value: redactionBar.visible ? Math.ceil(redactionBar.height) : 0
    }

    QQC.ScrollBar {
        id: historyScroll
        x: root.controller.history.x || 0
        y: root.controller.history.y || 0
        height: root.controller.history.height || 0
        width: root.controller.history.width || 0
        orientation: Qt.Vertical
        // Whether the bar shows at all is up to visible and opacity below.
        policy: QQC.ScrollBar.AlwaysOn
        size: 1
        visible: size < 1
        active: hovered || pressed
        Accessible.name: qsTr("Scrollback position")
        // Window.scrollbar "auto": an overlay scrollbar. It appears while the view
        // scrolls or the pointer is on it, and fades out after the configured idle.
        // Output that arrives while the view follows the bottom does not reveal it.
        readonly property bool fades: root.controller.history.fade === true
        property bool revealed: false
        property real fromBottom: 0
        opacity: !fades || revealed || hovered || pressed ? 1 : 0
        Behavior on opacity {
            Fade {}
        }
        Timer {
            id: hideTimer
            // Window.scrollbarHideDelay. The map has no delay only while the bar is hidden.
            interval: root.controller.history.hideDelay || 0
            onTriggered: historyScroll.revealed = false
        }
        function reveal(): void {
            revealed = true;
            hideTimer.restart();
        }
        onHoveredChanged: if (!hovered)
            reveal()
        // The history changes that came while the bar was held show now.
        onPressedChanged: if (!pressed) {
            syncHistory();
            reveal();
        }
        property bool syncing: false
        // Size and position change together, while syncing. A new size that
        // leaves no room for the position moves it to 1 - size
        // (QQuickScrollBar::setSize), and positionChanged would send that
        // to the focused pane as a scroll. For example, the focus moves from
        // a pane at the bottom of a long history to a pane with a shorter
        // history that shows older rows: that pane would jump to its bottom.
        function syncHistory(): void {
            syncing = true;
            size = root.controller.history.size === undefined ? 1 : root.controller.history.size;
            position = root.controller.history.position || 0;
            syncing = false;
        }
        onPositionChanged: {
            if (!syncing)
                root.controller.scrollHistory(position);
        }
        Component.onCompleted: syncHistory()
        Connections {
            target: root.controller
            function onHistoryChanged(): void {
                const history = root.controller.history;
                const sizeNow = history.size === undefined ? 1 : history.size;
                const offset = 1 - (history.position || 0) - sizeNow;
                if (!historyScroll.pressed)
                    historyScroll.syncHistory();
                if (Math.abs(offset - historyScroll.fromBottom) > 1e-9) {
                    historyScroll.fromBottom = offset;
                    if (sizeNow < 1)
                        historyScroll.reveal();
                }
            }
        }
    }

    SearchBar {
        id: searchBar
        controller: root.controller
        anchors.top: root.top
        anchors.right: root.right
        anchors.margins: Metrics.space8
        anchors.topMargin: root.paneArea.y + Metrics.space8
        anchors.rightMargin: root.paneRightInset + Metrics.space8
        visible: root.controller.searchOpen
        onVisibleChanged: root.overlayChanged()
    }

    // URL mode: a Keycap label to type over each link.
    Repeater {
        model: root.controller.urlHints
        delegate: Row {
            id: hintRow
            required property var modelData
            x: modelData.x
            y: modelData.y
            spacing: Metrics.space2
            Repeater {
                model: (hintRow.modelData.label || "").length
                delegate: Keycap {
                    required property int index
                    text: (hintRow.modelData.label || "").charAt(index)
                    lit: true
                    dim: index < (hintRow.modelData.typed || 0)
                }
            }
        }
    }

    // Unicode input: the code being typed and what it makes. Below the
    // cursor, or above it when the cursor is on the last rows; always inside
    // the window.
    Surface {
        visible: root.controller.unicodeInput.active === true
        readonly property real below: (root.controller.unicodeInput.y || 0) + Metrics.space4
        readonly property real above: (root.controller.unicodeInput.top === undefined ? below - Metrics.space4 : root.controller.unicodeInput.top) - height - Metrics.space4
        x: Math.max(0, Math.min(root.controller.unicodeInput.x || 0, root.width - width))
        y: below + height <= root.height ? below : Math.max(0, above)
        padding: Metrics.space8
        radius: Metrics.radiusControl
        color: Theme.card
        border.color: Theme.focus
        Row {
            spacing: Metrics.space10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "U+" + (root.controller.unicodeInput.text || "")
                textFormat: Text.PlainText
                color: Theme.text
                font.family: Metrics.fontMono
                font.pixelSize: Metrics.textRow
                font.weight: Metrics.weightBody
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.controller.unicodeInput.preview || "…"
                textFormat: Text.PlainText
                color: Theme.text
                font.family: Metrics.fontUi
                font.pixelSize: Metrics.textHeading
                font.weight: Metrics.weightStrong
            }
        }
    }

    // Active key mode (copy, overview, key table, leader prefix, or script
    // key mode): mode name plus Keycaps for any held prefix.
    Osd {
        id: keyModeBadge
        anchors.bottom: root.bottom
        anchors.right: root.right
        anchors.bottomMargin: root.badgeBottomInset + Metrics.space12
        anchors.rightMargin: root.badgeRightInset + Metrics.space12
        visible: root.controller.keyMode.length > 0
        iconName: "keyboard"
        Accessible.name: root.controller.keyMode
        readonly property real maxContent: Math.max(40, (scriptStatusBadge.visible ? root.badgeShare : root.badgeArea.width * 0.6) - 2 * Metrics.padCard - Metrics.iconSize - Metrics.iconGap)
        trailing: Row {
            spacing: Metrics.space6
            Text {
                id: keyModeText
                anchors.verticalCenter: parent.verticalCenter
                visible: text.length > 0
                text: root.controller.keyModeName
                textFormat: Text.PlainText
                elide: Text.ElideRight
                width: Math.min(implicitWidth, Math.max(0, keyModeBadge.maxContent - (keyModeCaps.visible ? keyModeCaps.width + Metrics.space6 : 0)))
                color: Theme.text
                font.family: Metrics.fontUi
                font.pixelSize: Metrics.textRow
                font.weight: Metrics.weightStrong
            }
            Row {
                id: keyModeCaps
                anchors.verticalCenter: parent.verticalCenter
                visible: root.controller.keyModeKeys.length > 0
                spacing: Metrics.space4
                Repeater {
                    model: root.controller.keyModeKeys
                    delegate: Keycap {
                        required property string modelData
                        text: modelData
                    }
                }
            }
        }
    }

    // The overview keeps its cards above the bottom badges: the key-mode
    // badge, with its margin below and above it. Its height does not change
    // when it hides, so the cards do not move when the badge goes as the
    // overview closes.
    Binding {
        target: root.controller
        property: "badgeStrip"
        value: keyModeBadge.height + 24
    }

    // Tab::syncInput: what the user types goes to every pane of the tab.
    Osd {
        id: syncInputBadge
        objectName: "syncInputBadge"
        anchors.top: root.top
        anchors.right: root.right
        anchors.topMargin: root.paneArea.y + Metrics.space12
        anchors.rightMargin: root.paneRightInset + Metrics.space12
        // Not over the overview, which takes the keys from the panes.
        visible: root.controller.syncInput && !root.controller.overviewShowing
        iconName: "broadcast"
        text: qsTr("Input to all panes")
    }

    // Pane::readOnly of the focused pane: it takes no input. Below the
    // badge of the tab's input when both show.
    Osd {
        id: readOnlyBadge
        objectName: "readOnlyBadge"
        anchors.top: syncInputBadge.visible ? syncInputBadge.bottom : root.top
        anchors.right: root.right
        anchors.topMargin: syncInputBadge.visible ? Metrics.space6 : root.paneArea.y + Metrics.space12
        anchors.rightMargin: root.paneRightInset + Metrics.space12
        visible: root.controller.readOnly && !root.controller.overviewShowing
        iconName: "lock"
        text: qsTr("Read-only")
    }

    Osd {
        id: scriptStatusBadge
        anchors.bottom: root.bottom
        anchors.left: root.left
        anchors.bottomMargin: root.badgeBottomInset + Metrics.space12
        anchors.leftMargin: root.badgeLeftInset + Metrics.space12
        visible: root.controller.scriptStatus.length > 0
        iconName: "script"
        Accessible.name: root.controller.scriptStatus
        readonly property real maxText: Math.max(40, (keyModeBadge.visible ? root.badgeShare : root.badgeArea.width * 0.6) - 2 * Metrics.padCard - Metrics.iconSize - Metrics.iconGap)
        trailing: Text {
            text: root.controller.scriptStatus
            textFormat: Text.PlainText
            elide: Text.ElideRight
            width: Math.min(implicitWidth, scriptStatusBadge.maxText)
            color: Theme.text
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textRow
            font.weight: Metrics.weightStrong
        }
    }

    // First-start update notice: non-modal toast below modal scrims so it dims
    // behind prompts and the command palette.
    Toast {
        id: updateToast
        objectName: "updateToast"
        readonly property var spec: root.controller.updateToast
        readonly property bool wantShown: spec.visible === true
        anchors.right: root.right
        anchors.bottom: transferCard.visible ? transferCard.top : keyModeBadge.visible ? keyModeBadge.top : root.bottom
        anchors.rightMargin: root.badgeRightInset + Metrics.space12
        anchors.bottomMargin: (transferCard.visible || keyModeBadge.visible) ? Metrics.space8 : root.badgeBottomInset + Metrics.space12
        duration: 8000
        text: spec.text || ""
        actionText: spec.actionText || ""
        onWantShownChanged: {
            if (wantShown)
                show();
            else
                shown = false;
        }
        onShownChanged: {
            if (!shown && wantShown)
                root.controller.dismissUpdateToast();
        }
        Component.onCompleted: {
            if (wantShown)
                show();
        }
        onAction: root.controller.activateUpdateToast()
    }

    CommandPalette {
        id: commandPalette
        controller: root.controller
        anchors.fill: root
        visible: root.controller.paletteOpen
        onVisibleChanged: root.overlayChanged()
    }

    TitlePrompt {
        id: titlePrompt
        controller: root.controller
        anchors.fill: root
        visible: root.controller.titlePrompt.open === true
        onVisibleChanged: root.overlayChanged()
    }

    Loader {
        id: scriptDialog
        anchors.fill: root
        active: root.controller.scriptDialog.open === true
        onActiveChanged: root.overlayChanged()
        // Made inside the background incubation, the item can come after
        // the activation: restoreFocus needs it.
        onLoaded: root.overlayChanged()
        sourceComponent: Component {
            ScriptDialog {
                controller: root.controller
            }
        }
    }

    Loader {
        id: whatsNewDialog
        anchors.fill: root
        active: root.controller.whatsNewDialog.open === true
        onActiveChanged: root.overlayChanged()
        onLoaded: root.overlayChanged()
        sourceComponent: Component {
            WhatsNewDialog {
                controller: root.controller
            }
        }
    }

    ChromeContextMenu {
        id: contextMenu
        controller: root.controller
        anchors.fill: root
        visible: root.controller.contextMenu.open === true
        // The overlays before it in restoreFocus().
        covered: transferPrompt.visible || clipboardPrompt.visible || pasteConfirm.visible || confirmPrompt.visible
        onVisibleChanged: root.overlayChanged()
    }

    // The prompts that a program, a script or afterglow ctl opens (a link, a close,
    // a paste, a clipboard request) can open over any overlay and take the
    // keyboard: they come last, so they paint over it. Declaration order is
    // the paint order (every overlay has z 0).
    ConfirmPrompt {
        id: confirmPrompt
        controller: root.controller
        anchors.fill: root
        visible: root.controller.confirmPrompt.open === true
        onVisibleChanged: root.overlayChanged()
    }

    PasteConfirm {
        id: pasteConfirm
        controller: root.controller
        anchors.fill: root
        visible: root.controller.pasteConfirmOpen
        onVisibleChanged: root.overlayChanged()
    }

    // Active or finished file transfer card (bottom-right, above keyModeBadge if visible).
    TaskRow {
        id: transferCard
        objectName: "transferCard"
        readonly property var spec: root.controller.transferCard
        anchors.right: root.right
        anchors.bottom: keyModeBadge.visible ? keyModeBadge.top : root.bottom
        anchors.rightMargin: root.badgeRightInset + Metrics.space12
        anchors.bottomMargin: keyModeBadge.visible ? Metrics.space8 : root.badgeBottomInset + Metrics.space12
        visible: spec.visible === true
        card: true
        iconName: spec.icon || "download"
        text: spec.text || ""
        detail: spec.detail || ""
        rate: spec.rate || ""
        status: spec.status || "working"
        value: spec.value === undefined ? -1 : spec.value
        actionText: spec.actionText || ""
        onActionClicked: root.controller.transferCardAction()
        onStopped: root.controller.stopTransfer()
        onDismissed: root.controller.dismissTransferCard()
    }

    ClipboardPrompt {
        id: clipboardPrompt
        controller: root.controller
        anchors.fill: root
        visible: root.controller.clipboardPromptOpen
        onVisibleChanged: root.overlayChanged()
    }

    TransferPrompt {
        id: transferPrompt
        controller: root.controller
        anchors.fill: root
        visible: root.controller.transferPrompt.open === true
        onVisibleChanged: root.overlayChanged()
    }

    // A tab dragged over this window from another one: a drop adds it here.
    Rectangle {
        anchors.fill: parent
        visible: root.controller.tabDropActive
        color: "transparent"
        border.width: Metrics.focusWidth
        border.color: Theme.target
        z: -1
        enabled: false
    }
}
