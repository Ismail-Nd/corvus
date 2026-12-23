import QtQuick
import QtQuick.Controls

// A menu drawn as a small floating island: the same rounded fill, hairline
// border and soft shadow as the panes and the dock, so a menu reads as one
// more island on the desk rather than a stock popup.
Menu {
    id: menu
    required property var ui
    property int minimumWidth: ui.s(220)

    topPadding: ui.gap6
    bottomPadding: ui.gap6
    leftPadding: ui.gap6
    rightPadding: ui.gap6
    margins: ui.gap8
    overlap: 0
    implicitWidth: Math.max(minimumWidth, contentWidth + leftPadding + rightPadding)

    delegate: IslandMenuItem {}

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: menu.ui.exitDuration; easing.type: Easing.OutCubic }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: menu.ui.exitDuration; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: menu.ui.ms(100) }
    }

    background: Island {
        ui: menu.ui
        implicitWidth: menu.minimumWidth
        color: menu.ui.floating
        radius: menu.ui.islandRadius
        shadow: menu.ui.shadowDock
    }
}
