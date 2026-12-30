pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Corvus.Editor 1.0

// The tab and embedded views share their delegates and cell editor. Only the
// tab offers changes to the saved view. An embed sorts its own results.
Item {
    id: pane
    required property BaseView view
    required property var host
    required property var ui
    property bool embedded: false
    readonly property int limit: ui.s(320)
    readonly property var rows: view.rows
    readonly property var columns: view.columns
    readonly property var spec: view.viewSpec
    readonly property bool cards: view.viewType === "cards"
    readonly property string countText: rows.length < view.total ? qsTr("%1 of %2").arg(rows.length).arg(view.total)
        : qsTr("%n notes", "", rows.length)
    readonly property int nameColumn: columns.findIndex(c => c.id === "file.name")
    readonly property int rowHeight: ui.s(36)
    implicitHeight: embedded ? Math.min(limit, cards ? grid.implicitHeight : sheet.implicitHeight) : 0

    signal saveSort(string column, string direction)
    signal columnOptions(var column, Item heading)
    signal summaryOptions(string column, Item total)
    function directionFor(id) {
        if (view.sortColumn) return view.sortColumn === id ? (view.sortAscending ? "ASC" : "DESC") : ""
        return spec.sort?.find(s => s.property === id)?.direction || ""
    }
    function sortBy(id, direction) {
        if (embedded) {
            view.sortAscending = direction !== "ASC"
            view.sortColumn = id
        } else saveSort(id, direction === "ASC" ? "DESC" : direction ? "" : "ASC")
    }
    function startsGroup(i) {
        return !!view.groupBy && !!rows[i] && (i === 0 || rows[i - 1]?.groupText !== rows[i].groupText)
    }
    function focusResults() {
        if (cards) grid.forceActiveFocus()
        else table.forceActiveFocus()
    }
    function finish() { editor.finish() }
    onVisibleChanged: if (!visible) finish()
    Connections {
        target: pane.view
        function onViewIndexChanged() {
            table.contentX = 0
            table.positionViewAtBeginning()
            grid.positionViewAtBeginning()
        }
    }
    function openNote(row, modifiers) {
        if (modifiers & Qt.ControlModifier) host.workspace.newTab(row.url)
        else host.workspace.openFile(row.url)
    }
    function setCell(path, id, value) {
        const result = view.setCell(path, id, value)
        if (!result.ok) host.showToast(result.error)
    }

    // The saved names are language-independent, even in a translated view.
    readonly property var summaryLabels: ({
        Count: qsTr("Count"), Empty: qsTr("Empty"), Filled: qsTr("Filled"), Unique: qsTr("Unique"),
        Sum: qsTr("Sum"), Average: qsTr("Average"), Median: qsTr("Median"), Min: qsTr("Min"),
        Max: qsTr("Max"), Range: qsTr("Range"), Earliest: qsTr("Earliest"), Latest: qsTr("Latest"),
        Checked: qsTr("Checked"), Unchecked: qsTr("Unchecked")
    })
    function summaryLabel(name) { return summaryLabels[name] || name }

    component Caption: Text {
        font.family: pane.ui.uiFont
        font.pixelSize: pane.ui.body
        color: pane.ui.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }

    Item {
        id: sheet
        anchors.fill: parent
        visible: !pane.cards && pane.columns.length > 0
        clip: true
        // ListView estimates contentHeight from visible delegates. Count the
        // actual group labels for short embeds so scrolling never resizes them.
        implicitHeight: {
            let lines = pane.rows.length
            if (pane.view.groupBy && lines * pane.rowHeight < pane.limit) {
                for (let i = 0; i < pane.rows.length; ++i)
                    if (pane.startsGroup(i)) ++lines
            }
            return headings.height + lines * pane.rowHeight + footer.height + table.bottomMargin
        }
        readonly property int columnWidth: Math.max(pane.ui.s(154),
            Math.floor((width - pane.ui.s(56)) / Math.max(1, pane.columns.length)))
        function widthFor(i) { return columnWidth + (i === 0 ? pane.ui.s(56) : 0) }
        function reveal(item) {
            if (item.x < table.contentX) table.contentX = item.x
            else if (item.x + item.width > table.contentX + width)
                table.contentX = item.x + item.width - width
        }

        Row {
            id: headings
            x: -table.contentX
            height: pane.rowHeight
            Repeater {
                model: pane.columns
                delegate: AbstractButton {
                    id: heading
                    required property int index
                    required property var modelData
                    readonly property string direction: pane.directionFor(modelData.id)
                    width: sheet.widthFor(index)
                    height: headings.height
                    text: modelData.name
                    hoverEnabled: true
                    onVisualFocusChanged: if (visualFocus) sheet.reveal(heading)
                    Keys.onReturnPressed: click()
                    Keys.onEnterPressed: click()
                    function options() {
                        if (!pane.embedded) pane.columnOptions(modelData, heading)
                    }
                    onClicked: pane.sortBy(modelData.id, direction)
                    Keys.onPressed: event => {
                        if (pane.embedded) return
                        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                            options()
                            event.accepted = true
                        }
                    }
                    TapHandler { enabled: !pane.embedded; acceptedButtons: Qt.RightButton; onTapped: heading.options() }
                    background: Rectangle {
                        color: heading.hovered || heading.visualFocus ? pane.ui.hoverStrong : pane.ui.chip
                    }
                    contentItem: RowLayout {
                        spacing: pane.ui.gap4
                        Caption {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            leftPadding: pane.ui.gap12
                            text: heading.text
                            color: heading.direction ? pane.ui.accent : pane.ui.muted
                            font.weight: Font.DemiBold
                            font.pixelSize: pane.ui.small
                        }
                        Caption {
                            visible: !!heading.direction
                            Layout.rightMargin: pane.embedded ? pane.ui.gap12 : 0
                            text: heading.direction === "ASC" ? "↑" : "↓"
                            color: pane.ui.accent
                        }
                        OutlineIconButton {
                            visible: !pane.embedded
                            Layout.rightMargin: pane.ui.gap4
                            iconName: "chevron-down"
                            tooltip: qsTr("Column options for %1").arg(heading.text)
                            iconSize: pane.ui.smallIconSize
                            iconColor: pane.ui.text
                            opacity: heading.hovered || heading.visualFocus || hovered || visualFocus ? 1 : 0
                            onVisualFocusChanged: if (visualFocus) sheet.reveal(heading)
                            onClicked: heading.options()
                        }
                    }
                }
            }
        }

        Row {
            id: footer
            objectName: "baseSummaryRow"
            anchors.bottom: parent.bottom
            x: -table.contentX
            height: pane.columns.some(c => !!pane.spec.summaries?.[c.id]) ? pane.rowHeight : 0
            visible: height > 0
            Repeater {
                model: footer.visible ? pane.columns : []
                delegate: AbstractButton {
                    id: total
                    required property int index
                    required property var modelData
                    readonly property string summary: pane.spec.summaries?.[modelData.id] || ""
                    width: sheet.widthFor(index)
                    height: footer.height
                    hoverEnabled: true
                    onVisualFocusChanged: if (visualFocus) sheet.reveal(total)
                    Keys.onReturnPressed: click()
                    Keys.onEnterPressed: click()
                    ToolTip.visible: hovered && !!summary && pane.rows.length < pane.view.total
                    ToolTip.delay: 450
                    ToolTip.text: qsTr("Includes all matching notes, even beyond the limit.")
                    Accessible.name: qsTr("Summary for %1").arg(modelData.name) + " " + label.text + " " + value.text
                    enabled: !pane.embedded
                    onClicked: pane.summaryOptions(modelData.id, total)
                    background: Rectangle {
                        color: total.hovered || total.visualFocus ? pane.ui.hoverStrong : pane.ui.chip
                    }
                    contentItem: RowLayout {
                        spacing: pane.ui.gap8
                        Caption {
                            id: label
                            Layout.leftMargin: pane.ui.gap12
                            Layout.maximumWidth: total.width * 0.5
                            text: pane.summaryLabel(total.summary)
                            font.pixelSize: pane.ui.small
                            color: pane.ui.muted
                        }
                        Caption {
                            id: value
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.rightMargin: pane.ui.gap8
                            text: pane.view.summaries[total.index] || ""
                            font.features: pane.ui.tabularNumbers
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }
        Caption {
            anchors.centerIn: parent
            visible: !pane.rows.length
            color: pane.ui.muted
            text: qsTr("No notes match this view.")
        }
        ListView {
            id: table
            objectName: "baseTable"
            anchors.fill: parent
            anchors.topMargin: headings.height
            anchors.bottomMargin: footer.height
            clip: true
            contentWidth: headings.width
            interactive: !pane.embedded || contentWidth > width || sheet.implicitHeight > sheet.height
            flickableDirection: Flickable.AutoFlickIfNeeded
            boundsBehavior: Flickable.StopAtBounds
            bottomMargin: contentWidth > width ? pane.ui.gap8 : 0
            ScrollBar.horizontal: ScrollBar {
                implicitHeight: pane.ui.gap8
                policy: table.contentWidth > table.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            model: pane.cards ? 0 : pane.rows.length
            onMovementStarted: editor.finish()
            delegate: Item {
                id: line
                required property int index
                readonly property var entry: pane.rows[index]
                readonly property bool startGroup: pane.startsGroup(index)
                width: table.contentWidth
                height: pane.rowHeight + groupLabel.height
                Caption {
                    id: groupLabel
                    x: table.contentX
                    leftPadding: pane.ui.gap12
                    width: table.width
                    height: line.startGroup ? pane.rowHeight : 0
                    visible: line.startGroup
                    text: line.entry?.groupText || qsTr("Empty")
                    font.weight: Font.DemiBold
                    color: pane.ui.sectionLabel
                }
                Row {
                    y: groupLabel.height
                    Repeater {
                        model: pane.columns
                        delegate: Rectangle {
                            id: cell
                            required property int index
                            required property var modelData
                            readonly property bool link: index === pane.nameColumn ||
                                (index === 0 && pane.nameColumn < 0 && !modelData.editable)
                            readonly property bool checkbox: modelData.type === "checkbox"
                            readonly property bool checked: line.entry?.values[index] === true
                            readonly property string value: line.entry?.text[index] || ""
                            width: sheet.widthFor(index)
                            height: pane.rowHeight
                            color: activeFocus ? pane.ui.selected : pointer.containsMouse ? pane.ui.hover : "transparent"
                            activeFocusOnTab: link || modelData.editable
                            Accessible.name: modelData.name + " " + value
                            Accessible.role: link ? Accessible.Link : checkbox ? Accessible.CheckBox : Accessible.Cell
                            Accessible.checked: checked
                            function activate(modifiers) {
                                if (link) pane.openNote(line.entry, modifiers)
                                else if (modelData.editable && checkbox) pane.setCell(line.entry.path, modelData.id, !checked)
                                else if (modelData.editable) editor.begin(cell, line.entry)
                            }
                            Keys.onReturnPressed: event => activate(event.modifiers)
                            Keys.onEnterPressed: event => activate(event.modifiers)
                            Caption {
                                anchors.fill: parent
                                visible: !cell.checkbox
                                leftPadding: pane.ui.gap12
                                rightPadding: pane.ui.gap8
                                text: cell.value
                                color: cell.link ? pane.ui.accent : pane.ui.text
                                font.underline: cell.link && pointer.containsMouse
                                font.features: pane.ui.tabularNumbers
                            }
                            Loader {
                                active: cell.checkbox
                                x: pane.ui.gap12
                                anchors.verticalCenter: parent.verticalCenter
                                sourceComponent: Rectangle {
                                    width: pane.ui.s(16)
                                    height: width
                                    radius: pane.ui.gap4
                                    color: cell.checked ? pane.ui.accent : "transparent"
                                    border.color: cell.checked ? pane.ui.accent : pane.ui.muted
                                    Caption {
                                        anchors.centerIn: parent
                                        text: cell.checked ? "✓" : ""
                                        color: pane.ui.accentForeground
                                    }
                                }
                            }
                            MouseArea {
                                id: pointer
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: cell.link || cell.checkbox ? Qt.PointingHandCursor
                                    : cell.modelData.editable ? Qt.IBeamCursor : Qt.ArrowCursor
                                onPressed: cell.forceActiveFocus()
                                onClicked: mouse => {
                                    if (cell.link || cell.checkbox) cell.activate(mouse.modifiers)
                                }
                                onDoubleClicked: mouse => {
                                    if (!cell.link && !cell.checkbox) cell.activate(mouse.modifiers)
                                }
                            }
                        }
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: pane.ui.hairline }
            }

            // Keep one editor on the scrolling surface, independent of row
            // delegate lifetimes. A write may reorder or remove its row.
            TextField {
                id: editor
                objectName: "baseCellEditor"
                z: 2
                property string path
                property string columnId
                property string kind
                property string original
                visible: !!path
                height: pane.rowHeight
                function begin(cell, row) {
                    const pos = cell.mapToItem(table.contentItem, 0, 0)
                    x = pos.x
                    y = pos.y
                    width = cell.width
                    columnId = cell.modelData.id
                    kind = cell.modelData.type
                    original = kind === "number" ? String(row.values[cell.index] ?? "") : cell.value
                    text = original
                    path = row.path
                    forceActiveFocus()
                    selectAll()
                }
                function finish() {
                    if (!path) return
                    const target = path
                    path = ""
                    if (text === original) return
                    const list = ["list", "tags", "aliases"].includes(kind)
                    const value = list ? text.split(",").map(s => s.trim()).filter(Boolean)
                        : kind === "datetime" ? text.trim().replace(" ", "T") : text
                    pane.setCell(target, columnId, value)
                }
                onActiveFocusChanged: if (!activeFocus) finish()
                onAccepted: { finish(); table.forceActiveFocus() }
                Keys.onEscapePressed: { path = ""; table.forceActiveFocus() }
                font.family: pane.ui.uiFont
                font.pixelSize: pane.ui.body
                color: pane.ui.text
                selectByMouse: true
                leftPadding: pane.ui.gap12
                topPadding: 0
                bottomPadding: 0
                inputMethodHints: kind === "number" ? Qt.ImhFormattedNumbersOnly : Qt.ImhNone
                placeholderText: kind === "date" ? "YYYY-MM-DD" : kind === "datetime" ? "YYYY-MM-DDTHH:mm" : ""
                placeholderTextColor: pane.ui.muted
                background: Rectangle { color: pane.ui.page; border.color: pane.ui.accent; radius: pane.ui.gap4 }
            }
        }
    }

    GridView {
        id: grid
        objectName: "baseCards"
        anchors.fill: parent
        visible: pane.cards && pane.rows.length > 0
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        model: pane.cards ? pane.rows.length : 0
        readonly property int coverHeight: pane.view.imageColumn >= 0 ? pane.ui.s(120) : 0
        readonly property var details: pane.columns.map((c, i) => i)
            .filter(i => i !== pane.nameColumn && i !== pane.view.imageColumn).slice(0, 3)
        readonly property int across: Math.max(1, Math.floor(width / pane.ui.s(230)))
        implicitHeight: Math.ceil(count / across) * cellHeight
        interactive: !pane.embedded || implicitHeight > height
        cellWidth: Math.max(1, Math.floor(width / across))
        cellHeight: coverHeight + pane.ui.s(68 + 24 * details.length)
        function picture(value) {
            if (!value) return ""
            const path = String(value).trim().replace(/^!?\[\[([^|\]]+)(?:\|[^\]]*)?\]\]$/, "$1")
            if (/^https?:\/\//i.test(path)) return path
            if (!/\.(png|jpe?g|webp|gif|svg|bmp|avif)$/i.test(path)) return ""
            if (/^file:\/\//i.test(path)) return path
            const absolute = path.startsWith("/") ? path : pane.host.library.rootPath + "/" + path
            return "file://" + absolute.split("/").map(encodeURIComponent).join("/")
        }
        delegate: Item {
            id: card
            required property int index
            readonly property var entry: pane.rows[index]
            width: grid.cellWidth
            height: grid.cellHeight
            activeFocusOnTab: true
            Accessible.role: Accessible.Link
            Accessible.name: title.text
            Keys.onReturnPressed: event => pane.openNote(entry, event.modifiers)
            Keys.onEnterPressed: event => pane.openNote(entry, event.modifiers)
            Rectangle {
                anchors.fill: parent
                anchors.margins: pane.ui.gap6
                radius: pane.ui.islandRadius
                color: cardMouse.containsMouse ? pane.ui.hover : pane.ui.stripe
                border.color: card.activeFocus ? pane.ui.accent : pane.ui.outline
                Column {
                    id: cardBody
                    anchors.fill: parent
                    anchors.margins: pane.ui.gap12
                    spacing: pane.ui.gap6
                    Image {
                        width: parent.width
                        height: Math.max(0, grid.coverHeight - pane.ui.gap6)
                        visible: status === Image.Ready
                        source: pane.view.imageColumn < 0 ? "" : grid.picture(card.entry?.values[pane.view.imageColumn])
                        sourceSize.width: pane.ui.s(500)
                        asynchronous: true
                        fillMode: Image.PreserveAspectCrop
                        clip: true
                    }
                    Caption {
                        id: title
                        width: parent.width
                        height: pane.ui.s(24)
                        font.weight: Font.DemiBold
                        font.pixelSize: pane.ui.title
                        text: card.entry?.text[pane.nameColumn] || card.entry?.path.split("/").pop() || ""
                    }
                    Repeater {
                        model: grid.details
                        delegate: RowLayout {
                            required property int modelData
                            width: cardBody.width
                            height: pane.ui.s(18)
                            spacing: pane.ui.gap8
                            Caption {
                                Layout.maximumWidth: parent.width * 0.45
                                font.pixelSize: pane.ui.small
                                color: pane.ui.muted
                                text: pane.columns[parent.modelData]?.name || ""
                            }
                            Caption {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignRight
                                text: card.entry?.text[parent.modelData] || "—"
                            }
                        }
                    }
                }
                MouseArea {
                    id: cardMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: mouse => pane.openNote(card.entry, mouse.modifiers)
                }
            }
        }
    }
}
