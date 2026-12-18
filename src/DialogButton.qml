import QtQuick
import QtQuick.Controls

// A 28 px text button: the accent with its own ink for the primary action,
// a 0.08 fill for the rest, a focus ring of accent for the keyboard.
Button {
    id: control
    required property var ui
    property bool primary: false
    property bool danger: false
    implicitHeight: ui.s(28)
    leftPadding: ui.s(14)
    rightPadding: ui.s(14)
    topPadding: 0
    bottomPadding: 0
    topInset: 0
    bottomInset: 0
    leftInset: 0
    rightInset: 0
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
    contentItem: Label {
        text: control.text
        color: control.primary ? (control.danger ? "#ffffff" : control.ui.accentForeground) : control.ui.text
        font.family: control.ui.uiFont
        font.pixelSize: control.ui.small
        font.weight: control.primary ? Font.Medium : Font.Normal
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        implicitWidth: control.ui.s(72)
        radius: control.ui.radiusSmall
        color: control.primary ? (control.danger ? control.ui.danger : control.ui.accent) : control.ui.hover
        opacity: control.primary && (control.down ? 0.8 : control.hovered ? 0.9 : 1) || 1
        border.width: control.visualFocus ? 2 : 0
        border.color: control.primary ? control.ui.text : control.ui.accent
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            visible: !control.primary
            color: control.ui.text
            opacity: control.down ? 0.12 : control.hovered ? 0.06 : 0
        }
    }
}
