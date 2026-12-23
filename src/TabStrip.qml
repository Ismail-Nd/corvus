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
    property int paneIndex: 0
    readonly property var pane: workspace.panes[paneIndex] || { tabs: [], active: -1, stacked: false }
    readonly property int selected: pane.tabs.indexOf(pane.active)
    readonly property int tabWidth: Math.max(ui.s(96), Math.min(ui.s(180),
        (tabScroll.width - ui.s(30)) / Math.max(1, pane.tabs.length) - ui.gap6))
    readonly property int step: pane.stacked ? ui.s(38) : tabWidth + ui.gap6
    readonly property int extra: pane.stacked ? ui.s(156) - step : 0
    function offset(position) {
        return position * step + (position > selected ? extra : 0);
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
        return document === host.graphDocument ? qsTr("Graph") : name.replace(/\.(md|markdown)$/i, "");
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
            iconName: "sidebar"
            checkedLook: false
            tooltip: strip.sidebarOpen ? qsTr("Hide sidebar (Ctrl+\\)") : qsTr("Show sidebar (Ctrl+\\)")
            onClicked: strip.toggleSidebar()
        }
        BarButton {
            objectName: "backButton"
            visible: strip.width >= strip.ui.s(400)
            // The arrows point the way the reader goes, so they swap with the
            // layout in a right-to-left language.
            iconName: strip.rightToLeft ? "chevron-right" : "chevron-left"
            enabled: strip.canGoBack
            tooltip: qsTr("Back (Alt+Left)")
            onClicked: strip.goBack()
        }
        BarButton {
            objectName: "forwardButton"
            visible: strip.width >= strip.ui.s(400)
            iconName: strip.rightToLeft ? "chevron-left" : "chevron-right"
            enabled: strip.canGoForward
            tooltip: qsTr("Forward (Alt+Right)")
            onClicked: strip.goForward()
        }
        Item { Layout.preferredWidth: strip.ui.gap4 }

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
                width: strip.offset(strip.pane.tabs.length) + strip.ui.iconButton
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
                        readonly property bool active: strip.pane.active === index
                        readonly property bool folded: strip.pane.stacked && !active
                        readonly property bool hovered: tabMouse.containsMouse || closeButton.hovered
                        visible: paneId === strip.paneIndex
                        x: strip.offset(position)
                        width: strip.pane.stacked ? (folded ? strip.step : strip.ui.s(156)) - strip.ui.gap4 : strip.tabWidth
                        Behavior on x { NumberAnimation { duration: strip.ui.ms(160); easing.type: Easing.OutCubic } }
                        Behavior on width { NumberAnimation { duration: strip.ui.ms(160); easing.type: Easing.OutCubic } }
                        clip: true
                        ToolTip.visible: folded && hovered
                        ToolTip.text: tab.tabTitle
                        ToolTip.delay: 350
                        height: tabRow.height
                        Accessible.role: Accessible.PageTab
                        Accessible.name: strip.tabLabel(tab.document, tab.tabTitle)
                        Accessible.description: tab.dirty ? qsTr("Unsaved changes") : tab.pinned ? qsTr("Pinned") : ""
                        Accessible.selectable: true
                        Accessible.selected: active
                        Accessible.onPressAction: choose()
                        // One stop for Tab; the arrows go along the strip.
                        activeFocusOnTab: active || activeFocus
                        function choose() { strip.workspace.activeIndex = index; strip.host.focusEditor(); }
                        function neighbour(delta) {
                            const next = tabs.itemAt(strip.pane.tabs[position + delta]);
                            if (next) next.forceActiveFocus(Qt.TabFocusReason);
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
                            color: tab.active ? strip.ui.selected : tab.hovered ? strip.ui.hover : "transparent"
                            border.width: tab.activeFocus ? 2 : 0
                            border.color: strip.ui.accent
                        }
                        MouseArea {
                            id: tabMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                            preventStealing: true
                            drag.target: ghost
                            drag.threshold: 8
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
                                else tab.choose();
                            }
                        }
                        Rectangle {
                            id: ghost
                            parent: Overlay.overlay
                            property int tabIndex: tab.index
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
                                text: tab.tabTitle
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
                                visible: !tab.folded || !tab.pinned
                                font.weight: tab.active ? Font.Medium : Font.Normal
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
                OutlineIconButton {
                    objectName: "newTabButton"
                    x: strip.offset(strip.pane.tabs.length)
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
