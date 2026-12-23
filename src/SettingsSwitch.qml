import QtQuick

// A 34 × 20 switch (design language §4): off ink 0.20, on accent, a 16 px
// white knob. Space or ↩ flips it; it shows the accent focus ring on Tab.
Item {
    id: control
    required property var ui
    property bool checked: false
    signal toggled(bool checked)
    implicitWidth: ui.s(34)
    implicitHeight: ui.s(20)
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: row ? row.label : ""
    Accessible.description: row ? row.description : ""
    Accessible.checkable: true
    Accessible.checked: checked
    Accessible.onToggleAction: flip()
    Accessible.onPressAction: flip()
    // A control in a settings row is named by the row's label.
    readonly property var row: {
        let item = parent;
        for (let i = 0; i < 5 && item; ++i, item = item.parent)
            if (item.label !== undefined && item.description !== undefined) return item;
        return null;
    }

    function flip() { if (enabled) toggled(!checked); }
    Keys.onSpacePressed: flip()
    Keys.onReturnPressed: flip()
    Keys.onEnterPressed: flip()

    Rectangle {
        anchors.fill: parent
        anchors.margins: -control.ui.s(3)
        radius: height / 2
        color: "transparent"
        border.width: 2
        border.color: control.ui.accent
        visible: control.activeFocus
    }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: control.checked ? control.ui.accent : control.ui.ink(0.20)
        opacity: control.enabled ? 1 : 0.4
        Rectangle {
            width: control.ui.s(16)
            height: width
            radius: width / 2
            y: control.ui.s(2)
            x: control.checked ? parent.width - width - control.ui.s(2) : control.ui.s(2)
            color: "#ffffff"
            border.width: 1
            border.color: Qt.rgba(0, 0, 0, 0.1)
        }
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: { control.forceActiveFocus(Qt.MouseFocusReason); control.flip(); }
    }
}
