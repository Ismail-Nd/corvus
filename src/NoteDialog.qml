import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Asks for a name: a title, one outlined field, a line of help, and the two
// buttons. ↩ accepts and Esc cancels, losing nothing.
Popup {
    id: dialog
    required property var ui
    property string title
    property string hint
    property string placeholder
    property string initialText
    property string acceptText: qsTr("OK")
    property int containerWidth: 1280
    property int containerHeight: 820
    signal acceptedText(string text)

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: Math.min(ui.s(420), containerWidth - ui.s(48))
    x: Math.round((containerWidth - width) / 2)
    y: Math.round(containerHeight * 0.2)
    padding: ui.s(16)
    enter: Transition {}
    exit: Transition {}
    Overlay.modal: Rectangle { color: dialog.ui.scrim }
    background: Rectangle {
        color: dialog.ui.floating
        radius: dialog.ui.radiusCard
        border.color: dialog.ui.outline
    }
    onOpened: { field.text = initialText; field.selectAll(); field.forceActiveFocus(); }
    onClosed: initialText = ""

    function accept() {
        const value = field.text.trim();
        if (value === "") return;
        close();
        acceptedText(value);
    }

    contentItem: ColumnLayout {
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        Accessible.description: dialog.hint
        spacing: dialog.ui.s(10)
        // A popup doesn't inherit the window's mirroring; its content does.
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        Label {
            text: dialog.title
            color: dialog.ui.text
            font.family: dialog.ui.uiFont
            font.pixelSize: dialog.ui.title
            font.weight: Font.DemiBold
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: dialog.ui.fieldHeight + dialog.ui.s(4)
            radius: dialog.ui.radiusSmall
            color: "transparent"
            border.width: 1
            border.color: field.activeFocus ? dialog.ui.accent : dialog.ui.outline
            TextInput {
                id: field
                objectName: "noteDialogField"
                Accessible.name: dialog.title
                Accessible.description: dialog.hint
                anchors.fill: parent
                anchors.leftMargin: dialog.ui.s(10)
                anchors.rightMargin: dialog.ui.s(10)
                verticalAlignment: TextInput.AlignVCenter
                color: dialog.ui.text
                selectionColor: dialog.ui.accent
                selectedTextColor: dialog.ui.accentForeground
                font.family: dialog.ui.uiFont
                font.pixelSize: dialog.ui.body
                clip: true
                selectByMouse: true
                Keys.onReturnPressed: dialog.accept()
                Keys.onEnterPressed: dialog.accept()
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    horizontalAlignment: Text.AlignLeft
                    visible: field.text.length === 0
                    text: dialog.placeholder
                    color: dialog.ui.muted
                    font: field.font
                }
            }
        }
        Label {
            horizontalAlignment: Text.AlignLeft
            Layout.fillWidth: true
            visible: dialog.hint !== ""
            text: dialog.hint
            color: dialog.ui.muted
            font.family: dialog.ui.uiFont
            font.pixelSize: dialog.ui.caption
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: dialog.ui.s(4)
            spacing: dialog.ui.s(8)
            Item { Layout.fillWidth: true }
            DialogButton { ui: dialog.ui; text: qsTr("Cancel"); onClicked: dialog.close() }
            DialogButton { ui: dialog.ui; text: dialog.acceptText; primary: true; enabled: field.text.trim() !== ""; onClicked: dialog.accept() }
        }
    }
}
