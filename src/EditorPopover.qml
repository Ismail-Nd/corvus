import QtQuick
import QtQuick.Controls

// A small list at the caret, for the [[ link picker and the / insert menu
// (redesign spec §5.1). The editor keeps the focus and steers it: ↑ ↓ move,
// ↩ or Tab picks, Esc closes. 40 px rows with an icon on a tile, a title and
// a caption; group labels when the rows carry groups; a key-hint footer; and,
// on a wide window, a pane showing the Markdown the row writes.
Popup {
    id: popover
    required property var ui
    // [{ title, detail, icon, group, preview }]; all but title may be empty.
    property var rows: []
    property int currentIndex: 0
    // Shows the preview pane (the editor turns it on for wide windows).
    property bool wide: false
    property string acceptHint: qsTr("Insert")
    signal picked(int index)

    modal: false
    focus: false
    closePolicy: Popup.CloseOnPressOutsideParent
    padding: 1
    readonly property int listWidth: ui.s(320)
    readonly property bool showPreview: wide && rows.some(function(row) { return (row.preview || "") !== ""; })
    readonly property int previewWidth: showPreview ? ui.s(200) : 0
    width: Math.min(listWidth + previewWidth + 2, parent ? parent.width : listWidth)
    readonly property int rowHeight: ui.s(40)
    readonly property int labelHeight: ui.s(28)
    readonly property int footerHeight: ui.s(28)
    readonly property int inset: ui.s(6)
    // At most eight rows in view, ending on a row's edge.
    readonly property int listHeight: Math.min(list.contentHeight, 8 * rowHeight + labelCount(8) * labelHeight)
    height: listHeight + 2 * inset + footerHeight + 2
    enter: Transition {}
    exit: Transition {}

    function move(step) {
        if (rows.length === 0) return;
        currentIndex = (currentIndex + step + rows.length) % rows.length;
    }
    function labelled(index) {
        const group = rows[index] ? (rows[index].group || "") : "";
        return group !== "" && (index === 0 || (rows[index - 1].group || "") !== group);
    }
    function labelCount(limit) {
        let count = 0;
        for (let i = 0; i < Math.min(limit, rows.length); ++i)
            if (labelled(i)) ++count;
        return count;
    }
    onRowsChanged: currentIndex = rows.length > 0 ? Math.min(currentIndex, rows.length - 1) : 0

    background: Rectangle {
        color: popover.ui.floating
        radius: popover.ui.radiusCard
        border.color: popover.ui.outline
        border.width: 1
    }

    contentItem: Item {
        // A popup doesn't inherit the window's mirroring; its content does.
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ListView {
            id: list
            objectName: "popoverList"
            x: popover.inset
            y: popover.inset
            width: popover.listWidth - 2 * popover.inset
            height: popover.listHeight
            clip: true
            model: popover.rows
            currentIndex: popover.currentIndex
            boundsBehavior: Flickable.StopAtBounds
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: Item {
                id: row
                required property var modelData
                required property int index
                readonly property bool current: index === popover.currentIndex
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.title || ""
                Accessible.description: modelData.detail || ""
                Accessible.selectable: true
                Accessible.selected: current
                Accessible.onPressAction: popover.picked(index)
                onCurrentChanged: if (current && popover.opened) Accessible.announce(Accessible.name)
                readonly property bool hasLabel: popover.labelled(index)
                width: ListView.view.width
                height: popover.rowHeight + (hasLabel ? popover.labelHeight : 0)

                Label {
                    visible: row.hasLabel
                    height: popover.labelHeight
                    x: popover.ui.s(8)
                    verticalAlignment: Text.AlignVCenter
                    text: (row.modelData.group || "").toUpperCase()
                    color: popover.ui.sectionLabel
                    font.family: popover.ui.uiFont
                    font.pixelSize: popover.ui.caption
                    font.weight: Font.Medium
                    font.letterSpacing: 0.4
                }

                Rectangle {
                    objectName: "popoverRow"
                    y: row.hasLabel ? popover.labelHeight : 0
                    width: parent.width
                    height: popover.rowHeight
                    radius: popover.ui.radiusSmall
                    border.width: row.current ? 1 : 0
                    border.color: popover.ui.selectionOutline
                    color: row.current ? popover.ui.selection
                         : rowHover.hovered ? popover.ui.hover : "transparent"

                    HoverHandler { id: rowHover }
                    TapHandler { onTapped: popover.picked(row.index) }

                    Rectangle {
                        id: tile
                        visible: (row.modelData.icon || "") !== ""
                        width: popover.ui.s(24)
                        height: width
                        radius: popover.ui.radiusSmall
                        color: popover.ui.chip
                        anchors.left: parent.left
                        anchors.leftMargin: popover.ui.s(8)
                        anchors.verticalCenter: parent.verticalCenter
                        OutlineIcon {
                            anchors.centerIn: parent
                            name: row.modelData.icon || ""
                            color: row.current ? popover.ui.selectionText : popover.ui.icon
                            width: popover.ui.iconSize
                            height: width
                        }
                    }
                    Column {
                        anchors.left: tile.visible ? tile.right : parent.left
                        anchors.leftMargin: popover.ui.s(8)
                        anchors.right: parent.right
                        anchors.rightMargin: popover.ui.s(8)
                        anchors.verticalCenter: parent.verticalCenter
                        Label {
                            width: parent.width
                            text: row.modelData.title
                            color: row.current ? popover.ui.selectionText : popover.ui.text
                            font.family: popover.ui.uiFont
                            font.pixelSize: popover.ui.body
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignLeft
                            textFormat: Text.PlainText
                        }
                        Label {
                            width: parent.width
                            visible: text !== ""
                            text: row.modelData.detail || ""
                            color: popover.ui.muted
                            font.family: popover.ui.uiFont
                            font.pixelSize: popover.ui.caption
                            elide: Text.ElideMiddle
                            horizontalAlignment: Text.AlignLeft
                            textFormat: Text.PlainText
                        }
                    }
                }
            }
        }

        // What the current row writes, exactly, in the code font.
        Item {
            visible: popover.showPreview
            x: popover.listWidth
            width: popover.previewWidth
            height: list.height + 2 * popover.inset
            Rectangle { width: 1; height: parent.height; color: popover.ui.hairline }
            Label {
                objectName: "popoverPreview"
                anchors.fill: parent
                anchors.margins: popover.ui.s(12)
                text: popover.rows[popover.currentIndex] ? (popover.rows[popover.currentIndex].preview || "") : ""
                color: popover.ui.muted
                font.family: popover.ui.uiFont
                font.pixelSize: popover.ui.caption
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
                clip: true
            }
        }

        // ↑↓ Move  ↩ Insert  Esc Close
        Rectangle {
            y: list.height + 2 * popover.inset
            width: parent.width
            height: popover.footerHeight
            color: "transparent"
            Rectangle { width: parent.width; height: 1; color: popover.ui.hairline }
            Row {
                anchors.left: parent.left
                anchors.leftMargin: popover.ui.s(12)
                anchors.verticalCenter: parent.verticalCenter
                spacing: popover.ui.s(12)
                Repeater {
                    model: [["↑↓", qsTr("Move")], ["↩", popover.acceptHint], ["Esc", qsTr("Close")]]
                    delegate: Row {
                        required property var modelData
                        spacing: popover.ui.s(4)
                        Rectangle {
                            height: popover.ui.s(16)
                            width: Math.max(height, cap.implicitWidth + popover.ui.s(8))
                            radius: popover.ui.radiusThumb
                            color: popover.ui.rest
                            anchors.verticalCenter: parent.verticalCenter
                            Label {
                                id: cap
                                anchors.centerIn: parent
                                text: modelData[0]
                                color: popover.ui.muted
                                font.family: popover.ui.uiFont
                                font.pixelSize: popover.ui.caption
                            }
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData[1]
                            color: popover.ui.muted
                            font.family: popover.ui.uiFont
                            font.pixelSize: popover.ui.caption
                        }
                    }
                }
            }
        }
    }
}
