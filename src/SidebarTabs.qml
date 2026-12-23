import QtQuick
import QtQuick.Controls

// The sidebar's view tabs (redesign spec §4): Files, Search, Tags and
// Bookmarks as 28 x 24 icon tabs with 14 px icons, the active one on a 0.14
// fill, each with a tooltip naming it and its key, over a 1 px hairline.
Item {
    id: tabs
    required property var ui
    property string current: "files"
    readonly property var views: [
        { id: "files", icon: "folder", title: qsTr("Files"), key: "" },
        { id: "search", icon: "search", title: qsTr("Search"), key: "Ctrl+Shift+F" },
        { id: "tags", icon: "hash", title: qsTr("Tags"), key: "" },
        { id: "bookmarks", icon: "star", title: qsTr("Bookmarks"), key: "" }
    ]
    signal activated(string id)

    implicitHeight: ui.viewTabsHeight !== undefined ? ui.viewTabsHeight : ui.s(32)
    implicitWidth: row.implicitWidth

    Row {
        id: row
        anchors.left: parent.left
        anchors.leftMargin: ui.s(8)
        anchors.verticalCenter: parent.verticalCenter
        spacing: ui.s(4)
        Repeater {
            model: tabs.views
            delegate: AbstractButton {
                id: tab
                required property var modelData
                readonly property bool active: tabs.current === modelData.id
                objectName: "sidebarTab:" + modelData.id
                width: ui.ic(32)
                height: ui.iconButton
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                checkable: false
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.title
                Accessible.selectable: true
                Accessible.selected: active
                ToolTip.visible: hovered
                ToolTip.delay: 450
                ToolTip.text: modelData.key !== "" ? qsTr("%1 (%2)").arg(modelData.title).arg(modelData.key) : modelData.title
                onClicked: tabs.activated(modelData.id)
                background: Rectangle {
                    radius: ui.radiusSmall
                    color: tab.active ? ui.selected : tab.hovered ? ui.hover : "transparent"
                    border.width: tab.visualFocus ? 2 : 0
                    border.color: ui.accent
                }
                contentItem: Item {
                    OutlineIcon {
                        anchors.centerIn: parent
                        width: ui.iconSize; height: ui.iconSize
                        name: tab.modelData.icon
                        color: ui.text
                        opacity: tab.active || tab.hovered ? 1 : 0.75
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: ui.hairline
    }
}
