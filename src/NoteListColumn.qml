import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Corvus.Editor 1.0

// A second view of the library's filtered, sorted list. Only visible cards
// request cover swatches, never the entire vault.
Island {
    id: column
    required property var library
    signal openUrl(url location)
    DragSelection { id: selection }
    onVisibleChanged: selection.clear()
    property int revision: 0
    Connections {
        target: column.library
        function onIndexChanged() { ++column.revision; }
    }

    Label {
        id: titleLabel
        anchors.left: parent.left
        anchors.leftMargin: column.ui.gap16
        height: column.ui.barHeight
        verticalAlignment: Text.AlignVCenter
        font.family: column.ui.uiFont
        font.pixelSize: column.ui.body
        font.weight: Font.DemiBold
        color: column.ui.text
        text: qsTr("Notes")
    }
    Label {
        anchors.right: parent.right
        anchors.rightMargin: column.ui.gap16
        anchors.verticalCenter: titleLabel.verticalCenter
        font.family: column.ui.systemFont || "monospace"
        font.pixelSize: column.ui.caption
        color: column.ui.muted
        text: list.count.toLocaleString(Qt.locale(), 'f', 0)
    }
    ListView {
        id: list
        objectName: "noteCards"
        anchors.fill: parent
        anchors.margins: column.ui.gap8
        anchors.topMargin: titleLabel.height
        spacing: column.ui.gap4
        clip: true
        model: column.visible && column.library ? column.library.noteList : null
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Label {
            visible: !list.count && column.library && !column.library.indexing
            anchors.horizontalCenter: parent.horizontalCenter
            color: column.ui.muted
            font.family: column.ui.uiFont
            font.pixelSize: column.ui.small
            text: qsTr("No notes yet.")
        }
        delegate: AbstractButton {
            id: card
            required property int index
            required property string path
            required property url url
            required property string title
            required property string snippet
            readonly property bool current: path === column.library.currentPath
            objectName: "noteCard:" + path
            width: list.width
            height: column.ui.s(78)
            padding: column.ui.gap12
            hoverEnabled: true
            Accessible.name: title
            Accessible.description: snippet
            readonly property bool marked: selection.items.includes(path)
            Accessible.selected: current || marked
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            Keys.onUpPressed: if (index > 0) { list.positionViewAtIndex(index - 1, ListView.Contain); list.itemAtIndex(index - 1).forceActiveFocus(Qt.TabFocusReason); }
            Keys.onDownPressed: if (index + 1 < list.count) { list.positionViewAtIndex(index + 1, ListView.Contain); list.itemAtIndex(index + 1).forceActiveFocus(Qt.TabFocusReason); }
            onClicked: { selection.clear(); column.openUrl(url); }
            MouseArea {
                id: pointer
                anchors.fill: parent
                drag.target: ghost
                drag.threshold: 8
                drag.smoothed: false
                preventStealing: true
                onPressed: event => {
                    const pt = mapToItem(ghost.parent, event.x, event.y);
                    ghost.x = pt.x;
                    ghost.y = pt.y;
                }
                onClicked: event => {
                    if (event.modifiers & Qt.ControlModifier) selection.toggle(card.path);
                    else card.click();
                }
                onReleased: if (ghost.Drag.active) ghost.Drag.drop()
                onCanceled: ghost.Drag.cancel()
            }
            Label {
                id: ghost
                parent: Overlay.overlay
                visible: pointer.drag.active
                Drag.source: ghost
                Drag.active: pointer.drag.active
                Drag.keys: ["corvus/files"]
                readonly property var paths: card.marked ? selection.items : [card.path]
                function finishDrop() { selection.clear(); }
                text: paths.length > 1 ? qsTr("%n notes", "", paths.length) : card.title
                textFormat: Text.PlainText
                padding: column.ui.gap8
                color: column.ui.text
                background: Rectangle {
                    color: column.ui.floating
                    border.color: column.ui.accent
                    radius: column.ui.radiusSmall
                }
            }
            background: Rectangle {
                radius: column.ui.gap8
                BloomDots {
                    ui: column.ui
                    show: card.current
                    anchors.right: parent.right
                    anchors.rightMargin: ui.gap8
                    y: ui.gap6
                    width: Math.max(0, Math.min(parent.width * .38, cardTitle.width - cardTitle.implicitWidth))
                    height: ui.s(18)
                }
                color: card.marked ? column.ui.selection : card.down ? column.ui.pressed : card.current ? column.ui.selected
                     : card.hovered || card.visualFocus ? column.ui.hover : column.ui.stripe
                border.color: card.marked ? column.ui.accent : card.visualFocus ? column.ui.selectionOutline : "transparent"
            }
            contentItem: ColumnLayout {
                spacing: column.ui.gap4
                RowLayout {
                    Layout.fillWidth: true
                    spacing: column.ui.gap6
                    Image {
                        source: {
                            column.revision;
                            if (typeof Covers === "undefined") return "";
                            const hue = column.ui.appearance ? column.ui.appearance.hue : 0;
                            return Covers.swatch(column.library, card.path, column.ui.accent, hue);
                        }
                        visible: source.toString() !== ""
                        Layout.preferredWidth: column.ui.iconSize
                        Layout.preferredHeight: column.ui.iconSize
                        sourceSize: Qt.size(column.ui.iconSize, column.ui.iconSize)
                    }
                    Label {
                        Layout.fillWidth: true
                        id: cardTitle
                        text: card.title
                        textFormat: Text.PlainText
                        font.family: column.ui.uiFont
                        font.pixelSize: column.ui.body
                        font.weight: Font.DemiBold
                        color: column.ui.text
                        elide: Text.ElideRight
                    }
                }
                Label {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    text: card.snippet
                    textFormat: Text.PlainText
                    font.family: column.ui.uiFont
                    font.pixelSize: column.ui.small
                    color: column.ui.muted
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
            }
        }
    }
}
