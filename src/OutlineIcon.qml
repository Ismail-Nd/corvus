import QtQuick
import QtQuick.Controls.impl

// One stroke icon from src/icons (Hugeicons Stroke Rounded, 24 x 24, stroke
// 1.75, drawn white), tinted to `color`. The SVG is rasterized at the size it
// is shown at and Qt multiplies that by the screen's pixel ratio, so it stays
// crisp at any scale without a resampling pass. ColorImage is the image Qt
// Quick Controls tint their own icons with.
Item {
    id: icon
    property string name
    property color color: "#909191"
    implicitWidth: 16
    implicitHeight: 16

    // Older names some views still use.
    readonly property var aliases: ({ "up": "chevron-up", "down": "chevron-down", "open": "folder-open" })
    readonly property string resolvedName: aliases[name] !== undefined ? aliases[name] : name

    ColorImage {
        anchors.fill: parent
        // Relative, so it finds the icons in the resources and, when the views
        // load from the source tree as the tests do, next to this file.
        source: icon.resolvedName !== "" ? Qt.resolvedUrl("icons/" + icon.resolvedName + ".svg") : ""
        sourceSize: Qt.size(Math.max(1, Math.round(icon.width)), Math.max(1, Math.round(icon.height)))
        color: icon.color
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: false
        cache: true
    }
}
