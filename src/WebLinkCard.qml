import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Corvus.Editor 1.0

// The card for a web link under the pointer: the page's picture, site, title
// and description, fetched once per address and kept for the session.
Popup {
    id: card
    objectName: "webLinkCard"
    required property var host
    required property var ui
    property Item origin
    property point location
    property string url
    property var info: ({})
    readonly property bool loading: info.state === "loading"
    readonly property bool hasImage: !!info.image && picture.status !== Image.Error

    function track(item, x, y, address) {
        if (!/^https?:/i.test(address)) { leave(item); return }
        location = item.mapToItem(host.contentItem, x, y)
        const same = origin === item && url === address
        origin = item
        if (same) { if (visible) place(); return }
        url = address
        if (visible) close()
        pending.restart()
    }
    function leave(item) {
        if (item && origin !== item) return
        pending.stop()
        origin = null
        url = ""
        close()
    }
    function place() {
        x = Math.max(8, Math.min(host.width - width - 8, location.x + 12))
        y = location.y + 24 + height <= host.height - 8 ? location.y + 24 : Math.max(8, location.y - height - 12)
    }
    Timer {
        id: pending
        interval: 450
        onTriggered: {
            if (!card.origin || !card.url) return
            card.info = previews.lookup(card.url)
            card.open()
            card.place()
        }
    }
    LinkPreview {
        id: previews
        onUpdated: address => { if (address === card.url) { card.info = previews.lookup(address); Qt.callLater(card.place) } }
    }

    parent: host.contentItem
    width: Math.min(ui.s(340), host.width - 16)
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    focus: false
    modal: false
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 110 } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 80 } }
    background: Island { ui: card.ui; color: card.ui.floating; shadow: card.ui.shadowDock; border.color: card.ui.outline }

    contentItem: Column {
        id: body
        spacing: 0
        Item {
            width: parent.width
            height: card.hasImage && picture.status === Image.Ready
                    ? Math.min(card.ui.s(170), width * picture.implicitHeight / Math.max(1, picture.implicitWidth)) : 0
            clip: true
            visible: height > 0
            Image {
                id: picture
                objectName: "webLinkImage"
                anchors.fill: parent
                source: card.visible && card.info.image ? card.info.image : ""
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                sourceSize.width: card.width * 2
            }
        }
        ColumnLayout {
            width: parent.width
            spacing: card.ui.gap4
            Item { Layout.preferredHeight: card.ui.gap8; Layout.fillWidth: true }
            RowLayout {
                Layout.leftMargin: card.ui.gap12; Layout.rightMargin: card.ui.gap12
                spacing: card.ui.gap6
                Image {
                    id: favicon
                    Layout.preferredWidth: card.ui.s(14); Layout.preferredHeight: card.ui.s(14)
                    visible: status === Image.Ready
                    source: card.visible && card.info.icon ? card.info.icon : ""
                    sourceSize: Qt.size(32, 32)
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                }
                OutlineIcon {
                    visible: favicon.status !== Image.Ready
                    Layout.preferredWidth: card.ui.s(14); Layout.preferredHeight: card.ui.s(14)
                    name: "link"
                    color: card.ui.muted
                }
                Label {
                    Layout.fillWidth: true
                    text: card.info.site || ""
                    color: card.ui.muted
                    font.family: card.ui.uiFont
                    font.pixelSize: card.ui.small
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
            Label {
                objectName: "webLinkTitle"
                Layout.fillWidth: true
                Layout.leftMargin: card.ui.gap12; Layout.rightMargin: card.ui.gap12
                visible: text !== ""
                text: card.info.title || ""
                color: card.ui.text
                font.family: card.ui.uiFont
                font.pixelSize: card.ui.body
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: card.ui.gap12; Layout.rightMargin: card.ui.gap12
                visible: text !== ""
                text: card.loading ? qsTr("Loading preview…") : (card.info.description || "")
                color: card.ui.muted
                font.family: card.ui.uiFont
                font.pixelSize: card.ui.small
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: card.ui.gap12; Layout.rightMargin: card.ui.gap12
                text: card.url
                color: card.ui.accent
                font.family: card.ui.uiFont
                font.pixelSize: card.ui.caption
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
            }
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: card.ui.gap12; Layout.rightMargin: card.ui.gap12
                text: qsTr("Click to open · Ctrl+click while editing")
                color: card.ui.muted
                opacity: 0.8
                font.family: card.ui.uiFont
                font.pixelSize: card.ui.caption
                textFormat: Text.PlainText
            }
            Item { Layout.preferredHeight: card.ui.gap8; Layout.fillWidth: true }
        }
    }
}
