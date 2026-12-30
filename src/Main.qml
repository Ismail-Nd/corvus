import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import QtQuick.Window
import Corvus.Editor 1.0

ApplicationWindow {
    id: window
    width: 1280
    height: 820
    minimumWidth: 720
    minimumHeight: 520
    visible: true
    readonly property var workspace: backend.workspace()
    readonly property var current: workspace.activeBackend || backend
    // The notes library, when the backend provides one: search, tags,
    // backlinks, pinned and recent notes. Everything works without it.
    readonly property var library: typeof notes !== "undefined" ? notes : null
    property var graphDocument: null
    property string graphPath: ""
    readonly property bool graphActive: current === graphDocument
    function openGraph() {
        if (!graphActive && library.currentPath) graphPath = library.currentPath;
        for (let i = 0; i < documents.count; ++i) {
            const pane = documents.itemAt(i);
            if (pane && pane.backend === graphDocument) {
                workspace.activeIndex = i;
                pane.focusEditor();
                return;
            }
        }
        workspace.newTab();
        graphDocument = workspace.activeBackend;
    }
    readonly property alias paneContainer: documents
    readonly property var activePane: documents.count > 0 ? documents.itemAt(workspace.activeIndex) : null
    readonly property var visiblePdf: {
        for (const pane of workspace.panes) {
            const item = documents.itemAt(pane.active);
            if (item && item.referenceKind === "pdf" && item.ready) return item;
        }
        return null;
    }
    readonly property bool homeActive: !!(activePane && activePane.referenceKind === "home")
    function homeTag(tag) { showSidebar(); sidebar.showTag(tag); }
    function searchVault(query) { showSidebar(); sidebar.restoreSearch({ query: query }); }
    readonly property bool referenceActive: !!(activePane && activePane.referenceKind)
    readonly property color pageColor: theme.background
    readonly property color textColor: theme.foreground
    readonly property color accentColor: theme.accent
    // The sidebar, inspector and typewriter scrolling come back as they were
    // left; focus mode always starts off, so the window never opens bare.
    property bool sidebarVisible: backend.uiState("sidebarVisible", true)
    property bool inspectorVisible: backend.uiState("inspectorVisible", false)
    property bool noteListVisible: backend.uiState("noteListVisible", false)
    onNoteListVisibleChanged: backend.setUiState("noteListVisible", noteListVisible)
    property bool focusMode: false
    onFocusModeChanged: if (focusMode) closeOverlays()
    // Focus mode fades the chrome out (EXIT 150 ms) before it leaves the
    // layout, and back in when it ends. `focusDimming` is what stays lit:
    // "paragraph", "sentence" or "off" (FocusOverlay).
    property real chromeOpacity: focusMode ? 0 : 1
    Behavior on chromeOpacity { NumberAnimation { duration: window.focusMode ? theme.exitDuration : theme.enterDuration; easing.type: Easing.OutCubic } }
    readonly property bool chromeHidden: focusMode && chromeOpacity === 0
    property string focusDimming: backend.uiState("focusDimming", "paragraph")
    onFocusDimmingChanged: backend.setUiState("focusDimming", focusDimming)
    function cycleFocusDimming() { focusDimming = focusDimming === "paragraph" ? "sentence" : focusDimming === "sentence" ? "off" : "paragraph"; }
    // The writing goal and its progress, for the dock and the HUD.
    readonly property var goals: statsPopover
    property bool typewriterMode: backend.uiState("typewriterMode", false)
    onSidebarVisibleChanged: backend.setUiState("sidebarVisible", sidebarVisible)
    onInspectorVisibleChanged: backend.setUiState("inspectorVisible", inspectorVisible)
    onTypewriterModeChanged: backend.setUiState("typewriterMode", typewriterMode)
    property string viewMode: backend.uiState("viewMode", "live")
    onViewModeChanged: backend.setUiState("viewMode", viewMode)
    property int sidebarSize: backend.uiState("sidebarWidth", theme.sidebarWidth)
    property var visits: []
    property int visit: -1
    function rememberVisit() {
        if (!current || closingAll) return;
        const url = current.fileUrl.toString();
        if (url) graphPath = decodeURIComponent(url.replace(/^file:\/\//, ""));
        if (!url || visits[visit] === url) return;
        visits = visits.slice(0, visit + 1).concat([url]).slice(-100);
        visit = visits.length - 1;
    }
    function navigate(delta) {
        const target = visit + delta;
        if (target < 0 || target >= visits.length) return;
        visit = target;
        workspace.openFile(visits[target]);
    }
    // Whichever document is current and whenever its address arrives (a
    // note opened into a fresh tab gets it after the tab becomes current),
    // the binding sees it.
    readonly property string currentUrl: current ? current.fileUrl.toString() : ""
    onCurrentUrlChanged: {
        rememberVisit();
        const path = decodeURIComponent(currentUrl.replace(/^file:\/\//, ""));
        if (inVault(path)) openFolder = settingsStore.vaultRelative(path).split("/").slice(0, -1).join("/");
    }
    // The folder being worked in, relative to the vault: the one last clicked
    // in the sidebar, or the open note's. New notes go there.
    property string openFolder: ""
    readonly property string newFolderName: settingsStore.newNoteFolderPath().split("/").pop()
    function inVault(path) { return workspace.folderPath !== "" && path.startsWith(workspace.folderPath + "/"); }
    Binding { target: window.workspace; property: "newNoteFolder"; value: settingsStore.newNoteFolderPath() }
    Connections {
        target: window.workspace
        function onFolderChanged() { window.openFolder = ""; }
    }
    // Responsive (spec §4): under 1000 px, or when the editor would drop
    // under 480 px, the right panel floats over the editor; under 820 px the
    // sidebar does too. Floating, they open from their toggle and close on
    // Esc, a click outside, or when a note is chosen, and their docked state
    // is kept for when the window widens again.
    readonly property bool sidebarFloats: width < theme.s(820)
    readonly property int sideWidth: Math.min(Math.max(theme.s(200), sidebarSize), width * (sidebarFloats ? 0.5 : 0.36))
    // The icon rail stays at the window's edge, open sidebar or not.
    readonly property bool railShown: !chromeHidden && !focusMode && workspace.folderPath !== ""
    readonly property int railWidth: theme.s(48)
    readonly property int sidebarInlineWidth: (railShown ? railWidth + theme.islandGap : 0)
        + (sidebarFloats || !sidebarVisible || chromeHidden ? 0 : sideWidth + theme.islandGap)
    readonly property int listWidth: theme.s(248)
    readonly property int deskWidth: width - 2 * theme.islandGap - sidebarInlineWidth
    readonly property bool listFloats: sidebarFloats || deskWidth - listWidth - theme.islandGap < theme.s(480)
    property bool listOverlayOpen: false
    readonly property bool listShown: !!library && sidebarShown && (listFloats ? listOverlayOpen : noteListVisible)
    readonly property int listInlineWidth: listShown && !listFloats ? listWidth + theme.islandGap : 0
    readonly property bool panelFloats: width < theme.s(1000)
        || deskWidth - listInlineWidth - theme.inspectorWidth - theme.islandGap < theme.s(480)
    onListFloatsChanged: listOverlayOpen = false
    onSidebarShownChanged: if (!sidebarShown) listOverlayOpen = false
    function toggleNoteList() {
        if (listFloats) { panelOverlayOpen = false; listOverlayOpen = !listOverlayOpen; }
        else noteListVisible = !noteListVisible;
    }
    property bool sidebarOverlayOpen: false
    property bool panelOverlayOpen: false
    readonly property bool sidebarShown: !chromeHidden && (sidebarFloats ? sidebarOverlayOpen : sidebarVisible)
    readonly property bool panelShown: !homeActive && !chromeHidden && (panelFloats ? panelOverlayOpen : inspectorVisible)
    onSidebarFloatsChanged: sidebarOverlayOpen = false
    // The sidebar and right panel slide open and shut rather than jump:
    // 0 is closed, 1 is open. Docked, the editor narrows along with them.
    property real sideReveal: sidebarShown ? 1 : 0
    Behavior on sideReveal { NumberAnimation { duration: window.sidebarShown ? theme.enterDuration : theme.exitDuration; easing.type: Easing.OutCubic } }
    property real panelReveal: panelShown ? 1 : 0
    Behavior on panelReveal { NumberAnimation { duration: window.panelShown ? theme.enterDuration : theme.exitDuration; easing.type: Easing.OutCubic } }
    onPanelFloatsChanged: panelOverlayOpen = false
    function toggleSidebar() {
        focusMode = false;
        if (sidebarFloats) { panelOverlayOpen = false; sidebarOverlayOpen = !sidebarOverlayOpen; }
        else sidebarVisible = !sidebarVisible;
    }
    function toggleInspector() {
        focusMode = false;
        listOverlayOpen = false;
        if (panelFloats) { sidebarOverlayOpen = false; panelOverlayOpen = !panelOverlayOpen; }
        else inspectorVisible = !inspectorVisible;
    }
    function showSidebar() {
        focusMode = false;
        if (sidebarFloats) { panelOverlayOpen = false; sidebarOverlayOpen = true; }
        else sidebarVisible = true;
    }
    function showInspector() {
        focusMode = false;
        listOverlayOpen = false;
        if (panelFloats) { sidebarOverlayOpen = false; panelOverlayOpen = true; }
        else inspectorVisible = true;
    }
    function closeOverlays() { sidebarOverlayOpen = false; panelOverlayOpen = false; listOverlayOpen = false; }
    readonly property string panelTab: inspector.tab
    function showPanelTab(tab) {
        if (panelShown && inspector.tab === tab) toggleInspector();
        else { inspector.showTab(tab); showInspector(); }
    }
    function revealFolder(path) { showSidebar(); sidebar.revealFolder(path); }
    function toggleStats() { statsPopover.opened ? statsPopover.close() : statsPopover.open(); }
    function showNoteMenu(anchor) {
        // Its height is only known once it is open, so it follows its own size up
        // from the button rather than being placed once.
        const p = anchor.mapToItem(actionsMenu.parent, anchor.width, 0);
        actionsMenu.open();
        actionsMenu.x = Qt.binding(() => Math.max(theme.gap8, p.x - actionsMenu.width));
        actionsMenu.y = Qt.binding(() => Math.max(theme.gap8, p.y - actionsMenu.height - theme.gap12));
    }
    function closeTab(index) { closingAll = false; requestTabClose(index); }
    property bool closingAll: false
    property bool closeConfirmed: false
    title: (current.modified ? "* " : "") + current.fileName + " — Corvus"
    color: theme.deskColor
    background: Image {
        source: theme.grain ? theme.appearance.grainTile() : ""
        fillMode: Image.Tile
        opacity: theme.windowAlpha
    }
    Material.theme: theme.dark ? Material.Dark : Material.Light
    Material.accent: accentColor
    Material.background: pageColor
    Material.foreground: textColor

    UiTokens {
        id: theme
        textScale: backend.desktopTextScale * appearance.interfaceSize / 100
        windowRadius: backend.themeRadius !== undefined ? backend.themeRadius : 0
        systemFont: typeof systemFontFamily !== "undefined" ? systemFontFamily : ""
    }

    // Every icon's name shows in the one shared tooltip. Its text is light in
    // either theme, so its fill is dark, and solid, so no icon shows through.
    Component { id: tipFill; Rectangle { color: theme.dark ? theme.floating : "#2b2b2b"; radius: theme.gap6; border.color: theme.outline } }
    function dressTips() {
        const tip = body.ToolTip.toolTip;
        tip.background = tipFill.createObject(body);
        tip.font.family = Qt.binding(() => theme.uiFont);
        tip.font.pixelSize = Qt.binding(() => theme.small);
    }

    function toggleFullScreen() {
        visibility = visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen;
    }
    function requestTabClose(index) {
        workspace.activeIndex = index;
        const pane = documents.itemAt(index);
        if (pane) pane.requestClose();
    }
    function moveNote(source, destination) {
        if (library) library.moveNote(source, destination);
        else if (!workspace.moveFile(source, destination)) errorDialog.show(workspace.status);
    }
    function finishTabClose(index) {
        workspace.removeTab(index);
        if (closingAll) Qt.callLater(closeNext);
        else if (workspace.rowCount() === 0) workspace.newTab();
    }
    function closeNext() {
        if (workspace.rowCount() === 0) {
            closeConfirmed = true;
            close();
        } else requestTabClose(0);
    }
    // Opening a search result lands on its match once the note is showing,
    // which may be a moment later when it opens in a new tab.
    property var pendingJump: null
    // `length` > 0 also selects that many characters (a search hit), and
    // `newTab` opens the note in a tab of its own even when it is open.
    function bufferFor(url) {
        for (let i = 0; i < documents.count; ++i) {
            const pane = documents.itemAt(i)
            if (pane && pane.textEdit && pane.backend.fileUrl.toString() === url.toString())
                return pane.textEdit.text
        }
        return null
    }
    function openAt(url, position, length, newTab) {
        pendingJump = { url: url.toString(), position: position, length: length || 0 };
        if (newTab) workspace.newTab(url);
        else workspace.openFile(url);
        Qt.callLater(applyPendingJump);
    }
    function applyPendingJump() {
        if (!pendingJump || !activePane || current.fileUrl.toString() !== pendingJump.url) return;
        const position = pendingJump.position;
        const length = pendingJump.length;
        pendingJump = null;
        activePane.jumpTo(position, length);
    }
    Connections {
        target: window.current
        function onFileUrlChanged() { Qt.callLater(window.applyPendingJump); }
    }
    property int activationOrder: 0
    onActivePaneChanged: {
        if (activePane && activePane.textEdit) activePane.lastActive = ++activationOrder;
        Qt.callLater(applyPendingJump);
    }
    onReferenceActiveChanged: if (activePane) activePane.focusEditor()

    readonly property alias pagePreview: preview
    HoverPreview { id: preview; host: window; ui: theme }
    // Corvus Sync: the vault backed up to, and merged with, a GitHub repository.
    readonly property alias sidebarView: sidebar
    readonly property alias commandRegistry: registry
    readonly property alias vaultSync: syncEngine
    VaultSync {
        id: syncEngine
        root: window.library ? window.library.rootPath : ""
        onNotify: text => window.showToast(text)
        onRestored: path => { window.workspace.folder = "file://" + path; }
    }
    readonly property alias webLinkCard: webCard
    WebLinkCard { id: webCard; host: window; ui: theme }

    function openPdf(link) {
        if (!link.exists) {
            showToast(qsTr("PDF not found: %1").arg(link.name));
            return;
        }
        preview.close();
        workspace.openReference(link.url);
        if (referenceActive && link.page && link.end > link.start) activePane.goToPassage(link.page, link.start, link.end);
        else if (referenceActive && link.page) activePane.goToPage(link.page);
    }
    function showToast(text, undoFn) { toast.show(text, undoFn); }
    // What the document reports goes to a toast, except the routine news the
    // status bar already shows: opening, saving, a new file, unsaved changes.
    Connections {
        target: window.current
        function onStatusChanged() {
            const status = window.current.status;
            const name = window.current.fileName;
            if (status === "" || status === qsTr("Unsaved") || status === qsTr("Opened %1").arg(name)
                    || status === qsTr("Saved %1").arg(name) || status === qsTr("New file %1").arg(name))
                return;
            window.showToast(status);
        }
    }

    function focusEditor(reason) {
        if (activePane) activePane.focusEditor(reason);
    }
    // Where the keyboard was in the window itself, for when a sheet closes.
    property Item lastFocus: null
    onActiveFocusItemChanged: {
        for (const area of [sidebarIsland, noteList, rightIsland, documents])
            if (within(activeFocusItem, area)) lastFocus = activeFocusItem;
        // The tab whose note has the keyboard is the active one. In a split a
        // click lands on the other pane's editor before any handler around it
        // sees the press, so commands, the status bar and the panel would
        // otherwise keep acting on the pane that was active before.
        if (within(activeFocusItem, documents)) Qt.callLater(followFocus);
    }
    function followFocus() {
        if (!within(activeFocusItem, documents)) return;
        for (let i = 0; i < documents.count; ++i) {
            const pane = documents.itemAt(i);
            if (pane && pane.visible && i !== workspace.activeIndex && within(activeFocusItem, pane)) {
                workspace.activeIndex = i;
                return;
            }
        }
    }
    function within(item, area) {
        while (item && item !== area) item = item.parent;
        return !!item;
    }
    // A sheet closed without a choice gives the keyboard back to the side it
    // came from; anything else goes on in the note.
    function returnFocus() {
        const item = lastFocus;
        if (item && item.visible && !within(item, documents)) item.forceActiveFocus(Qt.PopupFocusReason);
        else focusEditor();
    }
    // F6: the note, the sidebar, the note list, the inspector, and the toast
    // while it has something to press.
    function cycleArea(step) {
        const areas = [documents, sidebarIsland, noteList, rightIsland].filter(area => area.visible);
        let at = areas.findIndex(area => within(activeFocusItem, area));
        if (toast.visible && toast.undoFn) {
            if (!toast.holding) { toast.takeFocus(); return; }
            at = step > 0 ? -1 : 0;
        }
        for (let i = 1; i <= areas.length; ++i) {
            const area = areas[((at < 0 && step < 0 ? 0 : at) + step * i + areas.length * 2) % areas.length];
            if (area === documents) { focusEditor(Qt.TabFocusReason); return; }
            if (area === sidebarIsland && sidebar.focusTree()) return;
            const item = area.nextItemInFocusChain(true);
            if (item && within(item, area)) { item.forceActiveFocus(Qt.TabFocusReason); return; }
        }
    }
    function createNote(title) {
        if (library) library.createNote(settingsStore.newNoteFolderPath(), title);
        else if (!workspace.createEntry(title, false)) errorDialog.show(workspace.status);
    }
    function runCommand(id) {
        if (id.startsWith("insert-")) {
            if (activePane) activePane.insertBlock(id.slice(7));
            return;
        }
        switch (id) {
        case "switch": commandSheet.show("notes"); break;
        case "palette": commandSheet.show("commands"); break;
        case "toggle-source": viewMode = viewMode === "live" ? "source" : "live"; break;
        case "read": viewMode = viewMode === "read" ? "live" : "read"; break;
        case "back": navigate(-1); break;
        case "forward": navigate(1); break;
        case "new-template": activePane.chooseTemplate(activePane.textEdit.cursorPosition, activePane.textEdit.cursorPosition, true); break;
        case "new-note": createDialog.directory = false; createDialog.open(); break;
        case "new-folder": createDialog.directory = true; createDialog.open(); break;
        case "home": closeOverlays(); workspace.openHome(); break;
        case "new-tab": workspace.newTab(); break;
        case "daily-settings": settingsSheet.show("daily"); break;
        case "calendar": sidebar.openCalendar(); break;
        case "daily": if (library) library.openDailyNote(); break;
        case "set-source": if (referenceActive) activePane.setSource(); break;
        case "reference": referenceDialog.open(); break;
        case "open": current.openDialog(); break;
        case "save": if (activePane && activePane.draft) activePane.settleTitle(true); else current.save(); break;
        case "save-as": current.saveAsDialog(); break;
        case "close-tab": closingAll = false; requestTabClose(workspace.activeIndex); break;
        case "choose-folder": folderDialog.open(); break;
        case "search-pdf": {
            if (!visiblePdf || !activePane.textEdit) break;
            const query = activePane.textEdit.selectedText;
            const pdf = visiblePdf;
            pdf.activate();
            pdf.openSearch(query);
            break;
        }
        case "find": if (activePane) activePane.openSearch(false); break;
        case "replace": if (activePane) activePane.openSearch(true); break;
        case "search-notes": showSidebar(); Qt.callLater(sidebar.focusSearch); break;
        case "sidebar": toggleSidebar(); break;
        case "inspector": toggleInspector(); break;
        case "focus": focusMode = !focusMode; break;
        case "typewriter": typewriterMode = !typewriterMode; break;
        case "fullscreen": toggleFullScreen(); break;
        case "bookmarks": showSidebar(); sidebar.activate("bookmarks"); break;
        case "bookmark-heading": {
            const pos = activePane.textEdit.cursorPosition;
            const heading = current.outline.filter(h => h.position <= pos).pop();
            if (heading) workspace.addBookmark("file", library.currentPath, heading.title);
            else showToast(qsTr("Move the cursor under a heading first."));
            break;
        }
        case "bookmark-search":
            if (typeof vault !== "undefined" && vault.searchQuery)
                workspace.addBookmark("search", vault.searchQuery, "", vault.searchCaseSensitive, vault.searchRegex);
            else if (library.searchQuery) workspace.addBookmark("search", library.searchQuery);
            else { showSidebar(); sidebar.focusSearch(); }
            break;
        case "pin": if (library && library.currentPath !== "") library.setPinned(library.currentPath, !library.currentPinned); break;
        case "rename": if (sidebar.visible && sidebar.beginRename()) break;
            if (library && library.currentPath !== "") renameDialog.ask(library.currentPath, current.fileName.replace(/\.(md|markdown)$/i, "")); break;
        case "trash": if (library && library.currentPath !== "") {
                if (settingsStore.confirmTrash) trashDialog.ask(library.currentPath, current.fileName);
                else library.trashNote(library.currentPath);
            } break;
        case "export-html": exportDialog.ask("html"); break;
        case "export-pdf": exportDialog.ask("pdf"); break;
        case "print": current.printDocument(); break;
        case "copy-html": current.copyAsHtml(); break;
        case "font": settingsSheet.show("editor"); break;
        case "settings": settingsSheet.show(); break;
        case "appearance": settingsSheet.show("appearance"); break;
        case "sync-settings": settingsSheet.show("sync"); break;
        case "sync-now": if (vaultSync.enabled) vaultSync.syncNow(); else settingsSheet.show("sync"); break;
        case "bigger": if (referenceActive) activePane.zoom(id); else if (graphActive) activePane.zoomGraph(1.25); else current.increaseTextSize(); break;
        case "smaller": if (referenceActive) activePane.zoom(id); else if (graphActive) activePane.zoomGraph(0.8); else current.decreaseTextSize(); break;
        case "reset-size": if (referenceActive) activePane.zoom(id); else if (graphActive) activePane.zoomGraph(0); else current.resetTextSize(); break;
        case "new-window": backend.newWindow(); break;
        case "shortcuts": if (activePane) activePane.showShortcuts(); break;
        case "quit": window.close(); break;
        }
    }
    readonly property alias composer: composerDialog
    ComposerDialog { id: composerDialog; host: window; ui: theme }
    CommandRegistry { id: registry; host: window; bindMainKeys: true; bindPaneKeys: true }
    // What Settings edits (src/SettingsStore.qml), for the panes and views.
    SettingsStore { id: settingsStore; host: window; registry: registry }
    readonly property var settings: settingsStore
    readonly property string attachmentsFolder: settingsStore.attachmentsFolder
    readonly property var commands: registry.entries

    onClosing: function(event) {
        if (closeConfirmed) return;
        event.accepted = false;
        documents.saveReferences();
        workspace.saveSession();
        closingAll = true;
        closeNext();
    }
    Shortcut {
        sequence: "Escape"
        enabled: !preview.visible && (window.sidebarOverlayOpen || window.listOverlayOpen || window.panelOverlayOpen)
        onActivated: { window.closeOverlays(); window.focusEditor(); }
    }
    Shortcut {
        // Esc leaves focus mode only when nothing nearer to the writer, the
        // find bar or a popup, would take it.
        sequence: "Escape"
        enabled: !preview.visible && window.focusMode && !(window.activePane && window.activePane.searchOpen)
        onActivated: window.focusMode = false
    }

    Dialogs.FileDialog {
        id: referenceDialog
        title: qsTr("Open reference beside…")
        nameFilters: [qsTr("PDFs and images (*.pdf *.png *.jpg *.jpeg *.webp *.gif *.svg)")]
        onAccepted: workspace.openReference(selectedFile)
    }
    Dialogs.FolderDialog {
        id: folderDialog
        title: qsTr("Choose your notes folder")
        currentFolder: workspace.folder
        onAccepted: workspace.folder = selectedFolder
    }
    Dialogs.FileDialog {
        id: exportDialog
        property string format: "html"
        function ask(kind) {
            format = kind;
            const base = window.current.fileName.replace(/\.(md|markdown)$/i, "");
            selectedFile = "file://" + (window.library && window.library.currentPath !== ""
                ? window.library.currentPath.replace(/\.(md|markdown)$/i, "") : base) + "." + kind;
            open();
        }
        title: format === "pdf" ? qsTr("Export as PDF") : qsTr("Export as HTML")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: format === "pdf" ? [qsTr("PDF files (*.pdf)")] : [qsTr("HTML files (*.html)")]
        onAccepted: {
            if (format === "pdf") window.library.exportPdf(selectedFile.toString());
            else window.library.exportHtml(selectedFile.toString());
        }
    }

    function createWithTemplate(path) { fromTemplate.source = path; fromTemplate.open(); }
    NoteDialog {
        id: fromTemplate
        objectName: "fromTemplateDialog"
        ui: theme
        property string source
        containerWidth: window.width
        containerHeight: window.height
        title: qsTr("New note from template")
        hint: window.newFolderName ? qsTr("Created in “%1”.").arg(window.newFolderName)
                                   : qsTr("Created in your notes folder. Use / to put it in a subfolder.")
        acceptText: qsTr("Create")
        onAcceptedText: function(name) {
            window.focusEditor();
            const slash = name.lastIndexOf("/");
            window.library.createFromTemplate(source, slash < 0 ? settingsStore.newNoteFolderPath() : name.slice(0, slash), name.slice(slash + 1));
        }
        onClosed: window.returnFocus()
    }
    NoteDialog {
        id: createDialog
        objectName: "createDialog"
        ui: theme
        property bool directory: false
        containerWidth: window.width
        containerHeight: window.height
        title: directory ? qsTr("New folder") : qsTr("New note")
        placeholder: directory ? qsTr("Projects") : qsTr("Meeting notes")
        hint: directory ? qsTr("Created in your notes folder. Use / for subfolders.")
                        : window.newFolderName ? qsTr("Created in “%1”.").arg(window.newFolderName)
                        : qsTr("Created in your notes folder. Use / to put it in a subfolder.")
        acceptText: qsTr("Create")
        onAcceptedText: function(name) {
            if (!directory) window.focusEditor();
            if (directory) {
                if (window.library) window.library.createFolder("", name);
                else if (!workspace.createEntry(name, true)) errorDialog.show(workspace.status);
            } else {
                const slash = name.lastIndexOf("/");
                if (window.library) window.library.createNote(slash >= 0 ? name.slice(0, slash) : settingsStore.newNoteFolderPath(), slash >= 0 ? name.slice(slash + 1) : name);
                else if (!workspace.createEntry(/\.(md|markdown)$/i.test(name) ? name : name + ".md", false)) errorDialog.show(workspace.status);
            }
        }
        onClosed: window.returnFocus()
    }
    NoteDialog {
        id: renameDialog
        ui: theme
        property string path
        function ask(notePath, name) { path = notePath; initialText = name; open(); }
        containerWidth: window.width
        containerHeight: window.height
        title: qsTr("Rename note")
        hint: settingsStore.updateLinksOnRename ? qsTr("Links to it in other notes are updated too.") : ""
        acceptText: qsTr("Rename")
        onAcceptedText: function(name) { window.library.renameNote(path, name, settingsStore.updateLinksOnRename); }
        onClosed: window.returnFocus()
    }
    ConfirmDialog {
        id: trashDialog
        ui: theme
        property string path
        function ask(notePath, name) { path = notePath; message = qsTr("“%1” goes to the desktop's trash, where you can restore it.").arg(name); open(); }
        containerWidth: window.width
        containerHeight: window.height
        title: qsTr("Move note to trash?")
        destructive: false
        acceptText: qsTr("Move to trash")
        onConfirmed: window.library.trashNote(path)
        onClosed: window.returnFocus()
    }
    ConfirmDialog {
        id: errorDialog
        ui: theme
        function show(text) { message = text; open(); }
        containerWidth: window.width
        containerHeight: window.height
        title: qsTr("Could not complete that")
        acceptText: qsTr("OK")
        showCancel: false
    }
    Connections {
        target: window.library
        ignoreUnknownSignals: true
        function onTemplateCursor(url, position) { window.openAt(url, position); }
        function onFailed(message) { errorDialog.show(message); }
        function onCompleted(action, path) {
            const name = path.slice(path.lastIndexOf("/") + 1).replace(/\.(md|markdown)$/i, "");
            if (action === "createLinkedNote") window.showToast(qsTr("Created “%1”").arg(name));
            else if (action === "trashNote") window.showToast(qsTr("Moved “%1” to the trash").arg(name));
            else if (action === "renameFolder" || action === "trashFolder") window.openFolder = "";
            else if (action === "renameNote") window.showToast(qsTr("Renamed to “%1”").arg(name));
            else if (action === "moveNote") window.showToast(qsTr("Moved “%1”").arg(name));
            else if (action === "exportHtml" || action === "exportPdf") window.showToast(qsTr("Exported %1").arg(path.slice(path.lastIndexOf("/") + 1)));
        }
    }

    readonly property real documentCenter: body.x + documents.x + documents.width / 2
    readonly property real dockTop: height - (chromeHidden ? 0 : theme.islandGap + theme.gap16 + theme.dockHeight)
    StatsPopover {
        id: statsPopover
        ui: theme
        host: window
        current: window.current
        pane: window.activePane
        anchorRight: Math.min(window.width - theme.gap8, window.documentCenter + width / 2)
        anchorBottom: window.dockTop
        onClosed: window.returnFocus()
    }

    Toast {
        id: toast
        ui: theme
        centerX: window.documentCenter
        bottomY: window.dockTop
        areaKey: registry.keysFor("next-area")[0] || ""
        onLetGo: window.returnFocus()
    }

    component NoteMenuItem: IslandMenuItem {
        required property string command
        readonly property var entry: window.commands.find(c => c.id === command)
        text: entry ? entry.title : ""
        iconName: entry ? entry.icon || "" : ""
        shortcut: entry && entry.keys && entry.keys.length ? entry.keys[0] : ""
        enabled: !!entry && entry.enabled !== false
        onTriggered: window.runCommand(command)
    }
    IslandMenu {
        id: actionsMenu
        objectName: "noteActions"
        ui: theme
        minimumWidth: theme.s(260)
        NoteMenuItem { command: "save" }
        NoteMenuItem { command: "save-as" }
        NoteMenuItem { command: "open" }
        NoteMenuItem { command: "rename" }
        NoteMenuItem { command: "pin" }
        IslandMenuSeparator { ui: theme }
        NoteMenuItem { command: "export-html" }
        NoteMenuItem { command: "export-pdf" }
        IslandMenuSeparator { ui: theme }
        NoteMenuItem { command: "palette" }
        NoteMenuItem { command: "shortcuts" }
        NoteMenuItem { command: "settings" }
    }

    SettingsSheet {
        id: settingsSheet
        ui: theme
        store: settingsStore
        registry: registry
        host: window
        workspace: window.workspace
        containerWidth: window.width
        containerHeight: window.height
        onClosed: Qt.callLater(window.returnFocus)
    }

    CommandPalette {
        id: commandSheet
        objectName: "commandPalette"
        ui: theme
        workspace: window.workspace
        library: window.library
        commands: window.commands
        containerWidth: window.width
        containerHeight: window.height
        onOpenUrl: function(url) { window.lastFocus = null; window.workspace.openFile(url); }
        onCommandTriggered: function(id) { window.lastFocus = null; Qt.callLater(registry.run, id); }
        onHeadingRequested: function(position) { window.lastFocus = null; window.activePane.jumpTo(position); }
        onTagRequested: function(tag) { window.showSidebar(); sidebar.showTag(tag); }
        onCreateNote: function(title) { window.lastFocus = null; window.createNote(title); }
        onClosed: Qt.callLater(window.returnFocus)
    }

    Item {
        id: body
        anchors.fill: parent
        // Right-to-left languages read the whole window mirrored.
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        anchors.margins: window.chromeHidden ? 0 : theme.islandGap

        // Files dropped where no note takes them (Home, an empty pane): a
        // Markdown file opens, a picture or PDF opens as a reference.
        DropArea {
            objectName: "windowDrop"
            anchors.fill: parent
            onEntered: drag => { if (!drag.hasUrls || drag.source) drag.accepted = false; }
            onDropped: drop => {
                if (!drop.hasUrls || drop.source) return;
                for (let i = 0; i < drop.urls.length; ++i) {
                    const url = drop.urls[i];
                    if (/\.(md|markdown)$/i.test(url.toString())) window.workspace.openFile(url);
                    else window.workspace.openReference(url);
                }
                drop.accept(Qt.CopyAction);
            }
        }

        RowLayout {
            anchors.fill: parent
            spacing: 0
            IconRail {
                id: rail
                ui: theme
                host: window
                visible: window.railShown
                Layout.fillHeight: true
                Layout.preferredWidth: width
                Layout.rightMargin: theme.islandGap
            }
            Item {
                visible: window.sideReveal > 0 && !window.sidebarFloats
                Layout.preferredWidth: window.sideWidth * window.sideReveal
                Layout.rightMargin: theme.islandGap * window.sideReveal
                Layout.fillHeight: true
                MouseArea {
                    id: resize
                    anchors.left: parent.right
                    width: theme.islandGap
                    height: parent.height
                    hoverEnabled: true
                    cursorShape: Qt.SplitHCursor
                    property real origin
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Splitter
                    Accessible.name: qsTr("Sidebar width")
                    function size(width) {
                        window.sidebarSize = Math.max(theme.s(200), Math.min(theme.s(420), width));
                        backend.setUiState("sidebarWidth", window.sidebarSize);
                    }
                    Keys.onLeftPressed: size(sidebarIsland.width + (Qt.application.layoutDirection === Qt.RightToLeft ? 1 : -1) * theme.gap16)
                    Keys.onRightPressed: size(sidebarIsland.width + (Qt.application.layoutDirection === Qt.RightToLeft ? -1 : 1) * theme.gap16)
                    Keys.onPressed: event => { if (event.key === Qt.Key_Home) { size(theme.sidebarWidth); event.accepted = true; } }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: parent.activeFocus
                        width: theme.s(3); height: theme.s(40)
                        radius: theme.gap2
                        color: theme.accent
                    }
                    onPressed: mouse => origin = mapToItem(window.contentItem, mouse.x, 0).x
                    onPositionChanged: mouse => {
                        if (!pressed) return;
                        const x = mapToItem(window.contentItem, mouse.x, 0).x;
                        const direction = Qt.application.layoutDirection === Qt.RightToLeft ? -1 : 1;
                        window.sidebarSize = Math.max(theme.s(200), Math.min(theme.s(420), sidebarIsland.width + direction * (x - origin)));
                        origin = x;
                    }
                    onReleased: backend.setUiState("sidebarWidth", window.sidebarSize)
                    onDoubleClicked: { window.sidebarSize = theme.sidebarWidth; backend.setUiState("sidebarWidth", window.sidebarSize); }
                }
            }
            Item {
                visible: window.listShown && !window.listFloats
                Layout.preferredWidth: window.listWidth
                Layout.rightMargin: theme.islandGap
                Layout.fillHeight: true
            }
            PaneContainer {
                id: documents
                ui: theme
                host: window
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
            Item {
                visible: window.panelReveal > 0 && !window.panelFloats
                Layout.preferredWidth: theme.inspectorWidth * window.panelReveal
                Layout.leftMargin: theme.islandGap * window.panelReveal
                Layout.fillHeight: true
            }
        }

        MouseArea {
            objectName: "overlayDismiss"
            anchors.fill: parent
            z: 10
            visible: window.sidebarOverlayOpen || window.listOverlayOpen || window.panelOverlayOpen
            onPressed: window.closeOverlays()
        }

        // Draw docked and overlay panels from the same instances. Keep their
        // selection, expanded folders and search text on a window resize.
        component SideIsland: Island {
            ui: theme
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            opacity: window.chromeOpacity
            // The content keeps its full width and slides in as the island
            // widens, so nothing reflows while it opens.
            default property alias content: inner.data
            property real fullWidth: width
            property bool fromRight: false
            Item {
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                Item {
                    id: inner
                    width: Math.max(0, parent.parent.fullWidth - 2)
                    height: parent.height
                    x: parent.parent.fromRight ? 0 : parent.width - width
                }
            }
        }
        SideIsland {
            id: sidebarIsland
            objectName: "sidebarIsland"
            anchors.left: parent.left
            anchors.leftMargin: window.railShown ? window.railWidth + theme.islandGap : 0
            fullWidth: window.sideWidth
            width: window.sideWidth * window.sideReveal
            color: window.sidebarFloats ? theme.islandFill : theme.sidebarFill
            z: window.sidebarFloats || window.listOverlayOpen ? 11 : 0
            visible: window.sideReveal > 0
            SidebarArt {
                ui: theme
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: theme.barHeight + theme.fieldHeight + (window.railShown ? 0 : theme.viewTabsHeight)
            }
            NotesSidebar {
                id: sidebar
                objectName: "notesSidebar"
                ui: theme
                workspace: window.workspace
                library: window.library
                current: window.current
                anchors.fill: parent
                color: "transparent"
                railed: window.railShown
                noteListOpen: window.listShown
                onToggleNoteList: window.toggleNoteList()
                onSettingsRequested: window.runCommand("settings")
                sync: window.vaultSync
                onSyncRequested: window.runCommand("sync-settings")
                onDailySettingsRequested: window.runCommand("daily-settings")
                updateLinksOnRename: settingsStore.updateLinksOnRename
                confirmTrash: settingsStore.confirmTrash
                onOpenUrl: function(url) { window.closeOverlays(); window.workspace.openFile(url); }
                onOpenAt: function(url, position) { window.closeOverlays(); window.openAt(url, position); }
                onOpenMatch: function(url, position, length, newTab) {
                    window.closeOverlays();
                    window.openAt(url, position, length, newTab);
                }
                searchViewSource: "SearchView.qml"
                onChooseFolder: folderDialog.open()
                openFolder: window.openFolder
                newFolderName: window.newFolderName
                onFolderChosen: function(path) { window.openFolder = path; }
                onCreateRequested: function(directory) { createDialog.directory = directory; createDialog.open(); }
                onMoveRequested: function(source, destination) { window.moveNote(source, destination); }
                onDismissed: { window.closeOverlays(); window.focusEditor(); }
            }
        }

        NoteListColumn {
            id: noteList
            objectName: "noteListColumn"
            ui: theme
            library: window.library
            anchors.left: sidebarIsland.right
            anchors.leftMargin: theme.islandGap
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: Math.min(window.listWidth, parent.width - sidebarIsland.width - theme.islandGap)
            opacity: window.chromeOpacity
            visible: window.listShown
            z: window.listFloats ? 12 : 0
            onOpenUrl: url => { window.closeOverlays(); window.workspace.openFile(url); window.focusEditor(); }
        }

        SideIsland {
            id: rightIsland
            objectName: "rightIsland"
            anchors.right: parent.right
            fullWidth: Math.min(theme.inspectorWidth, window.width - theme.s(64))
            fromRight: true
            width: fullWidth * window.panelReveal
            z: window.panelFloats ? 11 : 0
            visible: window.panelReveal > 0
            RightPanel {
                id: inspector
                objectName: "inspector"
                ui: theme
                current: window.current
                library: window.library
                pane: window.activePane
                folderPath: window.workspace.folderPath
                anchors.fill: parent
                color: "transparent"
                onOpenUrl: function(url) { window.lastFocus = null; window.workspace.openFile(url); }
                onOpenAt: function(url, position, newTab) { window.openAt(url, position, 0, newTab); }
                onNotify: function(text, undo) { window.showToast(text, undo); }
                onClose: { if (window.panelFloats) window.panelOverlayOpen = false; else window.inspectorVisible = false; }
            }
        }
    }
    Component.onCompleted: {
        dressTips();
        workspace.initializeWindow(window);
        const geometry = backend.windowGeometry();
        if (geometry.x >= 0) x = geometry.x;
        if (geometry.y >= 0) y = geometry.y;
        width = geometry.width; height = geometry.height;
        if (geometry.maximized) showMaximized();
    }
    Component.onDestruction: {
        if (!closingAll && !closeConfirmed) {
            documents.saveReferences();
            workspace.saveSession();
        }
        backend.saveWindowGeometry(x, y, width, height, visibility === Window.Maximized);
    }
}
