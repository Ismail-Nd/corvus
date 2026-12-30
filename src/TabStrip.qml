import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A local header so that each document island can have its own tabs.
// Navigation stays beside the tabs. Writing controls live on the dock.
Rectangle {
    id: strip
    required property var ui
    required property var workspace
    required property var host
    DragSelection { id: selection }
    Connections {
        target: strip.workspace
        function onRowsRemoved() { selection.clear(); }
        function onModelReset() { selection.clear(); }
    }
    property int paneIndex: 0
    readonly property var pane: workspace.panes[paneIndex] || { tabs: [], active: -1, stacked: false, groups: [] }
    readonly property var groups: pane.groups || []
    readonly property bool here: workspace.panes.length === 1 || workspace.activePane === paneIndex
    // In a split only the top-left pane carries the window's buttons (sidebar,
    // back, forward); the others show just their tabs.
    readonly property bool lead: {
        const panes = host ? host.paneContainer : null;
        if (!panes || workspace.panes.length === 1) return true;
        const box = panes.bounds(paneIndex);
        return box.x < 1 && box.y < 1;
    }
    readonly property bool showingReference: {
        const panes = host ? host.paneContainer : null;
        const item = panes && pane.active >= 0 && pane.active < panes.count ? panes.itemAt(pane.active) : null;
        return !!item && !!item.referenceKind;
    }
    function groupOf(tab) { return groups.find(group => group.tabs.includes(tab)) || null; }
    function chipLabel(group) {
        return group.folded ? (group.name ? group.name + "  " : "") + group.tabs.length : group.name;
    }
    // Where each tab and each group's chip stands. A folded group keeps only
    // its chip, and the open note if that is in it, so what is open always shows.
    readonly property var places: {
        const tabsAt = {}, chips = {}, wide = ui.s(156), narrow = ui.s(38);
        const shown = tab => { const group = groupOf(tab); return !group || !group.folded || tab === pane.active; };
        const chipWidth = group => Math.max(ui.s(26), Math.min(ui.s(140), Math.ceil(chipFont.advanceWidth(chipLabel(group))) + 2 * ui.gap8));
        let taken = ui.s(30);
        for (const group of groups) taken += chipWidth(group) + ui.gap6;
        const count = Math.max(1, pane.tabs.filter(shown).length);
        const width = Math.max(ui.s(96), Math.min(ui.s(180), (tabScroll.width - taken) / count - ui.gap6));
        let x = 0, last = null;
        for (const tab of pane.tabs) {
            const group = groupOf(tab);
            if (group && group !== last) {
                chips[group.id] = { x: x, width: chipWidth(group), end: x + chipWidth(group) };
                x += chipWidth(group) + ui.gap6;
            }
            last = group;
            const step = !shown(tab) ? 0 : pane.stacked ? (tab === pane.active ? wide : narrow) : width + ui.gap6;
            tabsAt[tab] = { x: x, width: Math.max(0, step - (pane.stacked ? ui.gap4 : ui.gap6)), shown: step > 0 };
            x += step;
            if (group && step) chips[group.id].end = x - ui.gap6;
        }
        return { tabs: tabsAt, chips: chips, end: x };
    }
    FontMetrics { id: chipFont; font.family: strip.ui.uiFont; font.pixelSize: strip.ui.small; font.weight: Font.DemiBold }
    // The group under a point of the strip, for a tab dropped there.
    property int dropGroup: 0
    function groupAt(point) {
        const x = tabRow.mapFromItem(strip, point.x, point.y).x;
        for (const group of groups) {
            const chip = places.chips[group.id];
            if (chip && x >= chip.x && x <= chip.end) return group.id;
        }
        return 0;
    }
    function nameGroup(id) {
        const chip = places.chips[id];
        if (!chip) return;
        groupEditor.group = id;
        const point = tabRow.mapToItem(strip, chip.x, 0);
        groupEditor.x = Math.max(ui.gap8, Math.min(strip.width - groupEditor.width - ui.gap8, point.x));
        groupEditor.open();
    }
    TapHandler {
        acceptedButtons: Qt.AllButtons
        onPressedChanged: if (pressed) strip.workspace.focusPane(strip.paneIndex)
    }
    readonly property bool sidebarOpen: host.sidebarShown
    readonly property bool inspectorOpen: host.panelShown
    readonly property bool canGoBack: host.visit > 0
    readonly property bool canGoForward: host.visit + 1 < host.visits.length
    signal toggleSidebar()
    signal toggleInspector()
    signal goBack()
    signal goForward()
    signal closeTab(int index)
    onToggleSidebar: host.toggleSidebar()
    onToggleInspector: host.toggleInspector()
    onGoBack: host.navigate(-1)
    onGoForward: host.navigate(1)
    onCloseTab: index => host.closeTab(index)
    visible: !host.chromeHidden
    opacity: host.chromeOpacity
    function tabLabel(document, name) {
        return document === host.graphDocument ? qsTr("Graph") : name.replace(/\.(md|markdown|base)$/i, "");
    }

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property real fillScale: ui.dark ? 1 : 0.7

    color: "transparent"
    implicitHeight: ui.documentHeaderHeight

    component BarButton: OutlineIconButton {
        iconColor: strip.ui.text
        radius: height / 2
        fillScale: strip.fillScale
        implicitWidth: strip.ui.iconButton
        implicitHeight: strip.ui.iconButton
        iconSize: strip.ui.iconSize
        Layout.alignment: Qt.AlignVCenter
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: ui.gap8
        anchors.rightMargin: ui.gap8
        spacing: ui.gap4

        BarButton {
            objectName: "sidebarToggle"
            // The icon rail has the sidebar button whenever it is shown.
            visible: strip.lead && !(strip.host && strip.host.railShown)
            iconName: "sidebar"
            checkedLook: false
            tooltip: strip.sidebarOpen ? qsTr("Hide sidebar (Ctrl+\\)") : qsTr("Show sidebar (Ctrl+\\)")
            onClicked: strip.toggleSidebar()
        }
        BarButton {
            objectName: "backButton"
            visible: strip.lead && strip.width >= strip.ui.s(400)
            // The arrows point the way the reader goes, so they swap with the
            // layout in a right-to-left language.
            iconName: strip.rightToLeft ? "chevron-right" : "chevron-left"
            enabled: strip.canGoBack
            tooltip: qsTr("Back (Alt+Left)")
            onClicked: strip.goBack()
        }
        BarButton {
            objectName: "forwardButton"
            visible: strip.lead && strip.width >= strip.ui.s(400)
            iconName: strip.rightToLeft ? "chevron-left" : "chevron-right"
            enabled: strip.canGoForward
            tooltip: qsTr("Forward (Alt+Right)")
            onClicked: strip.goForward()
        }
        Item { Layout.preferredWidth: strip.ui.gap4; visible: strip.lead }

        Flickable {
            id: tabScroll
            objectName: "tabScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: tabRow.width
            clip: true
            interactive: contentWidth > width
            boundsBehavior: Flickable.StopAtBounds
            readonly property bool overflowing: tabRow.width > width + 1
            Item {
                id: tabRow
                width: strip.places.end + strip.ui.iconButton
                height: tabScroll.height
                Repeater {
                    id: tabs
                    model: strip.workspace
                    delegate: Item {
                        id: tab
                        objectName: "tab" + index
                        required property int index
                        required property var document
                        required property string referenceKind
                        required property string tabTitle
                        required property bool dirty
                        required property int paneId
                        required property bool pinned
                        readonly property int position: strip.pane.tabs.indexOf(index)
                        readonly property var place: strip.places.tabs[index] || { x: 0, width: 0, shown: false }
                        readonly property var group: strip.groupOf(index)
                        readonly property bool active: strip.pane.active === index
                        readonly property bool marked: selection.items.includes(document)
                        readonly property bool folded: strip.pane.stacked && !active
                        readonly property bool hovered: tabMouse.containsMouse || closeButton.hovered
                        visible: paneId === strip.paneIndex && place.shown
                        x: place.x
                        width: place.width
                        Behavior on x { NumberAnimation { duration: strip.ui.ms(160); easing.type: Easing.OutCubic } }
                        Behavior on width { NumberAnimation { duration: strip.ui.ms(160); easing.type: Easing.OutCubic } }
                        clip: true
                        ToolTip.visible: folded && hovered
                        ToolTip.text: tab.tabTitle
                        ToolTip.delay: 350
                        height: tabRow.height
                        Accessible.role: Accessible.PageTab
                        Accessible.name: strip.tabLabel(tab.document, tab.tabTitle)
                        Accessible.description: (tab.group && tab.group.name ? qsTr("In group %1").arg(tab.group.name) + ". " : "")
                                                + (tab.dirty ? qsTr("Unsaved changes") : tab.pinned ? qsTr("Pinned") : "")
                        Accessible.selectable: true
                        Accessible.selected: active || marked
                        Accessible.onPressAction: choose()
                        // One stop for Tab; the arrows go along the strip.
                        activeFocusOnTab: active || activeFocus
                        function choose() { selection.clear(); strip.workspace.activeIndex = index; strip.host.focusEditor(); }
                        function neighbour(delta) {
                            for (let at = position + delta; at >= 0 && at < strip.pane.tabs.length; at += delta) {
                                const next = tabs.itemAt(strip.pane.tabs[at]);
                                if (!next || !next.visible) continue;
                                next.forceActiveFocus(Qt.TabFocusReason);
                                return;
                            }
                        }
                        Keys.onPressed: event => {
                            const forward = strip.rightToLeft ? Qt.Key_Left : Qt.Key_Right;
                            const back = strip.rightToLeft ? Qt.Key_Right : Qt.Key_Left;
                            if (event.modifiers === Qt.NoModifier && event.key === forward) neighbour(1);
                            else if (event.modifiers === Qt.NoModifier && event.key === back) neighbour(-1);
                            else if ([Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key)) choose();
                            else if (event.key === Qt.Key_Delete) { if (!pinned) strip.closeTab(index); }
                            else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier))
                                contextMenu.popup(tab, 0, height);
                            else return;
                            event.accepted = true;
                        }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: strip.ui.pillHeight
                            radius: height / 2
                            // The open note wears the accent, in the pane the
                            // keyboard is in; another pane's open one is grey.
                            objectName: "tabPill"
                            BloomDots {
                                ui: strip.ui
                                show: tab.active && !tab.folded
                                anchors.right: parent.right
                                anchors.rightMargin: ui.s(23)
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(0, Math.min(parent.width * .42, tabLabelText.width - tabLabelText.implicitWidth))
                                height: parent.height - ui.gap8
                            }
                            color: tab.marked ? strip.ui.selection : tab.active ? (strip.here ? strip.ui.withAlpha(strip.ui.accent, strip.ui.dark ? 0.28 : 0.18) : strip.ui.selected)
                                 : tab.hovered ? strip.ui.hover : "transparent"
                            border.width: tab.marked || tab.activeFocus ? 2 : tab.active ? 1 : 0
                            border.color: tab.marked || tab.activeFocus || strip.here ? strip.ui.accent : strip.ui.outline
                        }
                        MouseArea {
                            id: tabMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                            preventStealing: true
                            drag.target: ghost
                            drag.threshold: 8
                            drag.smoothed: false
                            onPressed: mouse => {
                                const pt = mapToItem(ghost.parent, mouse.x, mouse.y);
                                ghost.x = pt.x - ghost.width / 2;
                                ghost.y = pt.y - ghost.height / 2;
                            }
                            onReleased: if (ghost.Drag.active) ghost.Drag.drop()
                            onCanceled: ghost.Drag.cancel()
                            onClicked: function(event) {
                                if (event.button === Qt.RightButton) contextMenu.popup();
                                else if (event.button === Qt.MiddleButton) { if (!tab.pinned) strip.closeTab(tab.index); }
                                else if (event.modifiers & Qt.ControlModifier) selection.toggle(tab.document);
                                else tab.choose();
                            }
                        }
                        Rectangle {
                            id: ghost
                            parent: Overlay.overlay
                            Drag.source: ghost
                            function rows() {
                                const selected = selection.forDrag(tab.document);
                                return strip.pane.tabs.filter(i => selected.includes(tabs.itemAt(i).document));
                            }
                            function finishDrop() { selection.clear(); }
                            width: strip.ui.s(136); height: strip.ui.pillHeight
                            radius: height / 2
                            color: strip.ui.floating
                            border.color: strip.ui.accent
                            visible: tabMouse.drag.active
                            Drag.active: tabMouse.drag.active
                            Drag.keys: ["corvus-tab"]
                            Drag.hotSpot.x: width / 2
                            Drag.hotSpot.y: height / 2
                            Label {
                                anchors.centerIn: parent
                                width: parent.width - strip.ui.gap24
                                text: tab.marked && selection.items.length > 1
                                      ? qsTr("%n tabs", "", selection.items.length) : tab.tabTitle
                                textFormat: Text.PlainText
                                elide: Text.ElideMiddle
                                font.pixelSize: strip.ui.small
                                color: strip.ui.text
                            }
                        }
                        IslandMenu {
                            id: contextMenu
                            ui: strip.ui
                            IslandMenuItem {
                                iconName: "pin"
                                text: tab.pinned ? qsTr("Unpin tab") : qsTr("Pin tab")
                                onTriggered: strip.workspace.togglePin(tab.index)
                            }
                            IslandMenuItem {
                                objectName: "newGroupItem"
                                iconName: "group"
                                text: qsTr("New group…")
                                onTriggered: { const id = strip.workspace.groupTab(tab.index); Qt.callLater(strip.nameGroup, id); }
                            }
                            Instantiator {
                                model: strip.groups
                                delegate: IslandMenuItem {
                                    required property var modelData
                                    ui: strip.ui
                                    visible: !tab.group || tab.group.id !== modelData.id
                                    height: visible ? implicitHeight : 0
                                    text: modelData.name ? qsTr("Move to “%1”").arg(modelData.name)
                                        : qsTr("Move to the %1 group").arg(strip.ui.groupColorNames[modelData.color].toLowerCase())
                                    onTriggered: { const row = tab.index, id = modelData.id; Qt.callLater(strip.workspace.groupTab, row, id); }
                                }
                                onObjectAdded: (at, item) => contextMenu.insertItem(2 + at, item)
                                onObjectRemoved: (at, item) => contextMenu.removeItem(item)
                            }
                            IslandMenuItem {
                                visible: !!tab.group
                                height: visible ? implicitHeight : 0
                                text: qsTr("Take out of the group")
                                onTriggered: { const row = tab.index; Qt.callLater(strip.workspace.ungroupTab, row); }
                            }
                            IslandMenuItem {
                                text: qsTr("Stack tabs")
                                checkable: true
                                checked: strip.pane.stacked
                                onTriggered: strip.workspace.toggleStacked()
                            }
                            IslandMenuItem {
                                iconName: "close"
                                text: qsTr("Close pane")
                                enabled: strip.workspace.panes.length > 1
                                onTriggered: strip.workspace.closePane(strip.paneIndex)
                            }
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: strip.ui.gap12
                            anchors.rightMargin: strip.ui.gap4
                            spacing: strip.ui.gap4
                            OutlineIcon {
                                visible: !!tab.referenceKind || tab.pinned || tab.document === strip.host.graphDocument
                                name: tab.referenceKind || (tab.pinned ? "pin" : "link")
                                color: strip.ui.muted
                                Layout.preferredWidth: strip.ui.iconSize
                                Layout.preferredHeight: strip.ui.iconSize
                            }
                            Label {
                                id: tabLabelText
                                visible: !tab.folded || !tab.pinned
                                font.weight: tab.active ? Font.DemiBold : Font.Normal
                                horizontalAlignment: Text.AlignLeft
                                Layout.fillWidth: true
                                text: tab.folded ? tab.tabTitle.charAt(0) : strip.tabLabel(tab.document, tab.tabTitle)
                                color: tab.active ? strip.ui.text : strip.ui.muted
                                font.family: strip.ui.uiFont
                                font.pixelSize: strip.ui.small
                                elide: Text.ElideMiddle
                                textFormat: Text.PlainText
                            }
                            Item {
                                visible: !tab.folded && !tab.pinned
                                Layout.preferredWidth: strip.ui.s(16)
                                Layout.preferredHeight: strip.ui.s(16)
                                // The unsaved dot gives way to the close button
                                // under the pointer, so neither moves the name.
                                Rectangle {
                                    objectName: "modifiedDot"
                                    anchors.centerIn: parent
                                    visible: tab.dirty && !tab.hovered
                                    width: strip.ui.s(6); height: width; radius: width / 2
                                    color: tab.active ? strip.ui.text : strip.ui.icon
                                }
                                OutlineIconButton {
                                    id: closeButton
                                    anchors.fill: parent
                                    visible: tab.hovered || (tab.active && !tab.dirty)
                                    iconName: "close"; iconColor: strip.ui.text; iconSize: strip.ui.smallIconSize
                                    radius: width / 2
                                    fillScale: strip.fillScale
                                    tooltip: qsTr("Close %1 (Ctrl+W)").arg(tab.tabTitle)
                                    onClicked: strip.closeTab(tab.index)
                                }
                            }
                        }
                    }
                }
                Repeater {
                    // By number, so a group's chip survives a change to it.
                    model: strip.groups.length
                    delegate: Item {
                        id: chip
                        required property int index
                        readonly property var group: strip.groups[index] || { id: 0, name: "", color: 0, folded: false, tabs: [] }
                        readonly property var place: strip.places.chips[group.id] || { x: 0, width: 0, end: 0 }
                        readonly property color tint: strip.ui.groupColors[group.color]
                        objectName: "groupChip" + index
                        x: place.x
                        width: place.width
                        height: tabRow.height
                        Behavior on x { NumberAnimation { duration: strip.ui.ms(160); easing.type: Easing.OutCubic } }
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: chip.group.name ? qsTr("Group %1").arg(chip.group.name)
                            : qsTr("%1 group").arg(strip.ui.groupColorNames[chip.group.color])
                        Accessible.description: qsTr("%n tabs", "", chip.group.tabs.length)
                        Accessible.expandable: true
                        Accessible.expanded: !chip.group.folded
                        Accessible.onPressAction: strip.workspace.toggleGroup(chip.group.id)
                        Keys.onPressed: event => {
                            if ([Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key)) strip.workspace.toggleGroup(group.id);
                            else if (event.key === Qt.Key_F2) strip.nameGroup(group.id);
                            else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) chipMenu.popup(chip, 0, height);
                            else return;
                            event.accepted = true;
                        }
                        // A line in the group's colour runs under all its tabs.
                        Rectangle {
                            y: parent.height - height
                            width: chip.place.end - chip.place.x
                            height: strip.ui.gap2
                            radius: height / 2
                            color: chip.tint
                        }
                        Rectangle {
                            objectName: "groupPill"
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: strip.ui.s(20)
                            radius: strip.ui.s(6)
                            color: chip.tint
                            opacity: chipMouse.containsMouse ? 0.85 : 1
                            border.width: chip.activeFocus || strip.dropGroup === chip.group.id ? 2 : 0
                            border.color: strip.ui.text
                            Label {
                                anchors.fill: parent
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                leftPadding: strip.ui.gap6; rightPadding: strip.ui.gap6
                                text: strip.chipLabel(chip.group)
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: strip.ui.inkOn(chip.tint)
                                font: chipFont.font
                            }
                        }
                        ToolTip.visible: chipMouse.containsMouse && !groupEditor.visible && !chipMenu.visible
                        ToolTip.delay: 450
                        ToolTip.text: chip.group.folded ? qsTr("Show the group’s tabs · Double-click to name it")
                                                        : qsTr("Fold the group · Double-click to name it")
                        MouseArea {
                            id: chipMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: event => {
                                if (event.button === Qt.RightButton) chipMenu.popup();
                                else strip.workspace.toggleGroup(chip.group.id);
                            }
                            // The first click folded it; put that back.
                            onDoubleClicked: event => {
                                if (event.button !== Qt.LeftButton) return;
                                strip.workspace.toggleGroup(chip.group.id);
                                strip.nameGroup(chip.group.id);
                            }
                        }
                        IslandMenu {
                            id: chipMenu
                            ui: strip.ui
                            IslandMenuItem { iconName: "edit"; text: qsTr("Name and colour…"); onTriggered: Qt.callLater(strip.nameGroup, chip.group.id) }
                            IslandMenuItem {
                                text: chip.group.folded ? qsTr("Show tabs") : qsTr("Fold")
                                iconName: chip.group.folded ? "chevron-right" : "chevron-down"
                                onTriggered: strip.workspace.toggleGroup(chip.group.id)
                            }
                            IslandMenuItem { iconName: "close"; text: qsTr("Ungroup"); onTriggered: Qt.callLater(strip.workspace.dissolveGroup, chip.group.id) }
                        }
                    }
                }
                OutlineIconButton {
                    objectName: "newTabButton"
                    x: strip.places.end
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "plus"; iconColor: strip.ui.text; radius: height / 2
                    fillScale: strip.fillScale
                    implicitWidth: strip.ui.iconButton; implicitHeight: strip.ui.iconButton; iconSize: strip.ui.smallIconSize
                    tooltip: qsTr("New tab (Ctrl+N)")
                    onClicked: strip.workspace.newTab()
                }
            }
            function revealActive() {
                const tab = tabs.itemAt(strip.pane.active);
                if (!tab) return;
                if (tab.x < contentX) contentX = tab.x;
                else if (tab.x + tab.width > contentX + width) contentX = Math.min(tab.x + tab.width - width, Math.max(0, contentWidth - width));
            }
            Connections { target: strip.workspace; function onActiveChanged() { Qt.callLater(tabScroll.revealActive); } }
        }

        BarButton {
            id: overflowButton
            objectName: "tabOverflowButton"
            visible: tabScroll.overflowing
            iconName: "chevron-down"
            iconSize: strip.ui.smallIconSize
            tooltip: qsTr("All tabs")
            onClicked: tabMenu.opened ? tabMenu.close() : tabMenu.popup(overflowButton, 0, overflowButton.height + strip.ui.gap4)
        }
        // Names a group and picks its colour, both at once as they change.
        Popup {
            id: groupEditor
            objectName: "groupEditor"
            property int group: 0
            readonly property var entry: strip.groups.find(item => item.id === group) || null
            parent: strip
            y: strip.height
            width: strip.ui.s(232)
            padding: strip.ui.gap12
            focus: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            onAboutToShow: { groupName.text = entry ? entry.name : ""; }
            onOpened: { groupName.forceActiveFocus(); groupName.selectAll(); }
            onClosed: strip.host.focusEditor()
            background: Island { ui: strip.ui; color: strip.ui.floating; shadow: strip.ui.shadowDock }
            contentItem: Column {
                spacing: strip.ui.gap12
                Rectangle {
                    width: parent.width
                    height: strip.ui.fieldHeight
                    radius: strip.ui.gap6
                    color: "transparent"
                    border.color: groupName.activeFocus ? strip.ui.accent : strip.ui.outline
                    TextInput {
                        id: groupName
                        objectName: "groupName"
                        anchors.fill: parent
                        anchors.leftMargin: strip.ui.gap8; anchors.rightMargin: strip.ui.gap8
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        selectByMouse: true
                        maximumLength: 60
                        color: strip.ui.text
                        selectionColor: strip.ui.accent
                        selectedTextColor: strip.ui.accentForeground
                        font.family: strip.ui.uiFont
                        font.pixelSize: strip.ui.body
                        Accessible.name: qsTr("Group name")
                        onTextEdited: if (groupEditor.entry) strip.workspace.editGroup(groupEditor.group, text, groupEditor.entry.color)
                        Keys.onReturnPressed: groupEditor.close()
                        Keys.onEnterPressed: groupEditor.close()
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !groupName.text
                            text: qsTr("Name this group")
                            color: strip.ui.muted
                            font: groupName.font
                        }
                    }
                }
                Row {
                    spacing: strip.ui.gap8
                    Repeater {
                        model: strip.ui.groupColors.length
                        delegate: AbstractButton {
                            id: swatch
                            required property int index
                            readonly property bool chosen: !!groupEditor.entry && groupEditor.entry.color === index
                            objectName: "groupColor" + index
                            width: strip.ui.s(26); height: width
                            focusPolicy: Qt.TabFocus
                            Accessible.name: strip.ui.groupColorNames[index]
                            Accessible.checkable: true
                            Accessible.checked: chosen
                            ToolTip.visible: hovered
                            ToolTip.delay: 450
                            ToolTip.text: Accessible.name
                            Keys.onReturnPressed: click()
                            onClicked: if (groupEditor.entry) strip.workspace.editGroup(groupEditor.group, groupEditor.entry.name, index)
                            background: Rectangle {
                                radius: width / 2
                                color: "transparent"
                                border.width: swatch.chosen || swatch.visualFocus ? 2 : 0
                                border.color: swatch.visualFocus ? strip.ui.accent : strip.ui.text
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: strip.ui.s(18); height: width; radius: width / 2
                                    color: strip.ui.groupColors[swatch.index]
                                }
                            }
                        }
                    }
                }
            }
        }
        IslandMenu {
            id: tabMenu
            ui: strip.ui
            objectName: "tabMenu"
            Instantiator {
                model: strip.workspace
                delegate: IslandMenuItem {
                    ui: strip.ui
                    required property int index
                    required property string tabTitle
                    required property bool dirty
                    required property var document
                    text: (dirty ? "● " : "") + strip.tabLabel(document, tabTitle)
                    checkable: true
                    required property int paneId
                    visible: paneId === strip.paneIndex
                    height: visible ? implicitHeight : 0
                    checked: strip.pane.active === index
                    onTriggered: strip.workspace.activeIndex = index
                }
                onObjectAdded: function(index, object) { tabMenu.insertItem(index, object); }
                onObjectRemoved: function(index, object) { tabMenu.removeItem(object); }
            }
        }

        BarButton {
            objectName: "closePaneButton"
            visible: strip.workspace.panes.length > 1
            tooltip: qsTr("Close pane")
            iconName: "close"
            onClicked: strip.workspace.closePane(strip.paneIndex)
        }

        // Bookmarks the note this pane shows; filled while it is bookmarked.
        BarButton {
            id: bookmarkButton
            objectName: "bookmarkButton"
            readonly property var library: strip.host ? strip.host.library : null
            readonly property bool marked: !!library && library.currentPinned
            visible: strip.here && !strip.pane.home && !strip.showingReference && !!library && library.currentPath !== ""
            iconName: marked ? "bookmark-filled" : "bookmark"
            iconColor: marked ? strip.ui.accent : strip.ui.text
            tooltip: marked ? qsTr("Remove bookmark") : qsTr("Bookmark this note")
            onClicked: library.setPinned(library.currentPath, !marked)
        }

        BarButton {
            objectName: "inspectorToggle"
            visible: strip.workspace.panes.length === 1 && !strip.pane.home
            iconName: "panel-right"
            checkedLook: strip.inspectorOpen
            tooltip: strip.inspectorOpen ? qsTr("Hide right panel (Ctrl+Shift+I)") : qsTr("Show right panel (Ctrl+Shift+I)")
            onClicked: strip.toggleInspector()
        }
    }
}
