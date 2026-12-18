import QtQuick
import QtQuick.Controls

// A toast (spec §5.13, design language "Toasts"): 36 px on the Popover
// surface, centred over the editor just above the status bar, saying what
// just happened in the past tense, with an Undo text button when it can be
// undone. It rises in 200 ms and sinks out in 150 ms; a new toast while one
// shows only changes the words, without animating again. It goes by itself
// after 3 s, or 5 s when it offers Undo, and stays while the pointer is on it.
Popup {
    id: toast
    required property var ui
    property string text
    property var undoFn: null
    property real centerX: parent ? parent.width / 2 : 0
    property real bottomY: parent ? parent.height : 0
    readonly property real rise: ui.s(8)
    property real offset: 0

    objectName: "toast"
    modal: false
    focus: false
    closePolicy: Popup.NoAutoClose
    width: Math.min(implicitWidth, parent ? parent.width - 2 * ui.gap16 : implicitWidth)
    height: ui.toastHeight
    x: Math.round(centerX - width / 2)
    y: Math.round(bottomY - height - ui.gap12 + offset)
    padding: 0
    leftPadding: ui.s(14)
    rightPadding: undoFn ? ui.gap6 : ui.s(14)

    function show(message, undo) {
        text = message;
        undoFn = undo || null;
        if (!opened) open();
        hideTimer.restart();
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: toast.ui.enterDuration; easing.type: Easing.OutQuint }
            NumberAnimation { target: toast; property: "offset"; from: toast.rise; to: 0; duration: toast.ui.enterDuration; easing.type: Easing.OutQuint }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: toast.ui.exitDuration; easing.type: Easing.OutQuint }
            NumberAnimation { target: toast; property: "offset"; from: 0; to: toast.rise; duration: toast.ui.exitDuration; easing.type: Easing.OutQuint }
        }
    }

    background: Rectangle {
        color: toast.ui.floating
        radius: toast.ui.radiusCard
        border.color: toast.ui.outline
        // The Popover shadow, y 8, as a soft band under the surface.
        Rectangle {
            z: -1
            anchors.fill: parent
            anchors.topMargin: toast.ui.s(4)
            anchors.bottomMargin: -toast.ui.s(6)
            anchors.leftMargin: toast.ui.s(2)
            anchors.rightMargin: toast.ui.s(2)
            radius: parent.radius
            color: Qt.rgba(0, 0, 0, toast.ui.shadowPopover.opacity * 0.6)
        }
    }

    contentItem: Row {
        spacing: toast.ui.gap12
        Label {
            id: message
            objectName: "toastText"
            anchors.verticalCenter: parent.verticalCenter
            text: toast.text
            color: toast.ui.text
            font.family: toast.ui.uiFont
            font.pixelSize: toast.ui.body
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            width: Math.min(implicitWidth, (toast.parent ? toast.parent.width : 600) - toast.ui.s(160))
        }
        Rectangle {
            id: undoButton
            objectName: "toastUndo"
            visible: !!toast.undoFn
            anchors.verticalCenter: parent.verticalCenter
            width: undoLabel.implicitWidth + 2 * toast.ui.gap8
            height: toast.ui.iconButton
            radius: toast.ui.radiusSmall
            color: undoMouse.pressed ? toast.ui.pressed : undoMouse.containsMouse ? toast.ui.hover : "transparent"
            Label {
                id: undoLabel
                anchors.centerIn: parent
                text: qsTr("Undo")
                color: toast.ui.accent
                font.family: toast.ui.uiFont
                font.pixelSize: toast.ui.small
                font.weight: Font.Medium
            }
            MouseArea {
                id: undoMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    const undo = toast.undoFn;
                    toast.close();
                    if (undo) undo();
                }
            }
        }
    }

    HoverHandler { id: toastHover }
    Timer {
        id: hideTimer
        interval: toast.undoFn ? 5000 : 3000
        onTriggered: {
            if (toastHover.hovered) restart();
            else toast.close();
        }
    }
}
