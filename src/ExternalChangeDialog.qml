import QtQuick
import QtQuick.Controls

Dialog {
    id: root

    property bool deleted: false
    property bool locallyModified: false
    property bool darkMode: true
    // The window's surface tokens, so dialogs sit on the same floating
    // surface as the palette, with the desktop's corners.
    property color surfaceColor: darkMode ? "#1a1a1a" : "#ffffff"
    property color outlineColor: darkMode ? "#343434" : "#d8d8d8"
    property int cornerRadius: 0
    property color textColor: darkMode ? "#d0d0d0" : "#42464c"
    property color strongTextColor: darkMode ? "#eeeeee" : "#222324"
    property color activeButtonColor: "#428bca"
    property int containerWidth: 520
    property int containerHeight: 320
    property real textScale: 1
    // Closing without a choice, as with Escape, keeps the writer's text: it
    // decides nothing destructive and leaves auto-save able to resume.
    property bool decided: false

    signal keepRequested()
    signal reloadRequested()

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    width: Math.min(520, containerWidth - 48)
    x: Math.round((containerWidth - width) / 2)
    y: Math.round((containerHeight - height) / 2)
    padding: 20

    onAboutToShow: decided = false
    onOpened: {
        (deleted ? keepButton : reloadButton).forceActiveFocus();
        reason.Accessible.announce(reason.text);
    }
    // The file can vanish while the dialog is up; Enter must not reload it.
    onDeletedChanged: {
        if (deleted && opened)
            keepButton.forceActiveFocus();
    }
    onClosed: {
        if (!decided)
            keepRequested();
    }

    background: Rectangle {
        color: root.surfaceColor
        border.color: root.outlineColor
        border.width: 1
        radius: root.cornerRadius
    }

    contentItem: Column {
        Accessible.role: Accessible.Dialog
        Accessible.name: root.deleted ? qsTr("File removed") : qsTr("File changed")
        Accessible.description: reason.text
        spacing: 12

        Label {
            text: root.deleted ? qsTr("File removed") : qsTr("File changed")
            color: root.strongTextColor
            font.family: "IBM Plex Mono"
            font.pixelSize: Math.round(16 * root.textScale)
            font.bold: true
        }

        Label {
            id: reason
            width: parent.width
            text: root.deleted
                ? qsTr("This file was removed outside Corvus. Keep your text as an unsaved document?")
                : (root.locallyModified
                   ? qsTr("This file changed outside Corvus. Reloading will discard your changes.")
                   : qsTr("This file changed outside Corvus."))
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
                id: keepButton
                objectName: "keepButton"
                text: qsTr("Keep Mine")
                darkMode: root.darkMode
                textScale: root.textScale
                labelColor: root.deleted ? "#ffffff" : root.textColor
                primary: root.deleted
                activeColor: root.activeButtonColor
                KeyNavigation.left: reloadButton
                KeyNavigation.right: reloadButton
                KeyNavigation.tab: reloadButton
                KeyNavigation.backtab: reloadButton
                onClicked: {
                    root.decided = true;
                    root.close();
                    root.keepRequested();
                }
            }

            SquareDialogButton {
                id: reloadButton
                objectName: "reloadButton"
                text: qsTr("Reload")
                // There is nothing to reload from a removed file. Should it
                // come back, the dialog turns into a change and this returns.
                visible: !root.deleted
                enabled: !root.deleted
                primary: true
                darkMode: root.darkMode
                textScale: root.textScale
                activeColor: root.activeButtonColor
                KeyNavigation.left: keepButton
                KeyNavigation.right: keepButton
                KeyNavigation.tab: keepButton
                KeyNavigation.backtab: keepButton
                onClicked: {
                    root.decided = true;
                    root.close();
                    root.reloadRequested();
                }
            }
        }
    }
}
