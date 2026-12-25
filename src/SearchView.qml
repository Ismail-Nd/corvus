import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The sidebar's Search view (redesign spec §5.5, W2-D), mounted through
// NotesSidebar's `searchViewSource`. It drives the vault's operator search
// (`vault.searchQuery`, docs/BACKEND_API.md "Wave 1 index") and lists the
// results grouped per note: a 28 px note row, up to three 40 px match rows
// with the hits marked, then a "+ N more" row. ↑↓ walk every row from the
// field, ↩ opens at the match (Ctrl+↩ in a new tab), Esc clears, then leaves.
FocusScope {
    id: view
    objectName: "searchView"
    property var ui
    property var library
    property var workspace
    property var current
    property var sidebar

    readonly property var index: typeof vault !== "undefined" ? vault : null
    readonly property var results: index ? index.searchResults : null
    // The typed query; the field writes it as the user types.
    property string text
    readonly property string query: text
    onTextChanged: {
        cursor = -1;
        debounce.restart();
    }
    readonly property var field: body.item ? body.item.field : null
    readonly property var list: body.item ? body.item.list : null
    readonly property bool hasQuery: query.trim() !== ""
    readonly property string error: index ? index.searchError : ""
    // The query sent to the index; "file names only" wraps it in `file:( )`.
    readonly property string effectiveQuery: !hasQuery ? "" : fileNamesOnly ? "file:(" + query.trim() + ")" : query
    // A result list that matches what is typed (not a stale one mid-debounce).
    readonly property bool settled: index !== null && !debounce.running && !index.searching
                                    && index.searchQuery === effectiveQuery
    readonly property int previewLimit: 3

    property string sortBy: storedState("searchSort", "relevance")
    onSortByChanged: { storeState("searchSort", sortBy); rebuild(); }
    property bool fileNamesOnly: false
    onFileNamesOnlyChanged: debounce.restart()
    // path → true. Folded groups and groups showing every match they carry.
    property var collapsed: ({})
    property var expanded: ({})
    property var groups: []
    property var rows: []
    property int cursor: -1

    function storedState(key, fallback) {
        return typeof backend !== "undefined" && backend.uiState ? backend.uiState(key, fallback) : fallback;
    }
    function storeState(key, value) {
        if (typeof backend !== "undefined" && backend.setUiState) backend.setUiState(key, value);
    }

    function focusField() {
        if (!field) return;
        field.forceActiveFocus();
        field.selectAll();
    }

    // The view is rebuilt each time its tab opens, so it picks the query and
    // toggles up from the index, where they live.
    Component.onCompleted: {
        if (index) {
            const kept = index.searchQuery;
            const wrapped = /^file:\((.*)\)$/.exec(kept);
            fileNamesOnly = wrapped !== null;
            text = wrapped ? wrapped[1] : kept;
            debounce.stop();
        }
        rebuild();
    }

    Timer {
        id: debounce
        interval: 150
        onTriggered: if (view.index) view.index.searchQuery = view.effectiveQuery
    }
    // Only a search that takes a moment shows the spinner, so quick ones
    // don't flicker it.
    Timer {
        id: spinnerDelay
        interval: 200
        running: view.index !== null && view.index.searching
    }
    Connections {
        target: view.results
        function onModelReset() { Qt.callLater(view.rebuild); }
        function onCountChanged() { Qt.callLater(view.rebuild); }
    }

    function rebuild() {
        const list = [];
        if (results) for (let i = 0; i < results.count; ++i) {
            const row = results.get(i);
            row.order = i;
            list.push(row);
        }
        if (sortBy === "title")
            list.sort(function(a, b) { return a.title.localeCompare(b.title) || a.order - b.order; });
        else if (sortBy === "modified")
            list.sort(function(a, b) {
                const ta = a.modified ? new Date(a.modified).getTime() : 0;
                const tb = b.modified ? new Date(b.modified).getTime() : 0;
                return tb - ta || a.order - b.order;
            });
        groups = list;
        // A search started from a #tag lists the notes, folded to one row each.
        if (collapseNextResults && list.length) {
            collapseNextResults = false;
            const next = {};
            for (let g = 0; g < list.length; ++g) next[list[g].path] = true;
            collapsed = next;
        }
        flatten();
    }
    property bool collapseNextResults: false

    function rowKey(row) { return row ? row.path + "\n" + row.kind + "\n" + row.match : ""; }

    // One flat list for the ListView and the keyboard: note, match and more rows.
    function flatten() {
        const keep = rowKey(rows[cursor]);
        const out = [];
        for (let g = 0; g < groups.length; ++g) {
            const group = groups[g];
            const matches = group.matches || [];
            out.push({ kind: "note", path: group.path, group: g, match: -1 });
            if (collapsed[group.path]) continue;
            const shown = expanded[group.path] ? matches.length : Math.min(previewLimit, matches.length);
            for (let m = 0; m < shown; ++m)
                out.push({ kind: "match", path: group.path, group: g, match: m });
            const hidden = group.matchCount - shown;
            if (hidden > 0)
                out.push({ kind: "more", path: group.path, group: g, match: shown, hidden: hidden,
                           expandable: shown < matches.length });
        }
        rows = out;
        let next = -1;
        if (keep !== "") for (let i = 0; i < out.length; ++i) if (rowKey(out[i]) === keep) { next = i; break; }
        cursor = next;
    }

    function toggleGroup(path) {
        const next = Object.assign({}, collapsed);
        if (next[path]) delete next[path]; else next[path] = true;
        collapsed = next;
        flatten();
    }
    function expandGroup(path) {
        const next = Object.assign({}, expanded);
        next[path] = true;
        expanded = next;
        flatten();
    }
    readonly property bool anyCollapsed: Object.keys(collapsed).length > 0
    function setAllCollapsed(fold) {
        const next = {};
        if (fold) for (let g = 0; g < groups.length; ++g) next[groups[g].path] = true;
        collapsed = next;
        flatten();
    }

    function moveCursor(step) {
        if (!rows.length) return;
        cursor = cursor < 0 ? (step > 0 ? 0 : rows.length - 1)
                            : Math.max(0, Math.min(rows.length - 1, cursor + step));
        if (list) list.positionViewAtIndex(cursor, ListView.Contain);
    }

    // Opens a row: a match at its range, a note at its first match.
    function activateRow(i, newTab) {
        const row = rows[i];
        if (!row || !sidebar) return;
        const group = groups[row.group];
        if (row.kind === "more" && row.expandable && !newTab) { expandGroup(row.path); return; }
        const matches = group.matches || [];
        const hit = row.kind === "match" ? matches[row.match] : matches[0];
        const position = hit ? hit.position : 0;
        const length = hit ? hit.length : 0;
        if (sidebar.openMatch) sidebar.openMatch(group.url, position, length, newTab === true);
        else sidebar.openAt(group.url, position);
    }
    function openSelected(newTab) {
        if (!settled) return;
        if (cursor >= 0) { activateRow(cursor, newTab); return; }
        for (let i = 0; i < rows.length; ++i)
            if (rows[i].kind === "match") { activateRow(i, newTab); return; }
        if (rows.length) activateRow(0, newTab);
    }

    // The context line, cut to start shortly before the first hit so the hit
    // shows in a narrow sidebar, escaped, with each hit in accent on the
    // selection fill.
    function escapeHtml(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
    }
    function highlighted(context, ranges) {
        const sorted = (ranges || []).slice().sort(function(a, b) { return a.start - b.start; });
        let offset = 0;
        let prefix = "";
        const lead = 16;
        if (sorted.length && sorted[0].start > lead) {
            offset = sorted[0].start - lead;
            // Start on a word when one begins shortly after the cut.
            const space = context.indexOf(" ", offset);
            if (space >= 0 && space < sorted[0].start - 1 && space < offset + 10) offset = space + 1;
            prefix = "…";
        }
        const text = context.slice(offset);
        const accent = ui.accent.toString();
        const fill = ui.selection.toString();
        let out = escapeHtml(prefix), at = 0;
        for (let i = 0; i < sorted.length; ++i) {
            const start = sorted[i].start - offset;
            if (start < at) continue;
            out += escapeHtml(text.slice(at, start))
                + "<span style=\"color:" + accent + "; background-color:" + fill + "; font-weight:600\">"
                + escapeHtml(text.substr(start, sorted[i].length)) + "</span>";
            at = start + sorted[i].length;
        }
        return out + escapeHtml(text.slice(at));
    }

    // Puts an operator at the caret, with a space before it when needed.
    function insertOperator(operator, caretBack) {
        if (!field) return;
        const at = field.cursorPosition;
        const before = field.text.slice(0, at);
        const glue = before.length && !/\s$/.test(before) ? " " : "";
        field.insert(at, glue + operator);
        field.cursorPosition = at + glue.length + operator.length - (caretBack || 0);
        field.forceActiveFocus();
    }

    readonly property var operators: [
        { example: "file:roadmap", insert: "file:", back: 0, description: qsTr("File name") },
        { example: "path:projects/", insert: "path:", back: 0, description: qsTr("Folder and file path") },
        { example: "content:launch", insert: "content:", back: 0, description: qsTr("Note text only") },
        { example: "tag:#project", insert: "tag:#", back: 0, description: qsTr("Tag and its subtags") },
        { example: "line:(ship date)", insert: "line:()", back: 1, description: qsTr("All terms on one line") },
        { example: "block:(ship date)", insert: "block:()", back: 1, description: qsTr("All terms in one paragraph") },
        { example: "section:(ship date)", insert: "section:()", back: 1, description: qsTr("All terms under one heading") },
        { example: "task:call", insert: "task:", back: 0, description: qsTr("In a task") },
        { example: "task-todo:call", insert: "task-todo:", back: 0, description: qsTr("In an open task") },
        { example: "task-done:call", insert: "task-done:", back: 0, description: qsTr("In a done task") },
        { example: "is:orphan", insert: "is:orphan", back: 0, description: qsTr("Notes with no links in or out") },
        { example: "is:unresolved", insert: "is:unresolved", back: 0, description: qsTr("Links to notes that don't exist yet") },
        { example: "[status:draft]", insert: "[:]", back: 2, description: qsTr("Property contains a value") },
        { example: "\"launch plan\"", insert: "\"\"", back: 1, description: qsTr("Exact phrase") },
        { example: "-archive", insert: "-", back: 0, description: qsTr("Leave out notes that match") },
        { example: "draft OR idea", insert: "OR ", back: 0, description: qsTr("Either term") },
        { example: "(a OR b) c", insert: "()", back: 1, description: qsTr("Group terms") },
        { example: "/20\\d\\d/", insert: "//", back: 1, description: qsTr("Regular expression") }
    ]

    // Everything drawn waits for `ui`, which the sidebar hands over right
    // after it creates this view.
    Loader {
        id: body
        anchors.fill: parent
        focus: true
        active: view.ui !== undefined && view.ui !== null
        sourceComponent: FocusScope {
            property alias field: field
            property alias list: list
            focus: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // The field: 28 px, outlined, with the match-case, regex and operator
            // buttons inside its right end.
            Rectangle {
                id: fieldFrame
                Layout.fillWidth: true
                Layout.leftMargin: ui.s(10)
                Layout.rightMargin: ui.s(10)
                Layout.topMargin: ui.s(8)
                Layout.preferredHeight: ui.fieldHeight
                radius: ui.radiusSmall
                color: ui.stripe
                border.width: 1
                border.color: view.error !== "" ? ui.danger : field.activeFocus ? ui.accent : ui.outline
                OutlineIcon {
                    id: searchIcon
                    anchors.left: parent.left
                    anchors.leftMargin: ui.s(8)
                    anchors.verticalCenter: parent.verticalCenter
                    width: ui.iconSize; height: ui.iconSize
                    name: "search"; color: ui.text; opacity: 0.75
                }
                TextInput {
                    id: field
                    objectName: "searchViewField"
                    anchors.left: searchIcon.right
                    anchors.right: fieldButtons.left
                    anchors.leftMargin: ui.s(6)
                    anchors.rightMargin: ui.s(4)
                    anchors.verticalCenter: parent.verticalCenter
                    focus: true
                    color: ui.text
                    selectionColor: ui.accent
                    selectedTextColor: ui.accentForeground
                    font.family: ui.uiFont
                    font.pixelSize: ui.body
                    clip: true
                    selectByMouse: true
                    Accessible.name: qsTr("Search notes")
                    Component.onCompleted: text = view.text
                    onTextChanged: if (view.text !== text) view.text = text
                    Keys.onPressed: function(event) {
                        const ctrl = (event.modifiers & Qt.ControlModifier) !== 0;
                        if (event.key === Qt.Key_Down) view.moveCursor(1);
                        else if (event.key === Qt.Key_Up) view.moveCursor(-1);
                        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            if (debounce.running) { debounce.stop(); debounce.triggered(); }
                            Qt.callLater(view.openSelected, ctrl);
                        } else if (event.key === Qt.Key_Escape) {
                            if (field.text.length > 0) field.text = "";
                            else if (view.sidebar) { view.sidebar.view = "files"; view.sidebar.dismissed(); }
                        } else return;
                        event.accepted = true;
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        horizontalAlignment: Text.AlignLeft
                        visible: field.text.length === 0
                        text: qsTr("Search notes")
                        color: ui.muted
                        font: field.font
                        elide: Text.ElideRight
                    }
                }
                Row {
                    id: fieldButtons
                    anchors.right: parent.right
                    anchors.rightMargin: ui.s(4)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: ui.s(2)
                    OutlineIconButton {
                        objectName: "searchClear"
                        visible: field.text.length > 0
                        implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
                        iconName: "close"; iconColor: ui.text; iconSize: ui.smallIconSize
                        radius: ui.radiusThumb
                        tooltip: qsTr("Clear search (Esc)")
                        onClicked: { field.text = ""; field.forceActiveFocus(); }
                    }
                    ToggleText {
                        objectName: "searchMatchCase"
                        label: "Aa"
                        tooltip: qsTr("Match case")
                        checked: view.index !== null && view.index.searchCaseSensitive
                        onClicked: if (view.index) view.index.searchCaseSensitive = !view.index.searchCaseSensitive
                    }
                    ToggleText {
                        objectName: "searchRegex"
                        label: ".*"
                        tooltip: qsTr("Regular expression")
                        checked: view.index !== null && view.index.searchRegex
                        onClicked: if (view.index) view.index.searchRegex = !view.index.searchRegex
                    }
                    OutlineIconButton {
                        id: helpButton
                        objectName: "searchOperatorsButton"
                        implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
                        iconName: "help"; iconColor: ui.text; iconSize: ui.smallIconSize
                        radius: ui.radiusThumb
                        checkedLook: operatorPopup.opened
                        tooltip: qsTr("Search operators")
                        onClicked: operatorPopup.opened ? operatorPopup.close() : operatorPopup.open()
                    }
                }
            }

            // A parse error, in the user's language, right under the field.
            Label {
                objectName: "searchError"
                Layout.fillWidth: true
                Layout.leftMargin: ui.s(12)
                Layout.rightMargin: ui.s(12)
                Layout.topMargin: ui.s(6)
                visible: view.error !== "" && view.hasQuery
                text: view.error
                color: ui.danger
                font.family: ui.uiFont; font.pixelSize: ui.small
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignLeft
            }

            // "File names only" as a chip while it is on.
            Rectangle {
                Layout.leftMargin: ui.s(10)
                Layout.topMargin: ui.s(6)
                visible: view.fileNamesOnly
                implicitWidth: chipRow.implicitWidth + ui.s(12)
                implicitHeight: ui.s(20)
                radius: ui.radiusSmall
                color: ui.hoverStrong
                RowLayout {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: ui.s(4)
                    Label {
                        text: qsTr("File names only")
                        color: ui.text
                        font.family: ui.uiFont; font.pixelSize: ui.small
                    }
                    OutlineIconButton {
                        implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
                        iconName: "close"; iconColor: ui.text; iconSize: ui.smallIconSize
                        tooltip: qsTr("Search note text too")
                        onClicked: view.fileNamesOnly = false
                    }
                }
            }

            // Totals, sort and fold-all: one 28 px row once there is a query.
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: ui.rowHeight
                Layout.leftMargin: ui.s(16)
                Layout.rightMargin: ui.s(8)
                Layout.topMargin: ui.s(4)
                visible: view.hasQuery && view.error === ""
                         && (view.groups.length > 0 || (view.index !== null && view.index.searching))
                spacing: ui.s(4)
                BusyIndicator {
                    objectName: "searchSpinner"
                    Layout.preferredWidth: ui.s(14); Layout.preferredHeight: ui.s(14)
                    running: visible
                    visible: view.index !== null && view.index.searching && !spinnerDelay.running
                }
                Label {
                    objectName: "searchTotals"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    horizontalAlignment: Text.AlignLeft
                    text: !view.index ? "" : view.index.searchNoteCount === 0 ? ""
                        : qsTr("%1 in %2").arg(qsTr("%Ln matches", "", view.index.searchMatchCount))
                                          .arg(qsTr("%Ln notes", "", view.index.searchNoteCount))
                    color: ui.muted
                    font.family: ui.uiFont; font.pixelSize: ui.caption
                    font.features: ui.tabularNumbers
                    elide: Text.ElideRight
                }
                OutlineIconButton {
                    id: sortButton
                    objectName: "searchSortButton"
                    implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
                    iconName: "sort"; iconColor: ui.text; iconSize: ui.smallIconSize
                    radius: ui.radiusThumb
                    visible: view.groups.length > 1
                    tooltip: qsTr("Sort results")
                    onClicked: sortMenu.popup(sortButton, 0, sortButton.height + ui.s(4))
                }
                OutlineIconButton {
                    objectName: "searchFoldAll"
                    implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
                    iconName: view.anyCollapsed ? "chevron-down" : "chevron-up"
                    iconColor: ui.text; iconSize: ui.smallIconSize
                    radius: ui.radiusThumb
                    visible: view.groups.length > 0
                    tooltip: view.anyCollapsed ? qsTr("Expand all") : qsTr("Collapse all")
                    onClicked: view.setAllCollapsed(!view.anyCollapsed)
                }
            }

            // Before typing: the operators as a hint, and a way to the full list.
            Column {
                Layout.fillWidth: true
                Layout.leftMargin: ui.s(16)
                Layout.rightMargin: ui.s(12)
                Layout.topMargin: ui.s(8)
                visible: !view.hasQuery
                spacing: ui.s(6)
                Label {
                    objectName: "searchHint"
                    width: parent.width
                    horizontalAlignment: Text.AlignLeft
                    text: "path:  tag:  file:  line:  section:  task:  [prop:value]"
                    color: ui.muted
                    font.family: ui.uiFont; font.pixelSize: ui.caption
                    wrapMode: Text.Wrap
                }
                TextLink {
                    text: qsTr("All search operators")
                    onClicked: operatorPopup.open()
                }
            }

            // No results: what was looked for, and the file-name search.
            Column {
                objectName: "searchEmpty"
                Layout.fillWidth: true
                Layout.leftMargin: ui.s(16)
                Layout.rightMargin: ui.s(12)
                Layout.topMargin: ui.s(8)
                visible: view.hasQuery && view.error === "" && view.settled && view.groups.length === 0
                spacing: ui.s(6)
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignLeft
                    text: qsTr("No notes match \"%1\"").arg(view.query.trim())
                    color: ui.muted
                    font.family: ui.uiFont; font.pixelSize: ui.body
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
                TextLink {
                    text: view.fileNamesOnly ? qsTr("Search note text too") : qsTr("Search in file names only")
                    onClicked: view.fileNamesOnly = !view.fileNamesOnly
                }
            }

            ListView {
                id: list
                objectName: "searchResultsList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: ui.s(2)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: view.hasQuery && view.error === "" ? view.rows : []
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: ResultRow {}
                footer: Item { width: 1; height: ui.s(12) }
            }
        }

        // The operator list: a 320 px popover under the field. A click puts the
        // operator in the query at the caret.
        Popup {
            id: operatorPopup
            objectName: "searchOperatorsPopup"
            parent: fieldFrame
            y: fieldFrame.height + ui.s(4)
            x: 0
            width: Math.min(ui.s(320), view.width - ui.s(12))
            height: Math.min(implicitHeight, view.height - ui.s(60))
            padding: ui.s(6)
            focus: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
            onOpened: {
                const first = operatorList.itemAtIndex(0);
                if (first) first.forceActiveFocus(Qt.TabFocusReason);
            }
            onClosed: field.forceActiveFocus()
            background: Rectangle {
                color: ui.floating
                radius: ui.radiusCard
                border.width: 1
                border.color: ui.outline
            }
            contentItem: ListView {
                id: operatorList
                implicitHeight: contentHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: view.operators
                spacing: ui.s(2)
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                header: Label {
                    width: ListView.view.width
                    height: ui.rowHeight
                    leftPadding: ui.s(8)
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Search operators").toLocaleUpperCase(Qt.locale())
                    color: ui.sectionLabel
                    font.family: ui.uiFont; font.pixelSize: ui.caption; font.weight: Font.Medium
                    font.letterSpacing: 0.4
                }
                delegate: AbstractButton {
                    id: operatorRow
                    required property var modelData
                    required property int index
                    objectName: "searchOperator:" + modelData.insert
                    width: ListView.view.width
                    height: ui.tallRowHeight
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    Keys.onReturnPressed: click()
                    Keys.onEnterPressed: click()
                    Keys.onUpPressed: if (index > 0) operatorRow.ListView.view.itemAtIndex(index - 1).forceActiveFocus(Qt.TabFocusReason)
                    Keys.onDownPressed: {
                        const next = operatorRow.ListView.view.itemAtIndex(index + 1);
                        if (next) next.forceActiveFocus(Qt.TabFocusReason);
                    }
                    onActiveFocusChanged: if (activeFocus) operatorRow.ListView.view.positionViewAtIndex(index, ListView.Contain)
                    Accessible.name: modelData.example + " " + modelData.description
                    onClicked: {
                        view.insertOperator(modelData.insert, modelData.back);
                        operatorPopup.close();
                    }
                    background: Rectangle {
                        radius: ui.radiusSmall
                        color: operatorRow.down ? ui.pressed : operatorRow.visualFocus ? ui.selection : operatorRow.hovered ? ui.hover : "transparent"
                        border.width: operatorRow.visualFocus ? 1 : 0
                        border.color: ui.selectionOutline
                    }
                    contentItem: Column {
                        leftPadding: ui.s(8)
                        rightPadding: ui.s(8)
                        topPadding: ui.s(4)
                        Text {
                            width: operatorRow.width - ui.s(16)
                            text: operatorRow.modelData.example
                            color: ui.text
                            font.family: ui.uiFont; font.pixelSize: ui.small
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            lineHeight: ui.s(16); lineHeightMode: Text.FixedHeight
                        }
                        Text {
                            width: operatorRow.width - ui.s(16)
                            text: operatorRow.modelData.description
                            color: ui.muted
                            font.family: ui.uiFont; font.pixelSize: ui.caption
                            elide: Text.ElideRight
                            lineHeight: ui.s(16); lineHeightMode: Text.FixedHeight
                        }
                    }
                }
            }
        }

        IslandMenu {
            id: sortMenu
            ui: view.ui
            width: ui.s(200)
            Repeater {
                model: [
                    { id: "relevance", title: qsTr("Relevance") },
                    { id: "modified", title: qsTr("Last modified") },
                    { id: "title", title: qsTr("Title") }
                ]
                delegate: IslandMenuItem {
                    required property var modelData
                    objectName: "searchSort:" + modelData.id
                    text: modelData.title
                    checkable: true
                    checked: view.sortBy === modelData.id
                    onTriggered: view.sortBy = modelData.id
                }
            }
        }
        }
    }

    component ResultRow: Item {
        id: row
        required property var modelData
        required property int index
        readonly property var group: view.groups[modelData.group] || ({})
        readonly property var hit: modelData.kind === "match" ? (group.matches || [])[modelData.match] : null
        readonly property bool keyed: view.cursor === index
        Accessible.role: Accessible.TreeItem
        Accessible.name: modelData.kind === "note" ? group.title || ""
            : hit ? qsTr("Line %1: %2").arg(hit.line + 1).arg(hit.context) : modelData.kind === "more" ? qsTr("+ %Ln more", "", modelData.hidden) : ""
        Accessible.selectable: true
        Accessible.selected: keyed
        Accessible.expandable: modelData.kind === "note"
        Accessible.expanded: modelData.kind === "note" && !view.collapsed[modelData.path]
        Accessible.onPressAction: view.activateRow(index, false)
        onKeyedChanged: if (keyed) Accessible.announce(Accessible.name)
        readonly property bool here: modelData.kind === "note" && view.current
                                     && group.url !== undefined && view.current.fileUrl.toString() === group.url.toString()
        objectName: modelData.kind === "note" ? "searchGroup:" + group.relativePath
                  : modelData.kind === "match" ? "searchMatch:" + group.relativePath + ":" + modelData.match
                  : "searchMore:" + group.relativePath
        width: ListView.view.width
        height: modelData.kind === "note" ? ui.rowHeight + (index > 0 ? ui.s(4) : 0)
              : modelData.kind === "match" ? ui.tallRowHeight : ui.s(24)

        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: ui.s(6); anchors.rightMargin: ui.s(6)
            anchors.topMargin: row.modelData.kind === "note" && row.index > 0 ? ui.s(5) : 1
            anchors.bottomMargin: 1
            radius: ui.radiusSmall
            color: row.keyed ? ui.selection : rowMouse.containsMouse ? ui.hover : row.here ? ui.selected : "transparent"
            border.width: row.keyed ? 1 : 0
            border.color: ui.selectionOutline
        }

        // Note row: fold chevron, title, folder caption, match count.
        RowLayout {
            visible: row.modelData.kind === "note"
            anchors.left: parent.left; anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: ui.rowHeight
            anchors.leftMargin: ui.s(10); anchors.rightMargin: ui.s(14)
            spacing: ui.s(4)
            AbstractButton {
                objectName: "searchGroupFold"
                Layout.preferredWidth: ui.s(16); Layout.preferredHeight: ui.s(20)
                focusPolicy: Qt.NoFocus
                hoverEnabled: true
                z: 1
                Accessible.name: view.collapsed[row.modelData.path] ? qsTr("Expand") : qsTr("Collapse")
                onClicked: view.toggleGroup(row.modelData.path)
                contentItem: Item {
                    OutlineIcon {
                        anchors.centerIn: parent
                        width: ui.smallIconSize; height: ui.smallIconSize
                        name: view.collapsed[row.modelData.path] ? "chevron-right" : "chevron-down"
                        color: ui.text
                        opacity: parent.parent.hovered ? 1 : 0.75
                    }
                }
                background: null
            }
            Label {
                Layout.minimumWidth: 0
                // The title takes what it needs; the folder caption gets the rest.
                Layout.preferredWidth: Math.min(implicitWidth, row.width - groupCount.implicitWidth - ui.s(70))
                horizontalAlignment: Text.AlignLeft
                text: row.group.title || ""
                color: row.keyed ? ui.selectionText : ui.text
                font.family: ui.uiFont; font.pixelSize: ui.body; font.weight: Font.Medium
                elide: Text.ElideRight; textFormat: Text.PlainText
            }
            Label {
                Layout.minimumWidth: 0
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: row.group.folder || ""
                color: ui.muted
                font.family: ui.uiFont; font.pixelSize: ui.caption
                elide: Text.ElideMiddle; textFormat: Text.PlainText
            }
            Label {
                id: groupCount
                text: row.group.matchCount > 0 ? Number(row.group.matchCount).toLocaleString(Qt.locale(), "f", 0) : ""
                color: ui.muted
                font.family: ui.uiFont; font.pixelSize: ui.caption
                font.features: ui.tabularNumbers
            }
        }

        // Match row: line number, then the context line with the hits marked.
        RowLayout {
            visible: row.modelData.kind === "match"
            anchors.fill: parent
            anchors.leftMargin: ui.s(14); anchors.rightMargin: ui.s(12)
            spacing: ui.s(6)
            Label {
                Layout.preferredWidth: ui.s(26)
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: ui.s(4)
                horizontalAlignment: Text.AlignRight
                text: row.hit ? String(row.hit.line + 1) : ""
                color: ui.faint
                font.family: ui.uiFont; font.pixelSize: ui.caption
                font.features: ui.tabularNumbers
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: ui.s(3)
                Layout.bottomMargin: ui.s(3)
                clip: true
                Text {
                    objectName: "searchContext"
                    width: parent.width
                    text: row.hit ? view.highlighted(row.hit.context, row.hit.ranges) : ""
                    textFormat: Text.RichText
                    wrapMode: Text.Wrap
                    color: row.keyed ? ui.selectionText : ui.muted
                    font.family: ui.uiFont; font.pixelSize: ui.small
                    lineHeight: ui.s(16); lineHeightMode: Text.FixedHeight
                    horizontalAlignment: Text.AlignLeft
                }
            }
        }

        // "+ N more": shows the rest of the group's matches, or opens the note
        // when the index sent no more of them.
        Label {
            visible: row.modelData.kind === "more"
            anchors.left: parent.left; anchors.leftMargin: ui.s(46)
            anchors.verticalCenter: parent.verticalCenter
            text: row.modelData.kind === "more" ? qsTr("+ %Ln more", "", row.modelData.hidden) : ""
            color: rowMouse.containsMouse || row.keyed ? ui.text : ui.muted
            font.family: ui.uiFont; font.pixelSize: ui.small
        }

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            anchors.leftMargin: row.modelData.kind === "note" ? ui.s(28) : 0
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: function(mouse) {
                view.cursor = row.index;
                view.activateRow(row.index, (mouse.modifiers & Qt.ControlModifier) !== 0);
            }
        }
    }

    component ToggleText: AbstractButton {
        id: toggle
        property string label
        property string tooltip
        implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
        focusPolicy: Qt.TabFocus
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        hoverEnabled: true
        Accessible.name: tooltip
        Accessible.checkable: true
        Accessible.checked: checked
        ToolTip.visible: hovered
        ToolTip.text: tooltip
        ToolTip.delay: 450
        background: Rectangle {
            radius: ui.radiusThumb
            color: toggle.down ? ui.pressed : toggle.checked ? ui.selected : toggle.hovered ? ui.hover : "transparent"
            border.width: toggle.visualFocus ? 2 : toggle.checked ? 1 : 0
            border.color: toggle.visualFocus ? ui.accent : ui.outline
        }
        contentItem: Text {
            text: toggle.label
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: ui.text
            opacity: toggle.checked || toggle.hovered ? 1 : 0.75
            font.family: ui.uiFont; font.pixelSize: ui.caption
            font.weight: toggle.checked ? Font.DemiBold : Font.Normal
        }
    }

    component TextLink: AbstractButton {
        id: link
        focusPolicy: Qt.TabFocus
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        hoverEnabled: true
        padding: 0
        background: null
        contentItem: Text {
            text: link.text
            color: ui.accent
            font.family: ui.uiFont; font.pixelSize: ui.small
            font.underline: link.hovered || link.visualFocus
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
}
