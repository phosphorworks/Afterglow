// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls as QQC
import Phosphor.Design

// The right-click menu. Afterglow's own pane and tab menus are flat (one
// level); script menus may still nest submenus, which open beside their row.
// Panels keep inside the window, flipping left or up near an edge, and a panel
// taller than the window scrolls. Clicking outside closes everything; the
// keyboard works on the innermost panel. The keyboard focus follows the
// highlighted row, so that a screen reader reads it; with no row highlighted,
// the innermost panel has it.
//
// Items: { id, title, shortcut, keys, icon, enabled, checked, items (submenu) }
// or { separator: true }.
Item {
    id: menu

    required property QtObject controller
    // A prompt over the menu has the keyboard. The menu gets it back when the
    // prompt closes.
    property bool covered: false

    // Open panels, outermost first: { items, left, right, top, root }.
    property var levels: []
    // The highlighted row of each level, -1 for none.
    property var currents: []
    // How long the pointer rests on a submenu row before it opens.
    readonly property int submenuDelay: 160

    // One entry per open level. The panels follow this model, so opening or
    // closing a submenu adds or removes one panel and keeps the others (with
    // their rows and hover state) as they are.
    ListModel {
        id: panelModel
    }
    onLevelsChanged: {
        while (panelModel.count > levels.length)
            panelModel.remove(panelModel.count - 1);
        while (panelModel.count < levels.length)
            panelModel.append({});
        Qt.callLater(refocus);
    }

    function syncVisibility() {
        if (visible) {
            const at = controller.contextMenu;
            levels = [
                {
                    items: at.items || [],
                    left: at.x || 0,
                    right: at.x || 0,
                    top: at.y || 0,
                    root: true
                }
            ];
            currents = [-1];
            hoverTimer.stop();
        } else {
            levels = [];
            currents = [];
        }
    }

    onVisibleChanged: syncVisibility()
    Component.onCompleted: syncVisibility()

    function takeFocus() {
        refocus();
    }

    // The focus goes to the highlighted row of the innermost panel, else to
    // that panel. Keys reach `menu` from either: the rows and the panels are
    // inside it.
    function refocus() {
        if (!visible || covered)
            return;
        const level = levels.length - 1;
        const panel = panels.itemAt(level);
        if (!panel) {
            menuKeys.forceActiveFocus();
            return;
        }
        const row = panel.rowAt(currents[level]);
        if (row && row.usable)
            row.takeFocus();
        else
            panel.forceActiveFocus();
    }
    // Later: the panels and rows of a new level are made after the change.
    onCurrentsChanged: Qt.callLater(refocus)

    function itemAt(level: int, index: int): var {
        return level >= 0 && level < levels.length ? levels[level].items[index] : undefined;
    }

    function selectable(level: int, index: int): bool {
        const item = itemAt(level, index);
        return item !== undefined && !item.separator && item.enabled !== false;
    }

    function setCurrent(level: int, index: int) {
        const c = currents.slice();
        c[level] = index;
        currents = c;
    }

    function closeFrom(level: int) {
        if (level < levels.length) {
            levels = levels.slice(0, level);
            currents = currents.slice(0, level);
        }
    }

    // Opens the submenu of row @p index at @p level beside that row.
    function openSubmenu(level: int, index: int, highlightFirst: bool) {
        const item = itemAt(level, index);
        const panel = panels.itemAt(level);
        if (!item || !item.items || !panel)
            return;
        const row = panel.rowAt(index);
        const top = row ? row.mapToItem(menu, 0, 0).y - Metrics.space6 : panel.y;
        const lv = levels.slice(0, level + 1);
        lv.push({
            items: item.items,
            left: panel.x + Metrics.space4,
            right: panel.x + panel.width - Metrics.space4,
            top: top,
            root: false
        });
        const c = currents.slice(0, level + 1);
        c[level] = index;
        c.push(-1);
        levels = lv;
        currents = c;
        if (highlightFirst)
            step(level + 1, 1);
    }

    function step(level: int, direction: int) {
        const items = level < levels.length ? levels[level].items : [];
        if (items.length === 0)
            return;
        let i = currents[level];
        if (i < 0 && direction < 0)
            i = 0;
        for (let n = 0; n < items.length; ++n) {
            i = (i + direction + items.length) % items.length;
            if (selectable(level, i)) {
                setCurrent(level, i);
                const panel = panels.itemAt(level);
                if (panel)
                    panel.reveal(i);
                return;
            }
        }
    }

    // The first (@p direction 1) or the last (-1) row that can be chosen,
    // for Home, End, Page Up and Page Down.
    function edge(level: int, direction: int) {
        setCurrent(level, direction > 0 ? -1 : 0);
        step(level, direction);
    }

    // The next row after the highlighted one whose title starts with
    // @p letter, as in Qt and GTK menus. False when none does.
    function jump(level: int, letter: string): bool {
        const items = level < levels.length ? levels[level].items : [];
        const wanted = letter.toLocaleLowerCase();
        const from = currents[level];
        for (let n = 1; n <= items.length; ++n) {
            const i = (from + n + items.length) % items.length;
            const title = (items[i].title || "").trim().toLocaleLowerCase();
            if (selectable(level, i) && title.startsWith(wanted)) {
                setCurrent(level, i);
                const panel = panels.itemAt(level);
                if (panel)
                    panel.reveal(i);
                return true;
            }
        }
        return false;
    }

    // The level and the row at @p x, @p y of the menu, the innermost panel
    // first; index -1 between rows. Null outside every panel.
    function hitRow(x: real, y: real): var {
        for (let level = levels.length - 1; level >= 0; --level) {
            const panel = panels.itemAt(level);
            if (!panel || !panel.contains(panel.mapFromItem(menu, x, y)))
                continue;
            for (let i = 0; i < levels[level].items.length; ++i) {
                const row = panel.rowAt(i);
                if (row && row.contains(row.mapFromItem(menu, x, y)))
                    return {
                        level: level,
                        index: i
                    };
            }
            return {
                level: level,
                index: -1
            };
        }
        return null;
    }

    function overPanel(x: real, y: real): bool {
        return hitRow(x, y) !== null;
    }

    // The release of the button whose press opened the menu, after a drag:
    // it chooses the item under it, as in Qt, GTK and Konsole. A submenu row
    // stays open. True when an item ran.
    function releaseAt(x: real, y: real): bool {
        const hit = hitRow(x, y);
        if (!hit || !selectable(hit.level, hit.index) || itemAt(hit.level, hit.index).items)
            return false;
        activate(hit.level, hit.index);
        return true;
    }

    function activate(level: int, index: int) {
        if (!selectable(level, index))
            return;
        const item = itemAt(level, index);
        if (item.items)
            openSubmenu(level, index, true);
        else
            controller.activateMenuItem(item.id);
    }

    // Hovering a submenu row opens it after a moment, so passing over rows
    // on the way to another does not flicker panels open and shut.
    Timer {
        id: hoverTimer
        property int level: -1
        property int index: -1
        interval: menu.submenuDelay
        onTriggered: {
            const item = menu.itemAt(level, index);
            if (item && item.items && menu.selectable(level, index))
                menu.openSubmenu(level, index, false);
            else
                menu.closeFrom(level + 1);
        }
    }

    // Counts the changes of the two fonts. A change takes the width of each open
    // panel again, and an open submenu closes: its place is that of the old width.
    property int fontRevision: 0
    onFontRevisionChanged: closeFrom(1)

    FontMetrics {
        id: metrics
        onFontChanged: ++menu.fontRevision
        font.family: Metrics.fontUi
        font.pixelSize: Metrics.textBody
        font.weight: Metrics.weightBody
    }

    FontMetrics {
        id: keyMetrics
        onFontChanged: ++menu.fontRevision
        font.family: Metrics.fontMono
        font.pixelSize: Metrics.textCaption
        font.weight: Metrics.weightBody
    }

    // Anything outside the panels closes the menu, whatever the button.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: menu.controller.closeContextMenu()
    }

    Repeater {
        id: panels
        model: panelModel

        delegate: Surface {
            id: panel

            required property int index
            readonly property int level: index
            readonly property var spec: menu.levels[level] || ({
                    items: [],
                    left: 0,
                    right: 0,
                    top: 0,
                    root: true
                })
            readonly property bool hasIcons: spec.items.some(item => !item.separator && (item.icon || "").length > 0)
            readonly property real wanted: {
                // advanceWidth() is a call: only this read measures again after a font change.
                const revision = menu.fontRevision;
                let w = 0;
                for (const item of spec.items) {
                    if (item.separator)
                        continue;
                    let trailing = 0;
                    if (item.items) {
                        trailing = Metrics.iconSmall + Metrics.space16;
                    } else if (item.keys && item.keys.length > 0) {
                        let kw = 0;
                        for (const k of item.keys)
                            kw += Math.max(22, keyMetrics.advanceWidth(k) + 14);
                        kw += Math.max(0, item.keys.length - 1) * Metrics.space4;
                        trailing = kw + Metrics.space16;
                    }
                    if (item.checked !== undefined)
                        trailing += Metrics.iconSmall + Metrics.space10;
                    const leading = hasIcons ? Metrics.iconSmall + Metrics.iconGap : 0;
                    w = Math.max(w, leading + metrics.advanceWidth(item.title || "") + trailing + 2 * Metrics.space10);
                }
                return w + 2 * padding;
            }

            function rowAt(i: int): Item {
                return rows.itemAt(i);
            }

            // Scrolls row @p i into view when the panel is shorter than its rows.
            function reveal(i: int) {
                const row = rows.itemAt(i);
                if (!row)
                    return;
                if (row.y < scroller.contentY)
                    scroller.contentY = row.y;
                else if (row.y + row.height > scroller.contentY + scroller.height)
                    scroller.contentY = row.y + row.height - scroller.height;
            }

            z: level
            padding: Metrics.space6
            radius: Metrics.radiusCard
            Accessible.role: Accessible.PopupMenu
            Keys.forwardTo: [menuKeys]
            Accessible.name: level === 0 ? qsTr("Context menu") : (menu.itemAt(level - 1, menu.currents[level - 1]) || {}).title || ""
            width: Math.min(Math.max(spec.root ? 220 : 180, wanted), menu.width - Metrics.space8)
            height: Math.min(column.implicitHeight + 2 * padding, menu.height - Metrics.space8)
            // A submenu opens on the side where the text ends, and flips at
            // the edge of the window.
            readonly property bool fitsRight: spec.right + width + Metrics.space4 <= menu.width
            readonly property bool fitsLeft: spec.left - width >= Metrics.space4
            x: (menuKeys.mirrored ? !fitsLeft && fitsRight : fitsRight) ? spec.right : Math.max(Metrics.space4, spec.left - width)
            y: spec.root ? (spec.top + height + Metrics.space4 <= menu.height ? spec.top : Math.max(Metrics.space4, spec.top - height)) : Math.max(Metrics.space4, Math.min(spec.top, menu.height - height - Metrics.space4))

            // Presses between rows must not close the menu.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
            }

            Flickable {
                id: scroller
                anchors.fill: parent
                contentWidth: width
                contentHeight: column.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentHeight > height
                QQC.ScrollBar.vertical: QQC.ScrollBar {}

                Column {
                    id: column
                    width: scroller.width

                    Repeater {
                        id: rows
                        model: panel.spec.items
                        // Another submenu in this panel starts at its top,
                        // not at the scroll of the one it replaced.
                        onModelChanged: scroller.contentY = 0

                        delegate: Item {
                            id: entry

                            required property int index
                            required property var modelData
                            readonly property bool separator: modelData.separator === true
                            readonly property bool usable: !separator && modelData.enabled !== false
                            readonly property bool submenu: !separator && modelData.items !== undefined
                            readonly property bool current: menu.currents[panel.level] === index

                            width: column.width
                            height: separator ? divider.implicitHeight : menuItem.implicitHeight

                            function takeFocus() {
                                menuItem.forceActiveFocus();
                            }

                            // What the row needs of the menu. The row reads
                            // these, not the ids of the menu: inside the
                            // row, a property of the row with the name of
                            // an id hides that id, as `keys` and `menu` do.
                            readonly property Item keyTarget: menuKeys
                            readonly property bool hasIcons: panel.hasIcons

                            function choose() {
                                menu.activate(panel.level, entry.index);
                            }

                            QQC.MenuSeparator {
                                id: divider
                                visible: entry.separator
                                width: parent.width
                            }

                            QQC.MenuItem {
                                id: menuItem
                                visible: !entry.separator
                                width: parent.width
                                enabled: entry.usable
                                highlighted: entry.current && entry.usable
                                focusPolicy: Qt.NoFocus
                                // The label shows markup as it is. It reads "&" as the mark
                                // of a mnemonic and "&&" as "&".
                                readonly property string literalTitle: entry.modelData.title || ""
                                text: literalTitle.replace(/&/g, "&&")
                                Accessible.name: literalTitle
                                iconName: entry.modelData.icon || ""
                                iconSpace: entry.hasIcons
                                keys: entry.submenu ? [] : (entry.modelData.keys || [])
                                checkable: entry.modelData.checked !== undefined
                                checked: entry.modelData.checked === true
                                Accessible.description: entry.modelData.shortcut || ""
                                // The menu's keys, not the button's: Space and
                                // Return act on the highlighted row. Inside
                                // the item, `keys` is its keycaps and `menu`
                                // the Menu that holds it, which is none here.
                                // So the row goes through `entry`.
                                Keys.forwardTo: [entry.keyTarget]
                                onTriggered: entry.choose()

                                Icon {
                                    visible: entry.submenu
                                    x: menuItem.mirrored ? Metrics.space10 : menuItem.width - width - Metrics.space10
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: menuItem.mirrored ? "chevronLeft" : "chevronRight"
                                    size: Metrics.iconSmall
                                    color: Theme.muted
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                enabled: !entry.separator
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onEntered: {
                                    menu.setCurrent(panel.level, entry.usable ? entry.index : -1);
                                    hoverTimer.level = panel.level;
                                    hoverTimer.index = entry.index;
                                    hoverTimer.restart();
                                }
                                onClicked: {
                                    hoverTimer.stop();
                                    menu.activate(panel.level, entry.index);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Item {
        id: menuKeys
        readonly property int level: menu.levels.length - 1
        // In a right-to-left layout, submenus open to the left: Left opens
        // one and Right closes it.
        readonly property bool mirrored: Qt.application.layoutDirection === Qt.RightToLeft

        function openCurrent() {
            const item = menu.itemAt(level, menu.currents[level]);
            if (item && item.items && menu.selectable(level, menu.currents[level]))
                menu.openSubmenu(level, menu.currents[level], true);
        }
        function closeCurrent() {
            if (level > 0)
                menu.closeFrom(level);
        }

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Home || event.key === Qt.Key_PageUp) {
                menu.edge(level, 1);
                event.accepted = true;
            } else if (event.key === Qt.Key_End || event.key === Qt.Key_PageDown) {
                menu.edge(level, -1);
                event.accepted = true;
            } else if (!(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) && event.text.length === 1 && event.text.trim().length === 1) {
                // A letter jumps to the next row that starts with it.
                event.accepted = menu.jump(level, event.text);
            }
        }
        Keys.onUpPressed: menu.step(level, -1)
        Keys.onDownPressed: menu.step(level, 1)
        Keys.onRightPressed: mirrored ? closeCurrent() : openCurrent()
        Keys.onLeftPressed: mirrored ? openCurrent() : closeCurrent()
        Keys.onReturnPressed: menu.activate(level, menu.currents[level])
        Keys.onEnterPressed: menu.activate(level, menu.currents[level])
        Keys.onSpacePressed: menu.activate(level, menu.currents[level])
        Keys.onEscapePressed: {
            if (level > 0)
                menu.closeFrom(level);
            else
                menu.controller.closeContextMenu();
        }
    }
}
