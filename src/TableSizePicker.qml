import QtQuick
import QtQuick.Controls

// Point at a grid to choose a table's size, as in a word processor, then
// click (or press Enter). Arrows change the size from the keyboard.
Popup {
    id: picker
    objectName: "tableSizePicker"
    required property var ui
    property int columns: 3
    property int rows: 3
    readonly property int maxColumns: 8
    readonly property int maxRows: 8
    readonly property real cell: ui.s(22)
    signal picked(int columns, int rows)

    padding: ui.gap12
    focus: true
    modal: false
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onOpened: { columns = 3; rows = 3; grid.forceActiveFocus(); }
    background: Island { ui: picker.ui; color: picker.ui.floating; shadow: picker.ui.shadowDock; border.color: picker.ui.outline }
    contentItem: Column {
        spacing: picker.ui.gap8
        Text {
            text: qsTr("Table · %1 columns × %2 rows").arg(picker.columns).arg(picker.rows)
            color: picker.ui.text
            font.family: picker.ui.uiFont
            font.pixelSize: picker.ui.small
            font.weight: Font.Medium
        }
        Grid {
            id: grid
            objectName: "tableSizeGrid"
            columns: picker.maxColumns
            spacing: picker.ui.gap4
            focus: true
            Keys.onLeftPressed: picker.columns = Math.max(1, picker.columns - 1)
            Keys.onRightPressed: picker.columns = Math.min(picker.maxColumns, picker.columns + 1)
            Keys.onUpPressed: picker.rows = Math.max(1, picker.rows - 1)
            Keys.onDownPressed: picker.rows = Math.min(picker.maxRows, picker.rows + 1)
            Keys.onReturnPressed: picker.choose()
            Keys.onEnterPressed: picker.choose()
            Repeater {
                model: picker.maxColumns * picker.maxRows
                delegate: Rectangle {
                    required property int index
                    readonly property int column: index % picker.maxColumns + 1
                    readonly property int row: Math.floor(index / picker.maxColumns) + 1
                    readonly property bool inside: column <= picker.columns && row <= picker.rows
                    width: picker.cell; height: picker.cell * 0.78
                    radius: picker.ui.radiusSmall / 2
                    color: inside ? picker.ui.withAlpha(picker.ui.accent, row === 1 ? 0.55 : 0.3) : picker.ui.chip
                    border.color: inside ? picker.ui.accent : picker.ui.outline
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        onEntered: { picker.columns = parent.column; picker.rows = parent.row; }
                        onClicked: picker.choose()
                    }
                }
            }
        }
        Text {
            text: qsTr("The first row is the header. Tab moves between cells, Enter adds a row.")
            width: grid.width
            wrapMode: Text.Wrap
            color: picker.ui.muted
            font.family: picker.ui.uiFont
            font.pixelSize: picker.ui.caption
        }
    }
    function choose() {
        const c = columns, r = rows;
        close();
        picked(c, r);
    }
}
