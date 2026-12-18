# Corvus notes API

The global QML context property `notes` follows `backend.workspace()` automatically, including folder changes, tab switches, saves and renames. Choose the root with `workspace.folder = selectedFolder`. Use local filesystem paths for strings, or the note's `url` with `workspace.openFile(url)`. Folder arguments accept absolute paths inside the root, root-relative folders, or `""` for the root. All positions are zero-based UTF-16 offsets.

## State

| Property | QML example | Meaning |
|---|---|---|
| string rootPath | `enabled: notes.rootPath !== ""` | Absolute root, empty until chosen |
| bool indexing | `running: notes.indexing` | Background index in progress |
| int noteCount | `text: notes.noteCount` | Total Markdown files |
| string currentPath | `text: notes.currentPath` | Active file or empty |
| bool currentPinned | `checked: notes.currentPinned` | Active file is pinned |
| string currentFolder | `notes.currentFolder = model.folder` | Writable, direct children only. Default `"*"` shows all folders |
| string currentTag | `notes.currentTag = model.tag` | Writable, intersects currentFolder. Empty clears it |
| string sortBy | `notes.sortBy = "title"` | Writable, "modified" (newest first, default) or "title" |
| string searchQuery | `onTextChanged: notes.searchQuery = text` | Writable, full text across library, empty clears results |
| string quickQuery | `onTextChanged: notes.quickQuery = text` | Writable, fuzzy title and path, empty shows recent first |
| string error | `text: notes.error` | Last library error |

Each property has its own `<property>Changed()` signal. Model objects are constant, with notifying `count` and `get(index)` returning a role map, e.g. `workspace.openFile(notes.quickResults.get(0).url)`.

## Models

| ListView binding | Roles |
|---|---|
| `model: notes.folders` | string name, path (absolute), folder (relative), int depth (top level 0), noteCount (direct children). Root omitted |
| `model: notes.tags` | string tag (without #), int noteCount |
| `model: notes.noteList` | Common note roles, filtered and sorted as above |
| `model: notes.searchResults` | Common roles plus int matchStart (document), matchLength, matchCount and list matchRanges of {start, length} relative to snippet |
| `model: notes.quickResults` | Common roles plus int score |
| `model: notes.backlinks` | Common roles for notes linking to currentPath |
| `model: notes.pinned` | Common roles, persisted per library |
| `model: notes.recent` | Common roles, up to 30 most recently activated notes, persisted per library |
| `model: notes.templates` | Common roles for notes under Templates/ (case insensitive) |

Common roles are string `path` (absolute), url `url`, string `relativePath`, `folder` (relative), `fileName` (with extension), `title` (first heading or file stem), `snippet`, date `modified`, int `wordCount`, string lists `tags` and `links`, bool `pinned`.

```qml
ListView {
    model: notes.noteList
    delegate: ItemDelegate {
        required property var model
        text: model.title
        onClicked: workspace.openFile(model.url)
    }
}
```

## Actions and signals

File actions return void. Creation and daily notes open automatically in the workspace. Rename and move preserve open tabs. Confirm trash in the UI first. File changes refresh the models automatically. Listen for completion and errors instead of assuming synchronous results.

| QML example | Effect |
|---|---|
| `notes.createNote("Projects", "Plan")` | Creates missing folders and Plan.md with a title heading, choosing a unique name |
| `notes.createFolder("", "Projects")` | Creates a child folder, including missing parents |
| `notes.renameNote(model.path, "Design", true)` | Renames the file. Optional final bool defaults to false and enables rewriting wiki targets in other notes. Heading stays intact |
| `notes.moveNote(model.path, "Archive")` | Moves into an existing folder |
| `notes.trashNote(model.path)` | Moves to desktop trash. Refuses unsaved edits |
| `notes.setPinned(model.path, !model.pinned)` | Pins or unpins |
| `notes.openDailyNote()` | Opens or creates Daily/YYYY-MM-DD.md using Templates/Daily.md if present |
| `notes.createFromTemplate(model.path, "", "Plan")` | Creates a note using the template, expanding {{title}} and {{date}} |
| `const path = notes.resolveWikiLink("Plan")` | Returns absolute path or empty string. Supports aliases and anchors |
| `notes.openNote(path)` | Opens a library note via the workspace |
| `notes.exportHtml(selectedFile.toString())` | Exports active buffer, including edits, to a local .html file |
| `notes.exportPdf(selectedFile.toString())` | Same for PDF. Exports accept absolute paths or file URLs |
| `notes.refresh()` | Requests a full rescan |

```qml
Connections {
    target: notes
    function onFailed(message) { errorLabel.text = message }
    function onCompleted(action, path) { console.log(action, path) }
    function onNoteCountChanged() { console.log(notes.noteCount) }
}
```

`completed(string action, string path)` uses the file action method name and resulting absolute path (old path for trash). `failed(string message)` reports failures, including partial link updates.

## Live editor statistics

Use the active Backend, `workspace.activeBackend`, or a pane's own document backend. No need to push editor text into the library.

| Property | Example |
|---|---|
| int wordCount | `text: current.wordCount` |
| int characterCount | `text: current.characterCount` |
| int readingMinutes | `text: current.readingMinutes` (200 words/min, rounded up) |
| list outline | `model: current.outline`, then `text: modelData.title`, `leftPadding: modelData.level * 12`, `onClicked: editor.cursorPosition = modelData.position` |

Word count and reading time notify via `wordCountChanged()`, character count and outline via `statisticsChanged()`.

## Editing helpers

| QML example | Effect |
|---|---|
| `current.wikiLinkAt(editor.cursorPosition)` | Target of the `[[link]]` at or against the position (alias dropped), or `""`. Fenced code has none |
| `current.toggleTask(position, onBoxOnly)` | Ticks or clears the `- [ ]` box on the position's line as one undo step; with `onBoxOnly` only a position on the box counts. Returns whether it toggled |
| `backend.uiState("sidebarVisible", true)` / `backend.setUiState(key, value)` | Window state kept across restarts under `ui/` in the settings. The fallback's type decides the value's, so a bool reads back as a bool. Writes are skipped while `OMARCHY_LOOK_SCREENSHOT` is set |

Wiki links whose target no note resolves to are drawn quieter with a dashed underline. The library hands each open document a resolver and restyles only lines holding `[[` when the index changes. Live preview hides a heading's `#`s off the caret's line, and inline markers, backticks, link destinations and a wiki link's brackets (and `target|` before an alias) off the caret's span. It is formatting only: the saved bytes are the loaded ones, non-breaking spaces and line separators included.

## Desktop integration

Use `radius: backend.themeRadius` (int, default 0, themeRadiusChanged), `color: backend.themeColors.red || backend.themeAccent` (map, themeColorsChanged) and `text: translator.language` (string, changed). The translator watches the Omarchy language and reads `:/i18n/<code>.json`. Flat English keys map to translated strings or plural objects such as `{"one":"%n note","other":"%n notes"}`. Use `qsTr("%n notes", "", count)`.

For chrome that follows only the desktop scale, bind to `backend.desktopTextScale` (real, `textScaleChanged`). Use `backend.textScale` for the editor including zoom.

Set `CORVUS_NOTES_FOLDER` to an existing local directory for a session-only root in the app or CLI. An offscreen capture uses `OMARCHY_LOOK_SIZE` (for example `1200x800`), ignores maximized state and leaves saved geometry and note history alone. Example with a sample folder:

```sh
CORVUS_NOTES_FOLDER=/tmp/sample-notes OMARCHY_LOOK_SIZE=1200x800 \
  OMARCHY_LOOK_KEYS=Ctrl+P OMARCHY_LOOK_SCREENSHOT=/tmp/notes.png ./build/corvus
```

## Requests from UI

### From the UI agent (2026-12-17)

1. **Wire `notes` into QML** in `main.cpp` (`setContextProperty("notes", …)`) and into the test harness that loads `qrc:/Main.qml`. Until it lands the UI guards with `typeof notes !== "undefined"`.
2. **Window rounding**: `backend.themeRadius` (int, NOTIFY) from Hyprland's `decoration:rounding`, re-read on `configreloaded` as in the omarchy-make-app `Theme` template. The UI caps small elements at `Math.min(4, radius)`. 0 when Hyprland isn't running.
3. **Translations**: there is no translation mechanism yet. The UI now writes every string as `qsTr(...)`. Please add the template `Translator` (reads `~/.config/omarchy/language`, loads `:/i18n/<code>.json`, installs itself so `qsTr` resolves, emits a change that triggers `engine.retranslate()`), exposed as `translator` with a `language` property. I (UI) own `src/i18n/*.json` and `resources.qrc`; I'll add `src/i18n/en.json` listing every string once you confirm the loader's expected format (template: flat `{ "English": "Translation" }`, plural forms as `{ "one": …, "other": … }`).
4. **Theme palette extras** (nice to have): `backend.themeMuted` isn't needed — the UI derives greys from foreground at fixed alphas — but `backend.themeColors` (QVariantMap of every key in colors.toml, NOTIFY themeColorsChanged) would let the UI use `red` for destructive actions.
5. **Look harness `--language`** works only once (3) lands; nothing else needed there.

### Backend integration status

All five UI requests are implemented. The app and test harness both expose `notes` and `translator`. For the quick switcher, listen for `onModelReset()` on `notes.quickResults` as the order can change with the same count.

### From the UI agent, round 2 (2026-12-17)

6. **Chrome scale without the user's zoom**: please expose `backend.desktopTextScale` (qreal, NOTIFY textScaleChanged) — the desktop's factor alone, without the Ctrl+=/− zoom. The sidebar, tabs and status bar follow it; only the writing follows `textScale`. (With the user's saved zoom of 0.75 the chrome otherwise drops to 9 px.) The UI falls back to `max(0.9, textScale)` until it lands.
7. **Look harness size**: `OMARCHY_LOOK_SIZE` loses to the saved geometry, because `Main.qml` calls `showMaximized()` from `backend.windowGeometry()` after main.cpp resizes. Could `windowGeometry()` report `maximized: false` and the requested size while `OMARCHY_LOOK_SCREENSHOT` is set (or main.cpp resize after load and `showNormal()`)? Screenshots currently come out 796×796.
8. **Look harness folder** (nice to have): an env var such as `CORVUS_NOTES_FOLDER` that overrides the saved workspace folder for a session (not persisted), so screenshots can use a sample library instead of the user's real notes.

### From the UI agent, round 3 (2026-12-17)

9. **Window tests for the new UI** (tests are yours): objectNames to drive — `commandPalette` (Popup; `show("notes"|"commands")`, list `paletteList`), `notesSidebar` (`focusSearch()`, field `sidebarSearchField`), `inspector`, `sidebarToggle`, `inspectorToggle`, `paletteButton`, `newNoteButton`, `dailyNoteButton`, `createDialog` (field `noteDialogField`), `toast`, `statusBar`, `wordCountLabel`. Worth covering: Ctrl+P opens the switcher and Enter opens the top row; Ctrl+Shift+P runs a command; Ctrl+Shift+F hides `notesSidebar` and `statusBar` and Esc restores them; the inspector's outline follows `current.outline`.
10. **Look harness keys with `sequences:`**: `OMARCHY_LOOK_KEYS=F1` doesn't open the shortcuts dialog because that Shortcut uses `sequences: ["Ctrl+?", "Ctrl+/", "F1"]`; matching against `sequences` too would let screenshots open it.
11. **Shortcut changes for the user's notes**: `Ctrl+P` is now the quick switcher (print moved to `Ctrl+Alt+P`), `Ctrl+Q` quits through the close path, `Ctrl+K` stays Insert Link (a test relies on it), so the palette is `Ctrl+Shift+P` only.

### Backend integration status, rounds 2 and 3

6–8. Done: `backend.desktopTextScale` (NOTIFY `textScaleChanged`); `windowGeometry()` reports the requested size and `maximized: false` while `OMARCHY_LOOK_SCREENSHOT` is set, and doesn't save geometry then; `CORVUS_NOTES_FOLDER` overrides the workspace folder for the session without being saved. Covered by `keepsSessionOverridesOutOfWorkspacePreferences`.

9. Done: `drivesTheNotesWindowFromTheKeyboard` loads the real `Main.qml` over a temp notes folder (`CORVUS_NOTES_FOLDER`) with the test's temp settings. Ctrl+P opens the switcher and Enter opens the top row, Ctrl+Shift+P runs "Show inspector", the inspector's `outline` follows the current note and its edits, and Ctrl+Shift+F hides `notesSidebar`, `statusBar` and `inspector` until Esc. Any QML warning fails it.

10. Done: the look harness presses keys through every `Shortcut` in the window, Repeater delegates included, matching `sequence` or any of `sequences`, so `--keys F1` opens the shortcuts dialog.

11. Noted; the window test relies on Ctrl+P being the switcher and Ctrl+Shift+P the palette.

Translations: `scripts/i18n-extract.py` now reads `tr()` in the C++ sources as well as `qsTr()` in QML, skipping comments, so `en.json` gains the library's error messages. `englishCatalogListsEveryString` and `catalogsMatchTheEnglishOne` (from the omarchy-make-app template) keep `en.json` and every catalog in step with the sources. `src/i18n/da.json` translates every string, and `danishCatalogTranslatesEveryString` keeps it complete. Backend status messages (for example "Opened %1") and the workspace's errors go through `tr()` too and are in both catalogs. A status already shown keeps its language until the next one replaces it.

## Wave 1 index (W1-D)

A second global context property, `vault` (C++ `VaultIndex`, in `src/vaultindex.*`; the index itself is `NoteIndex` in
`src/noteindex.*`, queries in `src/searchquery.*`), reads the same index snapshot as `notes` (`notes.index()`, refreshed on
`notes.indexChanged()`, no second scan) and adds links with anchors, unlinked mentions, nested tags, headings and block ids, typed
properties and operator search. It follows `notes.currentPath`. Everything slow (unlinked mentions, search) runs on a
worker thread; results arrive through the models below. Until the app registers it, guard with
`typeof vault !== "undefined"`. All positions are zero-based UTF-16 offsets into the note's text; `line` is zero-based.

### Grouped results (one shape everywhere)

`backlinks`, `unlinked` and `searchResults` are list models with one row per note:

| Role | Meaning |
|---|---|
| string `path`, url `url`, string `relativePath`, `folder`, `title` | The note holding the matches |
| int `matchCount` | Total matches in that note (may exceed `matches.length`) |
| list `matches` | Up to 50 of `{position, length, line, context, ranges}`, in document order |

Each match: int `position`/`length` (document range of the hit: the whole `[[…]]`/`[…](…)` for a link, the word(s) for a
mention or search hit), int `line`, string `context` (the matching line with the Markdown left in, newlines flattened,
ellipsized around the hit to ~160 chars with a leading `…` when cut), list `ranges` of `{start, length}` relative to
`context`. Backlink matches add string `anchor` (`Heading` or `^blockid`, empty for none), `display` (alias / link
text, empty for none) and bool `embed` (`![[…]]`).

```qml
ListView {
    model: vault.backlinks                      // LINKED FROM
    delegate: Column {
        required property var model
        Text { text: model.title }
        Repeater { model: parent.model.matches; Text { text: modelData.context } }
    }
}
```

### Current note

| Property | Meaning |
|---|---|
| string `currentPath` (read-only) | Mirrors `notes.currentPath` |
| `outgoing` (model) | One row per link in the current note: string `target` (as written), `anchor`, `display`, bool `embed`, bool `wiki` (false for `[…](x.md)`), bool `resolved`, string `path`/url `url`/`title`/`relativePath` of the resolved note (empty when unresolved), int `position`, `length`, `line`, int `count` (how often that target occurs; rows are unique per resolved path, or per written target when unresolved) |
| `backlinks` (model) | Grouped results of notes linking here (anchors, aliases, embeds and Markdown links included) |
| `unlinked` (model) | Grouped results of plain-text mentions of the current note's file name, title or `aliases:` as whole words (case-insensitive), outside links, code, URLs and front matter, not in the note itself. Computed off the GUI thread only while `unlinkedEnabled` is true |
| bool `unlinkedEnabled` (writable, default false) | Set true while the UNLINKED MENTIONS section is visible |
| bool `unlinkedBusy` | Mentions are being computed |
| `headings` (model) | Current note's headings: string `title`, int `level`, `position`, `line` |
| `blocks` (model) | Current note's block ids: string `id` (without `^`), `text` (the block's line without the id), int `position`, `line` |
| `properties` (model) | Current note's front matter: string `key`, `type` (`text`, `number`, `checkbox`, `date`, `datetime`, `list`, `tags`, `aliases`), var `value` (string, number, bool, or string list; dates as `YYYY-MM-DD[THH:MM[:SS]]` strings), string `text` (display form, lists joined with `, `), bool `inferred` (type guessed, not in types.json) |

Each changes with `<name>Changed()` (models: `countChanged`/model reset).

### Vault

| Property / model | Meaning |
|---|---|
| `tagTree` (model) | Nested tags as a pre-order flattened tree: string `tag` (full, e.g. `project/corvus`, no `#`), `name` (last segment), `parent` (full parent tag or empty), int `depth`, `noteCount` (notes with the tag or any child tag), `ownCount` (notes with exactly this tag), bool `hasChildren`. Tags from the body (`#a/b`) and from front matter `tags:` |
| `propertyKeys` (model) | Every front-matter key in the vault: string `key`, `type`, bool `inferred`, int `noteCount` |

### Search

| Property | Meaning |
|---|---|
| string `searchQuery` (writable) | Obsidian-style query, see below. Empty clears |
| bool `searchCaseSensitive` (writable) | The `Aa` toggle (operators `match-case:`/`ignore-case:` override per term) |
| bool `searchRegex` (writable) | The `.*` toggle: every bare term is a regular expression |
| `searchResults` (model) | Grouped results, notes ordered by match count then title. File-name and path matches give a row with `matchCount` 0 and no `matches` when nothing in the text matched |
| bool `searching` | A search is running |
| string `searchError` | Parse error (unbalanced parenthesis, bad regex), empty when fine |
| int `searchMatchCount`, `searchNoteCount` | Totals for the header |

Query syntax: terms separated by spaces must all match (AND), anywhere in the note or its file name; `OR` (upper case)
between terms; `( … )` groups; `-term` / `-(…)` excludes; `"exact phrase"`; `/regex/`. Operators take a term or a
group: `file:` (file name), `path:` (relative path), `content:` (text only), `tag:` (`tag:#a` matches `a` and `a/…`),
`line:(a b)` (on one line), `block:(a b)` (in one paragraph), `section:(a b)` (under one heading), `task:` (in any
task line), `task-todo:` (open tasks), `task-done:` (done tasks), `match-case:`, `ignore-case:`, `[prop]` (has property),
`[prop:value]` (value contains term; `[prop:"a b"]`, `[prop:/re/]`, `[prop:null]` for empty, `[prop:(a OR b)]`).
Matching ignores case and diacritics unless case sensitive.

### Invokables

| QML example | Returns |
|---|---|
| `vault.resolve("Plan#Goals", fromPath)` | Absolute path or `""`. Obsidian rules: path relative to `fromPath` or the root, then shortest-path match by file name (`a/Plan` matches `…/a/Plan.md`), case-insensitive; ties prefer the source's folder, then the shortest path, then path order; then `aliases:`; then a note's first heading. `fromPath` may be `""` |
| `vault.resolveAnchor("Plan#Goals", fromPath)` | `{path, position, line}` where position is the heading's (or `^block`'s) start, 0 without an anchor or when it isn't found; `{}` when the note doesn't resolve. `[[#Heading]]` resolves in `fromPath` |
| `vault.headingsOf("Plan", fromPath)` | `[{title, level, position, line}]` for `[[Plan#` completion |
| `vault.blocksOf("Plan", fromPath)` | `[{id, text, position, line}]` for `[[Plan#^`/`[[Plan^` completion |
| `vault.linkTextFor(path, fromPath)` | The shortest unique link text for `path`: the file stem if unique, else the shortest path suffix that is (`b/Plan`); what to write inside `[[…]]` |
| `vault.propertiesOf(path)` | Same rows as `properties` for any note |
| `vault.propertyType(key)` | The registered or inferred type |
| `vault.setPropertyType(key, type)` | Records the type in `<vault>/.corvus/types.json` (Obsidian's shape, `{"types": {"key": "number"}}`, other keys kept; atomic write, then the library rescans); returns false for an unknown type or a failed write. Keys are case-folded |
| `vault.notesWithTag("project")` | Absolute paths of notes tagged `project` or `project/…` |
| `vault.graph()` | `{nodes: [{path, title, tags, links}], edges: [{source, target}]}` (paths; `links` = degree) for the graph |

C++ consumers (graph, renderer) use `NoteIndex` directly: `outgoing(path)`, `inbound(path)`, `resolveLink()`,
`tagTree()`, `properties(path)`.

### CLI

`corvus notes search '<query>' [--case] [--json]` takes the same operators and prints `relativePath<TAB>title<TAB>matchCount`
then one indented `line:context` row per match. `corvus notes backlinks <file> [--unlinked] [--json]` lists the
notes that link to (or, with `--unlinked`, mention without linking) the note, with their context lines.
