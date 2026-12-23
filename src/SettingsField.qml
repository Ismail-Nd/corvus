import QtQuick

// A 28 px outlined text field for a setting. It commits on ↩ and when it
// loses focus, so typing doesn't write the settings on every key.
Rectangle {
    id: field
    required property var ui
    property string text
    property string placeholder
    // What the field holds right now, before it is committed.
    readonly property alias currentText: input.text
    signal committed(string text)
    // A control in a settings row is named by the row's label.
    readonly property var row: {
        let item = parent;
        for (let i = 0; i < 5 && item; ++i, item = item.parent)
            if (item.label !== undefined && item.description !== undefined) return item;
        return null;
    }
    implicitWidth: ui.s(200)
    implicitHeight: ui.fieldHeight
    radius: ui.radiusSmall
    color: "transparent"
    border.width: 1
    border.color: input.activeFocus ? ui.accent : ui.outline
    function commit() { if (input.text !== text) committed(input.text.trim()); }
    onTextChanged: input.text = text

    TextInput {
        id: input
        objectName: field.objectName + "Input"
        Accessible.name: field.row ? field.row.label : field.placeholder
        Accessible.description: field.row ? field.row.description : ""
        anchors.fill: parent
        anchors.leftMargin: field.ui.s(8)
        anchors.rightMargin: field.ui.s(8)
        verticalAlignment: TextInput.AlignVCenter
        text: field.text
        color: field.ui.text
        selectionColor: field.ui.accent
        selectedTextColor: field.ui.accentForeground
        font.family: field.ui.uiFont
        font.pixelSize: field.ui.body
        clip: true
        selectByMouse: true
        activeFocusOnTab: true
        Keys.onReturnPressed: field.commit()
        Keys.onEnterPressed: field.commit()
        onActiveFocusChanged: if (!activeFocus) field.commit()
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: input.text.length === 0
            text: field.placeholder
            color: field.ui.faint
            font: input.font
        }
    }
}
