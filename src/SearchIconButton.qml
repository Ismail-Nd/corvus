import QtQuick
import QtQuick.Controls

// The find bar's previous, next and close buttons: an 18 px stroke icon at
// 0.75, full on hover, with a tooltip naming what it does.
Button {
    id: control

    property string iconName
    property color iconColor: "#666666"
    property string tooltip: iconName === "close" ? qsTr("Close Find")
                           : iconName === "up" ? qsTr("Previous Match in Find")
                           : qsTr("Next Match in Find")

    implicitWidth: 30
    implicitHeight: 30
    padding: 0
    Accessible.name: tooltip
    ToolTip.visible: hovered && tooltip.length > 0
    ToolTip.text: tooltip
    ToolTip.delay: 450

    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()

    background: Rectangle {
        color: "transparent"
        radius: 4
        border.width: control.visualFocus ? 2 : 0
        border.color: control.iconColor
    }

    contentItem: Item {
        OutlineIcon {
            anchors.centerIn: parent
            width: 18
            height: 18
            name: control.iconName
            color: control.iconColor
            opacity: !control.enabled ? 0.3 : (control.hovered || control.visualFocus) ? 1 : 0.75
        }
    }
}
