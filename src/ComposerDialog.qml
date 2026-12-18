import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Corvus.Editor 1.0

Dialog {
    id: dialog
    required property var host
    required property var ui
    property bool merging: false
    property var origin
    property int start
    property int end
    property string selected
    property string problem
    modal: true
    focus: true
    anchors.centerIn: parent
    width: Math.min(parent.width - ui.gap24, ui.s(440))
    padding: ui.gap16
    background: Rectangle {
        color: dialog.ui.floating
        radius: dialog.ui.islandRadius
        border.color: dialog.ui.islandBorder
    }
    NoteComposer { id: composer }
    function extractSelection() {
        const editor = host.activePane.textEdit
        if (editor.readOnly || editor.selectionStart === editor.selectionEnd) return
        origin = host.current
        start = editor.selectionStart
        end = editor.selectionEnd
        selected = editor.text.slice(start, end)
        merging = false
        problem = ""
        name.text = ""
        embed.checked = false
        open()
    }
    function mergeNote() {
        origin = host.current
        merging = true
        problem = ""
        destination.model = composer.destinations(host.library)
        destination.currentIndex = -1
        open()
    }
    onOpened: (merging ? destination : name).forceActiveFocus()
    function submit() {
        if (origin !== host.current) { reject(); return }
        if (merging) {
            if (!composer.merge(host.library, host.workspace, destination.currentText)) {
                problem = qsTr("Could not merge. Save changes and check that the notes are writable.")
                return
            }
            host.showToast(qsTr("Notes merged"), function() {
                if (!composer.undoMerge(dialog.host.library, dialog.host.workspace))
                    dialog.host.showToast(qsTr("Could not undo the merge. Check for changes to the notes."))
            })
        } else {
            if (host.activePane.textEdit.text.slice(start, end) !== selected
                || !composer.extract(host.library, host.workspace, name.text, start, end, selected, embed.checked)) {
                problem = qsTr("Could not extract the selection. Choose an unused note name.")
                return
            }
        }
        accept()
        host.activePane.focusEditor()
    }
    contentItem: ColumnLayout {
        spacing: dialog.ui.gap8
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.bold: true
            font.pixelSize: dialog.ui.title
            color: dialog.ui.text
            text: dialog.merging ? qsTr("Merge note into…") : qsTr("Extract selection to new note")
        }
        TextField {
            id: name
            objectName: "extractedName"
            Layout.fillWidth: true
            visible: !dialog.merging
            placeholderText: qsTr("Note name")
            onAccepted: if (confirm.enabled) dialog.submit()
        }
        CheckBox {
            id: embed
            visible: !dialog.merging
            text: qsTr("Embed the new note instead of linking")
        }
        ComboBox {
            id: destination
            Layout.fillWidth: true
            visible: dialog.merging
            displayText: currentIndex < 0 ? qsTr("Choose a note") : currentText
        }
        Label {
            Layout.fillWidth: true
            visible: dialog.merging
            wrapMode: Text.Wrap
            color: dialog.ui.muted
            text: qsTr("Append this note under a heading, update links and move the original to the trash.")
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.Wrap
            color: dialog.ui.text
            text: dialog.problem
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Button { text: qsTr("Cancel"); flat: true; onClicked: dialog.reject() }
            Button {
                id: confirm
                text: dialog.merging ? qsTr("Merge") : qsTr("Extract")
                enabled: dialog.merging ? destination.currentIndex >= 0 : name.text.trim().length > 0
                highlighted: true
                onClicked: dialog.submit()
            }
        }
    }
}
