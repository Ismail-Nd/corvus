import QtQuick
import QtQuick.Controls

Popup {
    id: box
    objectName: "readLightbox"
    required property var host
    required property var ui
    property var images: []
    property int index: 0
    function show(urls, at) {
        images = urls
        index = at
        open()
    }
    function step(by) { index = (index + by + images.length) % images.length }

    parent: host.contentItem
    width: host.width
    height: host.height
    padding: 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    background: Rectangle { color: box.ui.page }
    onOpened: contentItem.forceActiveFocus()
    onClosed: images = []
    contentItem: Item {
        Keys.onLeftPressed: box.step(-1)
        Keys.onRightPressed: box.step(1)
        Image {
            anchors.fill: parent
            anchors.margins: box.ui.barHeight
            asynchronous: true
            autoTransform: true
            fillMode: Image.PreserveAspectFit
            source: box.images[box.index] || ""
        }
        TapHandler { onTapped: box.close() }
        OutlineIconButton {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: box.ui.gap8
            iconName: "close"
            iconSize: box.ui.iconSize
            implicitWidth: box.ui.iconButton; implicitHeight: box.ui.iconButton
            iconColor: box.ui.text
            tooltip: qsTr("Close (Esc)")
            onClicked: box.close()
        }
        Repeater {
            model: box.images.length > 1 ? 2 : 0
            delegate: OutlineIconButton {
                required property int index
                anchors.verticalCenter: parent.verticalCenter
                x: index ? parent.width - width - box.ui.gap8 : box.ui.gap8
                iconName: index ? "chevron-right" : "chevron-left"
                iconSize: box.ui.iconSize
                implicitWidth: box.ui.iconButton; implicitHeight: box.ui.iconButton
                iconColor: box.ui.text
                tooltip: index ? qsTr("Next image") : qsTr("Previous image")
                onClicked: box.step(index ? 1 : -1)
            }
        }
    }
}
