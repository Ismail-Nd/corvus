import QtQuick
import Corvus.Editor 1.0

Rectangle {
    id: pill
    objectName: "tablePill"
    required property var pane
    required property var viewport
    readonly property var editor: pane.textEdit
    readonly property var ui: pane.ui
    readonly property bool active: pane.viewMode === "live" && !pane.searchOpen
        && editor.selectionStart === editor.selectionEnd && pane.popoverKind === ""
    property var table: ({})
    property bool applying: false
    property int revision: 0
    readonly property real caretTop: editor.y + editor.cursorRectangle.y
    readonly property real caretBottom: caretTop + editor.cursorRectangle.height
    visible: active && editor.activeFocus && table.start !== undefined
        && caretBottom >= viewport.contentY && caretTop <= viewport.contentY + viewport.height
    x: Math.max(0, Math.min(editor.x + editor.cursorRectangle.x - width / 2, viewport.width - width))
    y: {
        const below = caretBottom + ui.gap6
        const above = caretTop - height - ui.gap6
        // At the foot of a table keep the previous row readable.
        if (table.end !== undefined && table.end <= editor.length
                && editor.positionToRectangle(table.end).y === editor.cursorRectangle.y
                && below + height <= viewport.contentY + viewport.height) return below
        return above >= viewport.contentY ? above : below
    }
    z: 5
    radius: height / 2
    color: ui.floating
    border.color: ui.outline
    width: tools.width + ui.gap12
    height: ui.pillHeight + ui.gap8
    TableEditor { id: engine }

    // Only reformat a table we actually left. A replacement, a file load,
    // or an undo can also move the caret and must not cause a second edit.
    function refresh() {
        if (applying) return
        const cursor = editor.cursorPosition
        const old = table
        table = active ? engine.at(editor.textDocument, cursor, "") : {}
        if (!active || !editor.activeFocus || editor.canRedo || old.start === undefined
                || (cursor >= old.start && cursor <= old.end)) return
        const stamp = revision
        Qt.callLater(function() {
            if (stamp !== revision || !active || editor.cursorPosition !== cursor) return
            const edit = engine.at(editor.textDocument, old.start, "format")
            if (edit.replacement === undefined || edit.end !== old.end) return
            edit.cursor = cursor + (cursor > old.end ? edit.replacement.length - (old.end - old.start) : 0)
            apply(edit)
        })
    }
    function apply(edit) {
        applying = true
        if (edit.replacement !== undefined) editor.replaceText(edit.start, edit.end, edit.replacement)
        editor.cursorPosition = edit.cursor
        applying = false
        refresh()
    }
    function run(action) {
        if (!active) return false
        const edit = engine.at(editor.textDocument, editor.cursorPosition, action)
        if (edit.cursor === undefined) return false
        apply(edit)
        return true
    }
    onActiveChanged: Qt.callLater(refresh)
    Connections {
        target: pill.editor
        function onTextChanged() { pill.revision++; pill.table = ({}); Qt.callLater(pill.refresh) }
        function onCursorPositionChanged() { pill.refresh() }
        function onActiveFocusChanged() { pill.refresh() }
    }
    Row {
        id: tools
        anchors.centerIn: parent
        Repeater {
            model: [
                ["above", "↑+", qsTr("Add row above")], ["below", "↓+", qsTr("Add row below")],
                ["before", "←+", qsTr("Add column left")], ["after", "→+", qsTr("Add column right")],
                ["deleteRow", "−", qsTr("Delete row")], ["deleteColumn", "−", qsTr("Delete column")],
                ["left", "", qsTr("Align left")], ["center", "", qsTr("Align center")],
                ["right", "", qsTr("Align right")]
            ]
            delegate: OutlineIconButton {
                required property var modelData
                required property int index
                objectName: "table-" + modelData[0]
                radius: height / 2
                implicitHeight: pill.ui.pillHeight
                implicitWidth: Math.min(pill.ui.s(30), Math.floor((pill.viewport.width - pill.ui.gap12) / 9))
                iconColor: pill.ui.text
                tooltip: modelData[2]
                enabled: index === 4 ? pill.table.rows > 1 : index === 5 ? pill.table.columns > 1 : true
                onClicked: pill.run(modelData[0])
                opacity: enabled ? 1 : .35
                Rectangle {
                    visible: index === 4 || index === 5
                    anchors.centerIn: parent
                    width: pill.ui.s(index === 4 ? 15 : 10)
                    height: pill.ui.s(index === 4 ? 10 : 15)
                    color: "transparent"
                    radius: pill.ui.gap2
                    border.color: pill.ui.muted
                }
                Text {
                    anchors.centerIn: parent
                    text: modelData[1]
                    color: pill.ui.text
                    font.pixelSize: pill.ui.body
                    font.family: pill.ui.uiFont
                }
                Column {
                    visible: align >= 0
                    readonly property int align: index - 6
                    spacing: pill.ui.gap2
                    anchors.centerIn: parent
                    width: pill.ui.s(14)
                    Repeater {
                        model: [14, 9, 14, 7]
                        Rectangle {
                            required property int modelData
                            width: pill.ui.s(modelData)
                            height: pill.ui.s(1)
                            x: (parent.width - width) * parent.align / 2
                            color: pill.ui.text
                        }
                    }
                }
            }
        }
    }
}
