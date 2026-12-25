import QtQuick
import QtQuick.Layouts

Island {
    id: card
    required property string heading
    required property string icon
    default property alias contents: body.data
    Layout.fillWidth: true
    Layout.fillHeight: true
    Layout.minimumWidth: 0
    Layout.preferredWidth: 1
    implicitHeight: body.implicitHeight + 2 * ui.gap16
    Column {
        id: body
        x: card.ui.gap16; y: x
        width: Math.max(0, parent.width - 2*x)
        spacing: card.ui.gap12
        Row {
            width: parent.width
            spacing: card.ui.gap8
            OutlineIcon {
                name: card.icon; color: card.ui.accent
                width: card.ui.ic(20); height: width
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                width: parent.width - card.ui.ic(28)
                text: card.heading
                elide: Text.ElideRight
                color: card.ui.text
                font.family: card.ui.headingFont
                font.pixelSize: card.ui.title + (card.ui.bloom ? card.ui.s(3) : 0)
                font.weight: Font.DemiBold
            }
        }
    }
}
