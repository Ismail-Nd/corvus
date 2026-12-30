import QtQuick
import Corvus.Editor 1.0

// Every command the window offers, in one place: its id, its title (in the
// interface language), the icon that says what it does, the group the palette
// files it under, its default keys and what it does. The command palette, the
// shortcuts sheet and the menus read `entries`; wave 2's hotkey editor writes
// `keyOverrides`. A command runs through `run(id)`, which calls its own handler
// or, for the window's existing actions, `host.runCommand(id)`.
//
// Keys: `owner` says who binds a command's keys today. "registry" commands
// get their Shortcut here. "main" ones are still bound by Main.qml until it
// sets `bindMainKeys: true` in the same change that deletes its own Shortcut
// lines, and "pane" ones by DocumentPane.qml until `bindPaneKeys` is set: two
// Shortcuts on one key cancel each other out, so a key is bound in exactly
// one place. "editor" keys belong to the text field (formatting, undo) and
// are only listed here.
Item {
    id: registry
    visible: false
    width: 0
    height: 0

    // The window: its state (library, workspace, panes, toggles) and its
    // runCommand(id). Null in a registry used only for reading the list.
    property var host: null
    // The hand-over switches described at the top.
    property bool bindMainKeys: false
    property bool bindPaneKeys: false
    // id → [sequences] that replace a command's default keys.
    // Read back from the settings, where Settings › Hotkeys keeps them as JSON.
    property var keyOverrides: {
        const stored = typeof backend !== "undefined" && backend.uiState ? backend.uiState("keyOverrides", "") : "";
        try {
            const parsed = JSON.parse(stored);
            return parsed && typeof parsed === "object" && !Array.isArray(parsed) ? parsed : {};
        } catch (e) {
            return {};
        }
    }
    // Command ids, most recently run first, remembered between sessions.
    // Stored as one line per id: settings keep a string, not a JS array.
    property var recent: {
        const stored = typeof backend !== "undefined" && backend.uiState ? backend.uiState("recentCommands", "") : "";
        return typeof stored === "string" && stored !== "" ? stored.split("\n") : [];
    }
    readonly property int recentLimit: 5

    signal ran(string id)

    // Groups in the order the palette lists them (§5.7).
    readonly property var groupOrder: ["note", "view", "navigation", "insert", "vault"]
    readonly property var groupTitles: ({
        recent: qsTr("Recent"), note: qsTr("Note"), view: qsTr("View"),
        navigation: qsTr("Navigation"), insert: qsTr("Insert"), vault: qsTr("Vault")
    })

    readonly property bool hasHost: host !== null && host !== undefined
    readonly property var library: hasHost ? host.library : null
    readonly property bool hasFolder: hasHost && host.workspace && host.workspace.folder.toString() !== ""
    readonly property bool hasNote: library !== null && library !== undefined && library.currentPath !== ""
    readonly property bool hasPane: hasHost && host.activePane !== null && host.activePane !== undefined

    readonly property bool multiplePanes: hasPane && host.workspace.panes.length > 1

    // A BaseView listens to index changes. Only keep one for the duration of creation.
    Component { id: baseCreator; BaseView {} }

    // The commands, grouped. `keys` are portable sequences ("Ctrl+Shift+P");
    // the first is the one shown. `palette: false` keeps a command out of the
    // palette (it only means something with the editor focused) while the
    // shortcuts sheet still lists it.
    readonly property var definitions: [
        { id: "open-graph", group: "view", icon: "link", title: qsTr("Open graph"), keys: ["Ctrl+G"], owner: "registry",
          enabled: hasFolder && library !== null && !(hasPane && host.activePane.searchOpen),
          run: function() { registry.host.openGraph(); } },
        // NAVIGATION
        { id: "switch", group: "navigation", icon: "search", title: qsTr("Go to note"), keys: ["Ctrl+O"], owner: "pane",
          run: function() { registry.openPalette("notes"); } },
        { id: "palette", group: "navigation", icon: "command", title: qsTr("Command palette"), keys: ["Ctrl+P", "Ctrl+Shift+P"], owner: "main",
          run: function() { registry.openPalette("commands"); } },
        { id: "heading", group: "navigation", icon: "outline", title: qsTr("Go to heading"), keys: [], owner: "registry",
          enabled: hasPane, run: function() { registry.openPalette("headings"); } },
        { id: "tag", group: "navigation", icon: "tag", title: qsTr("Go to tag"), keys: [], owner: "registry",
          enabled: library !== null, run: function() { registry.openPalette("tags"); } },
        { id: "search-notes", group: "navigation", icon: "search", title: qsTr("Search all notes"), keys: ["Ctrl+Shift+F"], owner: "main" },
        { id: "home", group: "navigation", icon: "home", title: qsTr("Home"), keys: ["Ctrl+Shift+H"], owner: "registry" },
        { id: "daily", group: "navigation", icon: "calendar", title: qsTr("Open today's note"), keys: ["Ctrl+Shift+D"], owner: "main",
          enabled: library !== null && hasFolder },
        { id: "daily-settings", group: "vault", icon: "settings", title: qsTr("Daily note settings"), keys: [], owner: "registry", enabled: hasFolder },
        { id: "calendar", group: "navigation", icon: "calendar", title: qsTr("Open calendar"), keys: [], owner: "registry",
          enabled: hasFolder && library !== null },
        { id: "yesterday", group: "navigation", icon: "calendar", title: qsTr("Open yesterday's note"), keys: [], owner: "registry",
          enabled: hasFolder && library !== null, run: function() { registry.library.stepDaily(-1, true); } },
        { id: "tomorrow", group: "navigation", icon: "calendar", title: qsTr("Open tomorrow's note"), keys: [], owner: "registry",
          enabled: hasFolder && library !== null, run: function() { registry.library.stepDaily(1, true); } },
        { id: "previous-daily", group: "navigation", icon: "chevron-left", title: qsTr("Previous daily note"), keys: [], owner: "registry",
          enabled: hasFolder && library !== null, run: function() { registry.library.stepDaily(-1); } },
        { id: "next-daily", group: "navigation", icon: "chevron-right", title: qsTr("Next daily note"), keys: [], owner: "registry",
          enabled: hasFolder && library !== null, run: function() { registry.library.stepDaily(1); } },
        { id: "random-note", group: "navigation", icon: "file", title: qsTr("Open random note"), keys: [], owner: "registry",
          enabled: hasFolder && library && library.noteCount > 0, run: function() { registry.library.openRandomNote(); } },
        { id: "unique-note", group: "note", icon: "clock", title: qsTr("Create unique note"), keys: [], owner: "registry",
          enabled: hasFolder && library !== null, run: function() { registry.library.createUniqueNote(); } },
        // A board has bars of its own that F6 goes to.
        { id: "next-area", group: "navigation", icon: "tab-next", title: qsTr("Go to next area"), keys: ["F6"], owner: "registry",
          enabled: hasHost && !(hasPane && host.activePane.boardPath), run: function() { registry.host.cycleArea(1); } },
        { id: "previous-area", group: "navigation", icon: "tab-previous", title: qsTr("Go to previous area"), keys: ["Shift+F6"], owner: "registry",
          enabled: hasHost && !(hasPane && host.activePane.boardPath), run: function() { registry.host.cycleArea(-1); } },
        { id: "back", group: "navigation", icon: "tab-previous", title: qsTr("Go back"), keys: ["Alt+Left"], owner: "main" },
        { id: "forward", group: "navigation", icon: "tab-next", title: qsTr("Go forward"), keys: ["Alt+Right"], owner: "main" },
        { id: "new-tab", group: "navigation", icon: "plus", title: qsTr("New tab"), keys: ["Ctrl+N"], owner: "pane" },
        { id: "next-tab", group: "navigation", icon: "tab-next", title: qsTr("Next tab"), keys: ["Ctrl+Tab"], owner: "main",
          run: function() { registry.cycleTab(1); } },
        { id: "previous-tab", group: "navigation", icon: "tab-previous", title: qsTr("Previous tab"), keys: ["Ctrl+Shift+Tab"], owner: "main",
          run: function() { registry.cycleTab(-1); } },
        { id: "close-tab", group: "navigation", icon: "close", title: qsTr("Close tab"), keys: ["Ctrl+W"], owner: "main",
          enabled: !hasPane || !host.workspace.panes[host.workspace.activePane].activePinned },
        { id: "find", group: "navigation", icon: "search", title: hasHost && host.referenceActive ? qsTr("Search in PDF") : qsTr("Find in note"),
          enabled: !hasPane || !host.referenceActive || (host.activePane.pdf && host.activePane.ready), keys: ["Ctrl+F"], owner: "pane" },
        { id: "search-pdf", group: "navigation", icon: "search", title: qsTr("Search in PDF"),
          keys: [], owner: "registry", enabled: hasPane && !host.referenceActive && !!host.visiblePdf },
        { id: "replace", group: "navigation", icon: "replace", title: qsTr("Find and replace"), keys: ["Ctrl+H"], owner: "pane" },

        // NOTE
        { id: "add-property", group: "note", icon: "tag", title: qsTr("Add property"), keys: ["Ctrl+;"], owner: "registry",
          enabled: hasPane && host.viewMode === "live", run: function() { registry.host.activePane.editProperty(null, ""); } },
        { id: "save", group: "note", icon: "save", title: qsTr("Save"), keys: ["Ctrl+S"], owner: "pane" },
        { id: "save-as", group: "note", icon: "save", title: qsTr("Save as…"), keys: ["Ctrl+Shift+S"], owner: "pane" },
        { id: "quote-to-note", group: "navigation", icon: "quote", title: qsTr("Quote to note"),
          keys: ["Ctrl+Shift+Q"], owner: "registry", enabled: hasPane && !!host.activePane.canQuote,
          run: function() { registry.host.activePane.quote(); } },
        { id: "set-source", group: "navigation", icon: "file", title: qsTr("Set this reference as the note's source"), keys: [], owner: "registry", enabled: hasHost && host.referenceActive && !host.homeActive },
        { id: "reference", group: "navigation", icon: "panel-right", title: qsTr("Open reference beside…"), keys: [], owner: "registry" },
        { id: "open", group: "note", icon: "folder-open", title: qsTr("Open file…"), keys: ["Ctrl+Alt+O"], owner: "registry" },
        { id: "rename", group: "note", icon: "edit", title: qsTr("Rename note…"), keys: ["F2"], owner: "main", enabled: hasNote },
        { id: "bookmarks", group: "view", icon: "star", title: qsTr("Show bookmarks"), keys: [], owner: "registry", enabled: hasFolder },
        { id: "bookmark-heading", group: "note", icon: "hash", title: qsTr("Bookmark this heading"), keys: [], owner: "registry", enabled: hasPane && hasNote },
        { id: "bookmark-search", group: "navigation", icon: "search", title: qsTr("Bookmark this search"), keys: [], owner: "registry", enabled: hasFolder },
        { id: "pin", group: "note", icon: "star", title: hasNote && library.currentPinned ? qsTr("Remove bookmark") : qsTr("Bookmark this note"),
          keys: [], owner: "registry", enabled: hasNote },
        { id: "trash", group: "note", icon: "trash", title: qsTr("Move note to trash…"), keys: [], owner: "registry", enabled: hasNote },
        { id: "export-html", group: "note", icon: "export", title: qsTr("Export as HTML…"), keys: [], owner: "registry", enabled: library !== null },
        { id: "export-pdf", group: "note", icon: "export", title: qsTr("Export as PDF…"), keys: [], owner: "registry", enabled: library !== null },
        { id: "print", group: "note", icon: "print", title: qsTr("Print…"), keys: ["Ctrl+Alt+P"], owner: "pane" },
        { id: "copy-html", group: "note", icon: "copy", title: qsTr("Copy as HTML"), keys: ["Ctrl+Shift+C"], owner: "pane" },
        { id: "undo", group: "note", icon: "undo", title: qsTr("Undo"), keys: ["Ctrl+Z"], owner: "editor", palette: false },
        { id: "redo", group: "note", icon: "redo", title: qsTr("Redo"), keys: ["Ctrl+Shift+Z", "Ctrl+Y"], owner: "editor", palette: false },

        // VIEW
        { id: "split-right", group: "view", icon: "panel-right", title: qsTr("Split right"), keys: ["Ctrl+Alt+\\"], owner: "registry",
          enabled: hasPane, run: function() { registry.host.workspace.splitPane(false); registry.host.focusEditor(); } },
        { id: "split-down", group: "view", icon: "chevron-down", title: qsTr("Split down"), keys: ["Ctrl+Alt+-"], owner: "registry",
          enabled: hasPane, run: function() { registry.host.workspace.splitPane(true); registry.host.focusEditor(); } },
        { id: "focus-pane-left", group: "view", icon: "chevron-left", title: qsTr("Focus pane left"), keys: ["Ctrl+Alt+Left"], owner: "registry",
          enabled: multiplePanes, run: function() { registry.host.paneContainer.focusDirection(-1, 0); } },
        { id: "focus-pane-right", group: "view", icon: "chevron-right", title: qsTr("Focus pane right"), keys: ["Ctrl+Alt+Right"], owner: "registry",
          enabled: multiplePanes, run: function() { registry.host.paneContainer.focusDirection(1, 0); } },
        { id: "focus-pane-up", group: "view", icon: "chevron-up", title: qsTr("Focus pane up"), keys: ["Ctrl+Alt+Up"], owner: "registry",
          enabled: multiplePanes, run: function() { registry.host.paneContainer.focusDirection(0, -1); } },
        { id: "focus-pane-down", group: "view", icon: "chevron-down", title: qsTr("Focus pane down"), keys: ["Ctrl+Alt+Down"], owner: "registry",
          enabled: multiplePanes, run: function() { registry.host.paneContainer.focusDirection(0, 1); } },
        { id: "close-pane", group: "view", icon: "close", title: qsTr("Close pane"), keys: [], owner: "registry",
          enabled: multiplePanes, run: function() { registry.host.workspace.closePane(registry.host.workspace.activePane); registry.host.focusEditor(); } },
        { id: "save-workspace", group: "view", icon: "save", title: qsTr("Save workspace…"), keys: [], owner: "registry",
          enabled: hasFolder, run: function() { registry.host.paneContainer.saveLayout(); } },
        { id: "load-workspace", group: "view", icon: "folder-open", title: qsTr("Load workspace…"), keys: [], owner: "registry",
          enabled: hasFolder && host.workspace.workspaceNames.length > 0, run: function() { registry.host.paneContainer.loadLayout(); } },
        { id: "note-history", group: "view", icon: "clock", title: qsTr("Note history…"), keys: [], owner: "registry",
          enabled: hasPane && host.current.fileUrl.toString() !== "", run: function() { registry.host.paneContainer.showHistory(); } },
        { id: "toggle-source", group: "view", icon: "code", title: qsTr("Toggle Markdown source"), keys: ["Ctrl+E"], owner: "main" },
        { id: "read", group: "view", icon: "file", title: hasHost && host.viewMode === "read" ? qsTr("Leave reading view") : qsTr("Reading view"),
          keys: ["Ctrl+Shift+R"], owner: "main" },
        { id: "sidebar", group: "view", icon: "sidebar", title: hasHost && host.sidebarVisible ? qsTr("Hide sidebar") : qsTr("Show sidebar"),
          keys: ["Ctrl+\\"], owner: "main" },
        { id: "inspector", group: "view", icon: "panel-right", title: hasHost && host.inspectorVisible ? qsTr("Hide inspector") : qsTr("Show inspector"),
          keys: ["Ctrl+Shift+B", "Ctrl+Shift+I"], owner: "main" },
        { id: "focus", group: "view", icon: "focus", title: hasHost && host.focusMode ? qsTr("Leave focus mode") : qsTr("Focus mode"),
          keys: ["Ctrl+Shift+Return"], owner: "main" },
        { id: "focus-dimming", group: "view", icon: "focus",
          title: !hasHost || host.focusDimming === "paragraph" ? qsTr("Focus mode: dim all but the sentence")
               : host.focusDimming === "sentence" ? qsTr("Focus mode: no dimming") : qsTr("Focus mode: dim all but the paragraph"),
          keys: [], owner: "registry", run: function() { if (registry.hasHost) registry.host.cycleFocusDimming(); } },
        { id: "word-stats", group: "view", icon: "hash", title: qsTr("Word count and goal…"), keys: [], owner: "registry",
          enabled: !hasHost || host.goals !== undefined,
          run: function() { if (registry.hasHost && registry.host.goals) registry.host.goals.open(); } },
        { id: "typewriter", group: "view", icon: "typewriter",
          title: hasHost && host.typewriterMode ? qsTr("Turn off typewriter scrolling") : qsTr("Turn on typewriter scrolling"), keys: [], owner: "registry" },
        { id: "fullscreen", group: "view", icon: "fullscreen", title: qsTr("Full screen"), keys: ["F11", "Meta+F"], owner: "pane" },
        { id: "font", group: "view", icon: "font", title: qsTr("Choose font…"), keys: [], owner: "registry", enabled: !hasHost || hasPane },
        { id: "bigger", group: "view", icon: "zoom-in", title: qsTr("Increase text size"), keys: ["Ctrl+=", "Ctrl++"], owner: "pane" },
        { id: "smaller", group: "view", icon: "zoom-out", title: qsTr("Decrease text size"), keys: ["Ctrl+-"], owner: "pane" },
        { id: "reset-size", group: "view", icon: "text-size", title: qsTr("Reset text size"), keys: ["Ctrl+0"], owner: "pane" },
        { id: "shortcuts", group: "view", icon: "keyboard", title: qsTr("Keyboard shortcuts"), keys: ["F1", "Ctrl+?", "Ctrl+/"], owner: "pane" },

        // INSERT (the / menu's blocks, and the editor's formatting keys)
        { id: "bold", group: "insert", icon: "bold", title: qsTr("Bold"), keys: ["Ctrl+B"], owner: "editor", palette: false },
        { id: "italic", group: "insert", icon: "italic", title: qsTr("Italic"), keys: ["Ctrl+I"], owner: "editor", palette: false },
        { id: "strikethrough", group: "insert", icon: "strikethrough", title: qsTr("Strikethrough"), keys: ["Ctrl+Shift+X"], owner: "editor", palette: false },
        { id: "highlight", group: "insert", icon: "marker", title: qsTr("Highlight"), keys: ["Ctrl+Shift+M"], owner: "editor", palette: false },
        { id: "inline-code", group: "insert", icon: "code", title: qsTr("Inline code"), keys: ["Ctrl+Shift+K"], owner: "editor", palette: false },
        { id: "insert-link", group: "insert", icon: "link", title: qsTr("Link"), keys: ["Ctrl+K"], owner: "editor", insert: true },
        { id: "insert-h1", group: "insert", icon: "heading1", title: qsTr("Heading 1"), keys: [], owner: "registry", insert: true },
        { id: "insert-h2", group: "insert", icon: "heading2", title: qsTr("Heading 2"), keys: [], owner: "registry", insert: true },
        { id: "insert-h3", group: "insert", icon: "heading3", title: qsTr("Heading 3"), keys: [], owner: "registry", insert: true },
        { id: "insert-task", group: "insert", icon: "task", title: qsTr("Task list"), keys: [], owner: "registry", insert: true },
        { id: "insert-bullet", group: "insert", icon: "list", title: qsTr("Bullet list"), keys: [], owner: "registry", insert: true },
        { id: "insert-numbered", group: "insert", icon: "list-numbered", title: qsTr("Numbered list"), keys: [], owner: "registry", insert: true },
        { id: "insert-quote", group: "insert", icon: "quote", title: qsTr("Quote"), keys: [], owner: "registry", insert: true },
        { id: "insert-code", group: "insert", icon: "code", title: qsTr("Code block"), keys: [], owner: "registry", insert: true },
        { id: "insert-table", group: "insert", icon: "table", title: qsTr("Table"), keys: [], owner: "registry", insert: true },
        { id: "insert-divider", group: "insert", icon: "divider", title: qsTr("Divider"), keys: [], owner: "registry", insert: true },
        { id: "insert-cover", group: "insert", icon: "image", title: qsTr("Add cover"), keys: [], owner: "registry", insert: true },
        { id: "insert-image", group: "insert", icon: "image", title: qsTr("Image"), keys: [], owner: "registry", insert: true },
        { id: "insert-board", group: "insert", icon: "board", title: qsTr("Drawing board"), keys: [], owner: "registry", insert: true, enabled: hasFolder },
        { id: "insert-template", group: "insert", icon: "file", title: qsTr("Insert template"), keys: [], owner: "registry", insert: true, enabled: hasFolder },
        { id: "sync-now", group: "view", icon: "sync", title: qsTr("Sync now"), keys: [], owner: "main" },
        { id: "sync-settings", group: "view", icon: "cloud", title: qsTr("Sync settings…"), keys: [], owner: "main" },
        { id: "fold-heading", group: "note", icon: "chevron-down", title: qsTr("Fold or unfold this heading"), keys: ["Ctrl+Shift+["], owner: "registry",
          enabled: hasPane && host.viewMode !== "source" && !!host.activePane.toggleHeadingFold,
          run: function() { registry.host.activePane.toggleHeadingFold(); } },
        { id: "fold-all", group: "note", icon: "chevron-up", title: qsTr("Fold all headings"), keys: [], owner: "registry",
          enabled: hasPane && host.viewMode !== "source" && !!host.activePane.foldAllHeadings,
          run: function() { registry.host.activePane.foldAllHeadings(true); } },
        { id: "unfold-all", group: "note", icon: "chevron-down", title: qsTr("Unfold all headings"), keys: ["Ctrl+Shift+]"], owner: "registry",
          enabled: hasPane && !!host.activePane.foldAllHeadings,
          run: function() { registry.host.activePane.foldAllHeadings(false); } },
        { id: "copy-heading-link", group: "note", icon: "link", title: qsTr("Copy link to this heading"), keys: [], owner: "registry",
          enabled: hasPane && hasNote && !!host.activePane.copyHeadingLink,
          run: function() { registry.host.activePane.copyHeadingLink(-1); } },
        { id: "extract-selection", group: "note", icon: "file-plus", title: qsTr("Extract selection to new note"), keys: [], owner: "registry",
          enabled: hasNote && hasPane && host.viewMode !== "read" && !!host.activePane.textEdit && !!host.activePane.textEdit.selectedText,
          run: function() { registry.host.composer.extractSelection(); } },
        { id: "merge-note", group: "note", icon: "link", title: qsTr("Merge note into…"), keys: [], owner: "registry",
          enabled: hasNote && library.noteCount > 1, run: function() { registry.host.composer.mergeNote(); } },
        { id: "new-template", group: "note", icon: "file-plus", title: qsTr("New note from template"), keys: [], owner: "registry",
          enabled: hasFolder && hasPane && host.viewMode !== "read" },
        { id: "insert-date", group: "insert", icon: "calendar", title: qsTr("Date and time"), keys: [], owner: "registry", insert: true },

        // VAULT
        { id: "new-note", group: "vault", icon: "file-plus", title: qsTr("New note"), keys: [], owner: "registry", enabled: !hasHost || hasFolder },
        { id: "new-base", group: "vault", icon: "base", title: qsTr("New base"), keys: [], owner: "registry",
          enabled: hasFolder && !!library?.rootPath,
          run: function() {
              const creator = baseCreator.createObject(registry, { library: registry.library });
              const path = creator.createBase(registry.library.rootPath, qsTr("Untitled"));
              creator.destroy();
              if (path) registry.host.workspace.openFile(Qt.resolvedUrl("file://" + path.split("/").map(encodeURIComponent).join("/")));
              else registry.host.showToast(qsTr("Could not create the base."));
          } },
        { id: "new-folder", group: "vault", icon: "folder-plus", title: qsTr("New folder"), keys: [], owner: "registry", enabled: !hasHost || hasFolder },
        { id: "choose-folder", group: "vault", icon: "folder", title: qsTr("Choose notes folder…"), keys: ["Ctrl+Shift+O"], owner: "main" },
        { id: "new-window", group: "vault", icon: "window", title: qsTr("New window"), keys: ["Ctrl+Shift+N"], owner: "main" },
        { id: "settings", group: "vault", icon: "settings", title: qsTr("Settings"), keys: ["Ctrl+,"], owner: "registry" },
        { id: "appearance", group: "view", icon: "settings", title: qsTr("Appearance"), keys: [], owner: "registry" },
        { id: "quit", group: "vault", icon: "quit", title: qsTr("Quit"), keys: ["Ctrl+Q"], owner: "main" }
    ]

    // What everything else reads: one plain object per command, with the keys
    // in effect and `shortcut`, the first of them, for a menu's label.
    readonly property var entries: {
        const overrides = keyOverrides;
        return definitions.map(function(d) {
            const keys = overrides[d.id] !== undefined ? overrides[d.id] : d.keys;
            const noteOnly = d.group === "note" || d.group === "insert" ||
                ["replace", "heading", "note-history", "read", "toggle-source", "word-stats", "shortcuts"].includes(d.id);
            const insertOk = d.insert !== true || !registry.hasHost || (registry.hasPane && registry.host.viewMode !== "read");
            return {
                id: d.id, title: d.title, icon: d.icon, group: d.group,
                groupTitle: registry.groupTitles[d.group],
                keys: keys, shortcut: keys.length > 0 ? keys[0] : "",
                enabled: d.enabled !== false && insertOk && !(noteOnly && registry.hasHost && registry.host.referenceActive),
                palette: d.palette !== false,
                insert: d.insert === true
            };
        });
    }

    function entry(id) {
        for (let i = 0; i < entries.length; ++i)
            if (entries[i].id === id) return entries[i];
        return null;
    }
    function keysFor(id) {
        const e = entry(id);
        return e ? e.keys : [];
    }
    function definition(id) {
        for (let i = 0; i < definitions.length; ++i)
            if (definitions[i].id === id) return definitions[i];
        return null;
    }

    // Runs a command if it is there and enabled. Returns whether it ran.
    function run(id) {
        const d = definition(id);
        const e = entry(id);
        if (!d || !e || !e.enabled) return false;
        if (id !== "palette" && id !== "switch") remember(id);
        if (d.run) d.run();
        else if (hasHost && host.runCommand) host.runCommand(id);
        else return false;
        ran(id);
        return true;
    }
    function remember(id) {
        const list = recent.filter(function(r) { return r !== id; });
        list.unshift(id);
        recent = list.slice(0, 20);
        if (typeof backend !== "undefined" && backend.setUiState) backend.setUiState("recentCommands", recent.join("\n"));
    }

    function openPalette(mode) {
        if (hasHost && host.openPalette) host.openPalette(mode);
        else if (hasHost && host.runCommand) host.runCommand(mode === "notes" ? "switch" : "palette");
    }
    function cycleTab(delta) {
        if (!hasHost) return;
        const count = host.workspace.rowCount();
        if (count > 0) host.workspace.activeIndex = (host.workspace.activeIndex + count + delta) % count;
    }

    // The keys this registry binds itself.
    Repeater {
        model: registry.hasHost ? registry.definitions.filter(function(d) {
            return registry.keysFor(d.id).length > 0 && (d.owner === "registry" || (d.owner === "main" && registry.bindMainKeys)
                                         || (d.owner === "pane" && registry.bindPaneKeys));
        }) : []
        delegate: Item {
            id: binding
            required property var modelData
            readonly property var entry: registry.entry(modelData.id)
            Shortcut {
                sequences: binding.entry ? binding.entry.keys : []
                enabled: binding.entry !== null && binding.entry.enabled
                context: Qt.WindowShortcut
                onActivated: registry.run(binding.modelData.id)
            }
        }
    }
}
