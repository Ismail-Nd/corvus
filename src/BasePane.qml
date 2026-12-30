pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Corvus.Editor 1.0

FocusScope {
    id: pane
    objectName: "basePane"
    required property var document
    required property int index
    required property string referenceKind
    required property var ui
    required property var host
    readonly property var backend: document
    readonly property var textEdit: null
    readonly property bool pdf: false
    readonly property bool ready: !base.error
    readonly property var workspace: host.workspace
    readonly property bool sourceMode: sourceButton.checked
    readonly property bool cards: base.viewType === "cards"
    readonly property var rows: base.rows
    readonly property var columns: base.columns
    readonly property var spec: base.viewSpec
    // Automatic views acquire an explicit order on the first column edit.
    readonly property var order: spec.order?.length ? spec.order : columns.map(c => c.id)
    readonly property int nameColumn: columns.findIndex(c => c.id === "file.name")
    readonly property bool current: visible && host.activePane === pane
    readonly property int rowHeight: ui.s(36)
    clip: true

    BaseView {
        id: base
        objectName: "baseView"
        library: pane.host.library
        source: pane.document.fileUrl
        onViewIndexChanged: {
            table.contentX = 0
            table.positionViewAtBeginning()
            grid.positionViewAtBeginning()
        }
    }

    function focusEditor() {
        if (sourceMode) yaml.forceActiveFocus()
        else if (cards) grid.forceActiveFocus()
        else table.forceActiveFocus()
    }
    function requestClose() {
        editor.finish()
        if (yaml.dirty) discard.open()
        else host.finishTabClose(index)
    }
    function savePosition() { editor.finish() }
    function zoom(id) {
        if (id === "bigger") document.increaseTextSize()
        else if (id === "smaller") document.decreaseTextSize()
        else document.resetTextSize()
    }
    function setSource() {
        const target = host.paneContainer.quoteTarget(pane)
        if (target) target.setSource(workspace.referenceSource(document.fileUrl))
        else host.showToast(qsTr("Open a note to quote into"))
    }
    function openNote(row, modifiers) {
        if (modifiers & Qt.ControlModifier) workspace.newTab(row.url)
        else workspace.openFile(row.url)
    }
    function edit(write) {
        if (yaml.dirty) {
            host.showToast(qsTr("Save your Source changes before editing the view."))
            return false
        }
        const result = write()
        if (!result.ok) host.showToast(result.error)
        return result.ok
    }
    function changeView(changes) { return edit(() => base.updateView(changes)) }
    function sortBy(id, direction) {
        changeView({sort: direction ? [{property: id, direction: direction}] : []})
    }
    function toggleColumn(id) {
        if (!order.includes(id)) return changeView({order: order.concat([id])})
        if (order.length > 1) return changeView({order: order.filter(c => c !== id)})
        return false
    }
    function moveColumn(id, step) {
        const next = order.slice()
        const at = next.indexOf(id)
        if (at < 0 || at + step < 0 || at + step >= next.length) return
        next.splice(at, 1)
        next.splice(at + step, 0, id)
        changeView({order: next})
    }
    function openSource() { sourceButton.checked = true }
    function setCell(path, id, value) {
        const result = base.setCell(path, id, value)
        if (!result.ok) host.showToast(result.error)
    }
    function saveSource() {
        const result = base.saveSource(yaml.text)
        if (result.ok) yaml.saved = yaml.text
        yaml.failure = result.ok ? "" : result.error
    }
    onVisibleChanged: if (!visible) editor.finish()
    onSourceModeChanged: {
        editor.finish()
        focusEditor()
    }
    // The window disables Markdown commands on reference tabs. Reuse the
    // configured shortcuts here, scoped to this base and its source draft.
    Shortcut {
        sequences: pane.host.commandRegistry?.keysFor("toggle-source") ?? ["Ctrl+E"]
        enabled: pane.current
        onActivated: sourceButton.toggle()
    }
    Shortcut {
        sequences: pane.host.commandRegistry?.keysFor("save") ?? ["Ctrl+S"]
        enabled: pane.current && pane.sourceMode
        onActivated: pane.saveSource()
    }
    ConfirmDialog {
        id: discard
        parent: Overlay.overlay
        ui: pane.ui
        containerWidth: pane.host.width
        containerHeight: pane.host.height
        title: qsTr("Discard changes to this base?")
        message: qsTr("The source has unsaved changes.")
        acceptText: qsTr("Discard")
        destructive: true
        onConfirmed: pane.host.finishTabClose(pane.index)
    }

    IslandMenu {
        id: columnMenu
        objectName: "baseColumnMenu"
        ui: pane.ui
        property var column: ({})
        readonly property int position: pane.order.indexOf(column.id)
        readonly property bool grouped: !!pane.spec.groupBy
        IslandMenuItem { text: qsTr("Sort ascending"); onTriggered: pane.sortBy(columnMenu.column.id, "ASC") }
        IslandMenuItem { text: qsTr("Sort descending"); onTriggered: pane.sortBy(columnMenu.column.id, "DESC") }
        IslandMenuSeparator { ui: pane.ui }
        IslandMenuItem {
            visible: pane.spec.groupBy?.property !== columnMenu.column.id
            text: qsTr("Group by this column")
            onTriggered: pane.changeView({groupBy: {property: columnMenu.column.id, direction: "ASC"}})
        }
        IslandMenuItem {
            visible: columnMenu.grouped
            text: qsTr("Remove grouping")
            onTriggered: pane.changeView({groupBy: null})
        }
        IslandMenuItem {
            text: qsTr("Summary")
            shortcut: "›"
            onTriggered: summaryMenu.choose(columnMenu.column.id, columnMenu.x, columnMenu.y)
        }
        IslandMenuSeparator { ui: pane.ui }
        IslandMenuItem { text: qsTr("Rename column"); onTriggered: tools.renameColumn(columnMenu.column) }
        IslandMenuItem {
            text: qsTr("Move left")
            enabled: columnMenu.position > 0
            onTriggered: pane.moveColumn(columnMenu.column.id, -1)
        }
        IslandMenuItem {
            text: qsTr("Move right")
            enabled: columnMenu.position >= 0 && columnMenu.position < pane.order.length - 1
            onTriggered: pane.moveColumn(columnMenu.column.id, 1)
        }
        IslandMenuItem {
            text: qsTr("Hide column")
            enabled: pane.order.length > 1
            onTriggered: pane.toggleColumn(columnMenu.column.id)
        }
    }

    // The saved names are language-independent, even in a translated view.
    readonly property var summaryLabels: ({
        Count: qsTr("Count"), Empty: qsTr("Empty"), Filled: qsTr("Filled"), Unique: qsTr("Unique"),
        Sum: qsTr("Sum"), Average: qsTr("Average"), Median: qsTr("Median"), Min: qsTr("Min"),
        Max: qsTr("Max"), Range: qsTr("Range"), Earliest: qsTr("Earliest"), Latest: qsTr("Latest"),
        Checked: qsTr("Checked"), Unchecked: qsTr("Unchecked")
    })
    function summaryLabel(name) { return summaryLabels[name] || name }
    IslandMenu {
        id: summaryMenu
        objectName: "baseSummaryMenu"
        ui: pane.ui
        property string column
        function choose(id, x, y) {
            column = id
            popup(pane, x, y)
        }
        Instantiator {
            model: [""].concat(Array.from(base.summaryNames))
            delegate: IslandMenuItem {
                required property string modelData
                ui: pane.ui
                text: modelData ? pane.summaryLabel(modelData) : qsTr("None")
                checkable: true
                checked: (pane.spec.summaries?.[summaryMenu.column] || "") === modelData
                onTriggered: {
                    const summaries = Object.assign({}, pane.spec.summaries)
                    summaries[summaryMenu.column] = modelData
                    pane.changeView({summaries: summaries})
                }
            }
            onObjectAdded: (index, item) => summaryMenu.insertItem(index, item)
            onObjectRemoved: (index, item) => summaryMenu.removeItem(item)
        }
    }

    component Caption: Text {
        font.family: pane.ui.uiFont
        font.pixelSize: pane.ui.body
        color: pane.ui.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: pane.ui.gap16
        anchors.rightMargin: pane.ui.gap16
        spacing: pane.ui.gap8
        GridLayout {
            id: header
            Layout.fillWidth: true
            Layout.topMargin: pane.ui.gap12
            columnSpacing: pane.ui.gap8
            rowSpacing: pane.ui.gap8
            readonly property bool stacked: pane.width < pane.ui.s(690)
            columns: stacked ? 2 : 3
            RowLayout {
                Layout.row: 0
                Layout.column: 0
                Layout.fillWidth: true
                spacing: pane.ui.gap8
                Caption {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    font.family: pane.ui.headingFont
                    font.pixelSize: pane.ui.s(19)
                    font.weight: Font.DemiBold
                    text: pane.document.fileName.replace(/\.base$/i, "") + (yaml.dirty ? " *" : "")
                }
                Caption {
                    visible: !pane.sourceMode && !base.error && pane.width > pane.ui.s(420)
                    text: pane.rows.length < base.total ? qsTr("%1 of %2").arg(pane.rows.length).arg(base.total)
                        : qsTr("%n notes", "", pane.rows.length)
                    color: pane.ui.muted
                    font.pixelSize: pane.ui.small
                    font.features: pane.ui.tabularNumbers
                }
            }
            BaseToolbar {
                id: tools
                owner: pane
                view: base
                Layout.row: header.stacked ? 1 : 0
                Layout.column: header.stacked ? 0 : 1
                Layout.columnSpan: header.stacked ? 2 : 1
                Layout.fillWidth: header.stacked
                visible: !pane.sourceMode
            }
            RowLayout {
                Layout.row: 0
                Layout.column: header.columns - 1
                spacing: pane.ui.gap8
                HomePill {
                    id: sourceButton
                    objectName: "baseSourceButton"
                    ui: pane.ui
                    text: qsTr("Source")
                    symbol: "code"
                    checkable: true
                    primary: checked
                }
                HomePill {
                    objectName: "baseSaveButton"
                    ui: pane.ui
                    visible: pane.sourceMode
                    text: qsTr("Save")
                    symbol: "save"
                    onClicked: pane.saveSource()
                }
            }
        }

        Caption {
            Layout.fillWidth: true
            visible: !!text
            color: pane.ui.danger
            wrapMode: Text.Wrap
            text: yaml.failure || base.error
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: pane.sourceMode
            clip: true
            TextArea {
                id: yaml
                objectName: "baseSource"
                property string saved
                property string failure
                readonly property bool dirty: text !== saved
                readonly property string definition: base.definitionText
                // An index refresh must not replace a source draft.
                function reload() {
                    if (dirty) return
                    text = definition
                    saved = text
                    cursorPosition = 0
                }
                Component.onCompleted: reload()
                onDefinitionChanged: reload()
                onTextChanged: failure = ""
                textFormat: TextEdit.PlainText
                selectByMouse: true
                font.family: pane.ui.systemFont || "monospace"
                font.pixelSize: pane.ui.title
                color: pane.ui.text
                selectionColor: pane.ui.selection
                selectedTextColor: pane.ui.selectionText
                background: Rectangle { color: pane.ui.stripe; radius: pane.ui.gap8 }
                topInset: 0
                topPadding: pane.ui.gap12
                bottomPadding: pane.ui.gap12
                leftPadding: pane.ui.gap12
                rightPadding: pane.ui.gap12
            }
        }

        Caption {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !pane.sourceMode && !pane.rows.length && !sheet.visible
            text: base.error ? qsTr("Open Source to fix the base definition.") : qsTr("No notes match this view.")
            color: pane.ui.muted
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }

        Item {
            id: sheet
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !pane.sourceMode && !pane.cards && pane.columns.length > 0
            clip: true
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
                        readonly property string direction: pane.spec.sort?.find(s => s.property === modelData.id)?.direction || ""
                        width: sheet.widthFor(index)
                        height: headings.height
                        text: modelData.name
                        hoverEnabled: true
                        onVisualFocusChanged: if (visualFocus) sheet.reveal(heading)
                        Keys.onReturnPressed: click()
                        Keys.onEnterPressed: click()
                        function options() {
                            const pos = mapToItem(pane, 0, height)
                            columnMenu.column = modelData
                            columnMenu.popup(pane, pos.x, pos.y)
                        }
                        onClicked: pane.sortBy(modelData.id, direction === "ASC" ? "DESC" : direction ? "" : "ASC")
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                                options()
                                event.accepted = true
                            }
                        }
                        TapHandler { acceptedButtons: Qt.RightButton; onTapped: heading.options() }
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
                                text: heading.direction === "ASC" ? "↑" : "↓"
                                color: pane.ui.accent
                            }
                            OutlineIconButton {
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
                visible: pane.columns.some(c => !!pane.spec.summaries?.[c.id])
                height: visible ? pane.rowHeight : 0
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
                        ToolTip.visible: hovered && !!summary && pane.rows.length < base.total
                        ToolTip.delay: 450
                        ToolTip.text: qsTr("Includes all matching notes, even beyond the limit.")
                        Accessible.name: qsTr("Summary for %1").arg(modelData.name) + " " + label.text + " " + value.text
                        onClicked: {
                            const pos = mapToItem(pane, 0, 0)
                            summaryMenu.choose(modelData.id, pos.x, pos.y - summaryMenu.height)
                        }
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
                                text: base.summaries[total.index] || ""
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
                    readonly property bool startGroup: !!base.groupBy && !!entry &&
                        (index === 0 || pane.rows[index - 1]?.groupText !== entry.groupText)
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
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !pane.sourceMode && pane.cards && pane.rows.length > 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            model: pane.cards ? pane.rows.length : 0
            readonly property int coverHeight: base.imageColumn >= 0 ? pane.ui.s(120) : 0
            readonly property var details: pane.columns.map((c, i) => i)
                .filter(i => i !== pane.nameColumn && i !== base.imageColumn).slice(0, 3)
            cellWidth: Math.max(1, Math.floor(width / Math.max(1, Math.floor(width / pane.ui.s(230)))))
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
                            source: base.imageColumn < 0 ? "" : grid.picture(card.entry?.values[base.imageColumn])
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
}
