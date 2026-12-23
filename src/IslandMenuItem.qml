import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One row of an IslandMenu: icon, label and its shortcut, on a rounded pill
// that lights up under the pointer.
MenuItem {
    id: item
    // Rows an Instantiator makes have no menu yet; those pass ui themselves.
    property var ui: menu ? menu.ui : null
    property string iconName: ""
    property string shortcut: ""
    property bool danger: false

    implicitHeight: ui ? Math.max(ui.s(32), ui.iconSize + ui.s(12)) : 32
    implicitWidth: row.implicitWidth + leftPadding + rightPadding
    leftPadding: ui ? ui.gap8 : 8
    rightPadding: ui ? ui.gap12 : 12
    topPadding: 0
    bottomPadding: 0
    height: visible ? implicitHeight : 0

    contentItem: RowLayout {
        id: row
        spacing: item.ui ? item.ui.gap8 : 8
        OutlineIcon {
            visible: item.iconName !== "" || item.checkable
            name: item.checkable ? (item.checked ? "callout-check" : "") : item.iconName
            color: !item.enabled ? item.ui.disabled : item.danger ? item.ui.danger : item.highlighted ? item.ui.text : item.ui.icon
            Layout.preferredWidth: item.ui.iconSize
            Layout.preferredHeight: item.ui.iconSize
        }
        Text {
            text: item.text
            Layout.fillWidth: true
            elide: Text.ElideRight
            font.family: item.ui.uiFont
            font.pixelSize: item.ui.body
            color: !item.enabled ? item.ui.disabled : item.danger ? item.ui.danger : item.ui.text
        }
        Text {
            visible: item.shortcut !== ""
            text: item.shortcut
            Layout.leftMargin: item.ui.gap16
            font.family: item.ui.uiFont
            font.pixelSize: item.ui.small
            font.features: item.ui.tabularNumbers
            color: item.ui.faint
        }
    }

    background: Rectangle {
        radius: item.ui ? item.ui.s(7) : 7
        color: item.down ? item.ui.pressed : item.highlighted ? item.ui.hoverStrong : "transparent"
        Behavior on color { ColorAnimation { duration: item.ui ? item.ui.ms(90) : 0 } }
    }
}
