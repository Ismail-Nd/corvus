import QtQuick
import QtQuick.Controls

// A bare icon button: ink at 0.75 at rest and full on hover, a 0.08 fill on
// hover, 0.14 while checked and 0.2 while pressed, after the design
// language's states. Fills are gentler in light themes (fillScale 0.7, the
// Monocode rule), and the tooltip names the action and its key.
Button {
    id: control
    property string iconName
    property color iconColor: "#909191"
    property string tooltip
    property int iconSize: 18
    property int radius: 0
    property bool checkedLook: false
    property real fillScale: 1
    implicitWidth: 28
    implicitHeight: 28
    // Material gives buttons insets and side padding of its own, which would
    // shrink the hover fill and push the icon off center.
    padding: 0
    leftPadding: 0
    rightPadding: 0
    topPadding: 0
    bottomPadding: 0
    topInset: 0
    bottomInset: 0
    leftInset: 0
    rightInset: 0
    // Tab reaches it, a click leaves the writing where it was.
    focusPolicy: Qt.TabFocus
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    Accessible.name: tooltip
    ToolTip.visible: hovered && tooltip.length > 0
    ToolTip.text: tooltip
    ToolTip.delay: 450
    background: Rectangle {
        radius: control.radius
        color: control.iconColor
        opacity: control.fillScale * (control.down ? 0.2 : control.checkedLook ? 0.14 : control.hovered ? 0.08 : 0)
    }
    contentItem: Item {
        Rectangle {
            anchors.fill: parent
            visible: control.visualFocus
            color: "transparent"
            radius: control.radius
            border.width: 2
            border.color: control.iconColor
        }
        OutlineIcon {
            anchors.centerIn: parent
            width: control.iconSize
            height: control.iconSize
            name: control.iconName
            color: control.iconColor
            opacity: !control.enabled ? 0.3 : (control.hovered || control.checkedLook) ? 1 : 0.75
        }
    }
}
