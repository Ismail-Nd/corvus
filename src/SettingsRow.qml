import QtQuick
import QtQuick.Layouts

// One setting (spec §5.11): a 13 px label with an 11 px description under it
// at 0.65, and its control at the end of the row. At least 44 px tall.
Item {
    id: row
    required property var ui
    property string label
    property string description
    default property alias control: slot.data
    implicitHeight: Math.max(ui.s(44), texts.implicitHeight + ui.s(16))
    Layout.fillWidth: true

    ColumnLayout {
        id: texts
        anchors.left: parent.left
        anchors.right: slot.left
        anchors.rightMargin: row.ui.gap16
        anchors.verticalCenter: parent.verticalCenter
        spacing: row.ui.gap2
        Text {
            Layout.fillWidth: true
            text: row.label
            color: row.ui.text
            font.family: row.ui.uiFont
            font.pixelSize: row.ui.body
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
        }
        Text {
            Layout.fillWidth: true
            visible: row.description !== ""
            text: row.description
            color: row.ui.muted
            font.family: row.ui.uiFont
            font.pixelSize: row.ui.caption
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignLeft
        }
    }
    Item {
        id: slot
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        implicitWidth: childrenRect.width
        width: implicitWidth
        height: childrenRect.height
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: row.ui.hairline
    }
}
