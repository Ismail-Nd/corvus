pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Flow {
    id: chips
    objectName: "propertyChips"
    required property var ui
    required property var pane
    // One property per line: an icon, the name in a column, then the value.
    spacing: ui.gap2
    readonly property bool editable: pane.viewMode !== "read"
    readonly property int chipHeight: ui.s(28)
    readonly property real keyWidth: Math.min(ui.s(132), width * 0.36)
    function iconFor(type) {
        return type === "date" || type === "datetime" ? "calendar" : type === "tags" ? "tag"
             : type === "checkbox" ? "task" : type === "number" ? "hash" : type === "list" || type === "multitext" ? "list"
             : type === "aliases" ? "link" : "text-size";
    }

    function anchorFor(key) {
        const i = pane.propertyRows.findIndex(row => row.key === key);
        return i < 0 ? addChip : properties.itemAt(i) || addChip;
    }

    function display(row) {
        const language = translator.language;
        if (row.type === "checkbox") return row.value === true || row.text === "true" ? "✓" : "–";
        if (row.type === "date" || row.type === "datetime") {
            // Parse a date without a timezone as local midnight, even west of UTC.
            const date = new Date(row.text.length === 10 ? row.text + "T00:00:00" : row.text);
            if (!isNaN(date.getTime()))
                return row.type === "date" ? date.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
                                           : date.toLocaleString(Qt.locale(), Locale.ShortFormat);
        }
        if (row.type === "number" && typeof row.value === "number" && Number.isInteger(row.value))
            return row.value.toLocaleString(Qt.locale(), "f", 0);
        return row.text;
    }

    component Chip: AbstractButton {
        id: chip
        property bool ghost: false
        height: chips.chipHeight
        width: chips.width
        padding: 0
        leftPadding: chips.ui.gap8
        rightPadding: chips.ui.gap8
        enabled: chips.editable
        focusPolicy: Qt.StrongFocus
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        background: Rectangle {
            radius: chips.ui.radiusSmall
            color: chip.down ? chips.ui.pressed : chip.hovered ? chips.ui.hover : "transparent"
            border.color: chip.visualFocus ? chips.ui.accent : "transparent"
        }
    }

    Repeater {
        model: chips.pane.sources
        delegate: Chip {
            id: sourceChip
            required property var modelData
            readonly property bool showing: chips.pane.sourceVisible(modelData.url)
            objectName: showing ? "propertyChip-source" : "openSource"
            enabled: true
            text: showing ? modelData.name : qsTr("Open source · %1").arg(modelData.name)
            onClicked: chips.pane.openSource(modelData.url)
            onPressAndHold: if (chips.editable) chips.pane.editProperty(sourceChip, chips.pane.sourceRow.key)
            contentItem: Row {
                spacing: chips.ui.gap6
                OutlineIcon {
                    name: "file"
                    width: chips.ui.smallIconSize
                    height: width
                    anchors.verticalCenter: parent.verticalCenter
                    color: chips.ui.muted
                }
                Text {
                    width: Math.min(implicitWidth, Math.max(0, chips.width - chips.ui.gap16 - chips.ui.smallIconSize - chips.ui.gap6))
                    height: sourceChip.height
                    text: sourceChip.text
                    textFormat: Text.PlainText
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    font.family: chips.ui.uiFont
                    font.pixelSize: chips.ui.small
                    color: chips.ui.text
                }
            }
        }
    }

    Repeater {
        id: properties
        model: chips.pane.propertyRows
        delegate: Chip {
            id: item
            required property var modelData
            visible: modelData.key.toLowerCase() !== "source" || !chips.pane.sources.length
            readonly property string valueText: chips.display(modelData)
            readonly property bool tags: modelData.type === "tags" && modelData.text !== ""
            objectName: "propertyChip-" + modelData.key
            text: modelData.key + " " + valueText
            onClicked: chips.pane.editProperty(item, modelData.key)
            ToolTip.visible: hovered && (keyLabel.truncated || valueLabel.truncated || tagRow.implicitWidth > tagRow.width)
            ToolTip.text: text
            contentItem: Row {
                spacing: chips.ui.gap6
                OutlineIcon {
                    name: chips.iconFor(item.modelData.type)
                    width: chips.ui.smallIconSize
                    height: width
                    anchors.verticalCenter: parent.verticalCenter
                    color: chips.ui.faint
                }
                Text {
                    id: keyLabel
                    width: chips.keyWidth - chips.ui.smallIconSize - chips.ui.gap6
                    height: item.height
                    verticalAlignment: Text.AlignVCenter
                    text: item.modelData.key
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.family: chips.ui.uiFont
                    font.pixelSize: chips.ui.caption
                    color: chips.ui.muted
                }
                Text {
                    id: valueLabel
                    visible: !item.tags
                    width: Math.max(0, chips.width - chips.keyWidth - chips.ui.gap16 - chips.ui.gap6)
                    height: item.height
                    verticalAlignment: Text.AlignVCenter
                    text: item.valueText || "–"
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.family: chips.ui.uiFont
                    font.pixelSize: chips.ui.small
                    color: chips.ui.text
                }
                Row {
                    id: tagRow
                    visible: item.tags
                    width: Math.max(0, chips.width - chips.keyWidth - chips.ui.gap16 - chips.ui.gap6)
                    height: item.height
                    spacing: chips.ui.gap4
                    clip: true
                    Repeater {
                        model: item.tags ? (typeof item.modelData.value === "string" ? [item.modelData.value] : item.modelData.value) : []
                        delegate: Rectangle {
                            required property string modelData
                            y: Math.round((item.height - height) / 2)
                            height: item.height - chips.ui.gap4
                            width: tagLabel.implicitWidth + chips.ui.gap8
                            color: chips.ui.rest
                            radius: chips.ui.radiusSmall
                            Text {
                                id: tagLabel
                                anchors.centerIn: parent
                                text: "#" + parent.modelData.replace(/^#/, "")
                                textFormat: Text.PlainText
                                font.family: chips.ui.uiFont
                                font.pixelSize: chips.ui.small
                                color: chips.ui.text
                            }
                        }
                    }
                }
            }
        }
    }

    Chip {
        id: addChip
        visible: chips.editable
        objectName: "addProperty"
        ghost: true
        text: qsTr("+ Property")
        onClicked: chips.pane.editProperty(addChip, "")
        contentItem: Text {
            text: addChip.text
            color: addChip.hovered ? chips.ui.text : chips.ui.muted
            font.family: chips.ui.uiFont
            font.pixelSize: chips.ui.small
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }
}
