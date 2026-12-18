import QtQuick
import Corvus.Editor 1.0

Item {
    id: view
    required property var pane
    required property var editor
    readonly property var ui: pane.ui
    property real padding: 0
    x: editor.x
    y: editor.y
    width: editor.width
    height: editor.implicitHeight
    z: 1
    visible: pane.viewMode === "live" && !pane.searchOpen

    RenderService {
        id: service
        source: view.visible ? view.editor.text : ""
        readonly property var colors: [view.ui.text, view.ui.accent, view.ui.page]
        onColorsChanged: theme(colors[0], colors[1], colors[2])
        onOverlaysChanged: view.padding = view.padding ? 0 : .01
    }
    function replacesBlock(position) {
        return service.overlays.some(row => row.block && !row.preview
            && position >= row.start && position < row.end)
    }
    function arrange() {
        service.layout(editor.textDocument, editor.cursorPosition, editor.font.pixelSize, width)
    }
    Component.onCompleted: arrange()
    onWidthChanged: Qt.callLater(arrange)
    Connections {
        target: view.editor
        function onCursorPositionChanged() { Qt.callLater(view.arrange) }
        function onFontChanged() { Qt.callLater(view.arrange) }
    }
    Repeater {
        model: service.overlays
        delegate: Item {
            id: row
            objectName: "liveFormula"
            required property var modelData
            x: modelData.bounds.x
            y: modelData.bounds.y
            width: modelData.bounds.width
            height: modelData.bounds.height
            Rectangle {
                visible: row.modelData.block && !row.modelData.preview
                x: -row.x
                y: row.modelData.sourceBounds.y - row.y
                width: view.width
                height: row.modelData.sourceBounds.height
                color: view.ui.page
            }
            Image {
                anchors.fill: parent
                source: row.modelData.image
                asynchronous: true
                sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
                fillMode: Image.PreserveAspectFit
            }
            Text {
                anchors.fill: parent
                text: row.modelData.error
                textFormat: Text.PlainText
                color: view.ui.accent
                font.pixelSize: view.ui.small
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
            TapHandler {
                enabled: !row.modelData.preview
                onTapped: {
                    view.editor.forceActiveFocus()
                    view.editor.cursorPosition = row.modelData.start + 1
                }
            }
        }
    }
}
