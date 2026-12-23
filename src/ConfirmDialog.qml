import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A question with one line of why, and its answer. Esc and a press outside
// take the answer that loses nothing.
Popup {
    id: dialog
    required property var ui
    property string title
    property string message
    property string acceptText: qsTr("OK")
    property bool showCancel: true
    property bool destructive: false
    property int containerWidth: 1280
    property int containerHeight: 820
    signal confirmed()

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
    onOpened: {
        (showCancel ? cancelButton : acceptButton).forceActiveFocus(Qt.TabFocusReason);
        contentItem.Accessible.announce(title + ". " + message);
    }

    contentItem: ColumnLayout {
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        Accessible.description: dialog.message
        spacing: dialog.ui.s(10)
        // A popup doesn't inherit the window's mirroring; its content does.
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        Label {
            horizontalAlignment: Text.AlignLeft
            Layout.fillWidth: true
            text: dialog.title
            color: dialog.ui.text
            font.family: dialog.ui.uiFont
            font.pixelSize: dialog.ui.title
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Label {
            horizontalAlignment: Text.AlignLeft
            Layout.fillWidth: true
            visible: dialog.message !== ""
            text: dialog.message
            color: dialog.ui.muted
            font.family: dialog.ui.uiFont
            font.pixelSize: dialog.ui.small
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: dialog.ui.s(4)
            spacing: dialog.ui.s(8)
            Item { Layout.fillWidth: true }
            DialogButton { id: cancelButton; ui: dialog.ui; visible: dialog.showCancel; text: qsTr("Cancel"); onClicked: dialog.close() }
            DialogButton {
                id: acceptButton
                ui: dialog.ui
                text: dialog.acceptText
                primary: true
                danger: dialog.destructive
                onClicked: { dialog.close(); dialog.confirmed(); }
            }
        }
    }
}
