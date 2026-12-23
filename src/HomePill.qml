import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AbstractButton {
    id: pill
    required property var ui
    property string symbol: ""
    property bool primary: false
    property int size: ui.small
    hoverEnabled: true
    leftPadding: ui.gap12; rightPadding: leftPadding
    topPadding: ui.gap6; bottomPadding: topPadding
    background: Rectangle {
        radius: height / 2
        color: pill.primary ? pill.ui.accent : pill.hovered ? pill.ui.hoverStrong : pill.ui.chip
        border.color: pill.visualFocus ? pill.ui.accent : pill.ui.islandBorder
        opacity: pill.down ? .7 : 1
    }
    contentItem: RowLayout {
        spacing: pill.ui.gap6
        OutlineIcon {
            visible: !!pill.symbol
            name: pill.symbol; color: label.color
            implicitWidth: pill.ui.iconSize; implicitHeight: implicitWidth
        }
        Text {
            id: label
            Layout.fillWidth: true
            text: pill.text; textFormat: Text.PlainText; elide: Text.ElideRight
            color: pill.primary ? pill.ui.accentForeground : pill.ui.text
            font.family: pill.ui.uiFont; font.pixelSize: pill.size; font.weight: Font.Medium
        }
    }
}
