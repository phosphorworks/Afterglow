// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Templates as T
import Phosphor.Design

// The tab bar below the title bar, or flush to the top-left edge when
// decorations are off. Tabs share the width between a minimum and a maximum; past that the bar scrolls (mouse wheel) and keeps
// the current tab in view. Press a tab to switch to it. Drag inside the bar to
// reorder, or outside to detach. Middle-click closes, double-click renames,
// right-click opens its menu. Double-clicking the empty bar opens a new tab.
Item {
    id: bar

    required property QtObject controller

    // The badge of an agent session's window (ChromeController::agentMarker),
    // which gives both or neither.
    readonly property var agent: controller.agentMarker || ({})
    readonly property string agentLabel: agent.label || ""
    readonly property color agentColor: agent.color ?? "transparent"
    readonly property bool flush: !controller.decorations
    readonly property int count: controller.tabTitles.length
    readonly property real minTab: 110
    readonly property real maxTab: 220
    readonly property real tabGap: flush ? 0 : Metrics.space2
    readonly property real tabHeight: flush ? height : Math.min(height, Math.max(Metrics.targetMin, Metrics.controlHeight))
    // The tabs start after the badge inside the strip slot.
    readonly property real stripX: agentBadge.visible ? agentBadge.x + agentBadge.width + Metrics.space6 : 0
    readonly property real available: Math.max(0, stripArea.width - stripX)
    readonly property real tabWidth: Math.max(minTab, Math.min(maxTab, count > 0 ? (available - (count - 1) * tabGap) / count : maxTab))
    readonly property real tabStep: tabWidth + tabGap

    // Dragging: the tab being moved, where it would land, and where it is drawn.
    property int dragFrom: -1
    property int dragTo: -1
    property real dragX: 0
    // The pointer in the bar, where the tab was grabbed, and whether it is
    // outside the bar, where a release opens a new window.
    property real dragPointerX: 0
    property real dragPointerY: 0
    property real dragGrab: 0
    property real dragGrabY: 0
    property bool detaching: false
    // The pointer reached the window's edge and the compositor took the drag
    // as a system drag, which draws the tab beyond the window too.
    property bool systemDragging: false
    readonly property string dragTitle: dragFrom >= 0 && dragFrom < controller.tabTitles.length ? controller.tabTitles[dragFrom] : ""
    // The tabs moved under the press (onTabsMoved): no drag until the next one.
    property bool dragCut: false
    // Set for the frame a move lands in, so tabs take their new places at once.
    property bool settling: false
    // Where the strip scrolls to. contentX can still be on its way there.
    property real scrollTarget: 0
    // What revealCurrent last saw, so a title change alone does not scroll.
    property int revealedTab: -1
    property int revealedCount: -1
    // Double-clicks, from two presses: the window passes both on as presses.
    property double lastPress: 0
    property int lastPressTab: -2

    // True when this press, on tab @p index (-1 for the empty bar), is the
    // second of a double-click.
    function secondClick(index: int): bool {
        const now = Date.now();
        const second = lastPressTab === index && now - lastPress < Qt.styleHints.mouseDoubleClickInterval;
        lastPress = second ? 0 : now;
        lastPressTab = index;
        return second;
    }

    // The Chip tone for a context kind: elevated, remote or container.
    function contextTone(kind: string): string {
        return kind === "elevated" ? "danger" : kind === "remote" ? "warning" : "accent";
    }

    // Where tab @p i is drawn while another is being dragged.
    function slotOf(i: int): int {
        if (dragFrom < 0 || i === dragFrom)
            return i;
        if (dragFrom < dragTo && i > dragFrom && i <= dragTo)
            return i - 1;
        if (dragTo < dragFrom && i >= dragTo && i < dragFrom)
            return i + 1;
        return i;
    }

    // True where a release detaches the tab: outside the bar, by the distance
    // a press must move before it is a drag.
    function outsideBar(x: real, y: real): bool {
        const margin = Qt.styleHints.startDragDistance;
        return x < -margin || x > width + margin || y < -margin || y > height + margin;
    }

    // The dragged tab, for the image of the system drag (TabDragImage.h).
    function ghostLook(): var {
        return {
            title: ghostTitle.text,
            width: dragGhost.width,
            height: dragGhost.height,
            margin: ghostTitle.anchors.leftMargin,
            radius: ghostCard.radius,
            lineWidth: ghostCard.border.width,
            fill: ghostCard.color,
            line: ghostCard.border.color,
            text: ghostTitle.color,
            font: ghostTitle.font,
            opacity: dragGhost.opacity
        };
    }

    function endDrag() {
        dragFrom = -1;
        dragTo = -1;
        detaching = false;
    }

    // Tab insertion slot index (0..count) for a horizontal drop position @p x in bar coordinates.
    function dropSlotAt(x: real): int {
        if (bar.count <= 0 || bar.tabStep <= 0)
            return 0;
        const localX = x - stripArea.x - bar.stripX + strip.contentX;
        return Math.max(0, Math.min(bar.count, Math.round(localX / bar.tabStep)));
    }

    // The nearest place that the strip can scroll to. Without tabs that is the start, and the first tabs do not slide in.
    function scrollLimited(x: real): real {
        return strip.width > 0 ? Math.max(0, Math.min(x, strip.contentWidth - strip.width)) : 0;
    }

    function scrollTo(x: real) {
        scrollTarget = scrollLimited(x);
        strip.contentX = scrollTarget;
    }

    function limitScroll() {
        scrollTo(scrollTarget);
    }

    function revealCurrent() {
        const left = controller.currentTab * tabStep;
        const x = scrollLimited(scrollTarget);
        scrollTo(Math.min(left, Math.max(left + tabWidth - strip.width, x)));
    }

    // Scroll to the current tab when it or the number of tabs changes. Titles
    // also emit tabsChanged, and they must not undo the user's wheel scroll.
    Connections {
        target: bar.controller
        function onTabsChanged() {
            const current = bar.controller.currentTab;
            const count = bar.controller.tabTitles.length;
            if (current === bar.revealedTab && count === bar.revealedCount)
                return;
            bar.revealedTab = current;
            bar.revealedCount = count;
            Qt.callLater(bar.revealCurrent);
        }
        // Show Tab Menu: the menu of the tab, below it, once it is in view.
        function onTabMenuKeyRequested(index: int) {
            if (index < 0 || index >= bar.count)
                return;
            bar.revealCurrent();
            // The strip and the tabs can still move, and the menu opens where the tab stops.
            const x = stripArea.x + bar.stripX + index * bar.tabStep - bar.scrollTarget;
            bar.controller.tabMenu(index, Math.max(0, x), bar.height);
        }
        // A key or a script moved a tab: the press now holds another tab's
        // place, so the drag stops until the next press.
        function onTabsMoved() {
            bar.endDrag();
            bar.controller.clearLocalTabDrag();
            bar.dragCut = true;
        }
    }
    // The delegates are made again when the count changes, and a drag under
    // way gets neither its release nor a cancel.
    onCountChanged: {
        if (dragFrom >= 0)
            controller.clearLocalTabDrag();
        endDrag();
        settling = false;
    }
    onWidthChanged: Qt.callLater(revealCurrent)

    Rectangle {
        id: row
        anchors.fill: parent
        color: Theme.sidebar

        Accessible.role: Accessible.ToolBar
        Accessible.name: qsTr("Tabs")

        Item {
            id: stripArea
            x: bar.flush ? 0 : Metrics.space8
            y: 0
            width: Math.max(0, trailing.x - Metrics.space4 - x)
            height: parent.height

            // The empty bar: double-click for a new tab.
            MouseArea {
                anchors.fill: parent
                onPressed: {
                    if (bar.secondClick(-1))
                        bar.controller.newTab();
                }
            }

            // The window shows an agent session: once for the window, before
            // its tabs. Its own area takes the clicks, so a double-click on it
            // opens no tab.
            Rectangle {
                id: agentBadge
                objectName: "agentBadge"
                visible: bar.agentLabel.length > 0
                x: bar.flush ? Metrics.space6 : 0
                anchors.verticalCenter: parent.verticalCenter
                // A long label is cut short: the tabs keep most of the bar.
                width: visible ? Math.min(agentText.implicitWidth + 2 * Metrics.space8, Math.max(40, bar.width * 0.2)) : 0
                height: 22
                radius: height / 2
                color: Theme.tint(bar.agentColor, 0.22)
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Agent session: %1").arg(bar.agentLabel)
                Text {
                    id: agentText
                    // The badge's name says it once.
                    Accessible.ignored: true
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, parent.width - Metrics.space12)
                    text: bar.agentLabel
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: bar.agentColor
                    font.family: Metrics.fontUi
                    font.pixelSize: Metrics.textCaption
                    font.weight: Metrics.weightStrong
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    QQC.ToolTip.visible: containsMouse
                    QQC.ToolTip.text: qsTr("An agent drives this session")
                }
            }

            Flickable {
                id: strip
                x: bar.stripX
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(bar.available, contentWidth)
                height: bar.tabHeight
                contentWidth: bar.count > 0 ? bar.count * bar.tabWidth + (bar.count - 1) * bar.tabGap : 0
                contentHeight: height
                interactive: false
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Accessible.role: Accessible.PageTabList
                // The badge of the agent and the chips take and give room without a new width of the bar.
                onWidthChanged: Qt.callLater(bar.limitScroll)

                Behavior on contentX {
                    enabled: bar.dragFrom < 0 && !Motion.reduced
                    FlowSpring {}
                }

                WheelHandler {
                    onWheel: event => {
                        const delta = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x;
                        bar.scrollTo(bar.scrollLimited(bar.scrollTarget) - delta);
                    }
                }

                Repeater {
                    id: tabs
                    // By count, not titles: tabs keep their items (and hover,
                    // clicks under way and animations) when titles or the
                    // current tab change.
                    model: bar.count

                    delegate: Item {
                        id: tab

                        required property int index
                        readonly property string title: bar.controller.tabTitles[index] || ""
                        readonly property string shownTitle: title.length > 0 ? title : qsTr("Shell")
                        readonly property bool current: index === bar.controller.currentTab
                        readonly property bool dragged: index === bar.dragFrom
                        readonly property bool hovered: body.containsMouse || closeButton.hovered

                        width: bar.tabWidth
                        height: strip.height
                        clip: true
                        z: dragged ? 10 : (current ? 2 : 1)
                        x: dragged ? bar.dragX : bar.slotOf(index) * bar.tabStep

                        Accessible.role: Accessible.PageTab
                        Accessible.name: shownTitle
                        Accessible.selected: current
                        Accessible.description: status.description

                        Behavior on x {
                            enabled: !tab.dragged && !bar.settling && !Motion.reduced
                            SnapSpring {}
                        }

                        // The preview under the pointer is the tab.
                        opacity: tab.dragged ? 0 : 1

                        Rectangle {
                            objectName: "tabBackground"
                            anchors.fill: parent
                            radius: bar.flush ? 0 : Metrics.radiusControl
                            color: tab.current ? (bar.flush ? Theme.card : Theme.selected) : tab.hovered ? Theme.hover : "transparent"

                            Behavior on color {
                                Tint {}
                            }
                        }

                        // Active accent bar flush to y = 0 for top-edge pointer targeting when title bar is hidden.
                        Rectangle {
                            objectName: "flushActiveMarker"
                            visible: bar.flush && tab.current
                            anchors.left: parent.left
                            anchors.right: parent.right
                            y: 0
                            height: Metrics.markerWidth
                            color: Theme.accent
                        }

                        // Its Tab Color: a band along the bottom edge.
                        Rectangle {
                            objectName: "tabColor"
                            readonly property string tint: bar.controller.tabColors[tab.index] || ""
                            visible: tint.length > 0
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            // Inside the round corners of the tab.
                            anchors.leftMargin: bar.flush ? 0 : Math.max(Metrics.space8, Metrics.radiusControl)
                            anchors.rightMargin: anchors.leftMargin
                            height: 3
                            radius: bar.flush ? 0 : 1.5
                            color: visible ? tint : "transparent"
                        }

                        StatusIndicator {
                            id: status
                            status: bar.controller.tabStatus[tab.index] || ({})
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: visible ? Metrics.space10 : 0
                            z: 10
                        }

                        // Where the tab's shell runs, when not here as you.
                        Item {
                            id: contextHolder
                            readonly property var context: bar.controller.tabContexts[tab.index] || ({})
                            readonly property string label: context.label || ""
                            visible: label.length > 0
                            anchors.left: status.right
                            anchors.leftMargin: visible ? (status.visible ? Metrics.space6 : Metrics.space10) : 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: visible ? Math.min(contextChip.implicitWidth * 0.86, tab.width * 0.45) : 0
                            height: contextChip.implicitHeight * 0.86
                            clip: true
                            Chip {
                                id: contextChip
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                text: contextHolder.label
                                tone: bar.contextTone(contextHolder.context.kind || "")
                                scale: 0.86
                                transformOrigin: Item.Left
                            }
                        }

                        // Shown when a multi-pane tab has a maximized (zoomed) pane.
                        Item {
                            id: paneChipHolder
                            objectName: "paneZoomChip"
                            readonly property var paneInfo: bar.controller.tabPanes[tab.index] || ({})
                            readonly property int paneCount: paneInfo.count || 0
                            readonly property real usedLeft: (status.visible ? Metrics.space10 + status.width : 0) + (contextHolder.visible ? (status.visible ? Metrics.space6 : Metrics.space10) + contextHolder.width : 0) + ((status.visible || contextHolder.visible) ? Metrics.space6 : Metrics.space10)
                            readonly property real rightEdge: closeButton.visible ? tab.width - closeButton.width - Metrics.space2 : tab.width - Metrics.space4
                            readonly property real maxWidth: Math.max(0, rightEdge - usedLeft)
                            visible: paneInfo.zoomed === true && paneCount > 1
                            anchors.left: contextHolder.right
                            anchors.leftMargin: visible ? ((status.visible || contextHolder.visible) ? Metrics.space6 : Metrics.space10) : 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: visible ? Math.min(paneChip.implicitWidth * 0.86, tab.width * 0.45, maxWidth) : 0
                            height: paneChip.implicitHeight * 0.86
                            clip: true
                            Chip {
                                id: paneChip
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                width: paneChipHolder.width / scale
                                text: qsTr("%1 panes").arg(paneChipHolder.paneCount)
                                tone: "accent"
                                scale: 0.86
                                transformOrigin: Item.Left
                            }
                        }

                        Text {
                            anchors.left: paneChipHolder.right
                            anchors.right: closeButton.visible ? closeButton.left : parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: paneChipHolder.visible || contextHolder.visible || status.visible ? Metrics.space6 : Metrics.space10
                            anchors.rightMargin: Metrics.space4
                            text: tab.shownTitle
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: tab.current || tab.hovered ? Theme.text : Theme.muted
                            font.family: Metrics.fontUi
                            font.pixelSize: Metrics.textLabel
                            font.weight: Metrics.weightStrong

                            Behavior on color {
                                Tint {}
                            }
                        }

                        // The tab itself: switch, drag to move, and the other buttons.
                        MouseArea {
                            id: body
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: bar.dragFrom >= 0 ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                            property point pressPosition: Qt.point(0, 0)
                            property real grabOffset: 0
                            property real grabOffsetY: 0
                            property bool pendingActivate: false
                            readonly property int tabPaneCount: (bar.controller.tabPanes[tab.index] || ({})).count || 1

                            onPressed: mouse => {
                                // The menu opens on the press, as the menu of a pane
                                // does: a drag to an item and a release choose it.
                                if (mouse.button === Qt.RightButton) {
                                    const p = mapToItem(bar, mouse.x, mouse.y);
                                    bar.controller.tabMenu(tab.index, p.x, p.y);
                                }
                                if (mouse.button === Qt.LeftButton) {
                                    bar.dragCut = false;
                                    pendingActivate = false;
                                    pressPosition = mapToItem(bar, mouse.x, mouse.y);
                                    grabOffset = mouse.x;
                                    grabOffsetY = mouse.y;
                                    if (bar.secondClick(tab.index))
                                        bar.controller.renameTab(tab.index);
                                    else if (!tab.current) {
                                        // Defer activation of a non-current single-pane tab
                                        // until release so dragging it down over the current
                                        // tab's panes can preview and dock it there.
                                        if (tabPaneCount === 1)
                                            pendingActivate = true;
                                        else
                                            bar.controller.activateTab(tab.index);
                                    }
                                }
                            }
                            onPositionChanged: mouse => {
                                if (!(mouse.buttons & Qt.LeftButton) || bar.dragCut)
                                    return;
                                const at = mapToItem(strip.contentItem, mouse.x, 0).x;
                                const position = mapToItem(bar, mouse.x, mouse.y);
                                if (bar.dragFrom < 0 && Math.hypot(position.x - pressPosition.x, position.y - pressPosition.y) < Qt.styleHints.startDragDistance)
                                    return;
                                pendingActivate = false;
                                const max = Math.max(0, (bar.count - 1) * bar.tabStep);
                                bar.dragX = Math.max(0, Math.min(max, at - grabOffset));
                                bar.dragTo = Math.max(0, Math.min(bar.count - 1, Math.round(bar.dragX / bar.tabStep)));
                                bar.dragPointerX = position.x;
                                bar.dragPointerY = position.y;
                                bar.dragGrab = grabOffset;
                                bar.dragGrabY = grabOffsetY;
                                bar.detaching = bar.outsideBar(position.x, position.y);
                                bar.dragFrom = tab.index;
                                bar.lastPress = 0;
                                bar.lastPressTab = -2;
                                // When the tab would be clipped by the window, the
                                // compositor takes it over as a system drag, which
                                // goes on over the desktop and onto another window.
                                // The tab is whole at that moment, so the two images
                                // meet without a jump.
                                const height = bar.parent ? bar.parent.height : bar.height;
                                const ghostX = position.x - bar.dragGrab;
                                const ghostY = position.y - grabOffsetY;
                                const belowBar = position.y > bar.height;
                                const outsideWindow = (position.x < 0 || position.x > bar.width || position.y < 0 || position.y > height || (belowBar && (ghostX < 0 || ghostX + bar.tabWidth > bar.width || ghostY + bar.tabHeight > height)));
                                if (outsideWindow && !bar.systemDragging) {
                                    const from = tab.index;
                                    const look = bar.ghostLook();
                                    bar.systemDragging = true;
                                    bar.controller.clearLocalTabDrag();
                                    bar.endDrag();
                                    bar.controller.startTabDrag(from, grabOffset, grabOffsetY, look);
                                    bar.systemDragging = false;
                                    return;
                                }
                                if (belowBar && bar.detaching)
                                    bar.controller.updateLocalTabDrag(tab.index, position.x, position.y);
                                else
                                    bar.controller.clearLocalTabDrag();
                            }
                            onReleased: mouse => {
                                const shouldActivate = pendingActivate;
                                pendingActivate = false;
                                if (mouse.button === Qt.LeftButton && bar.dragFrom >= 0) {
                                    const from = bar.dragFrom;
                                    const to = bar.dragTo;
                                    const position = mapToItem(bar, mouse.x, mouse.y);
                                    const detach = bar.outsideBar(position.x, position.y);
                                    bar.settling = true;
                                    bar.endDrag();
                                    if (detach) {
                                        bar.settling = false;
                                        bar.controller.finishLocalTabDrag(from, position.x, position.y);
                                    } else {
                                        bar.controller.clearLocalTabDrag();
                                        if (to !== from)
                                            bar.controller.moveTab(from, to);
                                        Qt.callLater(() => bar.settling = false);
                                    }
                                } else if (mouse.button === Qt.LeftButton && shouldActivate && !bar.dragCut) {
                                    bar.controller.activateTab(tab.index);
                                }
                            }
                            onCanceled: {
                                pendingActivate = false;
                                bar.controller.clearLocalTabDrag();
                                bar.endDrag();
                            }
                            onClicked: mouse => {
                                if (mouse.button === Qt.MiddleButton)
                                    bar.controller.closeTab(tab.index);
                            }
                        }

                        // Above the tab's own area, so a click here only closes.
                        IconButton {
                            id: closeButton
                            objectName: "close"
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.rightMargin: Metrics.space2
                            width: Math.min(implicitWidth, tab.height)
                            height: Math.min(implicitHeight, tab.height)
                            z: 20
                            visible: (tab.current || tab.hovered) && !tab.dragged
                            iconName: "close"
                            iconSize: 12
                            text: qsTr("Close %1").arg(tab.shownTitle)
                            focusPolicy: Qt.NoFocus
                            onClicked: bar.controller.closeTab(tab.index)
                            TapHandler {
                                acceptedButtons: Qt.MiddleButton
                                onTapped: bar.controller.closeTab(tab.index)
                            }
                        }
                    }
                }
            }

            // Vertical drop insertion indicator while dragging a pane or another window's tab over the tab bar.
            Rectangle {
                id: dropIndicator
                objectName: "tabDropIndicator"
                readonly property int dropSlot: bar.controller.tabDropIndex
                readonly property int clampedSlot: Math.max(0, Math.min(bar.count, dropSlot))
                readonly property real rawX: clampedSlot === 0 ? bar.stripX : clampedSlot >= bar.count ? bar.stripX + strip.contentWidth - strip.contentX - width : bar.stripX + clampedSlot * bar.tabStep - bar.tabGap * 0.5 - strip.contentX - width * 0.5
                visible: dropSlot >= 0
                z: 50
                x: Math.max(bar.stripX, Math.min(Math.max(bar.stripX, stripArea.width - width), rawX))
                anchors.verticalCenter: parent.verticalCenter
                width: Metrics.focusWidth
                height: Math.max(0, bar.tabHeight - (bar.flush ? 0 : 2 * Metrics.space4))
                radius: width / 2
                color: Theme.target
                enabled: false
            }
        }

        Row {
            id: trailing
            anchors.right: parent.right
            anchors.rightMargin: Metrics.space8
            anchors.verticalCenter: parent.verticalCenter
            spacing: Metrics.space2

            T.AbstractButton {
                id: redactionChipHolder
                objectName: "tabBarRedactionChip"
                anchors.verticalCenter: parent.verticalCenter
                visible: bar.controller.redactionActive && !bar.controller.redactionBarOpen
                implicitWidth: redactionChip.implicitWidth + Metrics.space4
                implicitHeight: redactionChip.implicitHeight
                width: visible ? implicitWidth : 0
                padding: 0
                focusPolicy: Qt.NoFocus
                hoverEnabled: true
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Open redaction bar")
                QQC.ToolTip.visible: hovered
                QQC.ToolTip.text: qsTr("Redaction is active. Click to open the redaction bar.")
                onClicked: bar.controller.redactionBarOpen = true

                contentItem: Item {
                    Chip {
                        id: redactionChip
                        anchors.verticalCenter: parent.verticalCenter
                        iconName: "eyeOff"
                        text: qsTr("Redaction")
                        tone: "accent"
                        hovered: redactionChipHolder.hovered
                    }
                }

                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
            }

            IconButton {
                objectName: "add"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "plus"
                text: qsTr("New tab")
                focusPolicy: Qt.NoFocus
                onClicked: bar.controller.newTab()
            }

            IconButton {
                objectName: "commandsButton"
                anchors.verticalCenter: parent.verticalCenter
                iconName: "commands"
                text: qsTr("Commands")
                focusPolicy: Qt.NoFocus
                onClicked: bar.controller.paletteOpen = true
            }
        }
    }

    Rectangle {
        objectName: "flushDivider"
        visible: bar.flush
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Metrics.lineWidth
        color: Theme.line
    }

    // The tab itself while it is dragged: the same size and title as the
    // strip's tab, so the system drag image takes over at the window edge
    // without a jump. Direct child of TabBar so no ancestor clips it.
    Item {
        id: dragGhost
        objectName: "tabDragGhost"
        visible: bar.dragFrom >= 0
        z: 1000
        width: bar.tabWidth
        height: bar.tabHeight
        x: bar.dragPointerX - bar.dragGrab
        y: bar.dragPointerY - bar.dragGrabY
        opacity: 0.97
        enabled: false

        Rectangle {
            id: ghostCard
            anchors.fill: parent
            radius: Metrics.radiusControl
            color: Theme.card
            border.width: Metrics.lineWidth
            border.color: Theme.line
        }

        Text {
            id: ghostTitle
            anchors.fill: parent
            anchors.leftMargin: Metrics.space10
            anchors.rightMargin: Metrics.space10
            verticalAlignment: Text.AlignVCenter
            text: bar.dragTitle.length > 0 ? bar.dragTitle : qsTr("Shell")
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Theme.text
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textLabel
            font.weight: Metrics.weightStrong
        }
    }
}
