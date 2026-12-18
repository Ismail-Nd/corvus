import QtQuick
import QtQuick.Effects

// Keep the shadow separate from the content, so scrolling a document never
// requires a layer or a blur of the editor itself.
Rectangle {
    id: island
    required property var ui
    property var shadow: ui.shadowIsland
    color: ui.islandFill
    radius: ui.islandRadius
    border.color: ui.islandBorder
    border.width: 1

    RectangularShadow {
        z: -1
        anchors.fill: parent
        visible: island.shadow !== null && island.color.a === 1
        radius: island.radius
        blur: island.shadow ? island.shadow.blur : 0
        offset: Qt.vector2d(0, island.shadow ? island.shadow.y : 0)
        color: Qt.rgba(0, 0, 0, island.shadow ? island.shadow.opacity : 0)
    }
}
