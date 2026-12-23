import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A section label after the Omarchy rule (redesign spec §5.5, design language
// §2.2): UPPERCASE 11 px medium in the theme's blue at 0.8, on a 28 px line
// with 8 px above it, and a 12 px fold chevron after the name; the label and
// chevron are one button that folds the section. `actions` are 20 px icon
// buttons at the far end that show while the pointer is over the heading;
// `actionIcon` is one that always shows.
Item {
    id: heading
    required property var ui
    property string text
    property bool open: true
    property bool foldable: true
    property string actionIcon
    property string actionTooltip
    // [{ id, icon, tooltip }]
    property var actions: []
    signal toggled()
    signal actionClicked()
    signal actionTriggered(string id)

    readonly property bool hovered: headingHover.hovered
    width: parent ? parent.width : 200
    height: visible ? ui.rowHeight + ui.s(8) : 0
    activeFocusOnTab: foldable
    Accessible.role: foldable ? Accessible.Button : Accessible.Heading
    Accessible.name: text
    Accessible.expandable: foldable
    Accessible.expanded: foldable && open
    Accessible.onPressAction: if (foldable) toggled()
    Keys.onPressed: event => {
        if (!foldable || ![Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key)) return;
        toggled();
        event.accepted = true;
    }
    Rectangle {
        anchors.fill: parent
        anchors.topMargin: ui.s(8)
        anchors.leftMargin: ui.s(8); anchors.rightMargin: ui.s(8)
        radius: ui.radiusSmall
        visible: heading.activeFocus
        color: ui.selection
        border.width: 1; border.color: ui.selectionOutline
    }

    HoverHandler { id: headingHover }

    RowLayout {
        anchors.fill: parent
        anchors.topMargin: ui.s(8)
        anchors.leftMargin: ui.s(16)
        anchors.rightMargin: ui.s(12)
        spacing: ui.s(4)
        Label {
            id: label
            horizontalAlignment: Text.AlignLeft
            text: heading.text.toLocaleUpperCase(Qt.locale())
            color: ui.sectionLabel !== undefined ? ui.sectionLabel : ui.muted
            font.family: ui.uiFont
            font.pixelSize: ui.caption
            font.weight: Font.Medium
            font.letterSpacing: 0.4
            textFormat: Text.PlainText
            elide: Text.ElideRight
            Layout.maximumWidth: heading.width - ui.s(96)
        }
        OutlineIcon {
            visible: heading.foldable
            Layout.preferredWidth: ui.smallIconSize
            Layout.preferredHeight: ui.smallIconSize
            name: heading.open ? "chevron-down" : "chevron-right"
            color: ui.text
            opacity: headingMouse.containsMouse ? 1 : 0.75
        }
        Item { Layout.fillWidth: true }
        Repeater {
            model: heading.actions
            delegate: OutlineIconButton {
                required property var modelData
                objectName: "sectionAction:" + modelData.id
                // Hidden but kept in the layout, so nothing shifts on hover.
                opacity: heading.hovered || hovered || visualFocus || heading.activeFocus ? 1 : 0
                iconName: modelData.icon
                iconColor: ui.text
                iconSize: ui.smallIconSize
                implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
                radius: width / 2
                tooltip: modelData.tooltip
                onClicked: heading.actionTriggered(modelData.id)
            }
        }
        OutlineIconButton {
            visible: heading.actionIcon !== ""
            iconName: heading.actionIcon
            iconColor: ui.text
            iconSize: ui.smallIconSize
            implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
            radius: width / 2
            tooltip: heading.actionTooltip
            onClicked: heading.actionClicked()
        }
    }
    MouseArea {
        id: headingMouse
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: ui.s(8)
        enabled: heading.foldable
        width: ui.s(16) + label.width + ui.s(20)
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: heading.toggled()
    }
}
