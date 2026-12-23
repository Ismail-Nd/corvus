import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

// The quick switcher and the command palette, one sheet (redesign spec §5.7).
// What the query starts with picks what it lists: nothing for notes (recent
// first), `>` commands, `#` tags, `@` headings in this note, `@@` headings in
// every note, `/` blocks to insert and `?` the list of these. The prefix stays
// in the field, so Backspace past it goes back to notes, and a chip at the
// left says which list this is.
//
// Keys: ↑↓ move, PgUp/PgDn move a page, Home/End the ends, Tab completes the
// query from the chosen row, ↩ opens or runs, Ctrl+↩ opens a note in a new tab,
// Shift+↩ creates a note named by the query, Esc closes. The chosen row follows
// the Omarchy rule: the theme's selection fill, a 1 px foreground outline,
// foreground text. The list always ends on a whole row.
Popup {
    id: sheet
    required property var ui
    required property var workspace
    required property var library
    // The registry's entries: { id, title, icon, group, groupTitle, keys,
    // shortcut, enabled, palette, insert }.
    property var commands: []
    property int containerWidth: 1280
    property int containerHeight: 820

    signal openUrl(url url)
    signal commandTriggered(string id)
    signal createNote(string title)
    signal headingRequested(int position)
    signal tagRequested(string tag)

    // "notes", "commands", "tags", "headings", "allHeadings", "insert", "help"
    property string mode: "notes"
    property string query: ""
    property var rows: []
    // The library answers on a worker thread: Enter pressed before it does
    // waits for the answer rather than opening the previous query's top row.
    property bool pending: false
    property bool deferredOpen: false
    property int deferredModifiers: 0

    readonly property var modes: [
        { prefix: ">", mode: "commands", icon: "command", title: qsTr("Commands") },
        { prefix: "#", mode: "tags", icon: "tag", title: qsTr("Tags") },
        { prefix: "@", mode: "headings", icon: "outline", title: qsTr("Headings in this note") },
        { prefix: "@@", mode: "allHeadings", icon: "outline", title: qsTr("Headings in all notes") },
        { prefix: "/", mode: "insert", icon: "plus", title: qsTr("Insert") },
        { prefix: "?", mode: "help", icon: "help", title: qsTr("Help") }
    ]
    readonly property var chipTitles: ({
        commands: qsTr("Commands"), tags: qsTr("Tags"), headings: qsTr("Headings"),
        allHeadings: qsTr("All headings"), insert: qsTr("Insert"), help: qsTr("Help")
    })
    readonly property var groupOrder: ["note", "view", "navigation", "insert", "vault"]

    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: Math.min(ui.s(560), Math.round(containerWidth * 0.9))
    x: Math.round((containerWidth - width) / 2)
    y: Math.round(containerHeight * 0.18)

    // Height: header, the rows up to ten choosable ones (ending on a row
    // boundary, never cutting one), footer. Shrinks by whole rows when the
    // window is short.
    readonly property int headerHeight: ui.barHeight
    readonly property int footerHeight: ui.s(32)
    readonly property int listPadding: ui.gap6
    // A row that starts a group carries the group's 28 px label above it, so
    // every row in `rows` can be chosen and the list stays one flat model.
    function bodyHeightOf(row) {
        return row && (row.kind === "note" || row.kind === "create") ? ui.tallRowHeight : ui.rowHeight;
    }
    function rowHeightOf(row) {
        return bodyHeightOf(row) + (row && row.section ? ui.rowHeight : 0);
    }
    readonly property int listHeight: {
        const room = containerHeight - y - ui.s(24) - headerHeight - footerHeight - 2 - 2 * listPadding;
        let h = 0, choosable = 0;
        for (let i = 0; i < rows.length; ++i) {
            const rh = rowHeightOf(rows[i]);
            if (h + rh > room || choosable >= 10) break;
            h += rh;
            ++choosable;
        }
        return Math.max(h, ui.rowHeight);
    }
    height: headerHeight + 1 + listHeight + 2 * listPadding + 1 + footerHeight

    Overlay.modal: Rectangle { color: sheet.ui.scrim }
    // Monodrive keeps the palette still: it shows at once.
    enter: Transition {}
    exit: Transition {}

    onClosed: deferredOpen = false

    function show(newMode) {
        const m = modes.find(function(entry) { return entry.mode === newMode; });
        field.text = m ? m.prefix : "";
        field.cursorPosition = field.text.length;
        if (!visible) open();
        refresh();
        field.forceActiveFocus();
    }

    // Letters in order, earlier and adjacent matches scoring higher, as a
    // quick switcher is expected to rank. -1 when the letters aren't there.
    function fuzzyScore(text, pattern) {
        if (pattern === "") return 0;
        const t = text.toLowerCase();
        const p = pattern.toLowerCase();
        let score = 0, ti = 0, run = 0;
        for (let pi = 0; pi < p.length; ++pi) {
            if (p[pi] === " ") continue;
            const found = t.indexOf(p[pi], ti);
            if (found < 0) return -1;
            run = found === ti ? run + 1 : 0;
            score += 10 + run * 5 - Math.min(found - ti, 10);
            if (found === 0 || " /-_".indexOf(t[found - 1]) >= 0) score += 8;
            ti = found + 1;
        }
        return score - t.length * 0.1;
    }
    // The positions fuzzyScore matched, for drawing them bold.
    function fuzzyPositions(text, pattern) {
        const out = [];
        const t = text.toLowerCase(), p = pattern.toLowerCase();
        let ti = 0;
        for (let pi = 0; pi < p.length; ++pi) {
            if (p[pi] === " ") continue;
            const found = t.indexOf(p[pi], ti);
            if (found < 0) return [];
            out.push(found);
            ti = found + 1;
        }
        return out;
    }
    function escapeHtml(s) {
        return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
    }
    // The title with the query's letters in full ink and semibold, the rest at
    // 0.85, as styled text.
    function highlighted(text, pattern, current) {
        const strong = current ? ui.selectionText : ui.text;
        const rest = current ? ui.selectionText : ui.ink(0.85);
        if (pattern === "") return "<font color=\"" + rest + "\">" + escapeHtml(text) + "</font>";
        const hits = fuzzyPositions(text, pattern);
        let out = "", run = "", inHit = false;
        const flush = function() {
            if (run === "") return;
            out += inHit ? "<b><font color=\"" + strong + "\">" + escapeHtml(run) + "</font></b>"
                         : "<font color=\"" + rest + "\">" + escapeHtml(run) + "</font>";
            run = "";
        };
        for (let i = 0; i < text.length; ++i) {
            const hit = hits.indexOf(i) >= 0;
            if (hit !== inHit) { flush(); inHit = hit; }
            run += text[i];
        }
        flush();
        return out;
    }

    // "Ctrl+Shift+P" → ["Ctrl", "Shift", "P"]; "Ctrl++" keeps its plus.
    function keyParts(sequence) {
        if (!sequence) return [];
        const parts = sequence.endsWith("++") ? sequence.slice(0, -2).split("+").concat(["+"]) : sequence.split("+");
        return parts.map(function(p) { return p === "Meta" ? "Super" : p; });
    }

    function parseQuery(text) {
        if (text.startsWith("@@")) return { mode: "allHeadings", query: text.slice(2) };
        for (let i = 0; i < modes.length; ++i)
            if (modes[i].prefix.length === 1 && text.startsWith(modes[i].prefix))
                return { mode: modes[i].mode, query: text.slice(1) };
        return { mode: "notes", query: text };
    }

    function recentCommandIds() {
        // Stored as one line per id: settings keep a string, not a JS array.
        const stored = typeof backend !== "undefined" && backend.uiState ? backend.uiState("recentCommands", "") : "";
        return typeof stored === "string" && stored !== "" ? stored.split("\n") : [];
    }
    function rememberCommand(id) {
        if (typeof backend === "undefined" || !backend.setUiState) return;
        const list = recentCommandIds().filter(function(r) { return r !== id; });
        list.unshift(id);
        backend.setUiState("recentCommands", list.slice(0, 20).join("\n"));
    }

    function commandRow(c, q) {
        return { kind: "command", id: c.id, title: c.title, icon: c.icon || "command", keys: c.keys || (c.shortcut ? [c.shortcut] : []),
                 enabled: c.enabled !== false, score: fuzzyScore(c.title, q) };
    }
    // Marks the first of `items` as starting the group `title` and appends them.
    function addGroup(out, title, items) {
        if (items.length === 0) return out;
        items[0].section = title;
        return out.concat(items);
    }

    function refresh() {
        deferredOpen = false;
        const parsed = parseQuery(field.text);
        mode = parsed.mode;
        query = parsed.query.trim();
        const q = query;
        let out = [];
        if (mode === "notes") {
            if (library) {
                pending = library.quickQuery !== q && library.rootPath !== "";
                library.quickQuery = q;
                if (!pending) refreshFromLibrary(true);
                return;
            }
            out = fileRows(q);
        } else if (mode === "commands") {
            out = commandRows(q, false);
        } else if (mode === "insert") {
            out = commandRows(q, true);
        } else if (mode === "tags") {
            out = tagRows(q);
        } else if (mode === "headings") {
            out = headingRows(q);
        } else if (mode === "allHeadings") {
            out = allHeadingRows(q);
        } else if (mode === "help") {
            for (let i = 0; i < modes.length; ++i) {
                if (modes[i].mode === "help") continue;
                out.push({ kind: "mode", title: modes[i].title, icon: modes[i].icon, prefix: modes[i].prefix,
                           keys: [modes[i].prefix], enabled: true });
            }
        }
        setRows(out, true);
    }

    function setRows(out, reset) {
        const keep = list.currentIndex;
        rows = out;
        let index = reset ? -1 : Math.min(keep, out.length - 1);
        if (index < 0 || !out[index] || !out[index].enabled) index = nextChoosable(-1, 1);
        list.currentIndex = index;
        if (reset) list.positionViewAtBeginning();
    }

    function commandRows(q, insertOnly) {
        const visible = commands.filter(function(c) {
            return insertOnly ? (c.insert === true || c.id.indexOf("insert-") === 0) : c.palette !== false;
        });
        if (q !== "") {
            const recent = recentCommandIds();
            return visible.map(function(c) {
                const row = commandRow(c, q);
                if (row.score >= 0 && recent.indexOf(c.id) >= 0) row.score += 6 - Math.min(5, recent.indexOf(c.id));
                return row;
            }).filter(function(r) { return r.score >= 0; })
              .sort(function(a, b) { return (b.enabled - a.enabled) || (b.score - a.score); });
        }
        let out = [];
        if (!insertOnly) {
            const recent = recentCommandIds().map(function(id) { return visible.find(function(c) { return c.id === id; }); })
                .filter(function(c) { return c && c.enabled !== false; }).slice(0, 5);
            out = addGroup(out, qsTr("Recent"), recent.map(function(c) { return commandRow(c, ""); }));
        }
        for (let g = 0; g < groupOrder.length; ++g) {
            const members = visible.filter(function(c) { return c.group === groupOrder[g]; });
            const items = members.map(function(c) { return commandRow(c, ""); });
            if (insertOnly) out = out.concat(items);
            else out = addGroup(out, members[0].groupTitle || groupOrder[g], items);
        }
        const others = visible.filter(function(c) { return groupOrder.indexOf(c.group) < 0; });
        others.forEach(function(c) { out.push(commandRow(c, "")); });
        return out;
    }

    function tagRows(q) {
        let out = [];
        const nested = typeof vault !== "undefined" && vault && vault.tagTree ? vault.tagTree : null;
        const model = nested || (library ? library.tags : null);
        if (!model) return out;
        for (let i = 0; i < model.count; ++i) {
            const t = model.get(i);
            const score = fuzzyScore(t.tag, q);
            if (score >= 0)
                out.push({ kind: "tag", title: t.tag, detail: Number(t.noteCount).toLocaleString(Qt.locale()), icon: "tag",
                           enabled: true, score: score });
        }
        if (q !== "") out.sort(function(a, b) { return b.score - a.score; });
        return out;
    }

    function currentHeadings() {
        const b = workspace ? workspace.activeBackend : null;
        if (b && b.outline) return b.outline;
        return [];
    }
    function headingIcon(level) { return level === 1 ? "heading1" : level === 2 ? "heading2" : level === 3 ? "heading3" : "outline"; }
    function headingRows(q) {
        let out = [];
        const headings = currentHeadings();
        for (let i = 0; i < headings.length; ++i) {
            const h = headings[i];
            const score = fuzzyScore(h.title, q);
            if (score >= 0)
                out.push({ kind: "heading", title: h.title, level: h.level, icon: headingIcon(h.level),
                           detail: "H" + h.level, position: h.position, enabled: true, score: score });
        }
        if (q !== "") out.sort(function(a, b) { return b.score - a.score; });
        return out;
    }
    // Every note's headings, through the link index (W1-D's `vault`). The notes
    // come from the library's quick results for an empty query: all of them,
    // recent first.
    function allHeadingRows(q) {
        let out = [];
        if (typeof vault === "undefined" || !vault || !vault.headingsOf || !library) return headingRows(q);
        const notes = library.quickResults;
        for (let n = 0; n < notes.count && n < 400; ++n) {
            const note = notes.get(n);
            const link = note.relativePath ? note.relativePath.replace(/\.(md|markdown)$/i, "") : note.title;
            const headings = vault.headingsOf(link, "");
            for (let i = 0; i < headings.length; ++i) {
                const h = headings[i];
                const score = fuzzyScore(h.title, q);
                if (score >= 0)
                    out.push({ kind: "noteHeading", title: h.title, level: h.level, icon: headingIcon(h.level),
                               detail: note.title, url: note.url, position: h.position, enabled: true, score: score });
            }
        }
        if (q !== "") out.sort(function(a, b) { return b.score - a.score; });
        return out.slice(0, 200);
    }

    function fileRows(q) {
        let out = [];
        const files = workspace.files || [];
        for (let i = 0; i < files.length; ++i) {
            const f = files[i];
            if (f.directory) continue;
            const title = f.name.replace(/\.(md|markdown)$/i, "");
            const score = fuzzyScore(title, q);
            if (score >= 0) out.push({ kind: "note", url: f.url, title: title, detail: "", enabled: true, score: score });
        }
        if (q !== "") out.sort(function(a, b) { return b.score - a.score; });
        return withCreateRow(out, q);
    }
    function withCreateRow(out, q) {
        if (q !== "" && workspace.folder.toString() !== ""
                && !out.some(function(r) { return r.kind === "note" && r.title.toLowerCase() === q.toLowerCase(); }))
            out.push({ kind: "create", title: qsTr("Create “%1”").arg(q), detail: qsTr("New note"), icon: "file-plus",
                       keys: ["Shift+↩"], enabled: true, name: q });
        return out;
    }

    // Notes from the library: those opened lately first under RECENT, then
    // the rest under NOTES, with "Create …" last.
    function refreshFromLibrary(reset) {
        if (!library) return;
        if (mode === "allHeadings") { setRows(allHeadingRows(query), reset); return; }
        if (mode !== "notes") return;
        const recentPaths = {};
        const recent = library.recent;
        for (let i = 0; recent && i < recent.count; ++i) recentPaths[recent.get(i).path] = true;
        // A note at the top level says which folder it is in too, so every
        // note row reads the same: title over where it lives.
        const root = library.rootPath || "";
        const vaultName = root.slice(root.replace(/\/+$/, "").lastIndexOf("/") + 1).replace(/\/+$/, "");
        const results = library.quickResults;
        let recentRows = [], noteRows = [];
        for (let i = 0; i < results.count && recentRows.length + noteRows.length < 50; ++i) {
            const r = results.get(i);
            const row = { kind: "note", url: r.url, path: r.path, title: r.title, detail: r.folder || vaultName,
                          icon: r.pinned ? "pin" : "file", enabled: true };
            if (recentPaths[r.path] && recentRows.length < 8) recentRows.push(row);
            else noteRows.push(row);
        }
        let out = addGroup([], qsTr("Recent"), recentRows);
        if (recentRows.length > 0) out = addGroup(out, qsTr("Notes"), noteRows);
        else out = out.concat(noteRows);
        setRows(withCreateRow(out, query), reset);
    }
    Connections {
        target: sheet.library
        ignoreUnknownSignals: true
        function onQuickResultsReady() {
            sheet.pending = false;
            if (!sheet.visible) return;
            sheet.refreshFromLibrary(true);
            if (sheet.deferredOpen) {
                sheet.deferredOpen = false;
                sheet.activate(list.currentIndex, sheet.deferredModifiers);
            }
        }
    }

    function nextChoosable(from, step) {
        const i = from + step;
        return i >= 0 && i < rows.length ? i : -1;
    }
    function move(step) {
        if (rows.length === 0) return;
        let target = list.currentIndex;
        const direction = step > 0 ? 1 : -1;
        for (let n = 0; n < Math.abs(step); ++n) {
            const next = nextChoosable(target, direction);
            if (next < 0) break;
            target = next;
        }
        if (target >= 0) list.currentIndex = target;
    }
    function moveToEnd(last) {
        const index = last ? nextChoosable(rows.length, -1) : nextChoosable(-1, 1);
        if (index >= 0) list.currentIndex = index;
    }
    readonly property int pageStep: Math.max(1, Math.floor(listHeight / ui.rowHeight) - 1)

    // Tab writes the chosen row into the query: a note's title, a tag, a
    // heading, or a mode's prefix.
    function complete() {
        const row = rows[list.currentIndex];
        if (!row) return;
        const prefix = mode === "notes" ? "" : mode === "allHeadings" ? "@@" : field.text.charAt(0);
        if (row.kind === "mode") field.text = row.prefix;
        else if (row.kind === "note" || row.kind === "tag" || row.kind === "heading" || row.kind === "noteHeading" || row.kind === "command")
            field.text = prefix + row.title;
        field.cursorPosition = field.text.length;
    }

    function activate(index, modifiers) {
        modifiers = modifiers || 0;
        if (pending && mode === "notes") {
            deferredOpen = true;
            deferredModifiers = modifiers;
            return;
        }
        if ((modifiers & Qt.ShiftModifier) && mode === "notes" && query !== "" && workspace.folder.toString() !== "") {
            const title = query;
            close();
            createNote(title);
            return;
        }
        const row = rows[index];
        if (!row || !row.enabled) return;
        if (row.kind === "mode") { field.text = row.prefix; field.cursorPosition = field.text.length; return; }
        // Commands that open another of this sheet's lists switch to it here.
        const within = { "switch": "", "palette": ">", "heading": "@", "tag": "#" };
        if (row.kind === "command" && within[row.id] !== undefined) {
            rememberCommand(row.id);
            field.text = within[row.id];
            field.cursorPosition = field.text.length;
            return;
        }
        close();
        if (row.kind === "note" && (modifiers & Qt.ControlModifier)) workspace.newTab(row.url);
        else if (row.kind === "note") openUrl(row.url);
        else if (row.kind === "create") createNote(row.name);
        else if (row.kind === "heading") headingRequested(row.position);
        else if (row.kind === "noteHeading") {
            const host = ApplicationWindow.window;
            if (host && host.openAt) host.openAt(row.url, row.position);
            else openUrl(row.url);
        } else if (row.kind === "tag") tagRequested(row.title);
        else if (row.kind === "command") { rememberCommand(row.id); commandTriggered(row.id); }
    }

    // Sheet elevation: y 16, blur 40, spread −8 under a 1 px outline.
    background: Item {
        RectangularShadow {
            anchors.fill: parent
            offset.y: sheet.ui.shadowSheet.y
            blur: sheet.ui.shadowSheet.blur
            spread: sheet.ui.shadowSheet.spread
            radius: sheet.ui.radiusCard
            color: Qt.rgba(0, 0, 0, sheet.ui.shadowSheet.opacity)
        }
        Rectangle {
            anchors.fill: parent
            color: sheet.ui.floating
            radius: sheet.ui.radiusCard
            border.color: sheet.ui.outline
            border.width: 1
        }
    }

    contentItem: ColumnLayout {
        spacing: 0
        // A popup doesn't inherit the window's mirroring; its content does.
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        // Header 40: search icon, the mode chip, the bare field, Esc.
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: sheet.headerHeight
            Layout.leftMargin: sheet.ui.gap16
            Layout.rightMargin: sheet.ui.gap16
            spacing: sheet.ui.gap8
            OutlineIcon {
                name: "search"
                color: sheet.ui.icon
                Layout.preferredWidth: sheet.ui.iconSize
                Layout.preferredHeight: sheet.ui.iconSize
            }
            Rectangle {
                objectName: "paletteModeChip"
                visible: sheet.mode !== "notes"
                Layout.preferredHeight: sheet.ui.s(20)
                Layout.preferredWidth: chipLabel.implicitWidth + sheet.ui.gap8 * 2
                radius: sheet.ui.radiusSmall
                color: sheet.ui.selected
                Label {
                    id: chipLabel
                    anchors.centerIn: parent
                    text: sheet.chipTitles[sheet.mode] || ""
                    color: sheet.ui.text
                    font.family: sheet.ui.uiFont
                    font.pixelSize: sheet.ui.small
                }
            }
            TextInput {
                id: field
                objectName: "paletteInput"
                Layout.fillWidth: true
                Layout.fillHeight: true
                verticalAlignment: TextInput.AlignVCenter
                focus: true
                color: sheet.ui.text
                selectionColor: sheet.ui.selection
                selectedTextColor: sheet.ui.selectionText
                font.family: sheet.ui.uiFont
                font.pixelSize: sheet.ui.title
                clip: true
                Accessible.name: placeholder.text
                onTextChanged: if (sheet.visible) sheet.refresh()
                Keys.onUpPressed: sheet.move(-1)
                Keys.onDownPressed: sheet.move(1)
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_PageDown) { sheet.move(sheet.pageStep); event.accepted = true; }
                    else if (event.key === Qt.Key_PageUp) { sheet.move(-sheet.pageStep); event.accepted = true; }
                    else if (event.key === Qt.Key_Home && (event.modifiers & Qt.ControlModifier)) { sheet.moveToEnd(false); event.accepted = true; }
                    else if (event.key === Qt.Key_End && (event.modifiers & Qt.ControlModifier)) { sheet.moveToEnd(true); event.accepted = true; }
                    else if (event.key === Qt.Key_Tab) { sheet.complete(); event.accepted = true; }
                    else if (event.key === Qt.Key_Backtab) { event.accepted = true; }
                    else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        sheet.activate(list.currentIndex, event.modifiers);
                        event.accepted = true;
                    }
                }
                Label {
                    id: placeholder
                    width: field.width
                    horizontalAlignment: Text.AlignLeft
                    anchors.verticalCenter: parent.verticalCenter
                    visible: field.text.length === 0
                    text: qsTr("Go to note, or type > for commands")
                    color: sheet.ui.muted
                    elide: Text.ElideRight
                    font: field.font
                }
            }
            Rectangle {
                Layout.preferredHeight: sheet.ui.s(16)
                Layout.preferredWidth: escLabel.implicitWidth + sheet.ui.gap8
                radius: sheet.ui.radiusSmall
                color: sheet.ui.rest
                Label {
                    id: escLabel
                    anchors.centerIn: parent
                    text: "Esc"
                    color: sheet.ui.muted
                    font.family: sheet.ui.uiFont
                    font.pixelSize: sheet.ui.caption
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: sheet.ui.hairline }

        ListView {
            id: list
            objectName: "paletteList"
            Layout.fillWidth: true
            Layout.preferredHeight: sheet.listHeight
            Layout.topMargin: sheet.listPadding
            Layout.bottomMargin: sheet.listPadding
            clip: true
            model: sheet.rows
            opacity: sheet.mode === "notes" && sheet.pending ? 0.45 : 1
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            currentIndex: -1
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                readonly property bool isCurrent: ListView.isCurrentItem
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.title || ""
                Accessible.selectable: true
                Accessible.selected: isCurrent
                Accessible.onPressAction: sheet.activate(index, 0)
                onIsCurrentChanged: if (isCurrent && sheet.opened) Accessible.announce(Accessible.name)
                readonly property bool hasSection: (modelData.section || "") !== ""
                readonly property bool twoLine: (modelData.kind === "note" || modelData.kind === "create")
                readonly property color ink: isCurrent ? sheet.ui.selectionText : sheet.ui.text
                width: list.width
                height: sheet.rowHeightOf(modelData)

                // Group label: uppercase 11, the section colour.
                Label {
                    visible: row.hasSection
                    anchors.left: parent.left
                    anchors.leftMargin: sheet.ui.gap16
                    y: sheet.ui.rowHeight - height - sheet.ui.gap6
                    text: row.hasSection ? row.modelData.section.toUpperCase() : ""
                    color: sheet.ui.sectionLabel
                    font.family: sheet.ui.uiFont
                    font.pixelSize: sheet.ui.caption
                    font.weight: Font.Medium
                    font.letterSpacing: 0.4
                }

                Item {
                    id: body
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: sheet.bodyHeightOf(row.modelData)
                Rectangle {
                    objectName: "rowBackground"
                    anchors.fill: parent
                    anchors.leftMargin: sheet.ui.gap6
                    anchors.rightMargin: sheet.ui.gap6
                    radius: sheet.ui.radiusSmall
                    color: row.isCurrent ? sheet.ui.selection : rowMouse.containsMouse ? sheet.ui.hover : "transparent"
                    border.width: row.isCurrent ? 1 : 0
                    border.color: sheet.ui.selectionOutline
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: sheet.ui.gap16
                    anchors.rightMargin: sheet.ui.gap16
                    spacing: sheet.ui.gap8
                    Item {
                        // Headings indent by level under the first.
                        visible: row.modelData.level !== undefined && row.modelData.level > 1
                        Layout.preferredWidth: visible ? sheet.ui.gap8 * Math.min(4, row.modelData.level - 1) : 0
                    }
                    OutlineIcon {
                        Layout.preferredWidth: sheet.ui.iconSize
                        Layout.preferredHeight: sheet.ui.iconSize
                        Layout.alignment: Qt.AlignVCenter
                        name: row.modelData.icon || "file"
                        color: row.ink
                        opacity: !row.modelData.enabled ? 0.3 : row.isCurrent ? 1 : 0.75
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 0
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            textFormat: Text.StyledText
                            text: row.modelData.kind === "create" ? sheet.escapeHtml(row.modelData.title)
                                  : sheet.highlighted(row.modelData.title || "", sheet.query, row.isCurrent)
                            color: row.ink
                            opacity: row.modelData.enabled ? 1 : 0.45
                            font.family: sheet.ui.uiFont
                            font.pixelSize: sheet.ui.body
                            elide: Text.ElideRight
                        }
                        Label {
                            visible: row.twoLine && text !== ""
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignLeft
                            text: row.twoLine ? (row.modelData.detail || "") : ""
                            color: row.isCurrent ? sheet.ui.selectionText : sheet.ui.muted
                            font.family: sheet.ui.uiFont
                            font.pixelSize: sheet.ui.caption
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                        }
                    }
                    Label {
                        visible: !row.twoLine && text !== ""
                        text: !row.twoLine ? (row.modelData.detail || "") : ""
                        color: row.isCurrent ? sheet.ui.selectionText : sheet.ui.muted
                        font.family: sheet.ui.uiFont
                        font.pixelSize: sheet.ui.caption
                        font.features: sheet.ui.tabularNumbers
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        Layout.maximumWidth: list.width * 0.35
                    }
                    // Key caps: the first sequence's keys, 16 px pills.
                    Row {
                        visible: (row.modelData.keys || []).length > 0
                        spacing: sheet.ui.gap2
                        Layout.alignment: Qt.AlignVCenter
                        Repeater {
                            model: sheet.keyParts((row.modelData.keys || [])[0])
                            delegate: Rectangle {
                                required property string modelData
                                height: sheet.ui.s(16)
                                width: Math.max(height, capText.implicitWidth + sheet.ui.gap4 * 2)
                                radius: sheet.ui.radiusSmall
                                color: sheet.ui.rest
                                Label {
                                    id: capText
                                    anchors.centerIn: parent
                                    text: parent.modelData
                                    color: row.isCurrent ? sheet.ui.selectionText : sheet.ui.muted
                                    font.family: sheet.ui.uiFont
                                    font.pixelSize: sheet.ui.caption
                                }
                            }
                        }
                    }
                }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: function(mouse) { sheet.activate(row.index, mouse.modifiers); }
                }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: list.count === 0
                text: sheet.mode === "commands" || sheet.mode === "insert" ? qsTr("No matching commands")
                    : sheet.mode === "tags" ? qsTr("No tags yet")
                    : sheet.mode === "headings" || sheet.mode === "allHeadings" ? qsTr("No headings")
                    : sheet.workspace.folder.toString() === "" ? qsTr("Choose a notes folder to switch between notes")
                    : qsTr("No matching notes")
                color: sheet.ui.muted
                font.family: sheet.ui.uiFont
                font.pixelSize: sheet.ui.small
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: sheet.ui.hairline }
        // Footer 32: the keys that work here.
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: sheet.footerHeight
            clip: true
            Row {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.leftMargin: sheet.ui.gap16
                spacing: sheet.ui.gap12
                Repeater {
                    model: sheet.mode === "notes"
                        ? [{ key: "↑↓", label: qsTr("Move") }, { key: "↩", label: qsTr("Open") },
                           { key: "Ctrl ↩", label: qsTr("New tab") }, { key: "Shift ↩", label: qsTr("Create") },
                           { key: ">", label: qsTr("Commands") }]
                        : [{ key: "↑↓", label: qsTr("Move") },
                           { key: "↩", label: sheet.mode === "commands" ? qsTr("Run") : sheet.mode === "insert" ? qsTr("Insert") : qsTr("Go") },
                           { key: "Tab", label: qsTr("Complete") },
                           { key: "⌫", label: qsTr("Notes") }]
                    delegate: Row {
                        required property var modelData
                        spacing: sheet.ui.gap6
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(height, keyLabel.implicitWidth + sheet.ui.gap4 * 2)
                            height: sheet.ui.s(16)
                            radius: sheet.ui.radiusSmall
                            color: sheet.ui.rest
                            Label {
                                id: keyLabel
                                anchors.centerIn: parent
                                text: modelData.key
                                color: sheet.ui.muted
                                font.family: sheet.ui.uiFont
                                font.pixelSize: sheet.ui.caption
                            }
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label
                            color: sheet.ui.muted
                            font.family: sheet.ui.uiFont
                            font.pixelSize: sheet.ui.caption
                        }
                    }
                }
            }
        }
    }
}
