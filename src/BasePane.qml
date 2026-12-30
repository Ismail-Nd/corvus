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
    readonly property var spec: base.viewSpec
    // Automatic views acquire an explicit order on the first column edit.
    readonly property var order: spec.order?.length ? spec.order : results.columns.map(c => c.id)
    readonly property bool current: visible && host.activePane === pane
    clip: true

    BaseView {
        id: base
        objectName: "baseView"
        library: pane.host.library
        source: pane.document.fileUrl
        active: pane.visible
    }

    function focusEditor() {
        if (sourceMode) yaml.forceActiveFocus()
        else results.focusResults()
    }
    function requestClose() {
        results.finish()
        if (yaml.dirty) discard.open()
        else host.finishTabClose(index)
    }
    function savePosition() { results.finish() }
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
    function saveSource() {
        const result = base.saveSource(yaml.text)
        if (result.ok) yaml.saved = yaml.text
        yaml.failure = result.ok ? "" : result.error
    }
    onSourceModeChanged: {
        results.finish()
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
                text: modelData ? results.summaryLabel(modelData) : qsTr("None")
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
                    text: results.countText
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
            visible: !pane.sourceMode && !results.rows.length && !results.visible
            text: base.error ? qsTr("Open Source to fix the base definition.") : qsTr("No notes match this view.")
            color: pane.ui.muted
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }

        BaseResults {
            id: results
            view: base
            ui: pane.ui
            host: pane.host
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !pane.sourceMode && (cards ? rows.length > 0 : columns.length > 0)
            onSaveSort: (column, direction) => pane.sortBy(column, direction)
            onColumnOptions: (column, heading) => {
                const pos = heading.mapToItem(pane, 0, heading.height)
                columnMenu.column = column
                columnMenu.popup(pane, pos.x, pos.y)
            }
            onSummaryOptions: (column, total) => {
                const pos = total.mapToItem(pane, 0, 0)
                summaryMenu.choose(column, pos.x, pos.y - summaryMenu.height)
            }
        }
    }
}
