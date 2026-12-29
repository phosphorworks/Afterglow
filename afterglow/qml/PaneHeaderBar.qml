// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Phosphor.Design

// Compact header bar drawn at the top of a visible pane when Window.paneHeaders
// is active. Shows the active accent marker, status or terminal icon, elided
// title and working directory detail, optional context and maximized chips, and
// quick pane actions. Clicking focuses the pane, double-clicking renames it,
// and dragging rearranges, promotes or detaches it.
Rectangle {
    id: header

    required property QtObject controller
    required property var modelData

    readonly property int paneId: modelData.id || 0
    readonly property string titleText: (modelData.title || "").length > 0 ? modelData.title : qsTr("Shell")
    readonly property string detailText: modelData.detail || ""
    readonly property var statusData: modelData.status || ({})
    readonly property string contextText: modelData.context || ""
    readonly property string contextKind: modelData.contextKind || ""
    readonly property bool focused: modelData.focused === true
    readonly property bool zoomed: modelData.zoomed === true
    readonly property int splitTotal: modelData.splitTotal || 1
    readonly property bool canPromote: modelData.canPromote === true
    readonly property bool canDetach: modelData.canDetach !== false

    property double lastPress: 0

    onPaneIdChanged: lastPress = 0

    function secondClick(): bool {
        const now = Date.now();
        const second = now - lastPress < Qt.styleHints.mouseDoubleClickInterval;
        lastPress = second ? 0 : now;
        return second;
    }

    function dragLook(): var {
        const cardWidth = Math.max(120, Math.min(220, header.width));
        return {
            title: header.titleText,
            width: cardWidth,
            height: Math.max(Metrics.targetMin, header.height),
            margin: Metrics.space10,
            radius: Metrics.radiusControl,
            lineWidth: Metrics.lineWidth,
            fill: Theme.card,
            line: Theme.line,
            text: Theme.text,
            font: headerTitle.font,
            opacity: 0.97
        };
    }

    x: modelData.x || 0
    y: modelData.y || 0
    width: modelData.width || 0
    height: modelData.height || 0
    visible: width > 0 && height > 0
    color: header.focused ? Theme.surface : Theme.sidebar
    clip: true

    Accessible.role: Accessible.ToolBar
    Accessible.name: header.titleText

    Rectangle {
        objectName: "paneHeaderActiveMarker"
        visible: header.focused
        x: 0
        width: Metrics.markerWidth
        height: Math.max(0, parent.height - Metrics.space8)
        anchors.verticalCenter: parent.verticalCenter
        radius: width / 2
        color: Theme.accent
    }

    MouseArea {
        id: dragArea
        objectName: "paneHeaderDragArea"
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: dragging ? Qt.ClosedHandCursor : Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton

        property point pressPosition: Qt.point(0, 0)
        property real grabOffset: 0
        property real grabOffsetY: 0
        property bool dragging: false
        property bool dragBlocked: false

        onPressed: mouse => {
            pressPosition = Qt.point(mouse.x, mouse.y);
            grabOffset = mouse.x;
            grabOffsetY = mouse.y;
            dragging = false;
            if (header.secondClick()) {
                dragBlocked = true;
                header.controller.renamePane(header.paneId);
            } else {
                dragBlocked = false;
                header.controller.focusPane(header.paneId);
            }
        }
        onPositionChanged: mouse => {
            if (!(mouse.buttons & Qt.LeftButton) || dragging || dragBlocked)
                return;
            if (Math.hypot(mouse.x - pressPosition.x, mouse.y - pressPosition.y) < Qt.styleHints.startDragDistance)
                return;
            dragging = true;
            dragBlocked = true;
            header.lastPress = 0;
            header.controller.startPaneDrag(header.paneId, grabOffset, grabOffsetY, header.dragLook());
            dragging = false;
        }
        onReleased: {
            dragging = false;
            dragBlocked = false;
        }
        onCanceled: {
            dragging = false;
            dragBlocked = false;
        }
    }

    Row {
        id: headerMetaRow
        objectName: "paneHeaderMetaRow"

        readonly property real _leadWidth: headerStatus.visible ? headerStatus.width : headerIcon.width
        readonly property real _afterLead: Math.max(0, width - _leadWidth - Metrics.space6)
        readonly property real _chipBudget: Math.max(0, _afterLead - Metrics.space48)
        readonly property real _minChipWidth: Metrics.space32
        readonly property real _maxChipWidth: Math.max(_minChipWidth, Math.min(Metrics.space48 * 3, _afterLead * 0.45))

        readonly property bool _wantContext: header.contextText.length > 0
        readonly property bool _wantMax: header.zoomed && header.splitTotal > 1

        readonly property real _contextCap: Math.min(_maxChipWidth, Math.max(0, _chipBudget - Metrics.space6))
        readonly property bool _showContext: _wantContext && _contextCap >= _minChipWidth
        readonly property real _contextWidth: _showContext ? Math.min(headerContextChip.implicitWidth, _contextCap) : 0
        readonly property real _afterContextBudget: Math.max(0, _chipBudget - (_showContext ? _contextWidth + Metrics.space6 : 0))

        readonly property real _maxCap: Math.min(_maxChipWidth, Math.max(0, _afterContextBudget - Metrics.space6))
        readonly property bool _showMax: _wantMax && _maxCap >= _minChipWidth
        readonly property real _maxChipActualWidth: _showMax ? Math.min(paneMaxChip.implicitWidth, _maxCap) : 0

        readonly property real _chipsUsed: (_showContext ? _contextWidth + Metrics.space6 : 0) + (_showMax ? _maxChipActualWidth + Metrics.space6 : 0)
        readonly property real _textRoom: Math.max(0, _afterLead - _chipsUsed)
        readonly property bool _canShowDetail: header.detailText.length > 0 && _textRoom >= Metrics.space48 + Metrics.space6 + Metrics.space32

        x: Metrics.space10
        width: Math.max(0, paneHeaderActionsHost.x - Metrics.space8 - x)
        visible: width > 0
        anchors.verticalCenter: parent.verticalCenter
        spacing: Metrics.space6
        clip: true

        StatusIndicator {
            id: headerStatus
            hoverable: false
            anchors.verticalCenter: parent.verticalCenter
            status: header.statusData
        }

        Icon {
            id: headerIcon
            anchors.verticalCenter: parent.verticalCenter
            visible: !headerStatus.visible
            name: "terminal"
            size: Metrics.space12
            color: header.focused ? Theme.accent : Theme.muted
        }

        Text {
            id: headerTitle
            objectName: "paneHeaderTitle"
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, headerMetaRow._canShowDetail ? Math.min(headerMetaRow._textRoom, Math.max(Metrics.space48, headerMetaRow._textRoom * 0.45)) : headerMetaRow._textRoom)
            text: header.titleText
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: header.focused ? Theme.text : Theme.muted
            font.family: Metrics.fontUi
            font.pixelSize: Metrics.textCaption
            font.weight: header.focused ? Metrics.weightStrong : Metrics.weightBody
        }

        Text {
            id: headerDetail
            objectName: "paneHeaderDetail"
            readonly property real _available: headerMetaRow._canShowDetail ? Math.max(0, headerMetaRow._textRoom - headerTitle.width - Metrics.space6) : 0
            anchors.verticalCenter: parent.verticalCenter
            visible: headerMetaRow._canShowDetail && _available >= Metrics.space32
            width: Math.min(implicitWidth, _available)
            text: header.detailText
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: Theme.muted
            font.family: Metrics.fontMono
            font.pixelSize: Metrics.textCaption
            font.weight: Metrics.weightBody
        }

        Chip {
            id: headerContextChip
            objectName: "paneHeaderContextChip"
            anchors.verticalCenter: parent.verticalCenter
            visible: headerMetaRow._showContext
            width: headerMetaRow._contextWidth
            text: header.contextText
            tone: header.contextKind === "elevated" ? "danger" : header.contextKind === "remote" ? "warning" : "accent"
        }

        Chip {
            id: paneMaxChip
            objectName: "paneHeaderMaxChip"
            anchors.verticalCenter: parent.verticalCenter
            visible: headerMetaRow._showMax
            width: headerMetaRow._maxChipActualWidth
            text: qsTr("Maximized · %1 panes").arg(header.splitTotal)
            tone: "accent"
        }
    }

    Item {
        id: paneHeaderActionsHost
        objectName: "paneHeaderActionsHost"
        z: 10
        readonly property real _minLeft: Metrics.markerWidth + Metrics.space4
        readonly property real _maxWidth: Math.max(0, header.width - Metrics.space6 - _minLeft)
        anchors.right: parent.right
        anchors.rightMargin: Metrics.space6
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(paneHeaderActions.implicitWidth, _maxWidth)
        height: paneHeaderActions.implicitHeight
        clip: true

        Row {
            id: paneHeaderActions
            objectName: "paneHeaderActions"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Metrics.space2

            IconButton {
                objectName: "paneSplitAuto"
                width: Math.min(implicitWidth, Math.max(0, header.height - Metrics.lineWidth))
                height: Math.min(implicitHeight, Math.max(0, header.height - Metrics.lineWidth))
                iconName: "tiling"
                iconSize: Metrics.space12
                text: qsTr("Split automatically")
                focusPolicy: Qt.NoFocus
                onClicked: header.controller.paneAction(header.paneId, "split_auto")
            }

            IconButton {
                objectName: "paneToggleZoom"
                visible: header.splitTotal > 1
                width: Math.min(implicitWidth, Math.max(0, header.height - Metrics.lineWidth))
                height: Math.min(implicitHeight, Math.max(0, header.height - Metrics.lineWidth))
                iconName: "zoomPane"
                iconSize: Metrics.space12
                text: header.zoomed ? qsTr("Restore pane") : qsTr("Maximize pane")
                color: header.zoomed ? Theme.accent : hovered || down ? Theme.text : Theme.muted
                focusPolicy: Qt.NoFocus
                onClicked: header.controller.paneAction(header.paneId, "toggle_pane_zoom")
            }

            IconButton {
                objectName: "panePromoteTab"
                visible: header.splitTotal > 1
                enabled: header.canPromote
                width: Math.min(implicitWidth, Math.max(0, header.height - Metrics.lineWidth))
                height: Math.min(implicitHeight, Math.max(0, header.height - Metrics.lineWidth))
                iconName: "tabs"
                iconSize: Metrics.space12
                text: qsTr("Promote to tab")
                focusPolicy: Qt.NoFocus
                onClicked: header.controller.paneAction(header.paneId, "move_pane_to_tab")
            }

            IconButton {
                objectName: "paneDetachWindow"
                enabled: header.canDetach
                width: Math.min(implicitWidth, Math.max(0, header.height - Metrics.lineWidth))
                height: Math.min(implicitHeight, Math.max(0, header.height - Metrics.lineWidth))
                iconName: "detach"
                iconSize: Metrics.space12
                text: qsTr("Detach to window")
                focusPolicy: Qt.NoFocus
                onClicked: header.controller.paneAction(header.paneId, "move_pane_to_window")
            }

            IconButton {
                objectName: "paneClose"
                width: Math.min(implicitWidth, Math.max(0, header.height - Metrics.lineWidth))
                height: Math.min(implicitHeight, Math.max(0, header.height - Metrics.lineWidth))
                iconName: "close"
                iconSize: Metrics.space12
                text: qsTr("Close pane")
                focusPolicy: Qt.NoFocus
                onClicked: header.controller.paneAction(header.paneId, "close_pane")
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Metrics.lineWidth
        color: Theme.line
    }
}
