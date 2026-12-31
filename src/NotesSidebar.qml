import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: sidebar
    DragSelection { id: selection }
    required property var ui
    required property var workspace
    required property var library
    required property var current
    signal openUrl(url url)
    signal openAt(url url, int position)
    // A search hit: select `length` characters at `position`, in a new tab
    // when `newTab` (W2-D's SearchView).
    signal openMatch(url url, int position, int length, bool newTab)
    property bool noteListOpen: false
    signal toggleNoteList()
    // Ctrl+K belongs to insert-link in the editor. Claim it locally for search
    // only while a sidebar child owns the keyboard.
    function searchKey(event) {
        return hasFolder && event.key === Qt.Key_K && event.modifiers === Qt.ControlModifier;
    }
    Keys.onShortcutOverride: event => { if (searchKey(event)) event.accepted = true; }
    Keys.onPressed: event => {
        if (searchKey(event)) { event.accepted = true; focusSearch(); }
    }
    signal chooseFolder()
    signal createRequested(bool directory)
    // Where new notes go, relative to the vault, and that folder's name.
    property string openFolder: ""
    property string newFolderName: ""
    readonly property string newNoteTip: newFolderName ? qsTr("New note in “%1”").arg(newFolderName) : qsTr("New note")
    signal folderChosen(string path)
    signal moveRequested(string source, string destination)
    signal dismissed()
    // Kept so a window that still connects it loads; the sidebar opens its
    // own context menus now and never emits it.
    signal noteMenuRequested(var note, Item anchor, real x, real y)

    color: ui.panel
    // Mount points for wave 2 (redesign spec §10, W2-D and W2-E): set
    // `searchViewSource` to "SearchView.qml" or `bookmarksViewSource` to
    // "BookmarksView.qml" and that view replaces the built-in one while its
    // tab is active. The loaded item gets `ui`, `library`, `workspace`,
    // `current` and `sidebar` (this item, for openUrl/openAt/context/
    // dismissed) when it declares them. Empty keeps the simple views below:
    // full-text search and the bookmarked (pinned) notes.
    property url searchViewSource: ""
    property url bookmarksViewSource: "BookmarksView.qml"
    readonly property url mountedViewSource: view === "search" ? searchViewSource
                                           : view === "bookmarks" ? bookmarksViewSource : ""
    readonly property bool hasFolder: workspace.folder.toString() !== ""
    signal settingsRequested()
    signal syncRequested()
    // Corvus Sync, when the window has it: its state shows in the footer.
    property var sync: null
    // From Settings › Files & links.
    property bool updateLinksOnRename: true
    property bool confirmTrash: true
    signal dailySettingsRequested()
    function openCalendar() { calendar.show(dailyButton); }
    CalendarPopover {
        id: calendar
        onSettingsRequested: sidebar.dailySettingsRequested()
        ui: sidebar.ui
        library: sidebar.library
        workspace: sidebar.workspace
    }
    property string view: "files"
    // The icon rail beside the sidebar carries the views, Home and New note,
    // so the sidebar doesn't repeat them.
    property bool railed: false
    readonly property bool searching: view === "search"
    readonly property bool filtered: view === "files" && library !== null && library.currentTag !== ""
    readonly property bool files: view === "files" && !filtered
    property bool descending: backend.uiState("descending", false)
    onDescendingChanged: backend.setUiState("descending", descending)
    property int cursor: -1
    property string editingPath
    property var counts: ({})
    property var bookmarked: ({})
    property var recentEntries: []
    function updateRecent() {
        const entries = [];
        if (library) for (let i = 0; i < library.recent.count && entries.length < 5; ++i) {
            const note = library.recent.get(i);
            if (note.url.toString() !== currentUrl) entries.push(note);
        }
        recentEntries = entries;
    }
    onCurrentUrlChanged: { updateRecent(); Qt.callLater(revealCurrent); }
    // Opening a note unfolds the folders above it, so its one "here" row is
    // always in the tree (as editors reveal the active file).
    function revealCurrent() {
        const root = workspace.folder.toString();
        if (!hasFolder || !currentUrl.startsWith(root + "/")) return;
        const parts = decodeURIComponent(currentUrl.slice(root.length + 1)).split("/");
        let path = workspace.folderPath;
        for (let i = 0; i < parts.length - 1; ++i) {
            path += "/" + parts[i];
            const folder = workspace.files.find(entry => entry.path === path && entry.directory);
            if (!folder) return;
            if (!folder.expanded) workspace.toggleFolder(path);
        }
    }
    Connections {
        target: sidebar.library ? sidebar.library.recent : null
        function onModelReset() { sidebar.updateRecent(); }
    }
    function updateCounts() {
        const next = {};
        if (library) for (let i = 0; i < library.folders.count; ++i) {
            const folder = library.folders.get(i);
            next[folder.path] = folder.noteCount;
        }
        counts = next;
    }
    function updateBookmarks() {
        const next = {};
        if (library) for (let i = 0; i < library.pinned.count; ++i)
            next[library.pinned.get(i).path] = true;
        bookmarked = next;
    }
    Component.onCompleted: { updateCounts(); updateBookmarks(); updateRecent(); }
    Connections {
        target: sidebar.library ? sidebar.library.folders : null
        function onModelReset() { sidebar.updateCounts(); }
    }
    Connections {
        target: sidebar.library ? sidebar.library.pinned : null
        function onModelReset() { sidebar.updateBookmarks(); }
    }
    Connections {
        target: sidebar.workspace
        function onFolderChanged() {
            selection.clear();
            sidebar.view = "files";
            sidebar.cursor = -1;
            searchField.clear();
        }
    }
    onViewChanged: {
        selection.clear();
        scroller.contentY = 0;
        cursor = -1;
        editingPath = "";
    }
    function activate(id) {
        view = id;
        if (id === "search") focusSearch();
        else if (id === "bookmarks" && viewMount.item) viewMount.item.focusList();
        else scroller.forceActiveFocus();
    }
    // A #tag clicked in a note: every note with it, in Search, folded.
    function searchTag(tag) {
        const query = "tag:#" + tag.replace(/^#/, "");
        restoreSearch({ query: query });
        Qt.callLater(() => {
            if (viewMount.item && viewMount.item.collapseNextResults !== undefined) {
                viewMount.item.collapseNextResults = true;
                if (viewMount.item.groups.length) viewMount.item.setAllCollapsed(true);
            }
        });
    }
    function restoreSearch(mark) {
        // SearchView restores its field and toggles from the index on load.
        if (typeof vault !== "undefined") {
            vault.searchCaseSensitive = !!mark.matchCase;
            vault.searchRegex = !!mark.regex;
            vault.searchQuery = mark.query;
        }
        activate("search");
        if (!viewMount.item) searchField.text = mark.query;
    }
    function revealFolder(relativePath) {
        if (library) library.currentTag = "";
        activate("files");
        foldersOpen = true;
        let path = workspace.folderPath;
        for (const part of relativePath.split("/")) {
            if (!part || part === ".") continue;
            path += "/" + part;
            const folder = workspace.files.find(entry => entry.path === path && entry.directory);
            if (!folder) return;
            if (!folder.expanded) workspace.toggleFolder(path);
        }
        Qt.callLater(function() {
            for (let i = 0; i < tree.count; ++i) {
                if (tree.itemAt(i).modelData.path === path) { selectRow(i); return; }
            }
            scroller.contentY = 0;
        });
    }
    function showTag(tag) {
        if (!library) return;
        library.currentFolder = "*";
        library.currentTag = tag;
        activate("files");
    }
    function selectRow(i) {
        const row = tree.itemAt(i);
        if (!row) return;
        cursor = i;
        if (row.y < scroller.contentY) scroller.contentY = row.y;
        else if (row.y + row.height > scroller.contentY + scroller.height)
            scroller.contentY = row.y + row.height - scroller.height;
    }
    // The list the keyboard moves through, on the open note to begin with.
    function focusTree() {
        if (view === "bookmarks" && viewMount.item) { viewMount.item.focusList(); return true; }
        if (viewMount.item && viewMount.item.focusField) { viewMount.item.focusField(); return true; }
        if (!files || !tree.count) return false;
        if (!tree.itemAt(cursor)) {
            let here = 0;
            for (let i = 0; i < tree.count; ++i) if (tree.itemAt(i).current) here = i;
            selectRow(here);
        }
        scroller.forceActiveFocus(Qt.TabFocusReason);
        return true;
    }
    function beginRename() {
        if (view === "bookmarks" && viewMount.item) return viewMount.item.beginRename();
        if (editingPath !== "") return true;
        if (!library || !files || !foldersOpen) return false;
        for (let i = 0; i < tree.count; ++i) {
            const row = tree.itemAt(i);
            if ((scroller.activeFocus && cursor >= 0) ? i !== cursor : !row.current) continue;
            if (!row.modelData.directory && !/\.md$/i.test(row.modelData.path)) return false;
            selectRow(i);
            editingPath = row.modelData.path;
            return true;
        }
        return false;
    }
    // Reverse siblings only; children must stay beneath the parent.
    function treeRows(entries) {
        if (!descending) return entries;
        const groups = [[]];
        for (const entry of entries) {
            const node = { entry: entry, children: [] };
            groups[entry.depth].push(node);
            groups[entry.depth + 1] = node.children;
        }
        const result = [];
        function append(nodes) {
            nodes.sort((a,b) => a.entry.directory === b.entry.directory
                ? b.entry.name.localeCompare(a.entry.name) : a.entry.directory ? -1 : 1);
            for (const node of nodes) { result.push(node.entry); append(node.children); }
        }
        append(groups[0]);
        return result;
    }
    // Each section stays folded or open across restarts.
    property bool pinnedOpen: backend.uiState("pinnedOpen", true)
    property bool recentOpen: backend.uiState("recentOpen", true)
    property bool foldersOpen: backend.uiState("foldersOpen", true)
    property bool tagsOpen: backend.uiState("tagsOpen", true)
    onPinnedOpenChanged: backend.setUiState("pinnedOpen", pinnedOpen)
    onRecentOpenChanged: backend.setUiState("recentOpen", recentOpen)
    onFoldersOpenChanged: backend.setUiState("foldersOpen", foldersOpen)
    onTagsOpenChanged: backend.setUiState("tagsOpen", tagsOpen)
    readonly property string currentUrl: current ? current.fileUrl.toString() : ""

    function focusSearch() {
        view = "search";
        if (viewMount.item && viewMount.item.focusField) { viewMount.item.focusField(); return; }
        searchField.forceActiveFocus();
        searchField.selectAll();
    }
    function openFirstResult() {
        if (library) {
            if (!resultsRepeater.count || searchDelay.running || library.searchQuery !== searchField.text) return;
            const first = library.searchResults.get(0);
            if (first) sidebar.openAt(first.url, first.matchStart);
        } else {
            for (let i = 0; i < workspace.files.length; ++i) {
                const entry = workspace.files[i];
                if (!entry.directory && matchesFilter(entry)) { sidebar.openUrl(entry.url); return; }
            }
        }
    }
    // The snippet with each match in full ink and medium weight, escaped so
    // nothing in a note is read as markup.
    function escapeHtml(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    }
    function highlighted(snippet, ranges) {
        if (!ranges || ranges.length === 0) return escapeHtml(snippet);
        const strong = ui.text.toString();
        let out = "", at = 0;
        const sorted = ranges.slice().sort(function(a, b) { return a.start - b.start; });
        for (let i = 0; i < sorted.length; ++i) {
            const r = sorted[i];
            if (r.start < at) continue;
            out += escapeHtml(snippet.slice(at, r.start))
                + "<font color=\"" + strong + "\"><b>" + escapeHtml(snippet.substr(r.start, r.length)) + "</b></font>";
            at = r.start + r.length;
        }
        return out + escapeHtml(snippet.slice(at));
    }
    function matchesFilter(entry) {
        return searchField.text === "" || entry.directory
            || entry.name.toLowerCase().indexOf(searchField.text.toLowerCase()) >= 0;
    }

    Timer {
        id: searchDelay
        interval: 150
        onTriggered: if (sidebar.library) sidebar.library.searchQuery = searchField.text
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: ui.barHeight
            Layout.leftMargin: ui.s(8)
            Layout.rightMargin: ui.s(8)
            spacing: ui.s(4)
            AbstractButton {
                id: folderButton
                objectName: "rootFolderButton"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: ui.s(28)
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                Accessible.name: workspace.folderName || qsTr("Open folder…")
                onClicked: sidebar.hasFolder ? vaultMenu.popup(folderButton, 0, height) : sidebar.chooseFolder()
                ToolTip.visible: hovered
                ToolTip.delay: 450
                ToolTip.text: sidebar.hasFolder ? workspace.folderPath : qsTr("Choose a folder for your notes")
                background: Rectangle {
                    radius: ui.radiusSmall
                    color: rootDrop.containsDrag ? ui.selected : folderButton.hovered ? ui.hover : "transparent"
                    border.width: rootDrop.containsDrag ? 2 : 0
                    border.color: ui.accent
                }
                contentItem: RowLayout {
                    spacing: ui.s(6)
                    // The Corvus icon, small.
                    Image {
                        objectName: "corvusMark"
                        Layout.preferredWidth: ui.s(24); Layout.preferredHeight: ui.s(24)
                        // Drawn in the current theme's colours.
                        source: ui.appearance.icon
                        sourceSize: Qt.size(ui.s(48), ui.s(48))
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        objectName: "vaultName"
                        text: workspace.folderName || qsTr("No vault")
                        color: ui.text
                        font.family: ui.uiFont; font.pixelSize: ui.body; font.weight: Font.Medium
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    OutlineIcon {
                        Layout.preferredWidth: ui.smallIconSize; Layout.preferredHeight: ui.smallIconSize
                        name: "chevron-down"; color: ui.muted
                    }
                }
                DropArea {
                    id: rootDrop
                    anchors.fill: parent
                    keys: ["corvus/note"]
                    onDropped: function(drop) {
                        const source = drop.source.sourcePath;
                        drop.acceptProposedAction();
                        Qt.callLater(sidebar.moveRequested, source, sidebar.workspace.folderPath);
                    }
                }
            }
            SideButton {
                objectName: "homeButton"
                visible: !sidebar.railed
                iconName: "home"; tooltip: qsTr("Home")
                onClicked: { sidebar.workspace.openHome(); sidebar.dismissed(); }
            }
            SideButton {
                objectName: "newNoteButton"
                visible: sidebar.hasFolder && !sidebar.railed
                iconName: "edit"; tooltip: sidebar.newNoteTip
                onClicked: sidebar.createRequested(false)
            }
            SideButton {
                objectName: "noteListToggle"
                visible: sidebar.hasFolder && sidebar.library !== null
                iconName: "list"
                checkedLook: sidebar.noteListOpen
                tooltip: checkedLook ? qsTr("Hide note list") : qsTr("Show note list")
                onClicked: sidebar.toggleNoteList()
            }
        }
        // Activating the field hands typing to the full SearchView, including
        // its operator, regular-expression and case-sensitive controls.
        AbstractButton {
            id: searchBox
            objectName: "sidebarSearchBox"
            visible: sidebar.hasFolder && !sidebar.searching
            Layout.fillWidth: true
            Layout.leftMargin: ui.gap8
            Layout.rightMargin: ui.gap8
            Layout.preferredHeight: Math.max(ui.s(30), ui.iconSize + ui.s(12))
            Layout.bottomMargin: ui.gap4
            hoverEnabled: true
            leftPadding: ui.gap8; rightPadding: ui.gap8
            topPadding: 0; bottomPadding: 0
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            Accessible.name: qsTr("Search notes")
            ToolTip.visible: hovered
            ToolTip.delay: 450
            ToolTip.text: qsTr("Search notes · Ctrl+Shift+F")
            onClicked: sidebar.focusSearch()
            background: Rectangle {
                color: searchBox.hovered ? ui.hoverStrong : ui.chip
                radius: ui.gap8
                border.color: searchBox.visualFocus ? ui.accent : ui.islandBorder
            }
            contentItem: RowLayout {
                spacing: ui.gap6
                OutlineIcon { name: "search"; color: ui.muted; implicitWidth: ui.iconSize; implicitHeight: ui.iconSize }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Search notes")
                    font.family: ui.uiFont
                    font.pixelSize: ui.small
                    color: ui.muted
                    elide: Text.ElideRight
                }
                Label {
                    text: "Ctrl K"
                    leftPadding: ui.gap4; rightPadding: ui.gap4
                    topPadding: ui.gap2; bottomPadding: ui.gap2
                    font.family: ui.systemFont || "monospace"
                    font.pixelSize: ui.caption
                    color: ui.muted
                    background: Rectangle { radius: ui.gap4; color: ui.rest }
                }
            }
        }
        SidebarTabs {
            ui: sidebar.ui
            Layout.fillWidth: true
            visible: sidebar.hasFolder && !sidebar.railed
            current: sidebar.view
            onActivated: function(id) { sidebar.activate(id); }
        }

        // Search: a pill-less field with an outline, 28 px.
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: ui.s(10)
            Layout.rightMargin: ui.s(10)
            Layout.bottomMargin: ui.s(8)
            Layout.preferredHeight: ui.fieldHeight
            visible: sidebar.hasFolder && sidebar.searching && !viewMount.active
            Layout.topMargin: ui.s(8)
            radius: ui.radiusSmall
            color: ui.stripe
            border.width: 1
            border.color: searchField.activeFocus ? ui.accent : ui.outline
            OutlineIcon {
                id: searchIcon
                anchors.left: parent.left
                anchors.leftMargin: ui.s(8)
                anchors.verticalCenter: parent.verticalCenter
                width: ui.iconSize; height: ui.iconSize
                name: "search"; color: ui.text; opacity: 0.75
            }
            TextInput {
                id: searchField
                objectName: "sidebarSearchField"
                anchors.left: searchIcon.right
                anchors.right: clearSearch.left
                anchors.leftMargin: ui.s(6)
                anchors.verticalCenter: parent.verticalCenter
                color: ui.text
                selectionColor: ui.accent
                selectedTextColor: ui.accentForeground
                font.family: ui.uiFont
                font.pixelSize: ui.body
                clip: true
                selectByMouse: true
                Accessible.name: qsTr("Search notes")
                onTextChanged: searchDelay.restart()
                Keys.onReturnPressed: sidebar.openFirstResult()
                Keys.onEscapePressed: {
                    if (text.length > 0) text = "";
                    else { sidebar.view = "files"; sidebar.dismissed(); }
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    horizontalAlignment: Text.AlignLeft
                    visible: searchField.text.length === 0
                    text: sidebar.library ? qsTr("Search notes") : qsTr("Filter notes")
                    color: ui.muted
                    font: searchField.font
                }
            }
            Rectangle {
                id: searchKeyCap
                anchors.right: parent.right
                anchors.rightMargin: ui.s(6)
                anchors.verticalCenter: parent.verticalCenter
                visible: searchField.text.length === 0 && !searchField.activeFocus
                width: keyCapLabel.implicitWidth + ui.s(8)
                height: ui.s(16)
                radius: ui.radiusThumb
                color: ui.hover
                Label {
                    id: keyCapLabel
                    anchors.centerIn: parent
                    text: "Ctrl+Shift+F"
                    color: ui.muted
                    font.family: ui.uiFont
                    font.pixelSize: ui.s(10)
                }
            }
            OutlineIconButton {
                id: clearSearch
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: searchField.text.length > 0
                width: visible ? ui.s(24) : ui.s(6); height: ui.s(24)
                iconName: "close"; iconColor: ui.text; iconSize: ui.smallIconSize
                tooltip: qsTr("Clear search")
                onClicked: searchField.text = ""
            }
        }

        Loader {
            id: viewMount
            objectName: "sidebarViewMount"
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: sidebar.hasFolder && sidebar.mountedViewSource.toString() !== ""
            visible: active
            source: sidebar.mountedViewSource
            HoverHandler {
                readonly property var preview: sidebar.Window.window ? sidebar.Window.window.pagePreview : null
                enabled: sidebar.searching && !!preview && !!viewMount.item && "list" in viewMount.item
                onPointChanged: if (hovered) preview.trackResult(viewMount, viewMount.item.list, point)
                onHoveredChanged: if (!hovered && preview) preview.leave(viewMount)
            }
            onLoaded: {
                if ("ui" in item) item.ui = Qt.binding(function() { return sidebar.ui; });
                if ("library" in item) item.library = Qt.binding(function() { return sidebar.library; });
                if ("workspace" in item) item.workspace = Qt.binding(function() { return sidebar.workspace; });
                if ("current" in item) item.current = Qt.binding(function() { return sidebar.current; });
                if ("sidebar" in item) item.sidebar = sidebar;
            }
        }

        Flickable {
            id: scroller
            visible: !viewMount.active
            activeFocusOnTab: true
            Accessible.role: Accessible.Tree
            Accessible.name: qsTr("Files")
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Escape) {
                    selection.clear();
                    sidebar.dismissed();
                    event.accepted = true;
                    return;
                }
                if (!sidebar.files || !tree.count) return;
                const item = tree.itemAt(sidebar.cursor);
                if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                    const step = event.key === Qt.Key_Up ? -1 : 1;
                    sidebar.selectRow(Math.max(0, Math.min(tree.count - 1, sidebar.cursor + step)));
                } else if (item && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                    if (item.expandable) item.toggled();
                    else item.clicked();
                } else if (item && item.expandable &&
                        ((item.expanded && event.key === Qt.Key_Left) || (!item.expanded && event.key === Qt.Key_Right))) {
                    item.toggled();
                } else if (!item || !item.openMenu(event)) return;
                event.accepted = true;
            }
            // The handler outlives delegates recreated on folder expansion.
            DragHandler {
                id: dragHandler
                target: null
                acceptedButtons: Qt.LeftButton
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onActiveChanged: {
                    if (active && dragGhost.sourcePath !== "") {
                        const preview = sidebar.Window.window?.pagePreview;
                        if (preview) preview.close();
                        dragGhost.paths = selection.forDrag(dragGhost.sourcePath);
                        dragGhost.Drag.active = true;
                    }
                    else if (dragGhost.Drag.active) dragGhost.Drag.drop();
                    if (!active) dragGhost.sourcePath = "";
                }
            }
            TapHandler {
                onPressedChanged: if (!pressed && !dragHandler.active) dragGhost.sourcePath = ""
            }
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: sections.implicitHeight + ui.s(12)
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            Column {
                id: sections
                width: scroller.width

                // Search results, from the library's full-text index.
                Repeater {
                    id: resultsRepeater
                    model: sidebar.searching && sidebar.library ? sidebar.library.searchResults : null
                    delegate: Item {
                        id: result
                        required property var model
                        width: sections.width
                        height: ui.tallRowHeight + ui.s(4)
                        Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: ui.s(6); anchors.rightMargin: ui.s(6)
                            anchors.topMargin: 1; anchors.bottomMargin: 1
                            radius: ui.radiusSmall
                            color: result.model.url.toString() === sidebar.currentUrl ? ui.selected
                                 : resultMouse.containsMouse ? ui.hover : "transparent"
                        }
                        Column {
                            anchors.left: parent.left; anchors.right: parent.right
                            anchors.leftMargin: ui.s(16); anchors.rightMargin: ui.s(14)
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: ui.s(2)
                            Label {
                                horizontalAlignment: Text.AlignLeft
                                width: parent.width
                                text: result.model.title
                                color: ui.text
                                font.family: ui.uiFont; font.pixelSize: ui.body; font.weight: Font.Medium
                                elide: Text.ElideRight; textFormat: Text.PlainText
                            }
                            Label {
                                horizontalAlignment: Text.AlignLeft
                                width: parent.width
                                text: sidebar.highlighted(result.model.snippet, result.model.matchRanges)
                                color: ui.muted
                                font.family: ui.uiFont; font.pixelSize: ui.caption
                                elide: Text.ElideRight; textFormat: Text.StyledText
                                maximumLineCount: 1
                            }
                        }
                        MouseArea {
                            id: resultMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: sidebar.openAt(result.model.url, result.model.matchStart)
                        }
                    }
                }
                Label {
                    horizontalAlignment: Text.AlignLeft
                    visible: sidebar.searching && sidebar.library !== null && resultsRepeater.count === 0
                    width: sections.width
                    padding: ui.s(16)
                    text: searchField.text === "" ? "path:  tag:  file:  task:  [prop:value]"
                        : sidebar.library && sidebar.library.indexing ? qsTr("Searching…") : qsTr("No notes match")
                    color: ui.muted
                    font.family: ui.uiFont; font.pixelSize: ui.small
                    wrapMode: Text.Wrap
                }

                SectionHeading {
                    ui: sidebar.ui
                    visible: sidebar.filtered
                    text: sidebar.library ? "#" + sidebar.library.currentTag : ""
                    foldable: false
                    actionIcon: "close"
                    actionTooltip: qsTr("Clear tag")
                    onActionClicked: sidebar.library.currentTag = ""
                }
                Repeater {
                    model: sidebar.filtered ? sidebar.library.noteList : null
                    delegate: NoteRow { ui: sidebar.ui }
                }
                SectionHeading {
                    ui: sidebar.ui
                    visible: recentRepeater.count > 0
                    text: qsTr("Recent")
                    open: sidebar.recentOpen
                    onToggled: sidebar.recentOpen = !sidebar.recentOpen
                }
                Repeater {
                    id: recentRepeater
                    model: sidebar.files ? sidebar.recentEntries : []
                    delegate: NoteRow {
                        required property var modelData
                        model: modelData
                        ui: sidebar.ui; iconName: "clock"
                        current: false
                        visible: sidebar.recentOpen
                    }
                }
                SectionHeading {
                    ui: sidebar.ui
                    visible: pinnedRepeater.count > 0 || sidebar.view === "bookmarks"
                    text: qsTr("Bookmarks")
                    open: sidebar.pinnedOpen
                    foldable: sidebar.files
                    onToggled: sidebar.pinnedOpen = !sidebar.pinnedOpen
                }
                Repeater {
                    id: pinnedRepeater
                    model: (sidebar.files || sidebar.view === "bookmarks") && sidebar.library ? sidebar.library.pinned : null
                    delegate: NoteRow {
                        ui: sidebar.ui; iconName: "star"
                        visible: sidebar.pinnedOpen || sidebar.view === "bookmarks"
                        current: sidebar.view === "bookmarks" && model.url.toString() === sidebar.currentUrl
                    }
                }
                SectionHeading {
                    ui: sidebar.ui
                    visible: sidebar.hasFolder && sidebar.files
                    text: qsTr("Files")
                    open: sidebar.foldersOpen
                    onToggled: sidebar.foldersOpen = !sidebar.foldersOpen
                    actions: [
                        { id: "sort", icon: "sort", tooltip: sidebar.descending ? qsTr("Sort A to Z") : qsTr("Sort Z to A") },
                        { id: "note", icon: "plus", tooltip: sidebar.newNoteTip },
                        { id: "folder", icon: "folder-plus", tooltip: qsTr("New folder") }
                    ]
                    onActionTriggered: function(id) {
                        if (id === "sort") sidebar.descending = !sidebar.descending;
                        else sidebar.createRequested(id === "folder");
                    }
                }
                Repeater {
                    id: tree
                    objectName: "fileTree"
                    model: sidebar.foldersOpen && (sidebar.files || (sidebar.searching && !sidebar.library))
                        ? sidebar.treeRows(sidebar.workspace.files) : []
                    delegate: SidebarRow {
                        id: fileRow
                        required property var modelData
                        required property int index
                        objectName: "fileRow:" + modelData.name
                        ui: sidebar.ui
                        width: sections.width
                        visible: !sidebar.searching || sidebar.matchesFilter(modelData)
                        height: visible ? implicitHeight : 0
                        label: modelData.directory ? modelData.name : modelData.name.replace(/\.(md|markdown)$/i, "")
                        depth: modelData.depth
                        indentGuides: true
                        expandable: modelData.directory
                        expanded: modelData.expanded === true
                        detail: modelData.directory && sidebar.counts[modelData.path] !== undefined ? sidebar.counts[modelData.path] : ""
                        readonly property bool chosen: modelData.directory && sidebar.openFolder !== ""
                            && modelData.path === sidebar.workspace.folderPath + "/" + sidebar.openFolder
                        iconName: chosen ? "folder-open" : modelData.directory ? "folder" : modelData.reference || "file"
                        multiSelectable: !modelData.directory
                        marked: selection.items.includes(modelData.path)
                        onToggleSelection: selection.toggle(modelData.path)
                        current: !modelData.directory && modelData.url.toString() === sidebar.currentUrl
                        holdsCurrent: expandable && !expanded && sidebar.currentUrl.startsWith(modelData.url.toString() + "/")
                        keySelected: scroller.activeFocus && sidebar.cursor === index
                        renaming: sidebar.editingPath === modelData.path
                        onRenameAccepted: function(name) {
                            const source = modelData.path;
                            sidebar.editingPath = "";
                            if (expandable) sidebar.library.renameFolder(source, name);
                            else sidebar.library.renameNote(source, name, sidebar.updateLinksOnRename);
                        }
                        onRenameCanceled: sidebar.editingPath = ""
                        dropTarget: folderDrop.containsDrag
                        onToggled: {
                            sidebar.cursor = index;
                            scroller.forceActiveFocus();
                            // Opening a folder makes it the one new notes go in;
                            // closing it hands that to the folder around it.
                            const inside = modelData.path.slice(sidebar.workspace.folderPath.length + 1);
                            if (!expanded) sidebar.folderChosen(inside);
                            else if ((sidebar.openFolder + "/").startsWith(inside + "/"))
                                sidebar.folderChosen(inside.split("/").slice(0, -1).join("/"));
                            sidebar.workspace.toggleFolder(modelData.path);
                        }
                        onClicked: {
                            sidebar.cursor = index;
                            selection.clear();
                            const now = Date.now();
                            const elapsed = now - lastClick;
                            if (current && elapsed > Qt.styleHints.mouseDoubleClickInterval && elapsed < 1200
                                    && sidebar.library && /\.md$/i.test(modelData.path)) {
                                lastClick = 0;
                                sidebar.editingPath = modelData.path;
                            } else {
                                lastClick = now;
                                sidebar.openUrl(modelData.url);
                            }
                        }
                        property double lastClick: 0
                        onPressedAt: function(px, py) {
                            dragGhost.sourcePath = expandable ? "" : modelData.path;
                            dragGhost.label = label;
                        }
                        onContextRequested: function(px, py) { sidebar.context(modelData, fileRow, px, py); }
                        PreviewHover { id: hoverNote; path: fileRow.expandable || fileRow.modelData.reference ? "" : fileRow.modelData.path }
                        ToolTip.visible: hovered && !dragHandler.active && !renaming && !(hoverNote.preview && hoverNote.preview.visible)
                        ToolTip.delay: 700
                        ToolTip.text: modelData.directory ? chosen ? qsTr("New notes go in this folder") : qsTr("Drop a note here to move it into this folder") : modelData.path
                        Timer {
                            interval: 600
                            running: folderDrop.containsDrag && !fileRow.expanded
                            onTriggered: sidebar.workspace.toggleFolder(fileRow.modelData.path)
                        }
                        DropArea {
                            id: folderDrop
                            anchors.fill: parent
                            enabled: fileRow.modelData.directory
                            keys: ["corvus/note"]
                            onDropped: function(drop) {
                                const source = drop.source.sourcePath;
                                const destination = fileRow.modelData.path;
                                drop.acceptProposedAction();
                                // Refreshing the tree destroys this delegate; finish in the sidebar.
                                Qt.callLater(sidebar.moveRequested, source, destination);
                            }
                        }
                    }
                }
                Column {
                    objectName: "emptyVaultLabel"
                    visible: sidebar.files && sidebar.foldersOpen && sidebar.workspace.files.length === 0 && sidebar.hasFolder
                    width: sections.width
                    leftPadding: ui.s(16); rightPadding: ui.s(16); topPadding: ui.s(4)
                    spacing: ui.s(8)
                    Label {
                        width: parent.width - parent.leftPadding - parent.rightPadding
                        horizontalAlignment: Text.AlignLeft
                        text: qsTr("No notes yet.")
                        color: ui.muted
                        font.family: ui.uiFont; font.pixelSize: ui.body
                        wrapMode: Text.Wrap
                    }
                    // A ghost text button, 24 px: 8 px padding, 0.65 text,
                    // 0.08 fill and full ink on hover.
                    AbstractButton {
                        id: firstNote
                        objectName: "emptyVaultNewNote"
                        x: -ui.s(8)
                        height: ui.s(24)
                        width: firstNoteLabel.implicitWidth + ui.s(16)
                        hoverEnabled: true
                        onClicked: sidebar.createRequested(false)
                        background: Rectangle { radius: ui.radiusSmall; color: firstNote.down ? ui.selected : firstNote.hovered ? ui.hover : "transparent" }
                        contentItem: Label {
                            id: firstNoteLabel
                            text: qsTr("New note")
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: firstNote.hovered ? ui.text : ui.muted
                            font.family: ui.uiFont; font.pixelSize: ui.small
                        }
                    }
                }

                SectionHeading {
                    ui: sidebar.ui
                    visible: sidebar.view === "tags"
                    text: qsTr("Tags")
                    open: sidebar.tagsOpen
                    onToggled: sidebar.tagsOpen = !sidebar.tagsOpen
                }
                Repeater {
                    id: tagsRepeater
                    model: sidebar.view === "tags" && sidebar.library ? sidebar.library.tags : null
                    delegate: SidebarRow {
                        required property var model
                        ui: sidebar.ui
                        width: sections.width
                        visible: sidebar.tagsOpen
                        height: visible ? implicitHeight : 0
                        iconName: "hash"
                        label: model.tag.split("/").pop()
                        depth: model.tag.split("/").length - 1
                        indentGuides: true; disclosureColumn: false
                        detail: model.noteCount
                        current: sidebar.library.currentTag === model.tag
                        activeFocusOnTab: true
                        keySelected: activeFocus
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        Keys.onSpacePressed: clicked()
                        Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                        Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                        onClicked: sidebar.showTag(model.tag)
                    }
                }

                Label {
                    visible: (sidebar.view === "tags" && tagsRepeater.count === 0)
                        || (sidebar.view === "bookmarks" && pinnedRepeater.count === 0)
                    width: sections.width
                    padding: ui.s(16)
                    text: sidebar.view === "tags" ? qsTr("Add #tags to your notes to find them here.")
                        : qsTr("Right-click a note to bookmark it.")
                    color: ui.muted
                    font.family: ui.uiFont; font.pixelSize: ui.small
                    wrapMode: Text.Wrap
                }
            }
        }
        Item {
            visible: sidebar.hasFolder
            Layout.fillWidth: true
            Layout.preferredHeight: ui.statusHeight
            Rectangle { width: parent.width; height: 1; color: ui.hairline }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: ui.s(8); anchors.rightMargin: ui.s(8)
                spacing: ui.s(6)
                SideButton {
                    objectName: "settingsButton"
                    visible: !sidebar.railed
                    iconName: "settings"; tooltip: qsTr("Settings (Ctrl+,)")
                    onClicked: sidebar.settingsRequested()
                }
                Label {
                    objectName: "noteCountLabel"
                    Layout.fillWidth: true
                    Layout.leftMargin: sidebar.railed ? ui.s(4) : 0
                    font.features: ui.tabularNumbers
                    color: ui.muted; font.family: ui.uiFont; font.pixelSize: ui.caption
                    text: sidebar.library ? qsTr("%Ln notes", "", sidebar.library.noteCount) : ""
                    elide: Text.ElideRight
                }
                SideButton {
                    id: syncButton
                    objectName: "syncButton"
                    visible: !sidebar.railed
                    readonly property string state: sidebar.sync ? sidebar.sync.state : "off"
                    iconName: state === "off" ? "cloud" : state === "syncing" ? "sync"
                            : state === "offline" || state === "error" ? "cloud-off" : "cloud"
                    iconColor: state === "error" ? ui.danger : state === "off" ? ui.muted
                             : state === "pending" || state === "offline" ? "#d8a23a" : ui.accent
                    tooltip: state === "off" ? qsTr("Sync: back up this vault to GitHub")
                           : state === "syncing" ? qsTr("Syncing…")
                           : state === "pending" ? qsTr("Sync: changes waiting")
                           : state === "offline" ? qsTr("Sync: offline, changes kept")
                           : state === "error" ? qsTr("Sync: %1").arg(sidebar.sync.message)
                           : qsTr("Sync: backed up")
                    RotationAnimator on rotation {
                        from: 0; to: -360; duration: 1100; loops: Animation.Infinite
                        running: syncButton.state === "syncing"
                        onRunningChanged: if (!running) syncButton.rotation = 0
                    }
                    onClicked: sidebar.syncRequested()
                }
                SideButton {
                    id: dailyButton
                    objectName: "dailyNoteButton"
                    visible: sidebar.library !== null
                    iconName: "calendar"; tooltip: qsTr("Calendar · Today (Ctrl+Shift+D)")
                    onClicked: sidebar.openCalendar()
                }
            }
            Timer {
                id: busyDelay
                interval: 400
                property bool indexing: sidebar.library !== null && sidebar.library.indexing
                onIndexingChanged: {
                    if (indexing) restart();
                    else { stop(); busy.visible = false; }
                }
                onTriggered: busy.visible = indexing
            }
            ProgressBar {
                id: busy
                visible: false; indeterminate: visible
                anchors.bottom: parent.bottom; width: parent.width; height: ui.s(4)
            }
        }
    }
    component SideButton: OutlineIconButton {
        iconColor: sidebar.ui.text; iconSize: sidebar.ui.iconSize
        implicitWidth: sidebar.ui.iconButton; implicitHeight: sidebar.ui.iconButton
        fillScale: sidebar.ui.light ? 0.7 : 1
        radius: sidebar.ui.radiusSmall
    }

    // A note from one of the library's lists: its title, with the folder it
    // lives in as a muted detail.
    component PreviewHover: HoverHandler {
        required property string path
        readonly property var preview: sidebar.Window.window ? sidebar.Window.window.pagePreview : null
        onPointChanged: {
            if (!preview || !hovered || !path) return;
            // Ctrl-click selects files. Do not cover the next row with
            // an instant preview while the user is building a selection.
            if ((point.modifiers & Qt.ControlModifier) || selection.items.length || dragHandler.active)
                preview.leave(parent);
            else preview.track(parent, point.position.x, point.position.y, path, 0, point.modifiers, 600);
        }
        onHoveredChanged: if (preview && !hovered) preview.leave(parent)
    }

    component NoteRow: SidebarRow {
        id: noteRow
        PreviewHover { path: noteRow.model.path }
        required property var model
        width: sections.width
        height: visible ? implicitHeight : 0
        label: model.title
        detail: model.folder
        iconName: "file"
        current: model.url.toString() === sidebar.currentUrl
        multiSelectable: true
        marked: selection.items.includes(model.path)
        onToggleSelection: selection.toggle(model.path)
        onPressedAt: {
            dragGhost.sourcePath = model.path;
            dragGhost.label = label;
        }
        onClicked: { selection.clear(); sidebar.openUrl(model.url); }
        onContextRequested: function(px, py) {
            sidebar.context({ path: model.path, url: model.url, name: model.fileName }, noteRow, px, py);
        }
    }

    Item {
        id: dragGhost
        property var paths: []
        function finishDrop() { selection.clear(); }
        property string sourcePath
        property string label
        visible: Drag.active
        parent: Overlay.overlay
        readonly property point pointer: scroller.mapToItem(parent, dragHandler.centroid.position.x, dragHandler.centroid.position.y)
        x: pointer.x
        y: pointer.y
        z: 1000
        width: ghostLabel.implicitWidth + ui.s(24)
        height: ui.rowHeight
        Drag.source: dragGhost
        // A multiple selection must never move just one file on disk.
        Drag.keys: paths.length > 1 ? ["corvus/files"] : ["corvus/note"]
        Drag.supportedActions: Qt.MoveAction
        Drag.proposedAction: Qt.MoveAction
        Rectangle { anchors.fill: parent; radius: ui.radiusSmall; color: ui.floating; border.color: ui.outline }
        Label {
            id: ghostLabel
            anchors.centerIn: parent
            text: dragGhost.paths.length > 1 ? qsTr("%n notes", "", dragGhost.paths.length) : dragGhost.label
            textFormat: Text.PlainText
            color: ui.text
            font.family: ui.uiFont; font.pixelSize: ui.small
        }
    }

    IslandMenu {

        ui: sidebar.ui
        id: vaultMenu
        width: Math.max(sidebar.width, ui.s(260))
        Instantiator {
            model: sidebar.library ? sidebar.library.recentVaults : []
            delegate: IslandMenuItem {
                ui: sidebar.ui
                required property string modelData
                text: modelData
                enabled: modelData !== sidebar.workspace.folderPath
                onTriggered: sidebar.workspace.folder = "file://" + modelData.split("/").map(encodeURIComponent).join("/")
            }
            onObjectAdded: function(index, item) { vaultMenu.insertItem(index, item); }
            onObjectRemoved: function(index, item) { vaultMenu.removeItem(item); }
        }
        IslandMenuSeparator { ui: sidebar.ui }
        IslandMenuItem { iconName: "folder-open"; text: qsTr("Open folder…"); onTriggered: sidebar.chooseFolder() }
        IslandMenuItem {
            iconName: "window"
            text: qsTr("Reveal in files")
            enabled: sidebar.library !== null
            onTriggered: sidebar.library.revealInFiles(sidebar.workspace.folderPath)
        }
    }

    function context(entry, anchor, px, py) {
        if (!library) return;
        fileMenu.entry = entry;
        fileMenu.popup(anchor, px, py);
    }
    IslandMenu {
        ui: sidebar.ui
        id: fileMenu
        property var entry: ({ path: "", name: "" })
        readonly property bool folder: entry.directory === true
        readonly property bool note: !folder && /\.md$/i.test(entry.path)
        readonly property bool marked: folder ? sidebar.workspace.bookmarks.some(
            item => item.type === "folder" && item.absolutePath === entry.path) : sidebar.bookmarked[entry.path] === true
        width: ui.s(224)
        function ask(mode) {
            actionDialog.mode = mode;
            actionDialog.path = entry.path;
            actionDialog.initialText = mode === "rename" ? entry.name.replace(/\.md$/i, "") : "";
            actionDialog.open();
        }
        IslandMenuItem {
            iconName: fileMenu.folder ? "file-plus" : "plus"
            text: fileMenu.folder ? qsTr("New note") : fileMenu.entry.reference ? qsTr("Open beside") : qsTr("Open in new tab")
            onTriggered: {
                if (fileMenu.folder) fileMenu.ask("note");
                else if (fileMenu.entry.reference) sidebar.workspace.openReference(fileMenu.entry.url);
                else sidebar.workspace.newTab(fileMenu.entry.url);
            }
        }
        IslandMenuItem {
            iconName: fileMenu.folder ? "folder-plus" : "folder"
            text: fileMenu.folder ? qsTr("New folder") : qsTr("Move to…")
            enabled: fileMenu.folder || fileMenu.note
            onTriggered: fileMenu.ask(fileMenu.folder ? "folder" : "move")
        }
        IslandMenuItem {
            iconName: "edit"
            text: qsTr("Rename…")
            enabled: fileMenu.folder || fileMenu.note
            onTriggered: {
                const path = fileMenu.entry.path;
                if (sidebar.files && sidebar.foldersOpen) {
                    for (let i = 0; i < tree.count; ++i) {
                        if (tree.itemAt(i).modelData.path !== path) continue;
                        sidebar.selectRow(i);
                        fileMenu.close();
                        Qt.callLater(function() { sidebar.editingPath = path; });
                        return;
                    }
                }
                fileMenu.ask("rename");
            }
        }
        IslandMenuItem {
            visible: fileMenu.note || fileMenu.folder
            height: visible ? implicitHeight : 0
            iconName: "star"
            text: fileMenu.marked ? qsTr("Remove bookmark") : qsTr("Bookmark")
            onTriggered: {
                if (fileMenu.note) sidebar.library.setPinned(fileMenu.entry.path, !fileMenu.marked);
                else if (!fileMenu.marked) sidebar.workspace.addBookmark("folder", fileMenu.entry.path);
                else sidebar.workspace.removeBookmark(sidebar.workspace.bookmarks.findIndex(
                    item => item.type === "folder" && item.absolutePath === fileMenu.entry.path));
            }
        }
        IslandMenuItem {
            visible: fileMenu.note
            height: visible ? implicitHeight : 0
            iconName: "link"
            text: qsTr("Copy link")
            onTriggered: sidebar.library.copyLink(fileMenu.entry.path)
        }
        IslandMenuItem {
            iconName: "window"
            text: qsTr("Reveal in files")
            onTriggered: sidebar.library.revealInFiles(fileMenu.entry.path)
        }
        IslandMenuSeparator { ui: sidebar.ui }
        IslandMenuItem {
            enabled: fileMenu.folder || fileMenu.note
            iconName: "trash"
            text: qsTr("Move to trash…")
            danger: true
            onTriggered: {
                trash.entry = fileMenu.entry;
                // A folder always asks; a note only when Settings says so.
                if (sidebar.confirmTrash || fileMenu.entry.directory) trash.open();
                else trash.confirmed();
            }
        }
    }
    NoteDialog {
        id: actionDialog
        parent: Overlay.overlay
        ui: sidebar.ui
        containerHeight: sidebar.height
        containerWidth: sidebar.Window.window ? sidebar.Window.window.width : 1280
        property string mode
        property string path
        title: mode === "folder" ? qsTr("New folder") : mode === "note" ? qsTr("New note")
             : mode === "move" ? qsTr("Move to…") : qsTr("Rename note")
        hint: mode === "move" ? qsTr("Enter a folder path, or . for the top level.")
            : mode === "rename" ? qsTr("Links to it in other notes are updated too.") : path
        acceptText: mode === "move" ? qsTr("Move") : mode === "rename" ? qsTr("Rename") : qsTr("Create")
        onAcceptedText: function(value) {
            if (mode === "folder") sidebar.library.createFolder(path, value);
            else if (mode === "note") sidebar.library.createNote(path, value);
            else if (mode === "move") sidebar.moveRequested(path, value);
            else sidebar.library.renameNote(path, value, sidebar.updateLinksOnRename);
        }
    }
    ConfirmDialog {
        id: trash
        parent: Overlay.overlay
        ui: sidebar.ui
        containerHeight: sidebar.height
        containerWidth: sidebar.Window.window ? sidebar.Window.window.width : 1280
        property var entry: ({ name: "" })
        title: entry.directory ? qsTr("Move folder and contents to trash?") : qsTr("Move note to trash?")
        message: qsTr("“%1” goes to the desktop's trash, where you can restore it.").arg(entry.name)
        acceptText: qsTr("Move to trash")
        destructive: true
        onConfirmed: {
            if (entry.directory) sidebar.library.trashFolder(entry.path);
            else sidebar.library.trashNote(entry.path);
        }
    }
}
