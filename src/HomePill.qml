import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AbstractButton {
    id: pill
    required property var ui
    property string symbol: ""
    property bool primary: false
    readonly property bool bloomPrimary: primary && ui.bloom
    property int size: ui.small
    hoverEnabled: true
    leftPadding: ui.gap12; rightPadding: leftPadding
    topPadding: ui.gap6; bottomPadding: topPadding
    background: Rectangle {
        radius: height / 2
        color: pill.bloomPrimary ? pill.ui.fill(pill.hovered ? .22 : .14) : pill.primary ? pill.ui.accent : pill.hovered ? pill.ui.hoverStrong : pill.ui.chip
        border.color: pill.visualFocus ? pill.ui.accent : pill.ui.islandBorder
        BloomDots {
            objectName: "bloomAction"
            ui: pill.ui
            show: pill.primary
            anchors.right: parent.right
            anchors.rightMargin: pill.rightPadding + ui.iconSize + ui.gap4
            anchors.verticalCenter: parent.verticalCenter
            width: ui.s(21); height: parent.height - ui.gap8
        }
        opacity: pill.down ? .7 : 1
    }
    contentItem: RowLayout {
        spacing: pill.bloomPrimary ? pill.ui.s(28) : pill.ui.gap6
        OutlineIcon {
            visible: !!pill.symbol && !pill.bloomPrimary
            name: pill.symbol; color: label.color
            implicitWidth: pill.ui.iconSize; implicitHeight: implicitWidth
        }
        Text {
            id: label
            Layout.fillWidth: true
            text: pill.text; textFormat: Text.PlainText; elide: Text.ElideRight
            color: pill.primary && !pill.bloomPrimary ? pill.ui.accentForeground : pill.ui.text
            font.family: pill.ui.uiFont; font.pixelSize: pill.size; font.weight: Font.Medium
        }
        Rectangle {
            visible: pill.bloomPrimary
            implicitWidth: pill.ui.iconSize; implicitHeight: implicitWidth
            radius: width / 2
            color: pill.ui.text
            OutlineIcon {
                anchors.centerIn: parent
                width: parent.width * .78; height: width
                name: "chevron-right"; color: pill.ui.background
            }
        }
    }
}
