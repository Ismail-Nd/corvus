import QtQuick
import Corvus.Editor 1.0

Flickable {
    id: canvas
    objectName: "imageReference"
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    readonly property bool ready: picture.ready
    readonly property bool failed: picture.failed
    property bool initialized: false
    property var saved: ({})
    property real zoom: 0
    readonly property real factor: zoom || Math.min(width / Math.max(1, picture.implicitWidth),
                                                   height / Math.max(1, picture.implicitHeight))
    contentWidth: Math.max(width, picture.width)
    contentHeight: Math.max(height, picture.height)

    function open(url, state) {
        saved = state;
        zoom = state.zoom || 0;
        picture.load(url);
    }
    function position() { return { zoom, x: contentX, y: contentY }; }
    function fit() { zoom = 0; returnToBounds(); }
    function setScale(value, point) {
        const x = (contentX + point.x - picture.x) / factor;
        const y = (contentY + point.y - picture.y) / factor;
        zoom = Math.max(0.01, Math.min(32, value));
        contentX = Math.max(0, Math.min(contentWidth - width, x * factor + picture.x - point.x));
        contentY = Math.max(0, Math.min(contentHeight - height, y * factor + picture.y - point.y));
    }
    function zoomBy(ratio) { setScale(factor * ratio, Qt.point(width / 2, height / 2)); }
    ReferenceImage {
        id: picture
        width: implicitWidth * canvas.factor
        height: implicitHeight * canvas.factor
        x: (canvas.contentWidth - width) / 2
        y: (canvas.contentHeight - height) / 2
        onLoaded: if (ready) {
            canvas.contentX = canvas.saved.x || 0;
            canvas.contentY = canvas.saved.y || 0;
            canvas.returnToBounds();
            canvas.initialized = true;
        }
    }
    TapHandler {
        onDoubleTapped: event => {
            if (canvas.zoom === 1) canvas.fit();
            else canvas.setScale(1, canvas.mapFromItem(parent, event.position));
        }
    }
    PinchHandler {
        target: null
        property real startScale
        onActiveChanged: if (active) startScale = canvas.factor
        onActiveScaleChanged: if (active)
            canvas.setScale(startScale * activeScale, canvas.mapFromItem(parent, centroid.position))
    }
}
