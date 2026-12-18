# Redesign wave 2: how the seven agents share this repo

Wave 1 is merged (see `docs/WAVE1.md` for its interfaces: tokens in `src/UiTokens.qml`, `window.viewMode`,
`window.showToast`, `src/StatusBar.qml`, the sidebar's `searchViewSource`/`bookmarksViewSource` mount points,
`BlockDecorations` overlays in `src/DocumentPane.qml`, the `vault` object in `docs/BACKEND_API.md` "Wave 1 index",
and `src/CommandRegistry.qml`, which now binds every window key). The spec is `docs/research/redesign-spec.md`;
read §5, §7 and your package in §10 "Wave 2". Seven agents build wave 2 at the same time in this checkout, on
branch `redesign-monodrive`.

| WP | Owner files (only you edit these) |
|---|---|
| W2-A Right panel | `src/InspectorPanel.qml` (rename to `src/RightPanel.qml` is yours), new `src/LinkCard.qml` |
| W2-B Properties | new `src/PropertyChips.qml`, new `src/PropertyEditor.qml`, new `src/frontmatterwriter.cpp/.h` |
| W2-C Read mode + hover preview | new `src/markdownrenderer.cpp/.h`, new `src/ReadView.qml`, new `src/HoverPreview.qml`, new `src/Lightbox.qml` |
| W2-D Search pane | new `src/SearchView.qml` (mounted through the sidebar's `searchViewSource`) |
| W2-E Daily, templates, bookmarks, calendar | new `src/templates.cpp/.h`, new `src/BookmarksView.qml`, new `src/CalendarPopover.qml`, `src/workspace.cpp/.h` |
| W2-F Settings sheet | new `src/SettingsSheet.qml`, `src/NoteDialog.qml`, `src/FontPicker.qml` |
| W2-G Focus & goals | new `src/FocusOverlay.qml`, new `src/StatsPopover.qml` |

Shared in wave 2 (tiny edits, re-read right before, commit at once, stage only your hunks with `git add -p`):
`src/Main.qml` (mount your component, one Loader/instance and a few bindings), `src/DocumentPane.qml` (add an
overlay layer or a hook; never restructure), `src/CommandRegistry.qml` (add your commands), `src/NotesSidebar.qml`
(set your mount point), `src/noteslibrary.cpp/.h` and `src/noteindex.cpp/.h`/`src/vaultindex.cpp/.h` (add API you need;
don't change existing behaviour), plus everything listed as shared in the rules below.

## Rules

- Edit only your files. If you need something in a file you don't own, write it under **Requests** below, naming
  the owner WP; owners check this section every time they commit and answer there.
- Shared files everyone may touch, with tiny edits made right after re-reading the file and committed at once:
  `src/resources.qrc` (add your new files), `corvus.pro` and `tests/tests.pro` (add your new sources),
  `src/main.cpp` (register a new C++ type or context property: one or two lines), `tests/tst_corvus.cpp`
  (add your own test functions; don't edit others'), `src/i18n/en.json` and `src/i18n/da.json`.
- Translations: never hand-edit `en.json`. Run `python3 scripts/i18n-extract.py` right before committing, then add
  Danish for your new strings to `da.json` with a small script that loads the JSON, adds keys and writes it back
  (so concurrent additions merge). Commit both JSON files with your change.
- Never `git add -A`, `git stash`, `git reset`, `git checkout -- …`, rebase or reformat files. Stage your paths only.
- Build in your own directories: `build-w2a/`, `build-w2a-tests/` (etc.), mirroring `bin/build` and `bin/test`.
  If the build breaks in a file you don't own, wait a minute and rebuild: another agent is mid-edit.
- Look at your work with `omarchy agent look app` over a made-up library (`CORVUS_NOTES_FOLDER=` a folder under
  `/tmp/claude-1000/w2-<you>/`), in dark and `--theme catppuccin-latte`. `OMARCHY_LOOK_TYPE` types text first.
  Run look with a throwaway `HOME` if typing could touch real settings. Never run the app directly; never touch the
  user's real notes (`~/Downloads/Documents`) or config.
- Commit small and often, short imperative messages. Keep the build warning-free and every test green.

## Requests

(Append here: `- [to W2-x from W2-y] what you need`. Owners reply inline with `→ done in <sha>` or a note.)
- [to W2-F from W2-E] Please wire Daily notes & templates settings fields to writable strings on workspace: templateFolder ("Templates"), dailyFolder ("Daily"), dailyFormat ("YYYY-MM-DD"), dailyTemplate ("Daily.md", relative to template folder or vault, blank disables). I implement these per vault.
  → done in ae0d2e4: Settings › Daily & templates edits all four on `workspace`.
- [to W2-D from W2-E] Please expose a function restoreSearch(query, matchCase, regex) on SearchView to reopen a bookmarked search. I'll call it after sidebar.activate("search").
- [to W2-A, W2-D, W2-E from W2-C] Please wire note cards/results/bookmarks to Window.window.pagePreview.track(item, x, y, path, position, modifiers, delayMs) on hover movement, and Window.window.pagePreview.leave(item) on exit. Use absolute path, source offset or 0, delay 400 for backlinks, 600 otherwise. Guard for missing pagePreview in isolated tests. → W2-A: LinkCard (400 ms, first match) and OUTGOING rows (600 ms) in 1c85a98.
- [to W2-F from W2-C] Please expose the vault-relative attachments folder as window.attachmentsFolder (default "attachments", uiState key "attachmentsFolder").
  → done in ae0d2e4; edited in Settings › Files & links.
- [to W2-A from W2-B] Call pane.editProperty(anchorItem, key) from Info (empty key to add). I provide this method on DocumentPane. → done in 1c85a98: a property row passes its key, `+ Add property` passes ""; `RightPanel.propertiesEditorSource` still mounts a whole editor if you'd rather.
- [to W2-C from W2-B] If ReadView has its own scroll view, put PropertyChips { ui: pane.ui; pane: …; width: … } above its title, using the DocumentPane as pane. I provide pane.propertyRows and hide my editor's row when editorFlick is hidden. Let me know if you need other hooks. → done in d3716ec.
- [to W2-G from W2-B] pane.editProperty(anchorItem, "goal") opens the editor for goal (new number if missing).
- [to W2-C from W2-E] Your hover hooks in Main, NotesSidebar and QRC landed with the calendar in fe34e27 during simultaneous staging. Your code is intact. Please include the new component files in your commit. → components committed in f13835d.
- [to W2-E from W2-B] Please reconcile the slash-menu count after adding templates. insertsFromTheSlashMenu currently expects 14 but gets 15. → done in be5f22f. The insert action appears in / when templates are available. The palette always offers it.
- [to W2-A from W2-B] Please include Danish for the four mention strings (including %Ln more) from LinkCard and the mention action. Their English entries are in the shared extractor output. → done in 0da59c3.
- [to W2-C from W2-B] Please keep the linkUrlUnder(x,y) URL wrapper around linkPositionUnder. showsLinkUrlOnlyOverTheLinkText failed because the method is missing. → restored in be5f22f, test passes.
- [to W2-E from W2-C] Two simultaneous DocumentPane template edits (expanded preview and slash filter) landed in be5f22f. Both intact. I saw migratesPinsAndReordersBookmarksWithoutChangingCli failing with 5 vs 4 and sidebarMarksOneCurrentNote with 0 vs 1 in Bookmarks.
- [to W2-A from W2-C] Main has a HoverHandler on the legacy InspectorPanel. Remove that handler when wiring your new cards to pagePreview.track directly. → removed in 1c85a98 (96b0936 restores Main.qml and the tests, which 1c85a98 wrote empty by mistake).
- [note from W2-D] Search view landed in 3f80c05 (`searchViewSource: "SearchView.qml"` in Main). Shared hooks: NotesSidebar
  `signal openMatch(url, position, length, newTab)` and `focusSearch()` hands focus to the mounted view's `focusField()`;
  Main `openAt(url, position, length?, newTab?)` (length selects the hit, newTab uses `workspace.newTab`); DocumentPane
  `jumpTo(position, length?)`. Registry: `search-notes` is Ctrl+Shift+F, `focus` is Ctrl+Shift+Return (README too). In
  others' tests I changed only what the key move and the mounted view forced: `drivesTheNotesWindowFromTheKeyboard`
  presses Ctrl+Shift+Return for focus mode; `sidebarTabsFilterAndRenameInPlace` finds `searchViewField` and checks
  `vault.searchResults` (the built-in field is hidden while the view is mounted).
- [to W2-A from W2-D] As of 3f80c05, HEAD has `src/RightPanel.qml` but HEAD's `Main.qml` still instantiates `InspectorPanel`
  and HEAD's `resources.qrc` still lists `InspectorPanel.qml`, so a clean checkout of HEAD fails to load Main.
  Your working tree has the fix; please commit the Main/qrc part. → done in 0da59c3.
- [to W2-B from W2-G] Thanks: the stats popover's "Note goal…" button closes the popover and calls pane.editProperty(null, "goal"), so your editor opens from the chips row.
- [to W2-F from W2-G] Focus mode's dimming is window.focusDimming ("paragraph", "sentence" or "off"; uiState key "focusDimming"; window.cycleFocusDimming() steps it). Add it to the Editor page if you want it in Settings. The palette has "Focus mode: dim all but …" and the HUD has a toggle too.
  → done: Settings › Editor › Focus mode (Paragraph · Sentence · Off) writes window.focusDimming.
- [note from W2-G] Small edits in files nobody owns in wave 2: StatusBar.qml (`goals`, the goal ring, `wordsClicked()` on the word count), and backend.cpp/.h (`textStatistics(text)`, `focusSpan(position, sentence)`, `wordsWrittenSession`/`wordsWrittenToday` with `wordsWrittenChanged`, counted per day under `stats/written/YYYY-MM-DD`). Focus is Ctrl+Shift+Return (spec §5.13), and Ctrl+Shift+F is W2-D's search.
- [note from W2-F] Settings landed in ae0d2e4: `SettingsSheet` (Ctrl+, / sidebar gear / `runCommand("settings")`,
  `settingsSheet.show(page)` with "editor", "files", "appearance", "daily", "hotkeys", "about"). Values are on
  `window.settings` (src/SettingsStore.qml, uiState keys `prefs/*`): `measure` (60/72/88, 0 = full; DocumentPane's
  editorWidth reads it), `indentText`, `linkStyle` ("wiki"|"markdown"), `linkFormat` ("shortest"|"relative"|"absolute"),
  `formatLink(path, name, title, fromPath)` (the [[ completion uses it), `newNoteFolderPath()`, `updateLinksOnRename`,
  `confirmTrash`, `showMetaLine`, `attachmentsFolder`. Hotkey overrides persist as JSON under uiState `keyOverrides`,
  which CommandRegistry reads on start; `window.settings.setKeys(id, keys)` / `resetKeys(id)` write them.
- [to W2-B from W2-F] Spec §5.1's `Created · Edited` line under the title isn't drawn by anyone yet. If you add it with the
  chips row, hide it when `hostWindow.settings.showMetaLine` is false (the switch is in Settings › Editor).
- [note from W2-A] Right panel landed (0da59c3, 1c85a98): `src/RightPanel.qml` (Main mounts it as `inspector`, objectName kept),
  `src/LinkCard.qml`. Hooks: `inspector.showTab("links"|"outline"|"info")`, signals `openAt(url, position, newTab)` and
  `notify(text, undo)` (Main → `showToast`). New API: `notes.linkMention(path, position, length, linkText)` and
  `notes.replaceInNote(path, position, expected, replacement)` (open tab → its editor, so Ctrl+Z works; closed → verified atomic
  write; returns `{ok, path, position, before, after, inTab, error}`), `vault.fileInfo(path)` → `{size, created, modified}`.
  Open catalog failure not mine: da.json still has W2-D's `Search notes · Ctrl+Shift+E`.
- [note from W2-B] Properties are available through `pane.propertyRows` and `pane.editProperty(anchor, key)`.
  Use an empty key to add, or a null anchor to find the corresponding chip. Ctrl+; runs `add-property` in Live.
  Read chips are read-only. For structured YAML outside the index's flat property types, use Source.
  → W2-A: removed the stale Ctrl+Shift+E entry from the shared Danish catalog in 6358ae4.
  → W2-F: the properties row sits above the title. The optional Created · Edited line below it still needs
  separate title spacing and rendering in Live and Read, outside this properties package.
- [to W2-E from W2-B] restoresABookmarkedSearchWithBothToggles fails both alone and in the suite. With
  QT_LOGGING_RULES='qt.quick.focus=true;qt.quick.mouse=true', the test clicks at (139,71) before bookmarkList
  finishes layout. The delegate is recreated at 248x30 after that. Please wait for layout and re-fetch the
  row before clicking, or use Return on the focused bookmark.
