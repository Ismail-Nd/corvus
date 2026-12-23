import QtQuick
import QtQuick.Controls

Dialog {
    id: root

    property string fileName: "Untitled.md"
    property bool darkMode: true
    // The window's surface tokens, so dialogs sit on the same floating
    // surface as the palette, with the desktop's corners.
    property color surfaceColor: darkMode ? "#1a1a1a" : "#ffffff"
    property color outlineColor: darkMode ? "#343434" : "#d8d8d8"
    property int cornerRadius: 0
    property color textColor: darkMode ? "#d0d0d0" : "#42464c"
    property color strongTextColor: darkMode ? "#eeeeee" : "#222324"
    property color activeButtonColor: "#428bca"
    property int containerWidth: 420
    property int containerHeight: 320
    property real textScale: 1

    // "&Save" becomes "<u>S</u>ave": the access key after the ampersand,
    // underlined, so each translation keeps its own.
    function accessKey(label) {
        const at = label.indexOf("&");
        return at >= 0 && at + 1 < label.length ? label[at + 1].toUpperCase() : "";
    }
    function accessKeyLabel(label) {
        const at = label.indexOf("&");
        if (at < 0 || at + 1 >= label.length) return label;
        return label.slice(0, at) + "<u>" + label[at + 1] + "</u>" + label.slice(at + 2);
    }

    signal saveRequested()
    signal discardRequested()
    signal cancelRequested()

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    onRejected: cancelRequested()

    onOpened: {
        saveButton.forceActiveFocus();
        contentItem.Accessible.announce(contentItem.Accessible.description);
    }
    width: Math.min(420, containerWidth - 48)
    x: Math.round((containerWidth - width) / 2)
    y: Math.round((containerHeight - height) / 2)
    padding: 20

    Shortcut {
        sequence: "Alt+" + root.accessKey(qsTr("&Cancel"))
        enabled: root.opened
        onActivated: cancelButton.clicked()
    }

    Shortcut {
        sequence: "Alt+" + root.accessKey(qsTr("&Discard"))
        enabled: root.opened
        onActivated: discardButton.clicked()
    }

    Shortcut {
        sequence: "Alt+" + root.accessKey(qsTr("&Save"))
        enabled: root.opened
        onActivated: saveButton.clicked()
    }

    background: Rectangle {
        color: root.surfaceColor
        border.color: root.outlineColor
        border.width: 1
        radius: root.cornerRadius
    }

    contentItem: Column {
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Unsaved changes")
        Accessible.description: qsTr("Save changes to %1 before closing?").arg(root.fileName)
        spacing: 12

        Label {
            text: qsTr("Unsaved changes")
            color: root.strongTextColor
            font.family: "IBM Plex Mono"
            font.pixelSize: Math.round(16 * root.textScale)
            font.bold: true
        }

        Label {
            width: parent.width
            text: qsTr("Save changes to %1 before closing?").arg(root.fileName)
            color: root.textColor
            wrapMode: Text.Wrap
            font.family: "IBM Plex Mono"
            font.pixelSize: Math.round(13 * root.textScale)
        }
    }

    footer: Item {
        implicitHeight: dialogButtons.implicitHeight + 20

        Row {
            id: dialogButtons
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            SquareDialogButton {
                id: cancelButton
                text: qsTr("&Cancel").replace("&", "")
                formattedText: root.accessKeyLabel(qsTr("&Cancel"))
                darkMode: root.darkMode
                textScale: root.textScale
                labelColor: root.textColor
                KeyNavigation.left: saveButton
                KeyNavigation.right: discardButton
                KeyNavigation.tab: discardButton
                KeyNavigation.backtab: saveButton
                onClicked: root.reject()
            }

            SquareDialogButton {
                id: discardButton
                text: qsTr("&Discard").replace("&", "")
                formattedText: root.accessKeyLabel(qsTr("&Discard"))
                darkMode: root.darkMode
                textScale: root.textScale
                labelColor: root.textColor
                KeyNavigation.left: cancelButton
                KeyNavigation.right: saveButton
                KeyNavigation.tab: saveButton
                KeyNavigation.backtab: cancelButton
                onClicked: {
                    root.close();
                    root.discardRequested();
                }
            }

            SquareDialogButton {
                id: saveButton
                text: qsTr("&Save").replace("&", "")
                formattedText: root.accessKeyLabel(qsTr("&Save"))
                primary: true
                darkMode: root.darkMode
                textScale: root.textScale
                activeColor: root.activeButtonColor
                KeyNavigation.left: discardButton
                KeyNavigation.right: cancelButton
                KeyNavigation.tab: cancelButton
                KeyNavigation.backtab: discardButton
                onClicked: {
                    root.close();
                    root.saveRequested();
                }
            }
        }
    }
}
