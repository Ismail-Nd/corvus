pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

RowLayout {
    id: bar
    required property var owner
    required property var view
    readonly property var ui: owner.ui
    readonly property var spec: owner.spec
    readonly property bool compact: owner.width < ui.s(475)
    spacing: ui.gap6

    component Tool: HomePill {
        required property string label
        ui: bar.ui
        text: bar.compact ? "" : label
        Accessible.name: label
        ToolTip.visible: bar.compact && hovered
        ToolTip.text: label
        ToolTip.delay: 400
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
    }
    HomePill {
        id: viewButton
        objectName: "baseViewButton"
        ui: bar.ui
        Layout.maximumWidth: Math.min(ui.s(158), bar.owner.width * 0.30)
        Layout.minimumWidth: ui.s(54)
        visible: bar.view.views.length > 0
        text: bar.spec.name || qsTr("View")
        symbol: "chevron-down"
        onClicked: views.open()
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
    }
    Item { Layout.fillWidth: true }
    Tool {
        id: columnsButton
        objectName: "baseColumnsButton"
        symbol: "table"
        label: qsTr("Columns")
        onClicked: columns.openPicker(false)
    }
    Tool {
        id: filterButton
        objectName: "baseFilterButton"
        symbol: "filter"
        readonly property int count: bar.spec.filterItems?.length || 0
        label: count ? qsTr("Filter (%1)").arg(count) : qsTr("Filter")
        onClicked: filters.open()
    }
    Tool {
        id: formulasButton
        objectName: "baseFormulasButton"
        symbol: "formula"
        label: qsTr("Formulas")
        onClicked: formulas.open()
    }

    component Panel: Popup {
        id: panel
        property int panelWidth: 340
        width: Math.min(bar.ui.s(panelWidth), bar.owner.host.width - 2 * margins)
        x: parent ? parent.width - width : 0
        y: parent ? parent.height + bar.ui.gap6 : 0
        margins: bar.ui.gap8
        padding: bar.ui.gap12
        focus: true
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        enter: Transition {}
        exit: Transition {}
        Overlay.modal: Item {}
        background: Island { ui: bar.ui; color: ui.floating; shadow: ui.shadowDock }
        Connections {
            target: bar
            function onVisibleChanged() { if (!bar.visible) panel.close() }
        }
    }
    component LabelText: Text {
        color: bar.ui.text
        font.family: bar.ui.uiFont
        font.pixelSize: bar.ui.body
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component Section: LabelText {
        color: bar.ui.sectionLabel
        font.pixelSize: bar.ui.small
        font.weight: Font.DemiBold
        Layout.fillWidth: true
    }
    component Field: Basic.TextField {
        id: field
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: bar.ui.rowHeight
        topInset: 0
        bottomInset: 0
        padding: bar.ui.gap8
        topPadding: 0
        bottomPadding: 0
        selectByMouse: true
        font.family: bar.ui.uiFont
        font.pixelSize: bar.ui.body
        color: bar.ui.text
        placeholderTextColor: bar.ui.muted
        selectionColor: bar.ui.selection
        selectedTextColor: bar.ui.selectionText
        Accessible.name: placeholderText
        background: Rectangle {
            color: bar.ui.stripe
            border.color: field.activeFocus ? bar.ui.accent : bar.ui.outline
            radius: bar.ui.radiusSmall
        }
    }
    component ActionIcon: OutlineIconButton {
        iconSize: bar.ui.smallIconSize
        iconColor: bar.ui.text
        implicitWidth: bar.ui.iconButton
        implicitHeight: implicitWidth
        radius: bar.ui.radiusSmall
        fillScale: bar.ui.dark ? 1 : 0.7
    }
    component Choice: AbstractButton {
        id: choice
        property string detail
        property bool showCheck: checkable
        Accessible.checkable: showCheck
        Accessible.checked: checked
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: bar.ui.rowHeight
        hoverEnabled: true
        leftPadding: bar.ui.gap6
        rightPadding: bar.ui.gap6
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        background: Rectangle {
            radius: bar.ui.radiusSmall
            color: choice.hovered || choice.visualFocus ? bar.ui.hoverStrong : "transparent"
        }
        contentItem: RowLayout {
            spacing: bar.ui.gap8
            Rectangle {
                visible: choice.showCheck
                implicitWidth: bar.ui.s(16)
                implicitHeight: implicitWidth
                radius: bar.ui.gap4
                color: choice.checked ? bar.ui.accent : "transparent"
                border.color: choice.checked ? bar.ui.accent : bar.ui.muted
                LabelText {
                    anchors.centerIn: parent
                    visible: choice.checked
                    text: "✓"
                    color: bar.ui.accentForeground
                }
            }
            LabelText {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: choice.text
            }
            LabelText {
                visible: !!choice.detail
                Layout.maximumWidth: choice.width * 0.52
                text: choice.detail
                color: bar.ui.muted
                font.pixelSize: bar.ui.small
                font.features: bar.ui.tabularNumbers
            }
        }
    }
    // Only the variable-length rows scroll. Keep the search and actions in reach.
    component Rows: ScrollView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, bar.owner.host.height * 0.46)
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.implicitWidth: bar.ui.gap6
        ScrollBar.vertical.policy: contentHeight > height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        function reveal(item) {
            if (!item) return
            const top = item.mapToItem(contentItem.contentItem, 0, 0).y
            if (top < contentItem.contentY) contentItem.contentY = top
            else if (top + item.height > contentItem.contentY + height)
                contentItem.contentY = top + item.height - height
        }
    }

    Panel {
        id: views
        objectName: "baseViewsPopup"
        parent: viewButton
        x: 0
        onAboutToShow: limit.text = bar.spec.limit ? String(bar.spec.limit) : ""
        onOpened: viewRows.itemAt(Math.min(bar.view.viewIndex, viewRows.count - 1))?.button.forceActiveFocus(Qt.TabFocusReason)
        contentItem: ColumnLayout {
            spacing: bar.ui.gap8
            Section { text: qsTr("Views") }
            Rows {
                id: viewScroll
                ColumnLayout {
                    width: viewScroll.availableWidth - bar.ui.gap8
                    spacing: bar.ui.gap2
                    Repeater {
                        id: viewRows
                        model: bar.view.views
                        delegate: RowLayout {
                            id: entry
                            required property int index
                            required property var modelData
                            property alias button: switchView
                            spacing: bar.ui.gap4
                            Choice {
                                id: switchView
                                text: entry.modelData.name
                                detail: entry.modelData.type === "cards" ? qsTr("Cards") : qsTr("Table")
                                showCheck: true
                                checked: entry.index === Math.min(bar.view.viewIndex, viewRows.count - 1)
                                Keys.onUpPressed: viewRows.itemAt(entry.index - 1)?.button.forceActiveFocus(Qt.BacktabFocusReason)
                                Keys.onDownPressed: viewRows.itemAt(entry.index + 1)?.button.forceActiveFocus(Qt.TabFocusReason)
                                onActiveFocusChanged: if (activeFocus) viewScroll.reveal(entry)
                                onClicked: {
                                    views.close()
                                    bar.view.viewIndex = entry.index
                                }
                            }
                            ActionIcon {
                                tooltip: qsTr("Rename view")
                                iconName: "edit"
                                onClicked: viewName.start(entry.index, entry.modelData.type, entry.modelData.name)
                            }
                            ActionIcon {
                                tooltip: qsTr("Delete view")
                                iconName: "trash"
                                enabled: viewRows.count > 1
                                onClicked: {
                                    deleteView.targetIndex = entry.index
                                    deleteView.message = entry.modelData.name
                                    views.close()
                                    deleteView.open()
                                }
                            }
                        }
                    }
                }
            }
            RowLayout {
                spacing: bar.ui.gap6
                Section { text: qsTr("New view") }
                HomePill { ui: bar.ui; symbol: "plus"; text: qsTr("Table"); onClicked: viewName.start(-1, "table", text) }
                HomePill { ui: bar.ui; symbol: "plus"; text: qsTr("Cards"); onClicked: viewName.start(-1, "cards", text) }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: bar.ui.hairline }
            RowLayout {
                visible: bar.spec.type === "cards"
                LabelText { text: qsTr("Picture column") }
                HomePill {
                    id: picture
                    ui: bar.ui
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    symbol: "chevron-down"
                    text: bar.view.availableColumns.find(c => c.id === bar.spec.image)?.name || bar.spec.image || qsTr("None")
                    onClicked: {
                        views.close()
                        columns.openPicker(true)
                    }
                }
            }
            RowLayout {
                spacing: bar.ui.gap8
                LabelText { text: qsTr("Limit") }
                Field {
                    id: limit
                    objectName: "baseLimit"
                    placeholderText: qsTr("No limit")
                    validator: IntValidator { bottom: 0 }
                    inputMethodHints: Qt.ImhDigitsOnly
                    function apply() {
                        if ((!text || acceptableInput) && bar.owner.changeView({limit: Number(text)})) views.close()
                    }
                    onAccepted: apply()
                }
                DialogButton {
                    ui: bar.ui
                    text: qsTr("Apply")
                    enabled: !limit.text || limit.acceptableInput
                    onClicked: limit.apply()
                }
            }
        }
    }
    NoteDialog {
        id: viewName
        parent: Overlay.overlay
        ui: bar.ui
        containerWidth: bar.owner.host.width
        containerHeight: bar.owner.host.height
        property int targetIndex
        property string kind
        title: targetIndex < 0 ? qsTr("New view") : qsTr("Rename view")
        acceptText: targetIndex < 0 ? qsTr("Create") : qsTr("Rename")
        function start(index, type, name) {
            targetIndex = index
            kind = type
            initialText = name
            views.close()
            open()
        }
        onAcceptedText: name => {
            // A lone Table may be implicit, with no views list in the file yet.
            if (targetIndex < 0) bar.owner.edit(() => bar.view.addView(kind, name))
            else if (bar.view.views.length === 1) bar.owner.changeView({name: name})
            else bar.owner.edit(() => bar.view.renameView(targetIndex, name))
        }
    }
    ConfirmDialog {
        id: deleteView
        parent: Overlay.overlay
        ui: bar.ui
        containerWidth: bar.owner.host.width
        containerHeight: bar.owner.host.height
        property int targetIndex
        title: qsTr("Delete this view?")
        acceptText: qsTr("Delete")
        destructive: true
        onConfirmed: {
            const current = bar.view.viewIndex
            if (bar.owner.edit(() => bar.view.removeView(targetIndex)) && targetIndex < current)
                bar.view.viewIndex = current - 1
        }
    }

    function renameColumn(column) {
        rename.columnId = column.id
        displayName.text = column.name
        rename.open()
    }
    Panel {
        id: rename
        parent: columnsButton
        property string columnId
        function save() {
            if (bar.owner.edit(() => bar.view.setDisplayName(columnId, displayName.text))) close()
        }
        onOpened: { displayName.forceActiveFocus(); displayName.selectAll() }
        contentItem: ColumnLayout {
            spacing: bar.ui.gap8
            Section { text: qsTr("Rename column") }
            Field { id: displayName; placeholderText: rename.columnId; onAccepted: rename.save() }
            RowLayout {
                DialogButton { ui: bar.ui; text: qsTr("Reset"); onClicked: { displayName.clear(); rename.save() } }
                Item { Layout.fillWidth: true }
                DialogButton { ui: bar.ui; text: qsTr("Save"); primary: true; onClicked: rename.save() }
            }
        }
    }

    Panel {
        id: columns
        objectName: "baseColumnsPopup"
        parent: pickingImage ? viewButton : columnsButton
        property bool pickingImage
        property var choices: []
        readonly property string query: search.text.trim().toLowerCase()
        readonly property var matches: choices.filter(c => (c.name + " " + c.id).toLowerCase().includes(query))
        function openPicker(image) {
            pickingImage = image
            search.clear()
            // Keep delegates and keyboard focus stable across each saved change.
            choices = Array.from(bar.view.availableColumns)
            columnScroll.contentItem.contentY = 0
            open()
        }
        function pick(id) {
            if (pickingImage) {
                if (bar.owner.changeView({image: id})) close()
            } else bar.owner.toggleColumn(id)
        }
        onOpened: search.forceActiveFocus()
        onClosed: choices = []
        contentItem: ColumnLayout {
            spacing: bar.ui.gap8
            Section { text: columns.pickingImage ? qsTr("Picture column") : qsTr("Columns") }
            Field {
                id: search
                objectName: "baseColumnSearch"
                placeholderText: qsTr("Search columns")
                onTextChanged: columnScroll.contentItem.contentY = 0
            }
            Choice {
                visible: columns.pickingImage
                text: qsTr("None")
                showCheck: true
                checked: !bar.spec.image
                onClicked: columns.pick("")
            }
            LabelText {
                visible: !columns.matches.length
                text: qsTr("No matching columns")
                color: bar.ui.muted
            }
            Rows {
                id: columnScroll
                Layout.preferredHeight: Math.min(contentHeight, bar.owner.host.height * 0.64)
                ColumnLayout {
                    width: columnScroll.availableWidth - bar.ui.gap8
                    spacing: bar.ui.gap2
                    Repeater {
                        model: columns.matches
                        delegate: ColumnLayout {
                            id: option
                            required property int index
                            required property var modelData
                            readonly property int position: bar.owner.order.indexOf(modelData.id)
                            readonly property bool ordered: !columns.pickingImage && position >= 0
                            spacing: bar.ui.gap2
                            Section {
                                Layout.topMargin: bar.ui.gap6
                                visible: option.index === 0 || columns.matches[option.index - 1]?.group !== option.modelData.group
                                text: option.modelData.group === "file" ? qsTr("File")
                                    : option.modelData.group === "note" ? qsTr("Note properties") : qsTr("Formulas")
                            }
                            RowLayout {
                                spacing: bar.ui.gap2
                                Choice {
                                    text: option.modelData.name
                                    detail: option.modelData.group === "file" ? option.modelData.id : ""
                                    showCheck: true
                                    checked: columns.pickingImage ? bar.spec.image === option.modelData.id : option.ordered
                                    enabled: !option.ordered || bar.owner.order.length > 1
                                    onActiveFocusChanged: if (activeFocus) columnScroll.reveal(option)
                                    onClicked: columns.pick(option.modelData.id)
                                }
                                LabelText {
                                    visible: option.ordered
                                    text: String(option.position + 1)
                                    font.features: bar.ui.tabularNumbers
                                    font.pixelSize: bar.ui.small
                                    color: bar.ui.muted
                                }
                                ActionIcon {
                                    visible: option.ordered
                                    enabled: option.position > 0
                                    iconName: "chevron-up"
                                    tooltip: qsTr("Move up")
                                    onClicked: bar.owner.moveColumn(option.modelData.id, -1)
                                }
                                ActionIcon {
                                    visible: option.ordered
                                    enabled: option.position < bar.owner.order.length - 1
                                    iconName: "chevron-down"
                                    tooltip: qsTr("Move down")
                                    onClicked: bar.owner.moveColumn(option.modelData.id, 1)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Panel {
        id: filters
        objectName: "baseFilterPopup"
        parent: filterButton
        panelWidth: 410
        readonly property bool editable: bar.spec.filtersEditable !== false
        property bool any
        function add() {
            drafts.append({expression: ""})
            Qt.callLater(() => expressions.itemAt(drafts.count - 1)?.field.forceActiveFocus())
        }
        function apply() {
            if (!editable) return
            const items = []
            for (let i = 0; i < drafts.count; ++i) {
                const text = expressions.itemAt(i).field.text.trim()
                if (text) items.push(text)
            }
            if (bar.owner.edit(() => bar.view.setViewFilters(any ? "or" : "and", items))) close()
        }
        onAboutToShow: {
            any = bar.spec.filterMode === "or"
            drafts.clear()
            for (const expression of bar.spec.filterItems || []) drafts.append({expression: expression})
            if (editable && !drafts.count) drafts.append({expression: ""})
        }
        onOpened: {
            if (editable) expressions.itemAt(0)?.field.forceActiveFocus()
            else source.forceActiveFocus(Qt.TabFocusReason)
        }
        ListModel { id: drafts }
        contentItem: ColumnLayout {
            spacing: bar.ui.gap12
            RowLayout {
                visible: filters.editable
                spacing: bar.ui.gap4
                Section { text: qsTr("Filter") }
                HomePill { ui: bar.ui; text: qsTr("All of"); primary: !filters.any; onClicked: filters.any = false }
                HomePill { ui: bar.ui; text: qsTr("Any of"); primary: filters.any; onClicked: filters.any = true }
            }
            Rows {
                id: filterScroll
                visible: filters.editable && drafts.count > 0
                ColumnLayout {
                    width: filterScroll.availableWidth - bar.ui.gap8
                    spacing: bar.ui.gap6
                    Repeater {
                        id: expressions
                        model: drafts
                        delegate: RowLayout {
                            id: rule
                            required property int index
                            required property string expression
                            property alias field: input
                            spacing: bar.ui.gap4
                            Field {
                                id: input
                                objectName: "baseFilterExpression"
                                text: rule.expression
                                placeholderText: qsTr("Expression") + '   status == "done"'
                                font.family: bar.ui.systemFont || "monospace"
                                onActiveFocusChanged: if (activeFocus) Qt.callLater(() => filterScroll.reveal(rule))
                                onAccepted: filters.apply()
                            }
                            ActionIcon {
                                tooltip: qsTr("Remove filter")
                                iconName: "close"
                                onClicked: drafts.remove(rule.index)
                            }
                        }
                    }
                }
            }
            RowLayout {
                visible: filters.editable
                HomePill { ui: bar.ui; text: qsTr("Add filter"); symbol: "plus"; onClicked: filters.add() }
                Item { Layout.fillWidth: true }
                DialogButton {
                    ui: bar.ui
                    text: qsTr("Apply")
                    primary: true
                    onClicked: filters.apply()
                }
            }
            LabelText { visible: !filters.editable; text: qsTr("These filters are edited in Source") }
            HomePill {
                id: source
                ui: bar.ui
                visible: !filters.editable
                text: qsTr("Open Source")
                symbol: "code"
                onClicked: { filters.close(); bar.owner.openSource() }
            }
        }
    }

    Panel {
        id: formulas
        objectName: "baseFormulasPopup"
        parent: formulasButton
        panelWidth: 420
        property string original
        function start(name, expression) {
            original = name
            formulaName.text = name
            formulaExpression.text = expression
            addColumn.checked = true
            if (opened) formulaName.forceActiveFocus()
        }
        function save() {
            const name = formulaName.text.trim()
            if (!name || !formulaExpression.text.trim()) return
            const include = !original && addColumn.checked
            if (!bar.owner.edit(() => bar.view.setFormula(original, name, formulaExpression.text))) return
            const id = "formula." + name
            if (include && !bar.owner.order.includes(id)) bar.owner.toggleColumn(id)
            close()
        }
        onAboutToShow: start("", "")
        onOpened: formulaName.forceActiveFocus()
        contentItem: ColumnLayout {
            spacing: bar.ui.gap8
            Section { text: qsTr("Formulas") }
            Rows {
                id: formulaScroll
                visible: bar.view.formulas.length > 0
                ColumnLayout {
                    width: formulaScroll.availableWidth - bar.ui.gap8
                    spacing: bar.ui.gap2
                    Repeater {
                        model: bar.view.formulas
                        delegate: RowLayout {
                            id: formula
                            required property var modelData
                            spacing: bar.ui.gap4
                            Choice {
                                text: formula.modelData.name
                                detail: formula.modelData.expression
                                onActiveFocusChanged: if (activeFocus) formulaScroll.reveal(formula)
                                onClicked: formulas.start(formula.modelData.name, formula.modelData.expression)
                            }
                            ActionIcon {
                                iconName: "trash"
                                tooltip: qsTr("Delete formula")
                                onClicked: {
                                    deleteFormula.message = formula.modelData.name
                                    deleteFormula.open()
                                }
                            }
                        }
                    }
                }
            }
            Rectangle { visible: formulaScroll.visible; Layout.fillWidth: true; implicitHeight: 1; color: bar.ui.hairline }
            Field { id: formulaName; objectName: "baseFormulaName"; placeholderText: qsTr("Formula name"); onAccepted: formulaExpression.forceActiveFocus() }
            Field {
                id: formulaExpression
                objectName: "baseFormulaExpression"
                placeholderText: qsTr("Expression") + "   pages - read"
                font.family: bar.ui.systemFont || "monospace"
                onAccepted: formulas.save()
            }
            RowLayout {
                Choice { id: addColumn; visible: !formulas.original; checkable: true; text: qsTr("Add to view") }
                HomePill {
                    visible: !!formulas.original
                    ui: bar.ui
                    text: qsTr("New formula")
                    symbol: "plus"
                    onClicked: formulas.start("", "")
                }
                Item { Layout.fillWidth: true }
                DialogButton {
                    ui: bar.ui
                    primary: true
                    text: formulas.original ? qsTr("Save") : qsTr("Add formula")
                    opacity: enabled ? 1 : 0.5
                    enabled: !!formulaName.text.trim() && !!formulaExpression.text.trim()
                    onClicked: formulas.save()
                }
            }
        }
    }
    ConfirmDialog {
        id: deleteFormula
        parent: Overlay.overlay
        ui: bar.ui
        containerWidth: bar.owner.host.width
        containerHeight: bar.owner.host.height
        title: qsTr("Delete this formula?")
        acceptText: qsTr("Delete")
        destructive: true
        onConfirmed: {
            if (bar.owner.edit(() => bar.view.setFormula(message, "", "")) && message === formulas.original)
                formulas.start("", "")
        }
    }
}
