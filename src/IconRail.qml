import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The slim column of icons at the window's edge, always there like
// Obsidian's ribbon or VS Code's activity bar, so nothing moves when the
// sidebar opens or closes: the sidebar toggle, its four views (the open one
// lit; clicking it again folds the sidebar), New note, Home and the graph,
// with Sync and Settings at the foot.
Island {
    id: rail
    objectName: "iconRail"
    required property var host
    readonly property var sync: host.vaultSync
    readonly property string openView: host.sidebarShown && host.sidebarView ? host.sidebarView.view : ""
    color: ui.sidebarFill
    width: ui.s(48)

    component RailButton: OutlineIconButton {
        Layout.alignment: Qt.AlignHCenter
        implicitWidth: rail.ui.s(36)
        implicitHeight: rail.ui.s(36)
        radius: rail.ui.s(12)
        iconSize: rail.ui.iconSize
        iconColor: rail.ui.text
        fillScale: rail.ui.light ? 0.7 : 1
    }
    component ViewButton: RailButton {
        required property string view
        objectName: "rail" + view.charAt(0).toUpperCase() + view.slice(1)
        checkedLook: rail.openView === view
        onClicked: rail.showView(view)
    }
    function showView(id) {
        if (openView === id) {
            host.toggleSidebar();
            return;
        }
        host.showSidebar();
        host.sidebarView.activate(id);
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: rail.ui.gap8
        anchors.bottomMargin: rail.ui.gap8
        spacing: rail.ui.gap4
        RailButton {
            objectName: "railShowSidebar"
            iconName: "sidebar"
            tooltip: rail.host.sidebarShown ? qsTr("Hide sidebar (Ctrl+\\)") : qsTr("Show sidebar (Ctrl+\\)")
            onClicked: rail.host.toggleSidebar()
        }
        Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: rail.ui.s(20); Layout.preferredHeight: 1; color: rail.ui.hairline }
        ViewButton { view: "files"; iconName: "folder"; tooltip: qsTr("Files") }
        ViewButton { view: "search"; iconName: "search"; tooltip: qsTr("Search (Ctrl+Shift+F)") }
        ViewButton { view: "tags"; iconName: "hash"; tooltip: qsTr("Tags") }
        ViewButton { view: "bookmarks"; iconName: "star"; tooltip: qsTr("Bookmarks") }
        Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: rail.ui.s(20); Layout.preferredHeight: 1; color: rail.ui.hairline }
        RailButton { objectName: "railNewNote"; iconName: "file-plus"; tooltip: qsTr("New note"); onClicked: rail.host.commandRegistry.run("new-note") }
        RailButton { objectName: "railHome"; iconName: "home"; tooltip: qsTr("Home (Ctrl+Shift+H)"); onClicked: rail.host.commandRegistry.run("home") }
        RailButton { objectName: "railGraph"; iconName: "link"; tooltip: qsTr("Graph (Ctrl+G)"); onClicked: rail.host.commandRegistry.run("open-graph") }
        Item { Layout.fillHeight: true }
        RailButton {
            id: syncButton
            objectName: "railSync"
            readonly property string state: rail.sync ? rail.sync.state : "off"
            iconName: state === "syncing" ? "sync" : state === "offline" || state === "error" ? "cloud-off" : "cloud"
            iconColor: state === "error" ? rail.ui.danger : state === "off" ? rail.ui.muted
                     : state === "pending" || state === "offline" ? "#d8a23a" : rail.ui.accent
            tooltip: state === "off" ? qsTr("Sync: back up this vault to GitHub")
                   : state === "syncing" ? qsTr("Syncing…")
                   : state === "pending" ? qsTr("Sync: changes waiting")
                   : state === "offline" ? qsTr("Sync: offline, changes kept")
                   : state === "error" ? qsTr("Sync: %1").arg(rail.sync.message)
                   : qsTr("Sync: backed up")
            RotationAnimator on rotation {
                from: 0; to: -360; duration: 1100; loops: Animation.Infinite
                running: syncButton.state === "syncing"
                onRunningChanged: if (!running) syncButton.rotation = 0
            }
            onClicked: rail.host.runCommand("sync-settings")
        }
        RailButton { objectName: "railSettings"; iconName: "settings"; tooltip: qsTr("Settings (Ctrl+,)"); onClicked: rail.host.runCommand("settings") }
    }
}
