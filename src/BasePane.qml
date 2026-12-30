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
    readonly property int nameColumn: columns.findIndex(c => c.id === "file.name")
    readonly property bool current: visible && host.activePane === pane
    readonly property int rowHeight: ui.s(36)
    clip: true

    BaseView {
        id: base
        objectName: "baseView"
        library: pane.host.library
        source: pane.document.fileUrl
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
    function sortBy(id) {
        if (base.sortColumn !== id) {
            base.sortAscending = true
            base.sortColumn = id
        } else if (base.sortAscending) base.sortAscending = false
        else base.sortColumn = ""
    }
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
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: pane.ui.gap12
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
            HomePill {
                id: viewButton
                objectName: "baseViewButton"
                ui: pane.ui
                Layout.maximumWidth: Math.min(ui.s(200), pane.width * 0.36)
                visible: !pane.sourceMode && base.views.length > 0
                readonly property int selected: Math.min(base.viewIndex, base.views.length - 1)
                text: base.views[selected]?.name || qsTr("View")
                symbol: "chevron-down"
                onClicked: views.open()
                IslandMenu {
                    id: views
                    ui: pane.ui
                    y: viewButton.height + ui.gap4
                    Instantiator {
                        model: base.views
                        delegate: IslandMenuItem {
                            required property int index
                            required property var modelData
                            ui: pane.ui
                            text: modelData.name
                            checkable: true
                            checked: viewButton.selected === index
                            onTriggered: {
                                base.viewIndex = index
                                table.contentX = 0
                                table.positionViewAtBeginning()
                                grid.positionViewAtBeginning()
                            }
                        }
                        onObjectAdded: (index, item) => views.insertItem(index, item)
                        onObjectRemoved: (index, item) => views.removeItem(item)
                    }
                }
            }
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
            visible: !pane.sourceMode && !pane.rows.length
            text: base.error ? qsTr("Open Source to fix the base definition.") : qsTr("No notes match this view.")
            color: pane.ui.muted
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }

        Item {
            id: sheet
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !pane.sourceMode && !pane.cards && pane.rows.length > 0
            clip: true
            readonly property int columnWidth: Math.max(pane.ui.s(154),
                Math.floor((width - pane.ui.s(56)) / Math.max(1, pane.columns.length)))
            function widthFor(i) { return columnWidth + (i === 0 ? pane.ui.s(56) : 0) }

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
                        readonly property bool sorted: base.sortColumn === modelData.id
                        width: sheet.widthFor(index)
                        height: headings.height
                        text: modelData.name
                        hoverEnabled: true
                        onClicked: pane.sortBy(modelData.id)
                        background: Rectangle {
                            color: heading.hovered || heading.visualFocus ? pane.ui.hoverStrong : pane.ui.chip
                        }
                        contentItem: Caption {
                            leftPadding: pane.ui.gap12
                            rightPadding: pane.ui.gap8
                            text: heading.text + (heading.sorted ? (base.sortAscending ? "   ↑" : "   ↓") : "")
                            color: heading.sorted ? pane.ui.accent : pane.ui.muted
                            font.weight: Font.DemiBold
                            font.pixelSize: pane.ui.small
                        }
                    }
                }
            }

            ListView {
                id: table
                objectName: "baseTable"
                anchors.fill: parent
                anchors.topMargin: headings.height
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
