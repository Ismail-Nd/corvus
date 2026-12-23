import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Corvus.Editor 1.0

// The drawing board, over the note it belongs to. Everything drawn saves
// itself into the board's own file.
Rectangle {
    id: editor
    objectName: "boardEditor"
    required property var ui
    required property var host
    property alias path: board.path
    signal closed()
    color: ui.page

    function focusBoard() { if (!words.visible) board.forceActiveFocus() }
    function close() {
        words.commit()
        if (board.save()) closed()
    }

    // Nothing under the board gets a click or a scroll meant for it.
    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

    BoardItem {
        id: board
        objectName: "boardCanvas"
        anchors.fill: parent
        editable: true
        focus: true
        accent: editor.ui.accent
        fontFamily: editor.ui.uiFont
        inks: editor.ui.boardInks
        onCloseRequested: editor.close()
        onSaveFailed: editor.host.showToast(qsTr("Could not save the board."))
        onViewChanged: words.commit()
        onTextRequested: (area, text, pixelSize, centered) => words.start(area, text, pixelSize, centered)
        Accessible.name: qsTr("Drawing board")
        PinchHandler {
            target: null
            onScaleChanged: delta => board.zoomAt(delta, centroid.position)
        }
    }
    TextEdit {
        id: words
        objectName: "boardText"
        property rect area
        property bool centered: false
        visible: false
        x: area.x
        y: centered ? area.y + (area.height - height) / 2 : area.y
        width: centered ? area.width : Math.max(editor.ui.s(24), contentWidth + 2)
        color: editor.ui.boardInks[board.ink]
        selectionColor: editor.ui.selection
        selectedTextColor: editor.ui.selectionText
        horizontalAlignment: centered ? TextEdit.AlignHCenter : TextEdit.AlignLeft
        wrapMode: centered ? TextEdit.Wrap : TextEdit.NoWrap
        font.family: editor.ui.uiFont
        textFormat: TextEdit.PlainText
        selectByMouse: true
        function start(where, was, size, middle) {
            area = where
            centered = middle
            font.pixelSize = Math.max(1, Math.round(size))
            text = was
            visible = true
            forceActiveFocus()
            selectAll()
        }
        function commit() {
            if (!visible) return
            visible = false
            board.commitText(text)
        }
        onActiveFocusChanged: if (!activeFocus) commit()
        Keys.onPressed: event => {
            const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter
            if (event.key !== Qt.Key_Escape && (!enter || event.modifiers & Qt.ShiftModifier)) return
            event.accepted = true
            commit()
            board.forceActiveFocus()
        }
        Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Escape
    }

    Text {
        anchors.centerIn: parent
        visible: board.status !== "" && !words.visible
        horizontalAlignment: Text.AlignHCenter
        text: board.status === "empty" ? qsTr("Pick a tool and draw.\nArrows drawn between shapes stay attached to them.")
            : board.status === "missing" ? qsTr("Board not found") : qsTr("This board can't be read, so it is left as it is.")
        color: editor.ui.muted
        font.family: editor.ui.uiFont
        font.pixelSize: editor.ui.body
        lineHeight: 1.4
    }

    component Tool: OutlineIconButton {
        iconColor: editor.ui.text
        iconSize: editor.ui.s(16)
        radius: width / 2
        fillScale: editor.ui.light ? 0.7 : 1
        implicitWidth: editor.ui.s(32)
        implicitHeight: implicitWidth
    }
    component Rule: Rectangle {
        Layout.leftMargin: editor.ui.gap4
        Layout.rightMargin: editor.ui.gap4
        implicitWidth: 1
        implicitHeight: editor.ui.s(16)
        color: editor.ui.outline
    }
    component Bar: Island {
        ui: editor.ui
        shadow: ui.shadowDock
        radius: height / 2
        color: ui.floating
        height: ui.dockHeight
        // The gaps between buttons are the bar's, not the board's.
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
    }

    Bar {
        objectName: "boardTools"
        readonly property bool roomy: editor.width > width + 2 * (done.width + editor.ui.gap24)
        x: roomy ? Math.round((editor.width - width) / 2) : editor.ui.gap8
        y: editor.ui.gap12
        width: tools.width + editor.ui.gap12
        Row {
            id: tools
            anchors.centerIn: parent
            Repeater {
                model: [
                    { id: "select", icon: "cursor", name: qsTr("Select"), key: "V" },
                    { id: "pen", icon: "pen", name: qsTr("Pen"), key: "P" },
                    { id: "rect", icon: "shape-rect", name: qsTr("Box"), key: "R" },
                    { id: "ellipse", icon: "shape-ellipse", name: qsTr("Circle"), key: "O" },
                    { id: "diamond", icon: "shape-diamond", name: qsTr("Diamond"), key: "D" },
                    { id: "arrow", icon: "shape-arrow", name: qsTr("Arrow"), key: "A" },
                    { id: "line", icon: "shape-line", name: qsTr("Line"), key: "L" },
                    { id: "text", icon: "shape-text", name: qsTr("Text"), key: "T" },
                    { id: "eraser", icon: "eraser", name: qsTr("Eraser"), key: "E" }
                ]
                delegate: Tool {
                    required property var modelData
                    objectName: "boardTool-" + modelData.id
                    iconName: modelData.icon
                    tooltip: qsTr("%1 (%2)").arg(modelData.name).arg(modelData.key)
                    checkedLook: board.tool === modelData.id
                    onClicked: { editor.commitWords(); board.tool = modelData.id }
                }
            }
        }
    }
    function commitWords() { words.commit(); board.forceActiveFocus() }

    Bar {
        id: done
        anchors.right: parent.right
        anchors.rightMargin: editor.ui.gap12
        y: editor.ui.gap12
        width: doneText.implicitWidth + editor.ui.gap24 * 1.5
        color: doneArea.containsMouse ? Qt.lighter(ui.accent, 1.08) : ui.accent
        Text {
            id: doneText
            anchors.centerIn: parent
            text: qsTr("Done")
            color: editor.ui.accentForeground
            font.family: editor.ui.uiFont
            font.pixelSize: editor.ui.body
            font.weight: Font.DemiBold
        }
        MouseArea {
            id: doneArea
            objectName: "boardDone"
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: editor.close()
        }
    }

    Bar {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: editor.ui.gap16
        width: styles.implicitWidth + editor.ui.gap16
        RowLayout {
            id: styles
            anchors.centerIn: parent
            spacing: 0
            Tool { iconName: "undo"; tooltip: qsTr("Undo (Ctrl+Z)"); enabled: board.canUndo; onClicked: { editor.commitWords(); board.undo() } }
            Tool { iconName: "redo"; tooltip: qsTr("Redo (Ctrl+Shift+Z)"); enabled: board.canRedo; onClicked: { editor.commitWords(); board.redo() } }
            Rule {}
            Repeater {
                model: [qsTr("Ink"), qsTr("Red"), qsTr("Yellow"), qsTr("Green"), qsTr("Blue"), qsTr("Purple")]
                delegate: AbstractButton {
                    id: dot
                    required property string modelData
                    required property int index
                    objectName: "boardInk-" + index
                    implicitWidth: editor.ui.s(24)
                    implicitHeight: editor.ui.s(32)
                    focusPolicy: Qt.NoFocus
                    Accessible.name: modelData
                    ToolTip.visible: hovered
                    ToolTip.text: modelData
                    ToolTip.delay: 450
                    onClicked: board.ink = index
                    contentItem: Item {
                        Rectangle {
                            anchors.centerIn: parent
                            width: editor.ui.s(20)
                            height: width
                            radius: width / 2
                            color: "transparent"
                            border.width: 1.5
                            border.color: board.ink === dot.index ? editor.ui.text : "transparent"
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: editor.ui.s(13)
                            height: width
                            radius: width / 2
                            color: editor.ui.boardInks[dot.index]
                        }
                    }
                }
            }
            Rule {}
            Repeater {
                model: [qsTr("Thin"), qsTr("Medium"), qsTr("Thick")]
                delegate: AbstractButton {
                    id: weightButton
                    required property string modelData
                    required property int index
                    implicitWidth: editor.ui.s(28)
                    implicitHeight: editor.ui.s(28)
                    focusPolicy: Qt.NoFocus
                    Accessible.name: modelData
                    ToolTip.visible: hovered
                    ToolTip.text: modelData
                    ToolTip.delay: 450
                    onClicked: board.weight = index
                    background: Rectangle {
                        radius: width / 2
                        color: board.weight === weightButton.index ? editor.ui.selected
                            : weightButton.hovered ? editor.ui.hover : "transparent"
                    }
                    contentItem: Item {
                        Rectangle {
                            anchors.centerIn: parent
                            width: editor.ui.s(14)
                            height: [1.5, 3, 5][weightButton.index]
                            radius: height / 2
                            color: editor.ui.text
                        }
                    }
                }
            }
            Tool { iconName: "shape-fill"; tooltip: qsTr("Fill shapes"); checkedLook: board.filled; onClicked: board.filled = !board.filled }
            Tool { iconName: "trash"; tooltip: qsTr("Delete (Del)"); enabled: board.selected > 0; onClicked: board.removeSelection() }
            Rule { visible: zoomLabel.visible }
            AbstractButton {
                id: zoomLabel
                visible: editor.width > editor.ui.s(520)
                implicitWidth: editor.ui.s(52)
                implicitHeight: editor.ui.s(32)
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("Fit the drawing (Ctrl+0)")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Fit the drawing (Ctrl+0)")
                ToolTip.delay: 450
                onClicked: { editor.commitWords(); board.fit() }
                contentItem: Text {
                    text: Math.round(board.zoom * 100) + "%"
                    color: zoomLabel.hovered ? editor.ui.text : editor.ui.muted
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.family: editor.ui.uiFont
                    font.pixelSize: editor.ui.small
                    font.features: editor.ui.tabularNumbers
                }
            }
        }
    }
}
