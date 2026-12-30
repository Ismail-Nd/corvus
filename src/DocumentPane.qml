import QtQuick
import Corvus.Editor 1.0
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import QtQuick.Window
import "EditorMutations.js" as EditorMutations

Item {
    id: win
    objectName: "documentPane"
    required property var backend
    required property var hostWindow
    property var workspace
    required property var ui
    property int tabIndex: 0
    property int lastActive: 0
    property bool hadCaret: false
    readonly property var sourceRow: propertyRows.find(row => row.key.toLowerCase() === "source")
    readonly property var sources: {
        if (!sourceRow || !workspace) return [];
        const value = sourceRow.value;
        return workspace.noteSources(typeof value === "string" ? [value] : value && value.length ? value : [], backend.fileUrl);
    }
    function sourceVisible(url) {
        return workspace.panes.some(p => {
            const item = hostWindow.paneContainer.itemAt(p.active);
            return item && item.referenceKind && item.document.fileUrl.toString() === url.toString();
        });
    }
    function openSource(url) {
        workspace.activeIndex = tabIndex;
        workspace.openReference(url);
    }
    function autoOpen() {
        if (hostWindow.activePane === win && hostWindow.settings.autoOpenSource && sources.length
                && !sourceVisible(sources[0].url))
            workspace.openReference(sources[0].url, false, true);
    }
    onLastActiveChanged: Qt.callLater(autoOpen)
    Connections {
        target: win.backend
        function onFileUrlChanged() { Qt.callLater(win.autoOpen); }
    }
    function sourceChange(source) {
        const key = sourceRow ? sourceRow.key : "";
        return yaml.change(editor.text, key, key || "source", "text",
                           source.wiki ? "[[" + source.wiki + "]]" : source.url);
    }
    function setSource(source) {
        const change = sourceChange(source);
        if (!change.error) backend.replaceRange(change.start, change.end, change.replacement);
    }
    function insertReference(markdown, source) {
        const change = sourceRow ? null : sourceChange(source);
        const at = Math.max(yaml.header.length, hadCaret ? editor.cursorPosition : editor.length);
        const left = editor.getText(Math.max(0, at - 2), at);
        const right = editor.getText(at, Math.min(editor.length, at + 2));
        const prefix = !at || left.endsWith("\n\n") ? "" : left.endsWith("\n") ? "\n" : "\n\n";
        const suffix = at === editor.length || right.startsWith("\n\n") ? "" : right.startsWith("\n") ? "\n" : "\n\n";
        const header = change && !change.error ? change : null;
        backend.replaceRange(at, at, prefix + markdown + suffix, header || {});
        editor.cursorPosition = at + prefix.length + markdown.length + (header ? header.replacement.length : 0);
        hadCaret = true;
    }
    property alias textEdit: editor
    readonly property string noteName: backend.fileName.replace(/\.(md|markdown)$/i, "")
    // A note that opens with its own name as an H1 shows that heading, so a
    // cover leaves its title off rather than print the name twice.
    readonly property bool bodyHasTitle: {
        const heading = editor.text.substr(yaml.header.length, 400).match(/^\s*#[ \t]+([^\n]*\S)/);
        return !!heading && (draft || heading[1].trim() === noteName || titleFollows);
    }

    // A new tab's note has no file until something is written in it. Then it
    // saves itself in the folder it was opened in, called by its first line.
    readonly property bool draft: backend.fileUrl.toString() === "" && workspace.folderPath !== ""
                                  && backend !== hostWindow.graphDocument
    // While a note is called what its first line says, the two change
    // together. `namedByLine` is a note named that way since this tab opened.
    property bool namedByLine: false
    property bool titleFollows: false
    property bool titlePending: false
    property string followedName: ""
    property bool naming: false
    Connections {
        target: win.backend
        function onFileUrlChanged() {
            if (!win.naming) {
                win.namedByLine = false;
                // Renamed from elsewhere: a heading that said the old name
                // says the new one.
                const line = backend.titleLine();
                if (win.followedName && line.heading && line.title === win.followedName && win.noteName !== line.title && !editor.readOnly) {
                    const text = editor.getText(line.start, line.end), at = text.lastIndexOf(line.title);
                    if (at >= 0) editor.replaceText(line.start + at, line.start + at + line.title.length, win.noteName);
                }
            }
            Qt.callLater(win.matchTitle);
        }
    }
    Component.onCompleted: { Qt.callLater(matchTitle); if (draft && backend.modified) draftTimer.start(); }
    function matchTitle() {
        const line = backend.titleLine();
        titleFollows = namedByLine || (!draft && !!line.heading && line.title === noteName);
        followedName = titleFollows ? noteName : "";
    }
    function titleEdited() {
        if (draft) { draftTimer.restart(); return; }
        if (titleFollows) titlePending = backend.titleLine().title !== noteName;
    }
    // Names the note after its first line, once the caret is done with it.
    function settleTitle(saveNow) {
        draftTimer.stop();
        const line = backend.titleLine();
        if (draft) {
            if (!saveNow && editor.text.trim() === "") return;
            nameDraft(line.title || qsTr("Untitled"), true);
            return;
        }
        if (!titlePending || !titleFollows) return;
        titlePending = false;
        if (!line.title || line.title === noteName) return;
        rename(line.title);
    }
    function nameDraft(name, byLine) {
        naming = true;
        const saved = workspace.saveDraft(tabIndex, name);
        naming = false;
        if (saved) namedByLine = byLine;
        else hostWindow.showToast(workspace.status || backend.status);
        return saved;
    }
    function rename(name) {
        const path = decodeURIComponent(backend.fileUrl.toString().replace(/^file:\/\//, ""));
        if (!library || !hostWindow.inVault(path)) return false;
        if (!workspace.nameFree(path, name)) {
            hostWindow.showToast(qsTr("Another note here is already called “%1”.").arg(name));
            return false;
        }
        naming = true;
        library.renameNote(path, name, hostWindow.settings.updateLinksOnRename);
        naming = false;
        return true;
    }
    // From the cover: the note's file, and its heading if they were the same.
    function setTitle(name) {
        name = name.trim().replace(/[\/\\\[\]#^|]+/g, " ").replace(/\s+/g, " ").replace(/^\.+/, "").trim();
        if (!name || name === noteName) return;
        if (draft) nameDraft(name, false);
        else { namedByLine = false; rename(name); }
    }
    Timer { id: draftTimer; interval: 1500; onTriggered: win.settleTitle(false) }
    readonly property string viewMode: hostWindow.viewMode
    readonly property int cursorLine: decorations.location.y
    readonly property int cursorColumn: decorations.location.x
    readonly property int selectedWordCount: editor.selectionStart === editor.selectionEnd ? 0 : decorations.words(editor.selectedText)
    readonly property string coverHeader: yaml.header
    readonly property var coverData: Covers.parse(coverHeader)
    readonly property var propertyRows: propertyEditor.rows.filter(row => !/^cover(?:-grain|-blur|-y)?$/i.test(row.key))
    readonly property int bodyStart: viewMode === "live" ? yaml.header.length : 0
    onBodyStartChanged: Qt.callLater(editor.skipHeader)
    function editProperty(anchor, key) { propertyEditor.showFor(anchor || chips.anchorFor(key), key); }
    function applyProperty(change) {
        if (editor.readOnly) return;
        const caret = editor.cursorPosition;
        EditorMutations.replaceRange(editor, change.start, change.end, change.replacement);
        if (caret >= change.end)
            editor.cursorPosition = caret + change.replacement.length - (change.end - change.start);
    }
    PropertyEditor { id: propertyEditor; ui: win.ui; pane: win; writer: yaml }
    property bool saveFailed: false
    onViewModeChanged: {
        if (propertyEditor.visible) propertyEditor.close();
        if (searchOpen) updateSearch(false);
        if (viewMode === "read") {
            closePopover();
            replaceOpen = false;
        }
    }
    property bool chromeHidden: false
    // Typewriter scrolling keeps the caret's line at the middle of the view.
    property bool typewriter: false
    readonly property bool editKeysEnabled: visible && hostWindow.activePane === win && !editor.readOnly && !boardOpen
    signal closeReady()
    // A deferred focus request can steal the next shortcut from the sidebar.
    onVisibleChanged: if (visible) focusEditor()
    onTypewriterChanged: if (typewriter) Qt.callLater(editorFlick.ensureCursorVisible)

    Loader {
        id: graphLayer
        anchors.fill: parent
        z: 100
        active: win.backend === win.hostWindow.graphDocument
        onLoaded: if (win.visible) item.focusGraph()
        sourceComponent: GraphView {
            ui: win.ui
            library: win.library
            path: win.hostWindow.graphPath
            onActivated: (url, newTab) => newTab ? win.workspace.newTab(url) : win.workspace.openFile(url)
        }
    }
    // A board opens over the note that shows it, and hands back to it.
    property string boardPath: ""
    property url boardNote
    readonly property bool boardOpen: boardPath !== ""
    readonly property string attachmentsRoot: attachments.root
    readonly property string attachmentsFolder: attachments.folder
    function openBoard(path) {
        if (path === "") return;
        closePopover();
        boardNote = backend.fileUrl;
        boardPath = path;
    }
    function insertBoard(start, end, lead) {
        const name = boards.create(attachments.root, attachments.folder, qsTr("Board") + " " + Qt.formatDate(new Date(), "yyyy-MM-dd"));
        if (name === "") {
            hostWindow.showToast(qsTr("Could not create a board in the attachments folder."));
            return;
        }
        EditorMutations.replaceRange(editor, start, end, lead + "![[" + name + "]]\n");
        openBoard(boards.locate(name, backend.fileUrl, attachments.root, attachments.folder));
    }
    BoardItem { id: boards; visible: false }
    Connections {
        target: win.backend
        // Another note in this tab leaves the board; a first save does not.
        function onFileUrlChanged() {
            if (win.boardOpen && win.boardNote.toString() !== "" && win.boardNote !== win.backend.fileUrl) win.boardPath = "";
        }
    }
    Loader {
        id: boardLayer
        anchors.fill: parent
        z: 90
        active: win.boardOpen
        onLoaded: if (win.visible) item.focusBoard()
        sourceComponent: BoardEditor {
            ui: win.ui
            host: win.hostWindow
            path: win.boardPath
            pane: win
            onClosed: { win.boardPath = ""; win.focusEditor(); }
        }
    }
    function focusEditor(reason) { if (graphLayer.item) graphLayer.item.focusGraph(reason); else if (boardLayer.item) boardLayer.item.focusBoard(); else if (reader.item) reader.item.focusText(); else editor.forceActiveFocus(); }
    function openFontPicker() { hostWindow.runCommand("font"); }
    function showShortcuts() { shortcutsDialog.open(); }
    // `length`, when given, selects that much from `position` (a search hit).
    function jumpTo(position, length) {
        if (reader.item) { reader.item.jumpTo(position); return; }
        editor.forceActiveFocus();
        const start = Math.max(0, Math.min(editor.length, position));
        if (length > 0) editor.select(start, Math.min(editor.length, start + length));
        else editor.cursorPosition = start;
        // Bring the heading to the upper third rather than the bottom edge.
        var top = editor.y + editor.cursorRectangle.y;
        editorFlick.scrollTo(editorFlick.clampContentY(top - editorFlick.height / 3));
    }
    // The document's ATX headings, outside code fences, for the inspector when
    // the backend has no outline of its own.
    function headings() {
        var text = editor.getText(0, editor.length);
        var out = [];
        let fence = false;
        let position = 0;
        let lines = text.split("\n");
        for (let i = 0; i < lines.length; ++i) {
            let line = lines[i];
            if (/^\s{0,3}(```|~~~)/.test(line)) fence = !fence;
            else if (!fence) {
                let match = line.match(/^ {0,3}(#{1,6})\s+(.*?)\s*#*\s*$/);
                if (match && match[2].length > 0)
                    out.push({ level: match[1].length, title: match[2], position: position });
            }
            position += line.length + 1;
        }
        return out;
    }

    readonly property bool darkMode: ui.dark
    readonly property color pageColor: ui.page
    readonly property color textColor: ui.text
    readonly property color mutedColor: ui.icon
    readonly property color selectionFill: ui.selection
    readonly property color selectionTextColor: ui.colors.selection_foreground || ui.text
    // The desktop's text size knob (GNOME's text-scaling-factor, which
    // `omarchy display text size` drives) anchored so its 12px default leaves
    // the app at the sizes it was designed around, times the user's own
    // text size set with Ctrl+= / Ctrl+- / Ctrl+wheel.
    readonly property real textScale: backend.textScale
    readonly property int editorFontPixelSize: scaledSize(
        typeof serifFamily === "string" && backend.editorFont === serifFamily ? 17 :
        typeof sansFamily === "string" && backend.editorFont === sansFamily ? 15 : 14)
    readonly property int footerHeight: 0
    readonly property int toolbarHeight: 0
    // Settings › Editor › Letter and Word spacing, as percents of the text size.
    readonly property real letterSpacingPx: hostWindow.settings ? editorFontPixelSize * hostWindow.settings.letterSpacing / 100 : 0
    readonly property real wordSpacingPx: hostWindow.settings ? editorFontPixelSize * hostWindow.settings.wordSpacing / 100 : 0
    readonly property int editorWidth: Math.min(
        // Settings › Line width: 60, 72 or 88 characters, 0 for the full width.
        hostWindow.settings && hostWindow.settings.measure === 0 ? width
            : Math.round(writerFontMetrics.averageCharacterWidth * (hostWindow.settings ? hostWindow.settings.measure : 72)),
        Math.max(0, width - Math.min(width / 4, scaledSize(96))))
    property bool closeConfirmed: false
    property bool searchOpen: false
    property bool searchUpdating: false
    property var searchMatches: []
    property int searchMatchIndex: -1
    property url pendingOpenUrl
    property string pendingAction: ""
    property bool replaceOpen: false
    property bool awaitingPendingSave: false



    function requestClose() {
        if (!backend.modified) { settleTitle(false); closeReady(); return; }
        // A draft with nothing in it is not worth a question, or a file.
        if (draft && editor.text.trim() === "") { closeReady(); return; }
        settleTitle(draft);
        if (!backend.modified) { closeReady(); return; }
        pendingAction = "close";
        if (!unsavedChangesDialog.opened) unsavedChangesDialog.open();
    }

    function requestOpen(url) { workspace.openFile(url); }

    function completePendingAction() {
        var action = pendingAction;
        pendingAction = "";
        if (action === "close") {
            closeReady();
        } else if (action === "open") {
            backend.open(pendingOpenUrl);
        }
    }

    FontMetrics {
        id: writerFontMetrics
        font.family: backend.editorFont
        font.pixelSize: win.editorFontPixelSize
        font.letterSpacing: win.letterSpacingPx
    }

    // Every hardcoded size in the interface is expressed at text scale 1.
    function scaledSize(pixels) {
        return Math.max(1, Math.round(pixels * win.textScale));
    }

    function toggleFullScreen() { hostWindow.toggleFullScreen(); }

    // Only the search field and the next and previous controls select a
    // match. When the document changes underneath, the matches follow along
    // without taking the writer's caret.
    function updateSearch(selectMatch) {
        searchDelay.stop();
        var previous = searchMatchIndex >= 0 ? searchMatches[searchMatchIndex] : 0;
        searchMatches = backend.searchMatches(searchField.text).filter(pos => pos >= win.bodyStart);
        searchMatchIndex = selectMatch ? (searchMatches.length > 0 ? 0 : -1)
                                       : matchAtOrAfter(previous);
        showSearchMatch(selectMatch);
    }

    function matchAtOrAfter(position) {
        for (var i = 0; i < searchMatches.length; ++i) {
            if (searchMatches[i] >= position)
                return i;
        }
        return searchMatches.length > 0 ? 0 : -1;
    }

    function showSearchMatch(selectMatch) {
        var start = searchMatchIndex >= 0 ? searchMatches[searchMatchIndex] : -1;
        searchUpdating = true;
        backend.setSearchHighlight(searchField.text, start);
        if (selectMatch && start >= 0) {
            editor.select(start, start + searchField.text.length);
            editorFlick.ensureCursorVisible();
        }
        searchUpdating = false;
    }

    // Typing in the search field waits for a pause before searching, so
    // anything that acts on the matches catches up with the field first.
    function flushSearch() {
        if (searchDelay.running)
            updateSearch(true);
    }

    function moveSearch(direction) {
        // A pending search lands on its first match, which is where the
        // writer meant to go, rather than one past it.
        if (searchDelay.running) {
            updateSearch(true);
            return;
        }
        if (searchMatches.length === 0)
            return;
        searchMatchIndex = (searchMatchIndex + direction + searchMatches.length)
                           % searchMatches.length;
        showSearchMatch(true);
    }

    // The matches stop following the field and the text while the bar is
    // closed, and a search still waiting for a pause is dropped on closing,
    // so opening the bar searches again for what the field holds.
    function zoomGraph(factor) { graphLayer.item.zoomBy(factor); }
    function openSearch(withReplace) {
        if (graphLayer.item) { graphLayer.item.filterNotes(); return; }
        searchOpen = true;
        if (withReplace && !editor.readOnly)
            replaceOpen = true;
        searchField.forceActiveFocus();
        searchField.selectAll();
        // A search still waiting in an open bar lands on its first match.
        updateSearch(searchDelay.running);
    }

    function closeSearch() {
        searchDelay.stop();
        // Hand focus to the editor before hiding the bar. Hiding the field
        // that holds focus leaves the input method with nothing focused for
        // a moment, and fcitx5 can then miss the next Ctrl+F.
        Qt.inputMethod.reset();
        editor.forceActiveFocus();
        searchOpen = false;
        searchUpdating = true;
        backend.setSearchHighlight("", -1);
        editor.deselect();
        searchUpdating = false;
        replaceOpen = false;
    }

    // Restyling a large document for each letter typed makes typing a word
    // stall, so the search waits until the typing pauses.
    Timer {
        id: searchDelay
        interval: 150
        onTriggered: win.updateSearch(true)
    }



    Shortcut {
        enabled: win.editKeysEnabled
        sequence: "Ctrl+B"
        context: Qt.WindowShortcut
        onActivated: editor.wrapSelection("**")
    }

    Shortcut {
        enabled: win.editKeysEnabled
        sequence: "Ctrl+I"
        context: Qt.WindowShortcut
        onActivated: editor.wrapSelection("*")
    }

    Shortcut {
        enabled: win.editKeysEnabled
        sequence: "Ctrl+Shift+X"
        context: Qt.WindowShortcut
        onActivated: editor.wrapSelection("~~")
    }

    Shortcut {
        enabled: win.editKeysEnabled
        sequence: "Ctrl+Shift+M"
        context: Qt.WindowShortcut
        onActivated: editor.wrapSelection("==")
    }

    Shortcut {
        enabled: win.editKeysEnabled
        sequence: "Ctrl+Shift+K"
        context: Qt.WindowShortcut
        onActivated: editor.wrapSelection("`")
    }

    Shortcut {
        enabled: win.editKeysEnabled
        sequence: "Ctrl+K"
        context: Qt.WindowShortcut
        onActivated: editor.insertLink()
    }











    Shortcut {
        enabled: win.editKeysEnabled
        sequence: "Ctrl+Z"
        context: Qt.WindowShortcut
        onActivated: win.undoEdit()
    }

    Shortcut {
        enabled: win.editKeysEnabled
        sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]
        context: Qt.WindowShortcut
        onActivated: win.redoEdit()
    }


    Shortcut {
        sequence: "Ctrl+G"
        enabled: win.visible && win.searchOpen && win.hostWindow.activePane === win
        onActivated: win.moveSearch(1)
    }

    Connections {
        target: backend

        function onOpenDialogRequested() {
            openFileDialog.open();
        }

        function onSaveDialogRequested(suggestedUrl) {
            draftTimer.stop();
            saveFileDialog.selectedFile = suggestedUrl;
            saveFileDialog.open();
        }

        function onSaveSucceeded() {
            if (win.hostWindow && win.hostWindow.vaultSync) win.hostWindow.vaultSync.noteSaved();
            win.saveFailed = false;
            // Only a save the writer chose in the prompt carries out the
            // pending close or open, never an auto-save that lands meanwhile.
            const confirmed = win.awaitingPendingSave;
            win.awaitingPendingSave = false;
            if (confirmed && win.pendingAction !== "")
                win.completePendingAction();
        }

        function onSaveFailed() {
            win.saveFailed = true;
            // A failed save leaves the document as it was, so the close or
            // open it was for is off; a later save must not carry it out.
            win.awaitingPendingSave = false;
            win.pendingAction = "";
        }

        function onExternalChangeDetected(deleted, locallyModified) {
            workspace.activeIndex = win.tabIndex;
            externalChangeDialog.deleted = deleted;
            externalChangeDialog.locallyModified = locallyModified;
            externalChangeDialog.open();
        }
    }

    Dialogs.FileDialog {
        id: openFileDialog
        title: qsTr("Open File")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [qsTr("Markdown files (*.md *.markdown)"), qsTr("All files (*)")]
        onAccepted: win.requestOpen(selectedFile)
    }

    // Pictures for the note: copied into the attachments folder under their
    // own names, embedded where the caret was when the dialog opened.
    Dialogs.FileDialog {
        id: imageFileDialog
        objectName: "imageFileDialog"
        property int start: 0
        property int end: 0
        title: qsTr("Insert image")
        fileMode: Dialogs.FileDialog.OpenFiles
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.gif *.webp *.svg *.bmp *.avif)"), qsTr("All files (*)")]
        onAccepted: win.insertImages(selectedFiles, start, end)
        onRejected: editor.forceActiveFocus()
    }
    function pickImage(start, end) {
        imageFileDialog.start = start === undefined ? editor.selectionStart : start;
        imageFileDialog.end = end === undefined ? editor.selectionEnd : end;
        imageFileDialog.open();
    }
    // Embeds each picture (or links each other file) on its own line at
    // start..end; returns how many.
    function insertImages(urls, start, end) {
        const embeds = [];
        for (let i = 0; i < urls.length; ++i) {
            const embed = attachments.importFile(attachments.root, attachments.folder, urls[i]);
            if (embed) embeds.push(embed);
        }
        if (!embeds.length) return 0;
        const from = Math.max(0, Math.min(start, editor.length)), to = Math.max(from, Math.min(end, editor.length));
        const before = from > 0 && editor.getText(from - 1, from) !== "\n" ? "\n" : "";
        const after = to < editor.length && editor.getText(to, to + 1) !== "\n" ? "\n" : "";
        const text = before + embeds.join("\n") + after;
        EditorMutations.replaceRange(editor, from, to, text, text.length - after.length, text.length - after.length);
        editor.forceActiveFocus();
        return embeds.length;
    }

    Dialogs.FileDialog {
        id: saveFileDialog
        title: qsTr("Save File")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: [qsTr("Markdown files (*.md *.markdown)"), qsTr("All files (*)")]
        onAccepted: backend.saveAs(selectedFile)
        onRejected: {
            win.awaitingPendingSave = false;
            win.pendingAction = "";
        }
    }

    UnsavedChangesDialog {
        id: unsavedChangesDialog
        surfaceColor: win.ui.floating
        outlineColor: win.ui.outline
        cornerRadius: win.ui.radiusCard
        objectName: "unsavedChangesDialog"
        fileName: backend.fileName
        darkMode: win.darkMode
        textScale: win.textScale
        textColor: win.textColor
        strongTextColor: win.textColor
        activeButtonColor: win.ui.accent
        containerWidth: win.width
        containerHeight: win.height

        // Discard must still mean discard, so nothing is auto-saved while
        // the writer decides.
        onAboutToShow: backend.holdAutoSave(true)
        onClosed: backend.holdAutoSave(false)

        onDiscardRequested: {
            backend.discardRecovery();
            win.completePendingAction();
        }

        onSaveRequested: {
            win.awaitingPendingSave = true;
            backend.save();
        }
        onCancelRequested: win.pendingAction = ""
    }

    ExternalChangeDialog {
        id: externalChangeDialog
        surfaceColor: win.ui.floating
        outlineColor: win.ui.outline
        cornerRadius: win.ui.radiusCard
        darkMode: win.darkMode
        textScale: win.textScale
        textColor: win.textColor
        strongTextColor: win.textColor
        activeButtonColor: win.ui.accent
        containerWidth: win.width
        containerHeight: win.height

        onKeepRequested: backend.keepExternalVersion()
        onReloadRequested: backend.reloadFromDisk()
    }

    ShortcutsDialog {
        id: shortcutsDialog
        registryCommands: win.hostWindow.commands
        scrimColor: win.ui.scrim
        surfaceColor: win.ui.floating
        outlineColor: win.ui.outline
        cornerRadius: win.ui.radiusCard
        darkMode: win.darkMode
        textScale: win.textScale
        textColor: win.textColor
        activeButtonColor: win.ui.accent
        containerWidth: win.width
        containerHeight: win.height
    }

    // Callout types (redesign spec §7.3): the theme's palette colour and an icon.
    function paletteColor(index, fallback) {
        const colors = ui.colors;
        const value = colors["color" + index];
        return value ? value : fallback;
    }
    function calloutLook(type) {
        const blue = paletteColor(4, ui.accent), cyan = paletteColor(6, "#22d3ee"),
              green = paletteColor(2, "#4ade80"), yellow = paletteColor(3, "#facc15"),
              red = paletteColor(1, "#ff453a"), magenta = paletteColor(5, "#b18cf2");
        const table = {
            note: [blue, "edit"], abstract: [cyan, "callout-clipboard"], summary: [cyan, "callout-clipboard"],
            tldr: [cyan, "callout-clipboard"], info: [blue, "callout-info"], todo: [blue, "callout-check"],
            tip: [cyan, "callout-flame"], hint: [cyan, "callout-flame"], important: [cyan, "callout-flame"],
            success: [green, "callout-check"], check: [green, "callout-check"], done: [green, "callout-check"],
            question: [yellow, "help"], help: [yellow, "help"], faq: [yellow, "help"],
            warning: [yellow, "callout-alert"], caution: [yellow, "callout-alert"], attention: [yellow, "callout-alert"],
            failure: [red, "callout-fail"], fail: [red, "callout-fail"], missing: [red, "callout-fail"],
            danger: [red, "callout-zap"], error: [red, "callout-zap"], bug: [red, "callout-bug"],
            example: [magenta, "list"], quote: [ui.muted, "quote"], cite: [ui.muted, "quote"]
        };
        const look = table[type] || [blue, "edit"];
        return { color: look[0], icon: look[1] };
    }

    // Block spacing rides along with the edit that needed it, but after a
    // typed character Qt keeps it as an undo step of its own that changes no
    // text. Undo and redo pass over such steps, so one press is one edit.
    function undoEdit() {
        const before = editor.getText(0, editor.length);
        const scroll = editorFlick.contentY;
        editor.undo();
        while (editor.canUndo && editor.getText(0, editor.length) === before)
            editor.undo();
        keepCaretAtChange(before, scroll);
    }
    function redoEdit() {
        const start = editor.getText(0, editor.length);
        const scroll = editorFlick.contentY;
        editor.redo();
        // The spacing that followed this edit comes back with it.
        while (editor.canRedo) {
            const before = editor.getText(0, editor.length);
            editor.redo();
            if (editor.getText(0, editor.length) !== before) {
                editor.undo();
                break;
            }
        }
        keepCaretAtChange(start, scroll);
    }
    // The spacing pass shares the edit's undo step, and Qt may then leave the
    // caret at the top of the note. Bring it back to what changed.
    function keepCaretAtChange(before, scroll) {
        const after = editor.getText(0, editor.length);
        if (after === before) return;
        const most = Math.min(before.length, after.length);
        let head = 0, tail = 0;
        while (head < most && before[head] === after[head]) ++head;
        while (tail < most && before[before.length - 1 - tail] === after[after.length - 1 - tail]) ++tail;
        const from = Math.min(head, after.length - tail), to = Math.max(head, after.length - tail);
        if (editor.cursorPosition < from || editor.cursorPosition > to) {
            editor.cursorPosition = from;
            editorFlick.scrollTo(editorFlick.clampContentY(scroll));
        }
        editorFlick.ensureCursorVisible();
    }

    function insertBlock(id) {
        if (editor.readOnly) return false;
        const item = slashItems.find(row => row.id === id);
        if (!item) return false;
        editor.forceActiveFocus();
        if (item.line && editor.selectionStart !== editor.selectionEnd) prefixLines(item.line);
        else insertSlashItem(item, editor.selectionStart, editor.selectionEnd);
        return true;
    }

    // Heading folds, kept per note between sessions.
    readonly property string foldKey: backend.fileUrl.toString() !== "" ? "folds/" + Qt.md5(backend.fileUrl.toString()) : ""
    property bool foldsRestored: false
    // A fold made before the note's saved folds come back waits for them.
    function settleFolds() {
        if (foldRestore.running || !foldsRestored) { foldRestore.stop(); restoreFolds(); }
    }
    function toggleHeadingFold(position) {
        settleFolds();
        const at = decorations.headingAt(position === undefined ? editor.cursorPosition : position);
        if (at < 0) return false;
        const folding = !decorations.isFolded(at);
        // Folding the section the caret is in sends the caret to its heading.
        if (folding && editor.cursorPosition > at) editor.cursorPosition = editor.text.indexOf("\n", at) < 0 ? editor.length : editor.text.indexOf("\n", at);
        decorations.toggleFold(at);
        return true;
    }
    function foldAllHeadings(folded) {
        settleFolds();
        if (folded) {
            const at = decorations.headingAt(editor.cursorPosition);
            if (at >= 0) editor.cursorPosition = at;
        }
        decorations.setAllFolded(folded);
    }
    // [[Note#Heading]] for the heading at `position` (or the caret's), on the clipboard.
    function copyHeadingLink(position) {
        const at = decorations.headingAt(position < 0 ? editor.cursorPosition : position);
        if (at < 0 || !library) { hostWindow.showToast(qsTr("Put the caret under a heading to link to it.")); return; }
        const end = editor.text.indexOf("\n", at);
        const title = editor.text.slice(at, end < 0 ? editor.length : end).replace(/^#{1,6}\s+/, "").replace(/\s+#+\s*$/, "").trim();
        const note = backend.fileName.replace(/\.(md|markdown)$/i, "");
        const link = "[[" + note + "#" + title.replace(/[\[\]|#^]/g, " ").replace(/\s+/g, " ").trim() + "]]";
        backend.copyText(link);
        hostWindow.showToast(qsTr("Copied %1").arg(link));
    }
    function saveFolds() {
        if (foldKey && foldsRestored) backend.setUiState(foldKey, JSON.stringify(decorations.foldedHeadings()));
    }
    function restoreFolds() {
        foldsRestored = false;
        let titles = [];
        try { titles = foldKey ? JSON.parse(backend.uiState(foldKey, "[]")) : []; } catch (e) { titles = []; }
        if (Array.isArray(titles) && titles.length) decorations.restoreFolds(titles);
        foldsRestored = true;
    }
    Timer { id: foldRestore; interval: 0; onTriggered: win.restoreFolds() }
    Connections {
        target: backend
        function onFileUrlChanged() { foldRestore.restart(); }
    }
    Connections {
        target: decorations
        function onFoldsChanged() { win.saveFolds(); }
    }

    function prefixLines(prefix) {
        const text = editor.getText(0, editor.length);
        const start = editor.selectionStart === 0 ? 0 : text.lastIndexOf("\n", editor.selectionStart - 1) + 1;
        const last = editor.selectionEnd > editor.selectionStart ? editor.selectionEnd - 1 : editor.selectionEnd;
        let end = text.indexOf("\n", last);
        if (end < 0) end = text.length;
        const replacement = text.substring(start, end).split("\n").map(function(line) { return prefix + line; }).join("\n");
        editor.replaceText(start, end, replacement);
    }

    // The [[ link picker and the / insert menu share one popover at the caret.
    // It opens on the key that starts it, follows what is typed after, and
    // closes when the caret leaves what it started.
    readonly property var library: typeof notes !== "undefined" ? notes : null
    property string popoverKind: ""      // "", "wiki" or "slash"
    property int popoverStart: -1        // where its [[ or / is
    property string popoverQuery: ""

    readonly property var slashItems: [
        { id: "h1", group: qsTr("Basic"), title: qsTr("Heading 1"), detail: qsTr("Big section heading"), icon: "heading1", keys: "h1 heading title", line: "# " },
        { id: "h2", group: qsTr("Basic"), title: qsTr("Heading 2"), detail: qsTr("Medium section heading"), icon: "heading2", keys: "h2 heading", line: "## " },
        { id: "h3", group: qsTr("Basic"), title: qsTr("Heading 3"), detail: qsTr("Small section heading"), icon: "heading3", keys: "h3 heading", line: "### " },
        { id: "quote", group: qsTr("Basic"), title: qsTr("Quote"), detail: qsTr("Set a passage apart"), icon: "quote", keys: "quote blockquote", line: "> " },
        { id: "callout", group: qsTr("Basic"), title: qsTr("Callout"), detail: qsTr("A note that stands out"), icon: "callout-info", keys: "callout admonition note warning tip",
          block: "> [!note]\n> ", caret: 12 },
        { id: "divider", group: qsTr("Basic"), title: qsTr("Divider"), detail: qsTr("A line across the page"), icon: "divider", keys: "divider rule horizontal line hr", block: "---\n" },
        { id: "task", group: qsTr("Lists"), title: qsTr("Task list"), detail: qsTr("Things to tick off"), icon: "task", keys: "todo checkbox task", line: "- [ ] " },
        { id: "bullet", group: qsTr("Lists"), title: qsTr("Bullet list"), detail: qsTr("A simple list"), icon: "list", keys: "bullet list unordered", line: "- " },
        { id: "numbered", group: qsTr("Lists"), title: qsTr("Numbered list"), detail: qsTr("A list in order"), icon: "list-numbered", keys: "numbered ordered list", line: "1. " },
        { id: "link", group: qsTr("Media"), title: qsTr("Link"), detail: qsTr("To a web page"), icon: "link", keys: "link url", inline: "link" },
        { id: "cover", group: qsTr("Media"), title: qsTr("Add cover"), detail: qsTr("A gradient or image above the note"), icon: "image", keys: "cover gradient banner" },
        { id: "image", group: qsTr("Media"), title: qsTr("Image"), detail: qsTr("A picture from a file"), icon: "image", keys: "image picture", inline: "image" },
        { id: "embed", group: qsTr("Media"), title: qsTr("Embed note or section"), detail: qsTr("Show another note, or one of its headings, here"), icon: "file", keys: "embed transclude note section heading" },
        { id: "board", group: qsTr("Media"), title: qsTr("Board"), detail: qsTr("Draw and diagram inside the note"), icon: "board", keys: "board draw drawing canvas sketch diagram whiteboard" },
        { id: "code", group: qsTr("Advanced"), title: qsTr("Code block"), detail: qsTr("Code, kept as written"), icon: "code", keys: "code block fence", block: "```\n\n```", caret: 4 },
        { id: "table", group: qsTr("Advanced"), title: qsTr("Table"), detail: qsTr("Rows and columns"), icon: "table", keys: "table grid",
          block: "| " + qsTr("Column") + " | " + qsTr("Column") + " | " + qsTr("Column") + " |\n| --- | --- | --- |\n|  |  |  |\n|  |  |  |",
          select: [2, 2 + qsTr("Column").length] },
        { id: "template", group: qsTr("Advanced"), title: qsTr("Insert template"), detail: qsTr("Choose a note template."), icon: "file", keys: "template" },
        { id: "date", group: qsTr("Advanced"), title: qsTr("Date and time"), detail: qsTr("Now, as text"), icon: "calendar", keys: "date time now today", inline: "date" }
    ]
    // The Markdown a / row writes, for the popover's preview pane.
    function slashPreview(item) {
        if (item.id === "template" || item.id === "cover" || item.id === "board") return "";
        if (item.line !== undefined) return item.line + "…";
        if (item.block !== undefined) return item.block;
        if (item.inline === "link") return "[" + qsTr("link text") + "](https://)";
        if (item.inline === "image") return "![" + qsTr("description") + "](image.png)";
        return Qt.formatDateTime(new Date(), "yyyy-MM-dd HH:mm");
    }

    // Letters in order, earlier and adjacent ones scoring higher, as the
    // quick switcher ranks; -1 when the letters aren't there.
    function fuzzyScore(text, pattern) {
        if (pattern === "") return 0;
        const t = text.toLowerCase();
        const p = pattern.toLowerCase();
        let score = 0, ti = 0, run = 0;
        for (let pi = 0; pi < p.length; ++pi) {
            const found = t.indexOf(p[pi], ti);
            if (found < 0) return -1;
            run = found === ti ? run + 1 : 0;
            score += 10 + run * 5 - Math.min(found - ti, 10);
            if (found === 0 || " /-_".indexOf(t[found - 1]) >= 0) score += 8;
            ti = found + 1;
        }
        return score - t.length * 0.1;
    }

    // Called once the key has landed, with where it was typed: keys that
    // arrive in a burst are all in the text by then, so the check looks at
    // the character typed rather than the one before the caret.
    function maybeOpenPopover(kind, at) {
        if (popoverKind !== "" || at < 0 || backend.insideFence(at))
            return;
        if (kind === "wiki") {
            if (at < 1 || editor.getText(at - 1, at + 1) !== "[[") return;
            popoverStart = at - 1;
        } else {
            // At the start of a line or after a space, so a path or a
            // fraction stays as typed.
            if (editor.getText(at, at + 1) !== "/") return;
            const before = at >= 1 ? editor.getText(at - 1, at) : "\n";
            if (before !== "\n" && before !== " " && before !== "\t" && before !== "\u2029") return;
            popoverStart = at;
        }
        popoverKind = kind;
        refreshPopover();
    }

    function closePopover() {
        popoverKind = "";
        popoverStart = -1;
        popoverQuery = "";
        if (popover.opened) popover.close();
        popover.rows = [];
    }

    property int templateEnd: -1
    function chooseTemplate(start, end, create) {
        if (!library || !library.templates.count) {
            hostWindow.showToast(qsTr("No templates found in %1.").arg(workspace.templateFolder || workspace.folderName));
            return;
        }
        editor.forceActiveFocus();
        popoverStart = start;
        templateEnd = end;
        popoverKind = create ? "new-template" : "template";
        const rows = [];
        for (let i = 0; i < library.templates.count; ++i) {
            const note = library.templates.get(i);
            rows.push({ title: note.fileName.slice(0, -3), detail: note.folder, icon: "file",
                        path: note.path, preview: create ? note.snippet :
                            library.expandedTemplate(note.path, backend.fileName.replace(/\.md$/i, "")).text });
        }
        showPopoverRows(rows);
    }

    function refreshPopover() {
        if (popoverKind === "template" || popoverKind === "new-template") {
            if (editor.cursorPosition !== templateEnd && editor.cursorPosition !== popoverStart) closePopover();
            return;
        }
        if (popoverKind === "") return;
        const pos = editor.cursorPosition;
        const marker = popoverKind === "wiki" ? 2 : 1;
        if (pos < popoverStart + marker || editor.selectionStart !== editor.selectionEnd) {
            closePopover();
            return;
        }
        const typed = editor.getText(popoverStart, pos);
        if (popoverKind === "wiki") {
            if (typed.slice(0, 2) !== "[[" || /[\[\]\n\u2029]/.test(typed.slice(2))) { closePopover(); return; }
            popoverQuery = typed.slice(2);
            if (library) library.quickQuery = popoverQuery.split("#")[0].split("|")[0].trim();
            rebuildWikiRows();
        } else {
            if (typed[0] !== "/" || !/^[^\s\/]*$/.test(typed.slice(1))) { closePopover(); return; }
            popoverQuery = typed.slice(1);
            const q = popoverQuery;
            const rows = slashItems
                .filter(item => item.id !== "template" || (library && library.templates.count > 0))
                .map(function(item) {
                    const score = Math.max(fuzzyScore(item.title, q), fuzzyScore(item.keys, q));
                    return { item: item, score: score };
                })
                .filter(function(r) { return r.score >= 0; });
            if (q !== "") rows.sort(function(a, b) { return b.score - a.score; });
            showPopoverRows(rows.map(function(r) {
                return { title: r.item.title, detail: r.item.detail, icon: r.item.icon, item: r.item,
                         group: q === "" ? r.item.group : "", preview: slashPreview(r.item) };
            }));
        }
    }

    function rebuildWikiRows() {
        if (popoverKind !== "wiki") return;
        const q = popoverQuery.split(/[#^|]/)[0].trim();
        let rows = [];
        if (popoverQuery.includes("|")) {
            // An alias is free text. Never replace it with a note suggestion.
            showPopoverRows([]);
            return;
        }
        const anchor = popoverQuery.match(/(#?\^|#)(.*)$/);
        if (anchor && library && typeof vault !== "undefined") {
            const block = anchor[1].endsWith("^");
            const destinations = block ? vault.blocksOf(q || "#", library.currentPath)
                                       : vault.headingsOf(q || "#", library.currentPath);
            for (const item of destinations) {
                const label = block ? item.id : item.title;
                if (fuzzyScore(label, anchor[2]) < 0) continue;
                rows.push({ title: label, detail: block ? item.text : q, icon: "hash",
                            name: q + anchor[1] + label });
                if (rows.length === 20) break;
            }
            showPopoverRows(rows);
            return;
        }
        if (library) {
            const results = library.quickResults;
            for (let i = 0; i < results.count && rows.length < 20; ++i) {
                const r = results.get(i);
                const name = typeof vault !== "undefined" && r.path ? vault.linkTextFor(r.path, library.currentPath) : "";
                rows.push({ title: r.title, detail: r.folder, icon: "file", name: name || r.title, path: r.path || "" });
            }
        }
        if (q !== "" && !rows.some(function(r) { return r.title.toLowerCase() === q.toLowerCase(); }))
            rows.push({ title: qsTr("Link to “%1”").arg(q), detail: qsTr("New note"), icon: "file-plus", name: q, create: true });
        showPopoverRows(rows);
    }

    function showPopoverRows(rows) {
        // Nothing matches: the popover steps aside and the text stays as typed.
        if (rows.length === 0) {
            popover.rows = [];
            if (popover.opened) popover.close();
            return;
        }
        const changed = JSON.stringify(rows.map(function(r) { return r.title; }))
                     !== JSON.stringify(popover.rows.map(function(r) { return r.title; }));
        popover.rows = rows;
        if (changed) popover.currentIndex = 0;
        placePopover();
        if (!popover.opened) popover.open();
    }

    // Below the caret's line, or above it when that would run off the view.
    function placePopover() {
        const rect = editor.cursorRectangle;
        popover.x = Math.max(0, Math.min(rect.x, editor.width - popover.width));
        const below = rect.y + rect.height + ui.s(4);
        const bottomInView = editor.y + below + popover.height - editorFlick.contentY;
        popover.y = bottomInView > editorFlick.height && rect.y - popover.height - ui.s(4) - editorFlick.contentY + editor.y > 0
            ? rect.y - popover.height - ui.s(4) : below;
    }

    function acceptPopover(index) {
        const row = popover.rows[index];
        if (!row || popoverKind === "") { closePopover(); return; }
        const kind = popoverKind;
        const start = popoverStart;
        let end = editor.cursorPosition;
        closePopover();
        if (kind === "wiki") {
            // A closing ]] already there is taken over rather than doubled.
            if (editor.getText(end, end + 2) === "]]") end += 2;
            // Settings › Files & links: wiki or Markdown, and which path.
            const settings = hostWindow.settings;
            EditorMutations.replaceRange(editor, start, end, settings
                ? settings.formatLink(row.path || "", row.name, row.title, library ? library.currentPath : "")
                : "[[" + row.name + "]]");
            // Picking "New note" makes the note too, so the link never dangles.
            // A link typed by hand stays a dashed link until it is followed.
            const target = row.create ? row.name.split("#")[0].split("|")[0].trim() : "";
            if (target !== "" && library && library.resolveWikiLink(target) === "") {
                const slash = target.lastIndexOf("/");
                library.createLinkedNote(slash >= 0 ? target.slice(0, slash) : "", slash >= 0 ? target.slice(slash + 1) : target);
            }
            return;
        }
        if (kind === "new-template") {
            hostWindow.createWithTemplate(row.path);
        } else if (kind === "template") {
            const result = library.expandedTemplate(row.path, backend.fileName.replace(/\.md$/i, ""));
            if (result.text !== undefined)
                EditorMutations.replaceRange(editor, start, templateEnd, result.text, result.cursor, result.cursor);
        } else if (row.item.id === "cover") {
            EditorMutations.replaceRange(editor, start, end, "");
            liveCover.choose();
        } else insertSlashItem(row.item, start, end);
    }

    function insertSlashItem(item, start, end) {
        if (item.id === "cover") { liveCover.choose(); return; }
        if (item.id === "template") { chooseTemplate(start, end, false); return; }
        const text = editor.getText(0, start);
        const lineStart = text.lastIndexOf("\n") + 1;
        const atLineStart = /^[ \t]*$/.test(text.slice(lineStart));
        // A line's kind starts its own line; mid-line it begins a new one.
        const lead = atLineStart ? "" : "\n";
        if (item.id === "board") { insertBoard(start, end, lead); return; }
        if (item.id === "table") { pickTableSize(start, end, lead); return; }
        if (item.id === "embed") {
            EditorMutations.replaceRange(editor, start, end, "![[]]", 3, 3);
            Qt.callLater(function() { win.maybeOpenPopover("wiki", start + 2); });
            return;
        }
        if (item.line !== undefined) {
            EditorMutations.replaceRange(editor, start, end, lead + item.line);
        } else if (item.block !== undefined) {
            const block = lead + item.block;
            if (item.select)
                EditorMutations.replaceRange(editor, start, end, block, lead.length + item.select[0], lead.length + item.select[1]);
            else if (item.caret !== undefined)
                EditorMutations.replaceRange(editor, start, end, block, lead.length + item.caret, lead.length + item.caret);
            else
                EditorMutations.replaceRange(editor, start, end, block);
        } else if (item.inline === "link") {
            const label = qsTr("link text");
            EditorMutations.replaceRange(editor, start, end, "[" + label + "](https://)", 1, 1 + label.length);
        } else if (item.inline === "image") {
            // The typed "/image" goes; the picture lands where it was.
            EditorMutations.replaceRange(editor, start, end, "", 0, 0);
            pickImage(start, start);
        } else if (item.inline === "date") {
            // Written into the note, so in a form any reader and tool
            // understands rather than the interface language's.
            EditorMutations.replaceRange(editor, start, end, Qt.formatDateTime(new Date(), "yyyy-MM-dd HH:mm"));
        }
    }

    // Tables: choose the size on a grid; the first row is the header.
    function tableMarkdown(columns, rows) {
        const header = [], rule = [], blank = [];
        for (let c = 0; c < columns; ++c) {
            header.push(qsTr("Column %1").arg(c + 1));
            rule.push("---");
            blank.push(" ");
        }
        const lines = ["| " + header.join(" | ") + " |", "| " + rule.join(" | ") + " |"];
        for (let r = 1; r < rows; ++r) lines.push("| " + blank.join(" | ") + " |");
        return lines.join("\n");
    }
    function pickTableSize(start, end, lead) {
        tableSizePicker.start = start;
        tableSizePicker.end = end;
        tableSizePicker.lead = lead;
        const rect = editor.positionToRectangle(start);
        const point = editor.mapToItem(win, rect.x, rect.y + rect.height + ui.gap6);
        tableSizePicker.x = Math.max(ui.gap8, Math.min(win.width - tableSizePicker.width - ui.gap8, point.x));
        tableSizePicker.y = Math.min(win.height - tableSizePicker.height - ui.gap8, point.y);
        tableSizePicker.open();
    }
    TableSizePicker {
        id: tableSizePicker
        ui: win.ui
        property int start: 0
        property int end: 0
        property string lead: ""
        onPicked: (columns, rows) => {
            const table = lead + win.tableMarkdown(columns, rows);
            const first = qsTr("Column %1").arg(1);
            EditorMutations.replaceRange(editor, start, end, table, lead.length + 2, lead.length + 2 + first.length);
            editor.forceActiveFocus();
        }
        onClosed: if (!editor.activeFocus) editor.forceActiveFocus()
    }
    // Cells copied from a spreadsheet (tab-separated lines) paste as a table.
    function tableFromTabs(text) {
        const lines = text.replace(/\r/g, "").replace(/\n+$/, "").split("\n");
        if (lines.length < 2) return "";
        const width = lines[0].split("\t").length;
        if (width < 2 || lines.some(line => line.split("\t").length !== width)) return "";
        const row = cells => "| " + cells.map(c => c.trim().replace(/\|/g, "\\|") || " ").join(" | ") + " |";
        const out = [row(lines[0].split("\t")), "| " + Array(width).fill("---").join(" | ") + " |"];
        for (let i = 1; i < lines.length; ++i) out.push(row(lines[i].split("\t")));
        return out.join("\n");
    }

    function pdfAt(position) {
        if (position < 0) return null;
        const wiki = backend.wikiLinkAt(position);
        const link = workspace.pdfLink(wiki || backend.linkUrlAt(position), backend.fileUrl, !!wiki);
        return link.path ? link : null;
    }

    // Ctrl+click or Ctrl+Enter on a [[link]] opens its note, and asks before
    // making one that isn't there yet.
    function openWikiLink(target) {
        const pdf = workspace.pdfLink(target, backend.fileUrl, true);
        if (pdf.path) { hostWindow.openPdf(pdf); return true; }
        if (!library || target === "") return false;
        if (/[#^]/.test(target) && typeof vault !== "undefined") {
            const result = vault.resolveAnchor(target, library.currentPath);
            if (result.url && result.position >= 0) {
                hostWindow.openAt(result.url, result.position);
                return true;
            }
        }
        const path = library.resolveWikiLink(target);
        if (path !== "") { library.openNote(path); return true; }
        // A file that isn't a note (a picture, a document) opens beside the
        // note; a missing one is reported rather than made into a note.
        if (/\.[A-Za-z0-9]{1,5}$/.test(target) && !/\.md$/i.test(target)) {
            const file = linkFiles.resolveFile(library, backend.fileUrl, target, attachmentsFolder);
            if (file.url && !file.remote) workspace.openReference(file.url);
            else if (hostWindow) hostWindow.showToast(qsTr("“%1” isn't in this vault").arg(target));
            return true;
        }
        createLinkDialog.ask(target);
        return true;
    }
    MarkdownRenderer { id: linkFiles }

    // What Ctrl+Enter does where the caret is: follow a link, or tick a task.
    function activateAtCaret() {
        const target = backend.wikiLinkAt(editor.cursorPosition);
        if (target !== "") return openWikiLink(target);
        const pdf = pdfAt(editor.cursorPosition);
        if (pdf) { hostWindow.openPdf(pdf); return true; }
        const caret = editor.cursorPosition;
        if (!editor.readOnly && backend.toggleTask(caret, false)) {
            editor.cursorPosition = caret;
            return true;
        }
        return false;
    }

    Connections {
        target: win.library ? win.library.quickResults : null
        ignoreUnknownSignals: true
        enabled: win.popoverKind === "wiki"
        function onModelReset() { Qt.callLater(win.rebuildWikiRows); }
        function onCountChanged() { Qt.callLater(win.rebuildWikiRows); }
    }

    ConfirmDialog {
        id: createLinkDialog
        objectName: "createLinkDialog"
        ui: win.ui
        property string target
        function ask(name) {
            target = name;
            title = qsTr("Create “%1”?").arg(name);
            message = qsTr("No note is called that yet. It is created in your notes folder, and the link then leads to it.");
            open();
        }
        containerWidth: win.width
        containerHeight: win.height
        acceptText: qsTr("Create")
        onConfirmed: {
            const slash = target.lastIndexOf("/");
            win.library.createNote(slash >= 0 ? target.slice(0, slash) : win.hostWindow.settings.newNoteFolderPath(), slash >= 0 ? target.slice(slash + 1) : target);
        }
        onClosed: editor.forceActiveFocus()
    }

    Item {
        anchors.fill: parent

        Loader {
            id: reader
            anchors.fill: parent
            active: win.viewMode === "read" && win.visible
            sourceComponent: ReadView { pane: win }
            onLoaded: item.focusText()
            onActiveChanged: if (!active && win.visible) editor.forceActiveFocus()
        }
        MarkdownRenderer {
            id: attachments
            readonly property string folder: win.hostWindow.attachmentsFolder || backend.uiState("attachmentsFolder", "attachments")
            readonly property string root: win.library ? win.library.rootPath : ""
            onAttachmentError: win.hostWindow.showToast(qsTr("Could not save image in the attachments folder."))
        }
        Flickable {
            id: editorFlick
            visible: win.viewMode !== "read"
            objectName: "editorScroll"
            anchors.fill: parent
            clip: true
            contentWidth: width
            // Typewriter scrolling needs room to bring the last line up to the
            // middle, so the page runs on by half the view below the text.
            contentHeight: Math.max(height, editor.y + editor.implicitHeight
                                    + liveConnections.height + Math.round(height / 2))
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                // Wheel scrolling moves contentY directly rather than
                // flicking the Flickable, so the bar has to be told about
                // that activity; linger briefly after the last event.
                active: hovered || pressed || wheelScroll.running || glide.running || scrollLinger.running
            }

            // Also lingers after paging through the document from the
            // keyboard, so the bar shows where the jump landed. Writing past
            // the bottom edge scrolls too, but leaves the bar hidden.
            Timer {
                id: scrollLinger
                objectName: "scrollLinger"
                interval: 600
            }

            // Flickable turns a wheel notch into a flick sized by the small
            // application font, which crawls next to a browser. Reproduce
            // Chromium's wheel physics instead (cc::ScrollOffsetAnimationCurve):
            // each notch moves 3 lines of 40px towards a running target, the
            // animation gets shorter as the outstanding distance grows, and a
            // notch landing mid-animation carries the current velocity into
            // the new curve, so sustained spinning keeps picking up speed.
            readonly property real wheelStep: win.scaledSize(120)

            FrameAnimation {
                id: wheelScroll
                running: false

                property real startY: 0
                property real targetY: 0
                property real duration: 0.2
                // Cubic bezier easing; ease-in-out (0.42, 0, 0.58, 1) for a
                // fresh scroll, with y1 tilted on retarget so the curve's
                // initial slope matches the velocity it inherits.
                property real cx1: 0.42
                property real cy1: 0
                readonly property real cx2: 0.58
                readonly property real cy2: 1

                onTriggered: {
                    var x = elapsedTime / duration;
                    if (x >= 1) {
                        editorFlick.contentY = editorFlick.snapToPixel(targetY);
                        stop();
                        return;
                    }
                    editorFlick.contentY = editorFlick.snapToPixel(
                        startY + (targetY - startY) * curveY(solveCurve(x)));
                }

                function begin(from, to, dur, slope) {
                    startY = from;
                    targetY = to;
                    duration = dur;
                    cx1 = 0.42;
                    cy1 = 0.42 * Math.max(-1000, Math.min(1000, slope));
                    restart();
                }

                function retarget(newTarget) {
                    var s = solveCurve(Math.min(1, elapsedTime / duration));
                    var pos = startY + (targetY - startY) * curveY(s);
                    var delta = newTarget - pos;
                    if (Math.abs(delta) < 0.5) {
                        editorFlick.contentY = newTarget;
                        stop();
                        return;
                    }

                    var velocity = curveDY(s) / Math.max(1e-6, curveDX(s))
                        * (targetY - startY) / duration;
                    var dur = editorFlick.wheelDuration(delta);
                    // When already moving faster than the eased curve would,
                    // bound the duration by the time to target at the current
                    // velocity; the 2.5x covers the ease-out tail.
                    if (velocity !== 0 && delta / velocity > 0)
                        dur = Math.min(dur, delta / velocity * 2.5);
                    begin(pos, newTarget, dur, velocity * dur / delta);
                }

                // Cubic bezier through (0,0), (cx1,cy1), (cx2,cy2), (1,1),
                // evaluated by Newton-solving the curve parameter from x.
                function curveX(s) { return 3 * s * (1 - s) * ((1 - s) * cx1 + s * cx2) + s * s * s; }
                function curveY(s) { return 3 * s * (1 - s) * ((1 - s) * cy1 + s * cy2) + s * s * s; }
                function curveDX(s) { return 3 * (1 - s) * (1 - s) * cx1 + 6 * (1 - s) * s * (cx2 - cx1) + 3 * s * s * (1 - cx2); }
                function curveDY(s) { return 3 * (1 - s) * (1 - s) * cy1 + 6 * (1 - s) * s * (cy2 - cy1) + 3 * s * s * (1 - cy2); }

                function solveCurve(x) {
                    var s = x;
                    for (var i = 0; i < 8; ++i) {
                        var error = curveX(s) - x;
                        if (Math.abs(error) < 0.001)
                            break;
                        var d = curveDX(s);
                        if (Math.abs(d) < 1e-6)
                            break;
                        s = Math.max(0, Math.min(1, s - error / d));
                    }
                    return s;
                }
            }

            WheelHandler {
                // Wayland compositors route every pointer's scroll through
                // one seat device that Qt classifies as a touchpad, so the
                // device type cannot tell a mouse wheel from two-finger
                // scrolling. Distinguish by event shape instead: discrete
                // wheel notches arrive with only angleDelta set, while
                // finger scrolling carries pixel-precise pixelDelta.
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: function(wheel) {
                    if (wheel.modifiers & Qt.ControlModifier) {
                        editorFlick.zoomByWheel(wheel);
                        wheel.accepted = true;
                        return;
                    }

                    scrollLinger.restart();
                    if (wheel.pixelDelta.y !== 0)
                        editorFlick.fingerScroll(wheel.pixelDelta.y * win.ui.touchpadScale, wheel.phase);
                    else if (wheel.phase === Qt.ScrollEnd)
                        editorFlick.fingersLifted();
                    else if (wheel.phase !== Qt.ScrollBegin)
                        editorFlick.scrollByWheel(wheel);
                    wheel.accepted = true;
                }
            }

            // Two-finger scrolling follows the fingers exactly, then glides on
            // and slows down when they lift, as in a browser. Wayland sends no
            // momentum of its own, so without this the page stops dead.
            property real fingerVelocity: 0      // px per second, positive moves down
            property real fingerTime: 0
            function fingerScroll(delta, phase) {
                glide.stop();
                wheelScroll.stop();
                const now = Date.now();
                const dt = now - fingerTime;
                fingerTime = now;
                const instant = -delta / Math.max(4, dt) * 1000;
                fingerVelocity = phase === Qt.ScrollBegin || dt > 120 ? instant : fingerVelocity * 0.6 + instant * 0.4;
                contentY = snapToPixel(clampContentY(contentY - delta));
                // Without phases (some X11 drivers) a pause counts as lifting.
                if (phase === Qt.NoScrollPhase) liftGuess.restart();
            }
            function fingersLifted() {
                liftGuess.stop();
                if (win.ui.still || Date.now() - fingerTime > 80 || Math.abs(fingerVelocity) < 120) return;
                glide.velocity = Math.max(-9000, Math.min(9000, fingerVelocity));
                glide.position = contentY;
                glide.restart();
            }
            Timer { id: liftGuess; interval: 70; onTriggered: editorFlick.fingersLifted() }
            FrameAnimation {
                id: glide
                objectName: "scrollGlide"
                property real velocity: 0
                property real position: 0
                onTriggered: {
                    const dt = Math.min(0.05, frameTime);
                    // Exponential friction: about a third of a second to lose
                    // two thirds of the speed, close to Chromium's fling.
                    velocity *= Math.exp(-dt / 0.33);
                    position += velocity * dt;
                    const clamped = editorFlick.clampContentY(position);
                    editorFlick.contentY = editorFlick.snapToPixel(clamped);
                    if (clamped !== position || Math.abs(velocity) < 12) stop();
                }
            }

            onMovementStarted: { wheelScroll.stop(); glide.stop(); }
            onContentYChanged: {
                editor.hoveredLinkUrl = "";
                if (win.hostWindow && win.hostWindow.webLinkCard) win.hostWindow.webLinkCard.leave(editor);
            }

            // Ctrl+wheel changes the text size, as it does in a browser. A
            // wheel notch is a whole step, but a touchpad trickles in pixels,
            // so bank the fractions and step once a whole one is scrolled.
            property real zoomNotches: 0

            function zoomByWheel(wheel) {
                // Finger scrolling synthesizes an angleDelta too, so pixelDelta
                // is the one to test first, as in onWheel.
                var notches = wheel.pixelDelta.y !== 0
                    ? wheel.pixelDelta.y / 50
                    : wheel.angleDelta.y / 120;
                if (zoomNotches * notches < 0)
                    zoomNotches = 0;

                zoomNotches += notches;
                while (zoomNotches >= 1) {
                    backend.increaseTextSize();
                    zoomNotches -= 1;
                }
                while (zoomNotches <= -1) {
                    backend.decreaseTextSize();
                    zoomNotches += 1;
                }
            }

            function scrollByWheel(wheel) {
                // High-resolution wheels report fractional notches; feed
                // those through the same animated path, like Chromium does
                // for every wheel-source event.
                var notches = wheel.angleDelta.y / 120;
                if (notches === 0)
                    return;

                glide.stop();
                if (wheelScroll.running) {
                    wheelScroll.retarget(clampContentY(wheelScroll.targetY - notches * wheelStep));
                    return;
                }

                var target = clampContentY(contentY - notches * wheelStep);
                if (win.ui.still) contentY = snapToPixel(target);
                else if (target !== contentY)
                    wheelScroll.begin(contentY, target, wheelDuration(target - contentY), 0);
            }

            // Chromium's inverse-delta duration: 200ms for a single notch,
            // ramping down to 100ms once 480px are outstanding.
            function wheelDuration(delta) {
                var pixels = Math.abs(delta) / win.textScale;
                return Math.max(6, Math.min(12, 14 - pixels / 60)) / 60;
            }

            function clampContentY(y) {
                return Math.max(0, Math.min(Math.max(0, contentHeight - height), y));
            }

            // Whole device pixels keep natively hinted glyphs from
            // re-rasterizing mid-animation, which reads as shimmer.
            function snapToPixel(y) {
                return Math.round(y * Screen.devicePixelRatio) / Screen.devicePixelRatio;
            }

            // Jump to a position, abandoning any wheel animation still running.
            function scrollTo(y) {
                wheelScroll.stop();
                glide.stop();
                contentY = snapToPixel(y);
            }

            // Keep the editing caret within the viewport so writing past the
            // bottom edge scrolls the page along with the text.
            function ensureCursorVisible() {
                // The page stays still under the pointer: a click puts the caret
                // where it can be seen, and only a drag past an edge scrolls.
                if (pointer.active && editor.selectionStart === editor.selectionEnd) return;
                var still = pointer.active || (editor.placedByPointer && !win.typewriter);
                var margin = still ? 0 : win.editorFontPixelSize * 2;
                // The floating dock sits over the bottom of the page, so
                // keep the caret clear of it as well.
                var bottomMargin = still ? 0 : Math.max(margin, win.ui.dockHeight + win.ui.gap16 * 2);
                var cursorTop = editor.y + editor.cursorRectangle.y;
                var cursorBottom = cursorTop + editor.cursorRectangle.height;
                var maxContentY = Math.max(0, contentHeight - height);

                // A selection being made with the mouse scrolls as usual, so
                // dragging past an edge still reaches the text beyond it.
                if (win.typewriter && editor.selectionStart === editor.selectionEnd) {
                    var centered = cursorTop + editor.cursorRectangle.height / 2 - height / 2;
                    scrollTo(Math.max(0, Math.min(maxContentY, centered)));
                    return;
                }

                if (cursorBottom + bottomMargin > contentY + height)
                    scrollTo(Math.min(maxContentY, cursorBottom + bottomMargin - height));
                else if (cursorTop - margin < contentY)
                    scrollTo(Math.max(0, cursorTop - margin));
            }

            // The block model uses the editor's native text layout in content
            // coordinates. Keep backgrounds behind the text and controls above.
            BlockDecorations {
                id: decorations
                property FrontmatterWriter frontmatter: FrontmatterWriter { id: yaml }
                readonly property real foldedHeight: win.bodyStart ? frontmatter.bodyTop : 0
                objectName: "blockDecorations"
                caret: editor.shownCaret
                mode: win.viewMode
                paragraphSpacing: win.hostWindow.settings ? win.hostWindow.settings.paragraphSpacing / 100 : 0
                viewport: Qt.rect(0, editorFlick.contentY - editor.y, editor.width, editorFlick.height)
            }
            Repeater {
                model: decorations
                delegate: Loader {
                    id: decoration
                    required property string kind
                    required property rect bounds
                    required property int offset
                    required property var detail
                    x: editor.x + bounds.x
                    y: editor.y + bounds.y
                    width: editor.width
                    height: bounds.height
                    z: kind === "task" || kind === "language" || kind === "table" || kind === "callout" || kind === "bullet" || kind === "fold" ? 1 : -1
                    visible: (kind !== "well" && kind !== "language") || !liveFormulae.replacesBlock(offset)
                    sourceComponent: kind === "task" ? taskBox : kind === "language" ? languageLabel
                        : kind === "heading" ? headingMarker : kind === "fold" ? foldToggle : kind === "guide" ? indentGuide : kind === "quote" ? quoteBar
                        : kind === "callout" ? calloutHeader : kind === "bullet" ? bulletDot
                        : kind === "well" ? codeWell : kind === "table" ? tableRow : ruleBar

                    Component {
                        id: bulletDot
                        Item {
                            Rectangle {
                                x: decoration.bounds.width / 2 - width / 2
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(4, Math.round(win.editorFontPixelSize * 0.32))
                                height: width
                                radius: width / 2
                                color: win.ui.icon
                            }
                        }
                    }
                    Component {
                        id: calloutHeader
                        Item {
                            readonly property var look: win.calloutLook(decoration.detail.type)
                            OutlineIcon {
                                id: calloutIcon
                                x: win.editorFontPixelSize
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.round(win.editorFontPixelSize * 1.0)
                                height: width
                                name: parent.look.icon
                                color: parent.look.color
                            }
                            Text {
                                objectName: "calloutTitle"
                                anchors.left: calloutIcon.right
                                anchors.leftMargin: Math.round(win.editorFontPixelSize * 0.45)
                                anchors.verticalCenter: parent.verticalCenter
                                text: decoration.detail.title
                                textFormat: Text.PlainText
                                color: parent.look.color
                                font.family: editor.font.family
                                font.pixelSize: Math.round(win.editorFontPixelSize * 0.93)
                                font.weight: Font.DemiBold
                            }
                        }
                    }

                    Component {
                        id: taskBox
                        Item {
                            Rectangle {
                                objectName: "taskCheckbox"
                                width: win.editorFontPixelSize
                                height: width
                                y: Math.round((parent.height - height) / 2)
                                radius: win.ui.radiusThumb
                                color: decoration.detail ? win.ui.accent : win.pageColor
                                border.color: decoration.detail ? win.ui.accent : win.ui.icon
                                border.width: 1
                                Text {
                                    anchors.centerIn: parent
                                    text: decoration.detail ? "✓" : ""
                                    color: win.ui.accentForeground
                                    font.pixelSize: win.editorFontPixelSize
                                    font.bold: true
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    enabled: !editor.readOnly
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.toggleTask(decoration.offset, true)
                                }
                            }
                        }
                    }
                    Component {
                        id: codeWell
                        Item {
                            Rectangle {
                                x: -win.ui.gap12
                                width: parent.width + win.ui.gap24
                                height: parent.height
                                color: win.darkMode ? Qt.rgba(0, 0, 0, 0.20) : Qt.rgba(0, 0, 0, 0.04)
                            }
                        }
                    }
                    Component {
                        id: languageLabel
                        Item {
                            HoverHandler { id: codeHover }
                            Row {
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: win.ui.gap4
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(implicitWidth, editor.width * 0.45)
                                    text: decoration.detail
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: win.ui.muted
                                    font.family: win.ui.uiFont
                                    font.pixelSize: win.ui.caption
                                }
                                OutlineIconButton {
                                    visible: codeHover.hovered || hovered
                                    iconName: "copy"
                                    iconColor: win.ui.text
                                    iconSize: win.ui.smallIconSize
                                    implicitWidth: win.scaledSize(20)
                                    implicitHeight: implicitWidth
                                    tooltip: qsTr("Copy code")
                                    onClicked: decorations.copyCode(decoration.offset)
                                }
                            }
                        }
                    }
                    // A chevron left of every heading: it shows on hover and
                    // stays while the heading is folded, with a link button
                    // beside it and a "…" after the folded title.
                    Component {
                        id: indentGuide
                        Rectangle { objectName: "indentGuide"; color: win.ui.hairline; opacity: 0.9 }
                    }
                    Component {
                        id: foldToggle
                        Item {
                            id: foldRow
                            readonly property bool folded: !!decoration.detail.folded
                            readonly property bool lineHovered: editor.linkHoverY >= 0 && editor.linkHoverY >= decoration.bounds.y
                                                               && editor.linkHoverY < decoration.bounds.y + decoration.bounds.height
                            readonly property bool shown: folded || lineHovered || chevronMouse.containsMouse || linkMouse.containsMouse
                            Rectangle {
                                id: chevron
                                objectName: "headingFold"
                                anchors.right: parent.left
                                anchors.rightMargin: win.ui.s(30)
                                anchors.verticalCenter: parent.verticalCenter
                                width: win.ui.s(20); height: width; radius: win.ui.radiusSmall
                                color: chevronMouse.containsMouse ? win.ui.hover : "transparent"
                                opacity: foldRow.shown ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration: 90 } }
                                OutlineIcon {
                                    anchors.centerIn: parent
                                    width: win.ui.s(14); height: width
                                    name: foldRow.folded ? "chevron-right" : "chevron-down"
                                    color: foldRow.folded ? win.ui.accent : win.ui.muted
                                }
                                MouseArea {
                                    id: chevronMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.toggleHeadingFold(decoration.offset)
                                }
                                ToolTip.visible: chevronMouse.containsMouse
                                ToolTip.delay: 450
                                ToolTip.text: foldRow.folded ? qsTr("Unfold heading (Ctrl+Shift+[)") : qsTr("Fold heading (Ctrl+Shift+[)")
                            }
                            Rectangle {
                                objectName: "headingLink"
                                visible: !!win.library && backend.fileUrl.toString() !== ""
                                anchors.right: chevron.left
                                anchors.verticalCenter: parent.verticalCenter
                                width: win.ui.s(20); height: width; radius: win.ui.radiusSmall
                                color: linkMouse.containsMouse ? win.ui.hover : "transparent"
                                opacity: foldRow.lineHovered || linkMouse.containsMouse || chevronMouse.containsMouse ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration: 90 } }
                                OutlineIcon { anchors.centerIn: parent; width: win.ui.s(13); height: width; name: "link"; color: win.ui.muted }
                                MouseArea {
                                    id: linkMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.copyHeadingLink(decoration.offset)
                                }
                                ToolTip.visible: linkMouse.containsMouse
                                ToolTip.delay: 450
                                ToolTip.text: qsTr("Copy link to this heading")
                            }
                            Rectangle {
                                objectName: "foldedEllipsis"
                                visible: foldRow.folded
                                x: Math.min(parent.width - width, decoration.detail.right + win.ui.gap8)
                                anchors.verticalCenter: parent.verticalCenter
                                width: dots.implicitWidth + win.ui.gap12; height: win.ui.s(18); radius: height / 2
                                color: ellipsisMouse.containsMouse ? win.ui.hover : win.ui.chip
                                Text { id: dots; anchors.centerIn: parent; text: "…"; color: win.ui.muted; font.pixelSize: win.ui.small; font.family: win.ui.uiFont }
                                MouseArea { id: ellipsisMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.toggleHeadingFold(decoration.offset) }
                            }
                        }
                    }
                    Component {
                        id: headingMarker
                        Item {
                            Text {
                                anchors.right: parent.left
                                anchors.rightMargin: win.ui.gap6
                                text: decoration.detail
                                color: win.ui.faint
                                font.family: editor.font.family
                                font.pixelSize: Math.min(win.editorFontPixelSize, Math.max(8, (editor.x - 6) / (text.length * 0.65)))
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                    Component {
                        id: quoteBar
                        Item {
                            readonly property color tint: win.calloutLook(decoration.detail).color
                            Rectangle {
                                x: -win.ui.gap12
                                width: parent.width + win.ui.gap24
                                height: parent.height
                                color: decoration.detail ? win.ui.withAlpha(parent.tint, win.darkMode ? 0.08 : 0.10) : "transparent"
                                Rectangle {
                                    width: win.ui.gap2
                                    height: parent.height
                                    color: decoration.detail ? parent.parent.tint : win.ui.pressed
                                }
                            }
                        }
                    }
                    Component {
                        id: ruleBar
                        Item {
                            Rectangle { visible: !win.ui.bloom; width: parent.width; height: 1; color: win.ui.outline; anchors.verticalCenter: parent.verticalCenter }
                            BloomDots {
                                ui: win.ui
                                kind: "rule"
                                width: parent.width; height: ui.s(14)
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                    Component {
                        id: tableRow
                        Rectangle {
                            // Keep the actual source selectable and searchable.
                            visible: !win.searchOpen && editor.selectionStart === editor.selectionEnd
                            color: win.pageColor
                            Rectangle {
                                anchors.fill: parent
                                color: decoration.detail.header ? win.ui.chip : "transparent"
                                border.color: win.ui.outline
                                border.width: 1
                            }
                            Row {
                                anchors.fill: parent
                                visible: !decoration.detail.rule
                                Repeater {
                                    model: decoration.detail.values
                                    delegate: Item {
                                        required property string modelData
                                        required property int index
                                        width: parent.width / decoration.detail.values.length
                                        height: parent.height
                                        Rectangle { width: 1; height: parent.height; color: win.ui.outline }
                                        Text {
                                            anchors.fill: parent
                                            anchors.margins: win.ui.gap2
                                            anchors.leftMargin: win.ui.gap8
                                            anchors.rightMargin: win.ui.gap8
                                            text: modelData
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            color: win.textColor
                                            verticalAlignment: Text.AlignVCenter
                                            horizontalAlignment: decoration.detail.alignment[index].endsWith(":")
                                                ? (decoration.detail.alignment[index].startsWith(":") ? Text.AlignHCenter : Text.AlignRight)
                                                : Text.AlignLeft
                                            font.family: editor.font.family
                                            font.weight: decoration.detail.header ? Font.DemiBold : Font.Normal
                                            font.pixelSize: Math.round(win.editorFontPixelSize * 0.93)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Move the actual text and every decoration together. Mask the
            // folded blocks above the first body block, including mouse hits.
            Rectangle {
                z: 2
                width: editorFlick.width
                height: chips.y + chips.height + win.ui.gap12
                visible: win.bodyStart > 0
                color: win.pageColor
                MouseArea { anchors.fill: parent }
            }
            BloomDots {
                objectName: "noteTexture"
                ui: win.ui
                kind: "wave"
                show: win.viewMode !== "source" && !liveCover.height
                width: Math.min(editorFlick.width * .52, ui.s(450))
                height: Math.max(0, chips.y - ui.gap4)
                x: editorFlick.width - width
            }
            NoteCover {
                id: liveCover
                pane: win
                editable: true
                cover: win.viewMode === "live" ? win.coverData : ({})
                title: win.bodyHasTitle ? "" : win.draft ? "" : win.noteName
                onRenamed: name => win.setTitle(name)
                width: editorFlick.width
                z: 3
            }
            PropertyChips {
                id: chips
                ui: win.ui
                pane: win
                visible: win.viewMode === "live"
                z: 3
                x: editor.x
                y: liveCover.height > 0 ? liveCover.height + win.ui.gap12 : win.scaledSize(48)
                width: editor.width
            }

            EmbedView { id: liveEmbeds; pane: win; editor: win.textEdit }
            FormulaView { id: liveFormulae; pane: win; editor: win.textEdit }
            TablePill { id: tablePill; pane: win; viewport: editorFlick }
            ConnectionsStrip {
                id: liveConnections
                pane: win
                visible: win.viewMode === "live"
                x: editor.x
                y: editor.y + editor.implicitHeight + win.ui.gap24
                width: editor.width
                z: 2
            }

            SelectionToolbar {
                id: selectionBar
                ui: win.ui
                pane: win
                viewport: editorFlick
                editor: win.textEdit
            }

            TextEdit {
                id: editor
                objectName: "sourceEditor"
                Accessible.name: backend.fileName
                bottomPadding: liveEmbeds.padding + liveFormulae.padding
                x: Math.round((editorFlick.width - width) / 2)
                y: chips.y + (chips.visible ? chips.height + win.ui.gap12 - decorations.foldedHeight : 0)
                readOnly: graphLayer.active || win.viewMode === "read"
                width: win.editorWidth
                // contentHeight is the cached layout height; reading implicitHeight
                // here re-ran the layout mid-binding while the width animated.
                height: Math.max(editorFlick.height - y - 96, contentHeight + topPadding + bottomPadding + 20)
                text: ""
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                persistentSelection: true
                onActiveFocusChanged: { if (activeFocus) win.hadCaret = true; else win.settleTitle(false); }
                activeFocusOnPress: true
                color: win.textColor
                selectedTextColor: win.selectionTextColor
                selectionColor: win.selectionFill
                font.family: backend.editorFont
                font.pixelSize: win.editorFontPixelSize
                font.weight: Font.Normal
                font.letterSpacing: win.letterSpacingPx
                font.wordSpacing: win.wordSpacingPx
                // Native rendering hints glyphs to the pixel grid, which is
                // crispest at whole scale factors but misplaces and unevenly
                // rasterizes glyphs at fractional ones (and goes stale when
                // the compositor delivers the fractional scale after the
                // first frame). Fall back to Qt's scalable renderer there.
                renderType: Screen.devicePixelRatio % 1 === 0 ? TextEdit.NativeRendering : TextEdit.QtRendering
                cursorDelegate: Rectangle {
                    width: 1
                    color: editor.readOnly || liveCover.titling ? "transparent" : win.textColor
                }
                onCursorRectangleChanged: editorFlick.ensureCursorVisible()

                // The caret whose line shows its markers. It waits for the
                // mouse button: markers appearing mid-click slide the text
                // under the pointer, which then selects what it never crossed.
                property int shownCaret: 0
                property bool placedByPointer: false
                property int clickedPosition: -1
                property bool pressedRendered: false
                function showCaret() {
                    if (pointer.active) return;
                    shownCaret = cursorPosition;
                    backend.setCaretPosition(cursorPosition);
                }
                PointHandler {
                    id: pointer
                    acceptedButtons: Qt.LeftButton
                    onActiveChanged: {
                        if (active) {
                            glide.stop();
                            wheelScroll.stop();
                            editor.placedByPointer = true;
                            // Whether the pressed line showed its rendered
                            // links, not their Markdown, when the press began.
                            const at = editor.positionAt(point.position.x, point.position.y);
                            const lineOf = p => editor.text.lastIndexOf("\n", p - 1);
                            editor.pressedRendered = win.viewMode === "live" && lineOf(at) !== lineOf(editor.shownCaret);
                            return;
                        }
                        // The line left behind may fold up; the clicked one stays put.
                        const before = editor.positionToRectangle(editor.cursorPosition).y;
                        editor.showCaret();
                        const moved = editor.positionToRectangle(editor.cursorPosition).y - before;
                        if (moved && !win.typewriter)
                            editorFlick.scrollTo(editorFlick.clampContentY(editorFlick.contentY + moved));
                        editorFlick.ensureCursorVisible();
                    }
                }
                function skipHeader() {
                    if (!win.bodyStart || selectionStart >= win.bodyStart || win.bodyStart > length) return;
                    if (selectionEnd <= win.bodyStart) cursorPosition = win.bodyStart;
                    else if (cursorPosition === selectionStart) select(selectionEnd, win.bodyStart);
                    else select(win.bodyStart, selectionEnd);
                }
                onSelectionStartChanged: skipHeader()
                onCursorPositionChanged: {
                    if (cursorPosition < win.bodyStart) skipHeader();
                    showCaret();
                    if (win.titlePending) {
                        const line = backend.titleLine();
                        if (cursorPosition < line.start || cursorPosition > line.end) Qt.callLater(win.settleTitle, false);
                    }
                    if (win.popoverKind !== "") Qt.callLater(win.refreshPopover);
                }
                onFontChanged: {
                    backend.documentFontChanged();
                    decorations.scheduleSpacing();
                }

                // One edit command, so a single undo takes the change back.
                function replaceText(start, end, replacement) {
                    if (!readOnly) backend.replaceRange(start, end, replacement);
                }

                // A note may end exactly at the closing delimiter. Insert its
                // missing line break together with the first body text.
                readonly property bool needsBodyBreak: win.bodyStart > 0 && length === win.bodyStart
                                                       && !yaml.header.endsWith("\n")
                function replaceSelectionWith(replacement) {
                    if (needsBodyBreak && !replacement.startsWith("\n")) replacement = "\n" + replacement;
                    EditorMutations.replaceRange(editor, selectionStart, selectionEnd, replacement);
                }

                function wrapSelection(marker) {
                    forceActiveFocus();
                    EditorMutations.toggleWrap(editor, marker,
                                               backend.emphasisSpanAt(cursorPosition, marker));
                }

                function insertLink() {
                    forceActiveFocus();
                    var start = selectionStart;
                    var end = selectionEnd;
                    var selected = text.slice(start, end);
                    var url = backend.clipboardUrl();
                    var label = selected.length > 0 ? selected : "link text";
                    var markdown = markdownLink(label, url.length > 0 ? url : "https://");
                    var labelLength = escapeMarkdownLinkText(label).length;
                    if (selected.length === 0) {
                        EditorMutations.replaceRange(editor, start, end, markdown,
                                                     1, 1 + labelLength);
                    } else if (url.length === 0) {
                        EditorMutations.replaceRange(editor, start, end, markdown,
                                                     labelLength + 3,
                                                     markdown.length - 1);
                    } else {
                        EditorMutations.replaceRange(editor, start, end, markdown);
                    }
                }

                function smartReturn(softBreak) {
                    if (softBreak) {
                        replaceSelectionWith("\n");
                        return;
                    }
                    var lineStart = text.lastIndexOf("\n", cursorPosition - 1) + 1;
                    var line = text.slice(lineStart, cursorPosition);
                    if (backend.insideFence(cursorPosition)) {
                        replaceSelectionWith("\n");
                        return;
                    }
                    var match = line.match(/^(\s*)([-+*]|\d+[.)]|>+)\s+(.*)$/);
                    if (match) {
                        if (match[3].length === 0) {
                            EditorMutations.replaceRange(editor, lineStart,
                                                         cursorPosition, "\n");
                        } else {
                            var marker = match[2];
                            if (/^\d/.test(marker))
                                marker = (parseInt(marker) + 1) + marker.slice(-1);
                            replaceSelectionWith("\n" + match[1] + marker + " ");
                        }
                        return;
                    }
                    // One Return is one line, everywhere but under a table, where
                    // the next line would be read as another of its rows.
                    replaceSelectionWith(/^\s*\|.*\|\s*$/.test(line) ? "\n\n" : "\n");
                }

                // Tab nests the list items the caret or selection touches four
                // spaces deeper, and Shift+Tab lifts them back out by the same
                // step. Lines that are neither items, their indented
                // continuations, nor blank, and code fences, leave Tab alone.
                function indentListItems(outdent) {
                    // "* * *" and "- - -" are rules, not items.
                    var listItem = function(line) {
                        return /^[ \t]*(?:[-+*]|\d+[.)])[ \t]/.test(line)
                            && !/^ {0,3}([-*])([ \t]*\1){2,}[ \t]*$/.test(line);
                    };
                    // A tab runs to the next four-column stop.
                    var columns = function(line) {
                        return line.match(/^[ \t]*/)[0].split("").reduce(function(column, c) {
                            return c === "\t" ? column + 4 - column % 4 : column + 1;
                        }, 0);
                    };

                    // A selection that ends at the start of a line leaves it be.
                    // lastIndexOf would read -1 as 0, a newline right there.
                    var start = selectionStart > 0 ? text.lastIndexOf("\n", selectionStart - 1) + 1 : 0;
                    var end = text.indexOf("\n", Math.max(start, selectionEnd - 1));
                    if (end < 0)
                        end = text.length;
                    var lines = text.slice(start, end).split("\n");
                    // The selection starts at an item and holds only lines that
                    // belong to one: other items, blanks, and indented lines.
                    // A fence indented under an item moves along with it whole;
                    // a selection that starts or ends inside code would split it.
                    var filled = lines.filter(function(line) { return /\S/.test(line); });
                    if (!listItem(filled[0] || "")
                        || filled.some(function(line) { return /^\S/.test(line) && !listItem(line); })
                        || backend.insideFence(start)
                        || backend.insideFence(end))
                        return false;

                    // Every line moves by the same step, so the nesting within
                    // the selection is kept. Four spaces nest under any marker
                    // up to "99.", and Shift+Tab lifts no further than the
                    // shallowest line can go.
                    var step = outdent ? -Math.min.apply(null, [4].concat(filled.map(columns))) : 4;
                    if (step === 0)
                        return true;
                    var moved = lines.map(function(line) {
                        var lead = line.match(/^[ \t]*/)[0];
                        return /\S/.test(line)
                            ? " ".repeat(columns(line) + step) + line.slice(lead.length)
                            : line;
                    });
                    var nested = moved.join("\n");
                    var from = Math.max(start, selectionStart + moved[0].length - lines[0].length);
                    // Neither end of the selection leaves its line, even when
                    // the indent it sat in is gone.
                    var lastStart = start + nested.length - moved[moved.length - 1].length;
                    var to = Math.max(from, lastStart, selectionEnd + nested.length - (end - start));
                    var forward = cursorPosition === selectionEnd;
                    replaceText(start, end, nested);
                    select(forward ? from : to, forward ? to : from);
                    return true;
                }

                function escapeMarkdownLinkText(linkText) {
                    return linkText.replace(/\\/g, "\\\\")
                                   .replace(/\[/g, "\\[")
                                   .replace(/\]/g, "\\]");
                }

                function escapeMarkdownLinkDestination(linkUrl) {
                    return linkUrl.replace(/\\/g, "\\\\")
                                  .replace(/\(/g, "\\(")
                                  .replace(/\)/g, "\\)");
                }

                function markdownLink(label, url) {
                    return "[" + escapeMarkdownLinkText(label) + "]("
                        + escapeMarkdownLinkDestination(url) + ")";
                }

                function pasteClipboardUrlAsMarkdownLink() {
                    var start = selectionStart;
                    var end = selectionEnd;
                    if (start === end)
                        return false;

                    var url = backend.clipboardUrl();
                    if (url === "")
                        return false;

                    var selected = text.slice(start, end);
                    var leading = selected.match(/^\s*/)[0];
                    var trailing = selected.match(/\s*$/)[0];
                    var linkText = selected.slice(leading.length,
                                                  selected.length - trailing.length);
                    if (linkText === "")
                        return false;

                    replaceSelectionWith(leading + markdownLink(linkText, url) + trailing);
                    return true;
                }

                DropArea {
                    anchors.fill: parent
                    enabled: !editor.readOnly
                    onDropped: drop => {
                        const format = drop.formats.find(f => f.startsWith("image/"))
                        const pos = editor.positionAt(drop.x, drop.y)
                        if (drop.hasUrls) {
                            if (win.insertImages(drop.urls, pos, pos)) drop.accept(Qt.CopyAction)
                            return
                        }
                        const embed = format ? attachments.dropData(attachments.root, attachments.folder, drop.getDataAsArrayBuffer(format)) : ""
                        if (!embed) return
                        EditorMutations.replaceRange(editor, pos, pos, embed)
                        drop.accept(Qt.CopyAction)
                    }
                }

                function pasteClipboardAsPlainText() {
                    var pastedText = backend.clipboardText();
                    var table = backend.insideFence(cursorPosition) ? "" : win.tableFromTabs(pastedText);
                    if (table) {
                        var lineStart = selectionStart === 0 || text.charAt(selectionStart - 1) === "\n";
                        replaceSelectionWith((lineStart ? "" : "\n") + table + "\n");
                        return;
                    }
                    if (pastedText.length > 0)
                        replaceSelectionWith(pastedText);
                }

                function moveCursorVisibly(direction) {
                    if (selectionStart !== selectionEnd) {
                        cursorPosition = direction > 0 ? selectionEnd : selectionStart;
                        return;
                    }

                    var pos = backend.cursorPositionStep(cursorPosition, direction);
                    cursorPosition = Math.max(0, Math.min(length, pos));
                }

                function movePage(direction, extendSelection) {
                    var pageStep = Math.max(win.editorFontPixelSize,
                                            editorFlick.height - win.editorFontPixelSize * 2);
                    var rect = cursorRectangle;
                    var targetY = rect.y + rect.height / 2 + direction * pageStep;
                    var target = positionAt(rect.x, Math.max(0, targetY));
                    if (extendSelection)
                        moveCursorSelection(target, TextEdit.SelectCharacters);
                    else
                        cursorPosition = target;
                }

                Keys.priority: Keys.BeforeItem
                // While the popover is open its keys reach it, ahead of the
                // window's Esc that leaves focus mode.
                Keys.onShortcutOverride: function(event) {
                    if (selectionBar.visible && event.key === Qt.Key_Escape) event.accepted = true;
                    if (popover.opened && [Qt.Key_Escape, Qt.Key_Up, Qt.Key_Down, Qt.Key_Return,
                                           Qt.Key_Enter, Qt.Key_Tab].indexOf(event.key) >= 0)
                        event.accepted = true;
                }
                Keys.onPressed: function(event) {
                    placedByPointer = false;
                    if (selectionBar.visible && event.key === Qt.Key_Escape) {
                        selectionBar.settled = false;
                        event.accepted = true;
                        return;
                    }
                    if (readOnly) return;
                    if (needsBodyBreak && event.text >= " " && event.key !== Qt.Key_Delete
                            && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
                        replaceSelectionWith(event.text);
                        event.accepted = true;
                        return;
                    }
                    if (win.bodyStart && event.key === Qt.Key_Backspace && cursorPosition <= win.bodyStart
                            && selectionStart === selectionEnd) {
                        event.accepted = true;
                        return;
                    }
                    // TextEdit would undo on its own, one Qt step at a time.
                    if (event.matches(StandardKey.Undo)) {
                        win.undoEdit();
                        event.accepted = true;
                        return;
                    }
                    if (event.matches(StandardKey.Redo)
                            || (event.key === Qt.Key_Z && event.modifiers === (Qt.ControlModifier | Qt.ShiftModifier))
                            || (event.key === Qt.Key_Y && event.modifiers === Qt.ControlModifier)) {
                        win.redoEdit();
                        event.accepted = true;
                        return;
                    }
                    if (popover.opened && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
                        if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                            popover.move(event.key === Qt.Key_Up ? -1 : 1);
                            event.accepted = true;
                            return;
                        }
                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Tab) {
                            win.acceptPopover(popover.currentIndex);
                            event.accepted = true;
                            return;
                        }
                        if (event.key === Qt.Key_Escape) {
                            // The [[ or / stays as typed.
                            win.closePopover();
                            event.accepted = true;
                            return;
                        }
                    }
                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                            && (event.modifiers & Qt.ControlModifier)
                            && !(event.modifiers & (Qt.AltModifier | Qt.MetaModifier | Qt.ShiftModifier))) {
                        if (win.activateAtCaret())
                            event.accepted = true;
                        return;
                    }
                    if ((event.text === "[" || event.text === "/") && selectionStart === selectionEnd) {
                        const kind = event.text === "[" ? "wiki" : "slash";
                        const at = cursorPosition;
                        Qt.callLater(function() { win.maybeOpenPopover(kind, at); });
                    }
                    var pasteKey = (event.key === Qt.Key_V)
                        && (event.modifiers & Qt.ControlModifier)
                        && !(event.modifiers & (Qt.AltModifier | Qt.MetaModifier | Qt.ShiftModifier));
                    var shiftInsert = (event.key === Qt.Key_Insert)
                        && (event.modifiers & Qt.ShiftModifier)
                        && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier));
                    if (pasteKey || shiftInsert) {
                        const embed = attachments.pasteImage(attachments.root, attachments.folder);
                        if (embed) replaceSelectionWith(embed);
                        else if (!pasteClipboardUrlAsMarkdownLink())
                            pasteClipboardAsPlainText();
                        event.accepted = true;
                        return;
                    }

                    var pageKey = event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp;
                    var documentEdgeKey = (event.key === Qt.Key_Home || event.key === Qt.Key_End)
                        && (event.modifiers & Qt.ControlModifier);
                    if (pageKey || documentEdgeKey)
                        scrollLinger.restart();

                    var returnKey = event.key === Qt.Key_Return || event.key === Qt.Key_Enter;
                    var commandModifier = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier);
                    if (!commandModifier && (returnKey || event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)
                            && tablePill.run(returnKey ? "enter" : (event.key === Qt.Key_Backtab
                                || (event.modifiers & Qt.ShiftModifier)) ? "previous" : "next")) {
                        event.accepted = true;
                    } else if (returnKey && !commandModifier) {
                        smartReturn(event.modifiers & Qt.ShiftModifier);
                        event.accepted = true;
                    } else if (!commandModifier && !(event.modifiers & Qt.ShiftModifier)
                               && event.key === Qt.Key_Right) {
                        moveCursorVisibly(1);
                        event.accepted = true;
                    } else if (!commandModifier && !(event.modifiers & Qt.ShiftModifier)
                               && event.key === Qt.Key_Left) {
                        moveCursorVisibly(-1);
                        event.accepted = true;
                    } else if (!commandModifier
                               && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)
                               && indentListItems(event.key === Qt.Key_Backtab
                                                  || (event.modifiers & Qt.ShiftModifier))) {
                        event.accepted = true;
                    } else if (!commandModifier && event.key === Qt.Key_Tab && !(event.modifiers & Qt.ShiftModifier)
                               && win.hostWindow.settings && win.hostWindow.settings.indentText !== "\t") {
                        // Settings › Tab key: spaces in place of a tab.
                        EditorMutations.replaceRange(editor, selectionStart, selectionEnd, win.hostWindow.settings.indentText);
                        event.accepted = true;
                    } else if (!commandModifier
                               && (event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp)) {
                        movePage(event.key === Qt.Key_PageDown ? 1 : -1,
                                 event.modifiers & Qt.ShiftModifier);
                        event.accepted = true;
                    }
                }

                onTextChanged: {
                    hoveredLinkUrl = "";
                    if (win.popoverKind !== "") Qt.callLater(win.refreshPopover);
                    if (win.searchUpdating)
                        return;
                    var contentChanged = backend.editorTextChanged();
                    if (contentChanged) { placedByPointer = false; win.titleEdited(); }
                    // Before the next frame, or the new line shows out of place.
                    decorations.settleSpacing();
                    if (win.searchOpen && contentChanged)
                        win.updateSearch(false);
                }

                Text {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    text: qsTr("# Start writing")
                    visible: editor.length === 0 && !editor.activeFocus
                    color: win.mutedColor
                    font.family: editor.font.family
                    font.pixelSize: editor.font.pixelSize
                    font.weight: editor.font.weight
                }

                property string hoveredLinkUrl: ""
                property real linkHoverX: 0
                property real linkHoverY: -1

                // positionAt() snaps to the nearest caret, even past the end of a
                // line, so only count a character the pointer is inside: the one
                // on either side of that caret, whichever way the text runs.
                function linkUrlUnder(x, y) {
                    const position = linkPositionUnder(x, y);
                    return position < 0 ? "" : backend.linkUrlAt(position);
                }

                function linkPositionUnder(x, y) {
                    var caret = positionAt(x, y);
                    for (var position = Math.max(0, caret - 1);
                         position <= caret && position < length; ++position) {
                        var box = positionToRectangle(position);
                        var next = positionToRectangle(position + 1);
                        // A hidden marker has no width; only a line's last
                        // character needs an estimate.
                        var edge = next.y === box.y
                            ? next.x : box.x + writerFontMetrics.averageCharacterWidth;
                        if (y >= box.y && y < box.y + box.height
                                && x >= Math.min(box.x, edge) && x < Math.max(box.x, edge))
                            return position;
                    }
                    return -1;
                }

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.NoButton
                    hoverEnabled: true
                    // A rendered link takes a click like a link on a page.
                    property bool overLink: false
                    cursorShape: overLink ? Qt.PointingHandCursor : Qt.IBeamCursor
                    onPositionChanged: (mouse) => {
                        editor.linkHoverX = mouse.x;
                        editor.linkHoverY = mouse.y;
                        const pos = editor.linkPositionUnder(mouse.x, mouse.y);
                        const target = pos >= 0 && win.viewMode === "live" ? backend.wikiLinkAt(pos) : "";
                        const url = pos < 0 ? "" : backend.linkUrlAt(pos);
                        const rawPos = editor.positionAt(mouse.x, mouse.y);
                        overLink = (target !== "" || url !== "" || backend.tagAt(rawPos) !== "") && win.viewMode === "live" && !editor.readOnly
                            && editor.text.lastIndexOf("\n", Math.max(pos, rawPos) - 1) !== editor.text.lastIndexOf("\n", editor.shownCaret - 1);
                        const pdf = (target || url) && win.viewMode === "live"
                            ? win.workspace.pdfLink(target || url, backend.fileUrl, !!target) : null;
                        const web = !pdf?.path && /^https?:/i.test(url) && win.hostWindow && win.hostWindow.webLinkCard;
                        editor.hoveredLinkUrl = pdf?.path || web ? "" : url;
                        if (web) win.hostWindow.webLinkCard.track(editor, mouse.x, mouse.y, url);
                        else if (win.hostWindow && win.hostWindow.webLinkCard) win.hostWindow.webLinkCard.leave(editor);
                        if (pdf?.path) {
                            win.hostWindow.pagePreview.track(editor, mouse.x, mouse.y, pdf.path, pdf.page, mouse.modifiers, 600, pdf);
                            return;
                        }
                        const hit = target ? vault.resolveAnchor(target, win.library.currentPath) : null;
                        const preview = win.hostWindow.pagePreview;
                        if (hit && hit.path) preview.track(editor, mouse.x, mouse.y, hit.path, hit.position, mouse.modifiers, 600);
                        else preview.leave(editor);
                    }
                    onExited: {
                        editor.linkHoverY = -1;
                        overLink = false;
                        editor.hoveredLinkUrl = "";
                        win.hostWindow.pagePreview.leave(editor);
                        if (win.hostWindow.webLinkCard) win.hostWindow.webLinkCard.leave(editor);
                    }
                }

                // Ctrl+click follows a [[link]] or a web link.
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    acceptedModifiers: editor.readOnly ? Qt.NoModifier : Qt.ControlModifier
                    onTapped: function(eventPoint) {
                        const position = editor.positionAt(eventPoint.position.x, eventPoint.position.y);
                        const target = backend.wikiLinkAt(position);
                        if (target !== "") {
                            win.openWikiLink(target);
                            return;
                        }
                        const pdf = win.pdfAt(position);
                        if (pdf) { win.hostWindow.openPdf(pdf); return; }
                        const url = backend.linkUrlAt(position);
                        if (/^(https?|mailto|ftp):/i.test(url))
                            Qt.openUrlExternally(url);
                    }
                }

                // In source and on the caret line the raw task syntax remains clickable.
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    acceptedModifiers: Qt.NoModifier
                    enabled: !editor.readOnly
                    onTapped: function(eventPoint) {
                        const position = editor.positionAt(eventPoint.position.x, eventPoint.position.y);
                        const pdf = win.viewMode === "live" ? win.pdfAt(position) : null;
                        if (pdf) { win.hostWindow.openPdf(pdf); return; }
                        // A link drawn as a link opens with a plain click, as
                        // on a page; once its Markdown shows, clicks edit it.
                        // It waits out a double click, which selects the word instead.
                        if (tapCount === 1 && editor.pressedRendered && editor.selectionStart === editor.selectionEnd) {
                            const wiki = backend.wikiLinkAt(position);
                            const web = wiki === "" ? backend.linkUrlAt(position) : "";
                            const tag = wiki === "" && web === "" ? backend.tagAt(position) : "";
                            if (wiki !== "" || /^(https?|mailto|ftp):/i.test(web) || tag !== "") {
                                linkOpener.wiki = wiki;
                                linkOpener.web = web;
                                linkOpener.tag = tag;
                                linkOpener.restart();
                                editor.clickedPosition = editor.cursorPosition;
                                return;
                            }
                        }
                        backend.toggleTask(position, true);
                        if (tapCount === 1) editor.clickedPosition = editor.selectionStart === editor.selectionEnd ? editor.cursorPosition : -1;
                    }
                    // The first click may have moved the text by showing its
                    // markers; the word is still the one that was clicked.
                    onDoubleTapped: {
                        linkOpener.stop();
                        if (tapCount !== 2 || editor.clickedPosition < 0) return;
                        editor.cursorPosition = editor.clickedPosition;
                        editor.selectWord();
                    }
                }

                Timer {
                    id: linkOpener
                    property string wiki
                    property string web
                    property string tag
                    interval: Qt.styleHints.mouseDoubleClickInterval
                    onTriggered: {
                        if (wiki !== "") win.openWikiLink(wiki);
                        else if (web !== "") Qt.openUrlExternally(web);
                        else if (tag !== "" && win.hostWindow && win.hostWindow.sidebarView) {
                            win.hostWindow.showSidebar();
                            win.hostWindow.sidebarView.searchTag(tag);
                        }
                    }
                }

                EditorPopover {
                    id: popover
                    objectName: "editorPopover"
                    ui: win.ui
                    wide: win.hostWindow && win.hostWindow.width >= 1100
                    acceptHint: win.popoverKind === "wiki" ? qsTr("Link") : win.popoverKind === "new-template" ? qsTr("Create") : qsTr("Insert")
                    onPicked: function(index) { win.acceptPopover(index); }
                    onClosed: if (win.popoverKind !== "" && rows.length > 0) win.closePopover()
                }

                ToolTip {
                    visible: editor.hoveredLinkUrl.length > 0
                    x: editor.linkHoverX + 12
                    y: editor.linkHoverY + 20
                    contentItem: Label {
                        objectName: "linkTooltipText"
                        // A destination is document text; AutoText would render
                        // one that looks like HTML instead of showing it.
                        textFormat: Text.PlainText
                        text: editor.hoveredLinkUrl
                        font.family: backend.editorFont
                        font.pixelSize: win.scaledSize(12)
                        elide: Text.ElideMiddle
                    }
                    width: Math.min(implicitWidth, win.width - 32)
                }

                Component.onCompleted: {
                    backend.attachDocument(textDocument);
                    win.ui.appearance.attach(backend, textDocument);
                    decorations.attach(textDocument);
                    yaml.attach(textDocument);
                    if (win.visible) forceActiveFocus();
                    workspace.documentReady(win.tabIndex);
                    foldRestore.restart();
                }
            }
        }

        // Focus mode's dimming and goal HUD, drawn over the text (W2-G).
        FocusOverlay {
            anchors.fill: editorFlick
            ui: win.ui
            pane: win
            editor: editor
            flick: editorFlick
            document: backend
            host: win.hostWindow
            active: win.chromeHidden
        }



        // The find bar floats over the top of the text, centered on the
        // column, on the same surface as the palette.
        Pane {
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.topMargin: win.scaledSize(6)
            width: Math.min(win.width - win.scaledSize(24), Math.max(win.scaledSize(520), win.editorWidth))
            height: win.scaledSize(win.replaceOpen ? 76 : 40)
            visible: win.searchOpen
            z: 10
            leftPadding: win.scaledSize(14)
            rightPadding: win.scaledSize(6)
            topPadding: 0
            bottomPadding: 0
            Material.elevation: 0
            // Reaches here from either field or the buttons beside them.
            Keys.onEscapePressed: function(event) {
                win.closeSearch();
                event.accepted = true;
            }

            background: Rectangle {
                radius: win.ui.radiusCard
                color: win.ui.floating
                border.color: win.ui.outline
            }

            RowLayout {
                anchors.fill: parent
                spacing: 8

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    TextInput {
                        id: searchField
                        objectName: "searchField"
                        Accessible.name: qsTr("Find")
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        height: win.replaceOpen ? parent.height / 2 : parent.height
                        verticalAlignment: TextInput.AlignVCenter
                        selectByMouse: true
                        activeFocusOnTab: true
                        color: win.textColor
                        selectionColor: win.selectionFill
                        selectedTextColor: win.selectionTextColor
                        font.pixelSize: win.ui.title
                        clip: true
                        onTextChanged: searchDelay.restart()
                        Keys.onReturnPressed: function(event) {
                            win.moveSearch((event.modifiers & Qt.ShiftModifier) ? -1 : 1);
                            event.accepted = true;
                        }
                    }

                    TextInput {
                        id: replaceField
                        objectName: "replaceField"
                        Accessible.name: qsTr("Replace with")
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: parent.height / 2
                        visible: win.replaceOpen
                        verticalAlignment: TextInput.AlignVCenter
                        selectByMouse: true
                        activeFocusOnTab: true
                        clip: true
                        color: win.textColor
                        selectionColor: win.selectionFill
                        selectedTextColor: win.selectionTextColor
                        font.pixelSize: win.ui.title
                        Keys.onReturnPressed: replaceCurrentButton.clicked()
                    }

                    Label {
                        anchors.verticalCenter: replaceField.verticalCenter
                        text: qsTr("Replace with")
                        visible: win.replaceOpen && replaceField.text.length === 0
                        color: win.mutedColor
                        font.pixelSize: win.ui.title
                    }

                    Label {
                        anchors.verticalCenter: searchField.verticalCenter
                        text: qsTr("Find")
                        visible: searchField.text.length === 0
                        color: win.mutedColor
                        font.pixelSize: win.ui.title
                    }
                }

                Label {
                    Layout.preferredWidth: win.scaledSize(58)
                    Layout.fillHeight: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: win.searchMatches.length === 0
                        ? "0/0"
                        : (win.searchMatchIndex + 1) + "/" + win.searchMatches.length
                    color: win.ui.muted
                    font.family: win.ui.uiFont
                    font.pixelSize: win.ui.small
                }

                Button {
                    id: replaceCurrentButton
                    objectName: "replaceButton"
                    visible: win.replaceOpen
                    text: qsTr("Replace")
                    flat: true
                    font.pixelSize: win.ui.small
                    onClicked: {
                        win.flushSearch();
                        if (win.searchMatchIndex < 0) return;
                        var start = win.searchMatches[win.searchMatchIndex];
                        var replacement = replaceField.text;
                        EditorMutations.replaceRange(editor, start,
                                                     start + searchField.text.length,
                                                     replacement);
                        // Carry on past what was just written, so a replacement
                        // the query also matches is not found again.
                        win.searchMatches = backend.searchMatches(searchField.text).filter(pos => pos >= win.bodyStart);
                        win.searchMatchIndex = win.matchAtOrAfter(start + replacement.length);
                        win.showSearchMatch(true);
                    }
                }

                Button {
                    objectName: "replaceAllButton"
                    visible: win.replaceOpen
                    text: qsTr("All")
                    flat: true
                    font.pixelSize: win.ui.small
                    onClicked: {
                        win.flushSearch();
                        var query = searchField.text;
                        var matches = win.searchMatches;
                        if (query.length === 0 || matches.length === 0) return;
                        // One replacement over the span of every match, so a
                        // single undo takes them all back.
                        var first = matches[0];
                        var replaced = "";
                        var position = first;
                        for (var i = 0; i < matches.length; ++i) {
                            replaced += editor.text.slice(position, matches[i]) + replaceField.text;
                            position = matches[i] + query.length;
                        }
                        EditorMutations.replaceRange(editor, first, position, replaced);
                        win.updateSearch(false);
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: win.scaledSize(20)
                    color: win.ui.outline
                }

                SearchIconButton {
                    iconName: "up"
                    iconColor: win.textColor
                    onClicked: win.moveSearch(-1)
                }

                SearchIconButton {
                    iconName: "down"
                    iconColor: win.textColor
                    onClicked: win.moveSearch(1)
                }

                SearchIconButton {
                    iconName: "close"
                    iconColor: win.textColor
                    onClicked: win.closeSearch()
                }
            }
        }
    }

}
