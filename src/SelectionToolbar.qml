import QtQuick
import QtQuick.Controls

Rectangle {
    id: bar
    objectName: "selectionToolbar"
    required property var ui
    required property var editor
    required property var viewport
    required property var pane

    readonly property bool eligible: editor.activeFocus && !editor.readOnly
        && editor.selectionStart !== editor.selectionEnd && pane.popoverKind === ""
        && !pane.searchOpen && !pane.chromeHidden
    property bool settled: false
    visible: eligible && settled && y >= viewport.contentY
        && y + height <= viewport.contentY + viewport.height
    color: ui.floating
    border.color: ui.outline
    radius: ui.radiusCard
    width: actions.width + ui.gap8
    height: ui.iconButton + ui.gap8
    z: 5

    function reconsider() {
        settled = false;
        if (eligible) delay.restart();
        else delay.stop();
    }
    onEligibleChanged: reconsider()
    Connections {
        target: bar.editor
        function onSelectionStartChanged() { bar.reconsider(); }
        function onSelectionEndChanged() { bar.reconsider(); }
        function onCursorRectangleChanged() { bar.reconsider(); }
    }
    Timer {
        id: delay
        interval: 300
        onTriggered: {
            if (!bar.eligible) return;
            if (Qt.application.keyboardModifiers & Qt.ShiftModifier) { restart(); return; }
            const start = bar.editor.positionToRectangle(bar.editor.selectionStart);
            const end = bar.editor.positionToRectangle(bar.editor.selectionEnd);
            const center = start.y === end.y ? (start.x + end.x) / 2 : bar.editor.cursorRectangle.x;
            bar.x = Math.max(0, Math.min(bar.viewport.width - bar.width,
                                         bar.editor.x + center - bar.width / 2));
            const top = bar.editor.y + start.y - bar.height - bar.ui.gap6;
            bar.y = top >= bar.viewport.contentY ? top
                : bar.editor.y + end.y + end.height + bar.ui.gap6;
            bar.settled = true;
        }
    }

    Row {
        id: actions
        anchors.centerIn: parent
        Repeater {
            model: [
                { icon: "heading1", label: qsTr("Heading 1"), prefix: "# " },
                { icon: "heading2", label: qsTr("Heading 2"), prefix: "## " },
                { icon: "bold", label: qsTr("Bold · Ctrl+B"), marker: "**" },
                { icon: "italic", label: qsTr("Italic · Ctrl+I"), marker: "*" },
                { icon: "strikethrough", label: qsTr("Strikethrough · Ctrl+Shift+X"), marker: "~~" },
                { icon: "code", label: qsTr("Inline code · Ctrl+Shift+K"), marker: "`" },
                { icon: "link", label: qsTr("Link · Ctrl+K") },
                { icon: "marker", label: qsTr("Highlight · Ctrl+Shift+M"), marker: "==" },
                { icon: "list", label: qsTr("Bullet list"), prefix: "- " },
                { icon: "file-plus", label: qsTr("Extract selection to new note"), extract: true },
                { icon: "task", label: qsTr("Task list"), prefix: "- [ ] " }
            ]
            delegate: OutlineIconButton {
                required property var modelData
                iconName: modelData.icon || ""
                enabled: !modelData.extract || !!bar.pane.library
                iconColor: bar.ui.text
                tooltip: modelData.label
                radius: bar.ui.radiusSmall
                iconSize: bar.ui.iconSize
                implicitWidth: Math.min(bar.ui.iconButton, Math.floor((bar.viewport.width - bar.ui.gap8) / 11))
                implicitHeight: bar.ui.iconButton
                Text {
                    anchors.centerIn: parent
                    text: modelData.letter || ""
                    color: parent.hovered ? bar.ui.text : bar.ui.muted
                    font.family: bar.ui.uiFont
                    font.pixelSize: bar.ui.body
                    font.strikeout: text === "S"
                    font.underline: text === "H"
                }
                onClicked: {
                    if (modelData.extract) { bar.pane.hostWindow.composer.extractSelection(); return; }
                    if (modelData.marker) bar.editor.wrapSelection(modelData.marker);
                    else if (modelData.prefix) bar.pane.prefixLines(modelData.prefix);
                    else bar.editor.insertLink();
                    bar.editor.forceActiveFocus();
                    bar.settled = false;
                }
            }
        }
    }
}
