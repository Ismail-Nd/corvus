pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Corvus.Editor 1.0

Rectangle {
    id: card
    required property var pane
    required property var note
    required property real maximumWidth
    readonly property var ui: pane.ui
    readonly property var host: pane.hostWindow
    readonly property string kind: note.kind === "linked" ? qsTr("LINKED")
                                : note.kind === "mention" ? qsTr("MENTION") : qsTr("OUT")
    readonly property color tint: note.kind === "linked" ? "#be9be9"
                               : note.kind === "mention" ? "#ffbf80" : "#7edbb4"
    objectName: "connection-" + note.kind
    width: Math.min(maximumWidth, content.implicitWidth + ui.gap16, ui.s(340))
    height: ui.pillHeight + ui.gap12
    radius: height / 2
    clip: true
    activeFocusOnTab: true
    border.color: activeFocus ? ui.accent : ui.ink(.08)
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop {
            position: 0
            color: Qt.tint(card.ui.islandFill, card.ui.withAlpha(card.tint, hover.hovered ? .22 : .11))
        }
        GradientStop {
            position: 1
            color: Qt.tint(card.ui.islandFill, hover.hovered ? card.ui.hoverStrong : card.ui.chip)
        }
    }
    Accessible.role: Accessible.Link
    Accessible.name: kind + " " + note.title + " " + note.folder
    Accessible.onPressAction: visit(0)
    function visit(modifiers) {
        host.pagePreview.leave(card)
        host.openAt(note.url, note.position, 0, !!(modifiers & Qt.ControlModifier))
    }
    Keys.onReturnPressed: event => visit(event.modifiers)
    Keys.onEnterPressed: event => visit(event.modifiers)
    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
        onPointChanged: if (hovered)
            card.host.pagePreview.track(card, point.position.x, point.position.y, card.note.path,
                                        card.note.position, point.modifiers, 400)
        onHoveredChanged: if (!hovered) card.host.pagePreview.leave(card)
    }
    MouseArea {
        anchors.fill: parent
        onClicked: mouse => card.visit(mouse.modifiers)
    }
    RowLayout {
        id: content
        anchors.fill: parent
        anchors.leftMargin: card.ui.gap6
        anchors.rightMargin: card.ui.s(10)
        spacing: card.ui.gap8
        Rectangle {
            Layout.preferredHeight: card.ui.pillHeight
            Layout.preferredWidth: height
            radius: height / 2
            color: card.ui.withAlpha(card.tint, .22)
            Image {
                id: swatch
                anchors.fill: parent
                sourceSize: Qt.size(64, 64)
                source: Covers.swatch(card.pane.library, card.note.path, card.ui.accent,
                                      card.ui.appearance ? card.ui.appearance.hue : 210)
            }
            Text {
                visible: swatch.status !== Image.Ready
                text: card.note.title.slice(0, 1).toUpperCase()
                color: card.ui.text
                font.family: card.ui.uiFont
                font.pixelSize: card.ui.small
                font.bold: true
                anchors.centerIn: parent
            }
        }
        Rectangle {
            implicitWidth: tag.implicitWidth + card.ui.gap8
            implicitHeight: tag.implicitHeight + card.ui.gap2
            radius: card.ui.gap4
            color: card.tint
            Text {
                id: tag
                anchors.centerIn: parent
                text: card.kind
                color: "#231f2a"
                font.family: card.ui.systemFont || "monospace"
                font.pixelSize: card.ui.s(10)
                font.weight: Font.DemiBold
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: Math.min(implicitWidth, card.ui.s(46))
            text: card.note.title
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.family: card.ui.uiFont
            font.pixelSize: card.ui.body
            color: card.ui.text
        }
        Text {
            Layout.maximumWidth: card.ui.s(90)
            visible: !!text && card.maximumWidth > card.ui.s(205)
            text: card.note.folder
            textFormat: Text.PlainText
            elide: Text.ElideLeft
            font.family: card.ui.uiFont
            font.pixelSize: card.ui.small
            color: card.ui.muted
        }
        Text {
            text: "↗"
            color: hover.hovered ? card.ui.text : card.ui.muted
            font.pixelSize: card.ui.title
        }
    }
}
