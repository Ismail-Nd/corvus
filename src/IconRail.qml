import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The slim column of icons that stands in for the sidebar while it is hidden,
// so the vault's places stay one click away: files, search, tags, bookmarks,
// the graph and Home, with Sync and Settings at the foot.
Island {
    id: rail
    objectName: "iconRail"
    required property var host
    readonly property var sync: host.vaultSync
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
    function openView(id) {
        rail.host.showSidebar();
        Qt.callLater(() => rail.host.sidebarView.activate(id));
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: rail.ui.gap8
        anchors.bottomMargin: rail.ui.gap8
        spacing: rail.ui.gap4
        RailButton {
            objectName: "railShowSidebar"
            iconName: "sidebar"
            tooltip: qsTr("Show sidebar (Ctrl+\\)")
            onClicked: rail.host.showSidebar()
        }
        Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: rail.ui.s(20); Layout.preferredHeight: 1; color: rail.ui.hairline }
        RailButton { objectName: "railFiles"; iconName: "folder"; tooltip: qsTr("Files"); onClicked: rail.openView("files") }
        RailButton { objectName: "railSearch"; iconName: "search"; tooltip: qsTr("Search (Ctrl+Shift+F)"); onClicked: rail.openView("search") }
        RailButton { objectName: "railTags"; iconName: "hash"; tooltip: qsTr("Tags"); onClicked: rail.openView("tags") }
        RailButton { objectName: "railBookmarks"; iconName: "star"; tooltip: qsTr("Bookmarks"); onClicked: rail.openView("bookmarks") }
        Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: rail.ui.s(20); Layout.preferredHeight: 1; color: rail.ui.hairline }
        RailButton { objectName: "railGraph"; iconName: "link"; tooltip: qsTr("Graph (Ctrl+G)"); onClicked: rail.host.commandRegistry.run("open-graph") }
        RailButton { objectName: "railHome"; iconName: "home"; tooltip: qsTr("Home (Ctrl+Shift+H)"); onClicked: rail.host.commandRegistry.run("home") }
        RailButton { objectName: "railNewNote"; iconName: "file-plus"; tooltip: qsTr("New note"); onClicked: rail.host.commandRegistry.run("new-note") }
        Item { Layout.fillHeight: true }
        RailButton {
            objectName: "railSync"
            readonly property string state: rail.sync ? rail.sync.state : "off"
            iconName: state === "syncing" ? "sync" : state === "offline" || state === "error" ? "cloud-off" : "cloud"
            iconColor: state === "error" ? rail.ui.danger : state === "off" ? rail.ui.muted
                     : state === "pending" || state === "offline" ? "#d8a23a" : rail.ui.accent
            tooltip: state === "off" ? qsTr("Sync: back up this vault to GitHub") : qsTr("Sync")
            onClicked: rail.host.runCommand("sync-settings")
        }
        RailButton { objectName: "railSettings"; iconName: "settings"; tooltip: qsTr("Settings (Ctrl+,)"); onClicked: rail.host.runCommand("settings") }
    }
}
