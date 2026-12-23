import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import Corvus.Editor 1.0

Popup {
    id: popup
    objectName: "hoverPreview"
    required property var host
    required property var ui
    property Item origin
    property point location
    property string path
    property int position: 0
    property var reference: null
    property var page: null

    // Keep the same timer while the pointer moves within one target. A
    // short grace period lets the pointer cross the gap into the preview.
    function track(item, x, y, file, at, modifiers, delayMs, pdf) {
        if (!file) { leave(item); return }
        dismiss.stop()
        const same = path === file && position === at && origin === item
        location = item.mapToItem(host.contentItem, x, y)
        origin = item
        reference = pdf || null
        path = file
        position = at
        if (same && visible) return
        if (modifiers & Qt.ControlModifier) showPage()
        else if (!same) {
            if (visible) close()
            pending.interval = delayMs
            pending.restart()
        }
    }
    function trackResult(mount, list, point) {
        if (!list || !list.visible) { leave(mount); return }
        const x = point.position.x, y = point.position.y
        const pos = mount.mapToItem(list, x, y)
        const row = list.contains(pos) ? list.itemAt(pos.x + list.contentX, pos.y + list.contentY) : null
        if (row && row.modelData && row.modelData.kind !== "more")
            track(mount, x, y, row.modelData.path, row.hit ? row.hit.position : 0, point.modifiers, 600)
        else leave(mount)
    }
    function leave(item) {
        if (origin !== item) return
        pending.stop()
        origin = null
        if (visible && !inside.hovered) dismiss.restart()
    }
    function showPage() {
        pending.stop()
        if (!origin || !host.activePane) return
        const target = reference || renderer.preview(host.library, path, position)
        if (!target.url) return
        page = target
        x = Math.max(8, Math.min(host.width - width - 8, location.x))
        y = location.y + height + 16 <= host.height ? location.y + 8
            : Math.max(8, location.y - height - 8)
        open()
    }
    function visit() {
        if (page.name && page.path) { host.openPdf(page); close(); return }
        const url = page.url
        close()
        host.closeOverlays()
        host.openAt(url, position)
    }
    parent: host.contentItem
    width: Math.min(480, ui.s(420), host.width - 16)
    height: Math.min(360, ui.s(320), host.height - 16)
    padding: 1
    focus: false
    closePolicy: Popup.CloseOnPressOutside
    onClosed: page = null
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: popup.ui.ms(120) } }
    exit: Transition {}
    background: Rectangle {
        color: popup.ui.page
        border.color: popup.ui.outline
        radius: popup.ui.radiusCard
        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowVerticalOffset: popup.ui.shadowPopover.y
            shadowOpacity: popup.ui.shadowPopover.opacity
            shadowBlur: 0.6
        }
    }
    MarkdownRenderer { id: renderer }
    Timer { id: pending; onTriggered: popup.showPage() }
    Timer { id: dismiss; interval: 300; onTriggered: popup.close() }
    Shortcut { sequence: "Esc"; enabled: popup.visible; onActivated: popup.close() }
    contentItem: Item {
        HoverHandler {
            id: inside
            onHoveredChanged: {
                if (hovered) dismiss.stop()
                else if (!popup.origin) dismiss.restart()
            }
        }
        Loader {
            id: contents
            anchors.fill: parent
            active: popup.page !== null && !popup.page.name && !!popup.host.activePane && !!popup.host.activePane.textEdit
            sourceComponent: ReadView {
                pane: popup.host.activePane
                preview: popup.page
            }
        }
        Column {
            anchors.fill: parent
            anchors.margins: popup.ui.gap12
            spacing: popup.ui.gap8
            visible: !!popup.page?.name
            Label {
                width: parent.width
                elide: Text.ElideMiddle
                color: popup.ui.text
                text: !parent.visible ? "" : popup.page.page
                    ? qsTr("%1, p. %2").arg(popup.page.name).arg(popup.page.page) : popup.page.name
            }
            Loader {
                width: parent.width
                height: parent.height - y
                property var pdf: parent.visible ? popup.page : null
                property var component
                onPdfChanged: if (pdf && pdf.exists && !component)
                    component = Qt.createComponent(Qt.resolvedUrl("PdfThumbnail.qml"))
                sourceComponent: pdf && pdf.exists && component?.status === Component.Ready ? component : null
            }
        }
        Rectangle {
            visible: !popup.page?.name && popup.position > 0
            width: 2
            height: popup.ui.s(20)
            y: popup.ui.gap12
            color: popup.ui.accent
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: popup.visit()
            onWheel: wheel => {
                const view = contents.item as Flickable
                if (!view) return
                const dy = wheel.pixelDelta.y || wheel.angleDelta.y / 120 * popup.ui.s(60)
                view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, view.contentY - dy))
                wheel.accepted = true
            }
        }
        OutlineIconButton {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: popup.ui.gap6
            iconName: "link"
            iconSize: popup.ui.iconSize
            implicitWidth: popup.ui.iconButton; implicitHeight: popup.ui.iconButton
            iconColor: popup.ui.text
            tooltip: popup.page?.name ? qsTr("Open PDF") : qsTr("Open note")
            onClicked: popup.visit()
        }
    }
}
