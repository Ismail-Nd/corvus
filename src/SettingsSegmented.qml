import QtQuick

// A segmented control (design language §4): a 24 px track at ink 0.08, 20 px
// segments, the chosen one raised. ← and → move the choice when it has focus.
// `options` is a list of { value, label }.
Item {
    id: control
    required property var ui
    property var options: []
    property var value
    signal picked(var value)
    activeFocusOnTab: true
    Accessible.role: Accessible.RadioButton
    Accessible.checkable: true
    Accessible.checked: true
    Accessible.name: (row ? row.label + ": " : "") + (index >= 0 ? options[index].label : "")
    Accessible.description: row ? row.description : ""
    // A control in a settings row is named by the row's label.
    readonly property var row: {
        let item = parent;
        for (let i = 0; i < 5 && item; ++i, item = item.parent)
            if (item.label !== undefined && item.description !== undefined) return item;
        return null;
    }
    implicitHeight: ui.s(24)
    implicitWidth: segments.implicitWidth + ui.s(4)

    readonly property int index: {
        for (let i = 0; i < options.length; ++i)
            if (options[i].value === value) return i;
        return -1;
    }
    function step(delta) {
        if (options.length === 0) return;
        const next = Math.max(0, Math.min(options.length - 1, (index < 0 ? 0 : index) + delta));
        if (next !== index) picked(options[next].value);
    }
    Keys.onLeftPressed: step(Qt.application.layoutDirection === Qt.RightToLeft ? 1 : -1)
    Keys.onRightPressed: step(Qt.application.layoutDirection === Qt.RightToLeft ? -1 : 1)

    Rectangle {
        anchors.fill: parent
        anchors.margins: -control.ui.s(3)
        radius: control.ui.radiusSmall + control.ui.s(3)
        color: "transparent"
        border.width: 2
        border.color: control.ui.accent
        visible: control.activeFocus
    }
    Rectangle {
        anchors.fill: parent
        radius: control.ui.radiusSmall
        color: control.ui.rest
    }
    Row {
        id: segments
        anchors.centerIn: parent
        spacing: 0
        Repeater {
            model: control.options
            delegate: Rectangle {
                id: segment
                required property var modelData
                required property int index
                readonly property bool chosen: index === control.index
                objectName: "segment:" + modelData.value
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checkable: true
                Accessible.checked: chosen
                Accessible.onPressAction: control.picked(modelData.value)
                height: control.ui.s(20)
                width: label.implicitWidth + control.ui.s(20)
                radius: control.ui.radiusSmall
                color: chosen ? control.ui.raised : "transparent"
                Text {
                    id: label
                    anchors.centerIn: parent
                    text: segment.modelData.label
                    color: segment.chosen || hover.containsMouse ? control.ui.text : control.ui.muted
                    font.family: control.ui.uiFont
                    font.pixelSize: control.ui.small
                    font.weight: segment.chosen ? Font.Medium : Font.Normal
                }
                MouseArea {
                    id: hover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: { control.forceActiveFocus(Qt.MouseFocusReason); control.picked(segment.modelData.value); }
                }
            }
        }
    }
}
