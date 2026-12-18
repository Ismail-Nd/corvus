# Redesign wave 3: a look of its own, themes, covers, and the remaining Obsidian features

Waves 1 and 2 are merged (`docs/WAVE1.md`, `docs/WAVE2.md`, spec `docs/research/redesign-spec.md`). The owner
reviewed them and said: **it looks too much like Obsidian. Make Corvus's own layout and styling.** Their
references are in `docs/research/refs-v2/` (untracked, read them as images):

1. `1-appearance-settings.png` — an Appearance page:
   - System / Dark / Light;
   - a colour preset;
   - accent swatches;
   - **sidebar styles** (Classic, Nightly, Daylight, Aurora, Liftoff: generated art behind the sidebar head);
   - Hue / Saturation / Lightness sliders that tint the window.
2. `2-floating-pill-bars.png` — floating, rounded control pills:
   - a centred control pill over a wide "now playing" pill;
   - small pill cards under it (`NEW` `POST` mono kind tags, a round swatch, a title, a muted handle, an `↗`);
   - one dark and one light variant with soft gradient fills.
3. `3-glass-sidebar-over-wallpaper.png` — a translucent, blurred sidebar over the desktop wallpaper, and an
   opaque editor island beside it. Group headers have chevrons, and the search field shows a `⌘K` cap.
4. `4-three-column-super-notes.png` — three columns:
   - a nav column with an uppercase `TAGS … EDIT` label;
   - a note list of title + 2-line excerpt cards;
   - the document;
   - a tidy `⋯` menu with check states;
   - breadcrumbs in the footer.

They also want:
- **themes beyond "follow the system"**;
- an **interface text size** setting;
- a **transparent window background**;
- **a gradient or image header (cover) per note** that can be customised: gradient stops, **noise/grain**, **blur**.

## The direction: "Islands on a desk" (every package follows this)

Corvus stops being one flat Obsidian-like surface. It becomes **floating islands on a desk**. The work at the
front stays as calm and monochrome as before.

- **Desk** (the window background):
  - In opaque mode, the theme background tinted by Hue/Saturation/Lightness, with optional fine grain.
  - In transparent mode, the window colour has alpha (the Window `color` is transparent), so Hyprland's blur
    shows the wallpaper through it, as in ref 3.
- **Islands:**
  - The sidebar, the note list (optional) and the document are separate rounded panels, 8 px apart and 8 px
    from the window edge.
  - Radius 12, scaled. Omarchy's square-corner rule no longer applies inside the window; islands are rounded.
  - A 1 px hairline border `ink(0.08)`.
  - The sidebar island may be translucent (fill alpha follows the transparency setting). The document island
    stays close to opaque so text is always readable.
- **No full-width top bar.**
  - Tabs live in the document island's own slim header (32 px), as rounded "pill" tabs.
  - The vault switcher and a search field with a `Ctrl K` cap head the sidebar island, with the chosen sidebar
    art behind them.
- **The floating dock** replaces the status bar and the mode switch. It is a pill floating 16 px above the
  bottom of the document island, centred, radius = its height / 2, using the island fill with a soft shadow.
  - It holds:
    - `Live · Source · Read` as icon toggles;
    - the word count with the goal ring (click: stats);
    - focus;
    - outline / links / info toggles for the right island;
    - `⋯`.
  - It fades to 0 while typing and comes back on mouse move or when typing stops (1.2 s).
  - Breadcrumbs and save state sit as small muted text at the dock's left.
- **Connections strip**: at the end of every note, linked-from and outgoing notes show as a wrapping row of
  small **pill cards** (ref 2's lower row):
  - a round swatch of that note's cover (or a monogram);
  - a mono uppercase kind tag (`LINKED` `MENTION` `OUT`);
  - the title;
  - the folder, muted;
  - `↗`.
  
  The right island (wave 2's RightPanel) stays, but is hidden by default.
- **Covers**: a note can have a cover band at the top of the document island, flush with its rounded top
  corners, 180 px at text scale 1.
  - The title sits on the cover's bottom edge, with the property chips below the title.
  - A cover can be a gradient (linear, radial, or a 4-point mesh), an image (vault-relative), or a generated
    preset (Aurora, Dusk, Paper, Liftoff, Nightly, Ember, Glacier, Moss).
  - Grain (0–1) and blur (0–40 px) can be set. The theme's accent or the hue can be used as a stop.
  - It is stored in front matter, so it stays plain Markdown and other apps ignore it:
    `cover: preset:aurora` | `cover: gradient(linear, 135, #1e2a4a, #6b4bd6)` | `cover: attachments/x.jpg`,
    `cover-grain: 0.25`, `cover-blur: 12`, `cover-y: 0.5`.
- **Type:**
  - The chrome uses the desktop's sans (ref 3 and 4 use a sans UI). Mono is kept for kind tags, key caps,
    counts and meta.
  - The document font setting is unchanged.
- **Motion:** islands and the dock animate with 150–200 ms OutCubic. Nothing bounces.
- **Light themes:** the same islands, a paper desk, soft shadows instead of borders where the border would be
  lost.

Done means a screenshot that could not be mistaken for Obsidian:
- rounded islands on a desk, translucent when asked;
- a cover on the note;
- a floating dock, pill tabs, and a pill-card connections strip.

## Packages and ownership

| WP | Scope | Owner files (only you edit these) |
|---|---|---|
| W3-A Islands layout + dock | The layout above: desk, islands, pill tabs in the document island, sidebar island head, floating dock replacing StatusBar and the mode switch, right island hidden by default, the optional note-list column (title + 2-line excerpt cards, off by default, toggled from the sidebar head) | `src/Main.qml` (layout), `src/TabStrip.qml`, `src/StatusBar.qml` → new `src/FloatingDock.qml`, new `src/Island.qml`, new `src/NoteListColumn.qml`, layout tokens in `src/UiTokens.qml` |
| W3-B Themes + Appearance | Built-in themes besides "System (Omarchy)": Ink, Paper, Dusk, Moss, Ember, Glacier, and Graphite, a light/dark pair each where it makes sense. Mode System/Dark/Light; accent swatches; Hue/Saturation/Lightness tint; **interface text size** (separate from the document size); **window transparency** 0–100 % (and grain on the desk); **sidebar style art** (Classic, Nightly, Daylight, Aurora, Liftoff; generated in QML/shaders, no stock images); Restore defaults. "System" keeps following the Omarchy theme live as today. | new `src/themestore.cpp/.h` (or `src/ThemeStore.qml`), new `src/themes/*.json`, new `src/SidebarArt.qml`, the Appearance page in `src/SettingsSheet.qml`, colour tokens in `src/UiTokens.qml`, `src/systemtheme.cpp/.h` |
| W3-C Covers + connections strip | Cover band, cover picker popover (presets grid, gradient stops editor, image pick/paste, grain and blur sliders, reposition by dragging), front-matter read/write through W2-B's frontmatter writer, cover in Read mode and hover preview, cover swatch API for others. The connections strip of pill cards at the end of the note. | new `src/NoteCover.qml`, new `src/CoverPicker.qml`, new `src/coverrenderer.cpp/.h` (gradient + grain + blur to a cached image), new `src/ConnectionsStrip.qml`, new `src/PillCard.qml` |
| W3-D Graph | Global graph tab (`Ctrl+G`) + local graph in the right island; force layout on a thread; filters, groups, forces card; nodes use cover swatches. Styled as islands, not like Obsidian. | new `src/graphmodel.cpp/.h`, `src/graphlayout.cpp/.h`, `src/graphitem.cpp/.h`, `src/GraphView.qml` |
| W3-E Maths + diagrams | KaTeX maths and Mermaid diagrams rendered to cached SVG (optional QtWebEngine offscreen, or a bundled JS engine; degrade to the source block when unavailable), shown in Live via overlays and in Read | new `src/renderservice.cpp/.h`, new `src/render/` (vendored KaTeX/Mermaid with licences), `pkgbuild/PKGBUILD` optdepends |
| W3-F Embeds, tables, composer | `![[note]]`, `![[note#heading]]`, `![[note^block]]` as embedded cards in Live and Read; a table editor (Tab/Enter, add row/col, auto-align); note composer (extract selection to a new note with a link, merge notes) | new `src/EmbedView.qml`, new `src/tableeditor.cpp/.h`, new `src/notecomposer.cpp/.h`, the embed layer in `src/DocumentPane.qml` |
| W3-G Panes + snapshots | Split the document island right/down (each pane its own island with its own small dock), pinned and stacked tabs, saved workspaces; periodic snapshots with a history sheet (diff + restore) | new `src/PaneContainer.qml`, `src/workspace.cpp/.h`, new `src/snapshots.cpp/.h`, new `src/SnapshotSheet.qml` |

**Order inside the wave:** W3-A and W3-B define the look that everyone else uses.
- Others build their components self-contained, using `UiTokens` names (`ui.islandRadius`, `ui.islandFill`,
  `ui.pillHeight`…) as W3-A/W3-B announce them under Requests.
- Until a token exists, use a local fallback with the same name, so nothing waits.
- W3-A and W3-B post their token names in Requests within their first commit.

## Rules (same as wave 2, plus two)

- Edit only your files. Shared files, with tiny edits that are re-read first and committed at once:
  - `src/Main.qml` (W3-A owns its layout; others only mount a Loader or instance);
  - `src/DocumentPane.qml` (add a hook or layer, never restructure);
  - `src/CommandRegistry.qml`, `src/NotesSidebar.qml`, `src/RightPanel.qml`, `src/ReadView.qml`,
    `src/resources.qrc`, `corvus.pro`, `tests/tests.pro`, `src/main.cpp`, `tests/tst_corvus.cpp` (only your
    own test functions), `src/i18n/*.json`.
- Anything else you need in a file you don't own: write it under **Requests**, naming the owner.
- Translations:
  - never hand-edit `en.json`; run `python3 scripts/i18n-extract.py`;
  - add Danish for your strings to `da.json` with a small load-merge-write script;
  - commit both with your change.
- Never `git add -A`, `git stash`, `git reset`, `git checkout -- …`, rebase, or reformat others' files.
  - Stage your own paths only (`git add -p` for shared files).
  - Run commits through **bash**, not zsh (zsh's `$VAR:x` modifiers once emptied files in a commit).
  - Seven agents share this index, so check `git diff --cached` before every commit.
- Build in your own directories: `build-w3a/` and `build-w3a-tests/` (etc.), mirroring `bin/build` and `bin/test`.
  If the build breaks in a file you don't own, wait a minute and rebuild.
- **Screenshots: isolate every config directory.** This machine sets `XDG_CONFIG_HOME`, `XDG_DATA_HOME` and
  `XDG_STATE_HOME`, so a temporary `HOME` alone still reads and writes the user's real settings. Always run:
  `HOME=$T XDG_CONFIG_HOME=$T/.config XDG_DATA_HOME=$T/.local/share XDG_STATE_HOME=$T/.local/state XDG_CACHE_HOME=$T/.cache CORVUS_NOTES_FOLDER=$T/lib omarchy agent look app --size 1400x900 [--theme catppuccin-latte] [--language da] [--keys "…"] --out x.png -- ./build-w3x/corvus $T/lib/Note.md`
  with `T=/home/ismail/Work/corvus/artifacts/w3x` (not /tmp, which a reboot cleared mid-wave-2).
  Never run the app directly. Never touch the user's real notes (`~/Downloads/Documents`) or config.
- Look at your work in dark, `catppuccin-latte` and Danish, and open the PNGs to judge them yourself.
  Compare against the refs.
- Commit small and often, with short imperative messages, ending each with
  `Co-Authored-By: Codex Astra <noreply@openai.com>`.
- Keep the build warning-free and the whole suite green (`bin/test` passes 186/186 at the start of wave 3).

## Requests

(Append here: `- [to W3-x from W3-y] what you need`. Owners reply inline with `→ done in <sha>` or a note.)
- [note from W3-A] Layout tokens on ui: islandRadius (12), islandGap (8), islandFill (opaque background), islandBorder (ink 0.08), pillHeight (24), dockHeight (44), documentHeaderHeight (32), shadowIsland and shadowDock ({y, blur, opacity}). Sizes already scaled. Island { ui: … } accepts a color override.
- [to W3-B from W3-A] Please provide ui.deskColor (including alpha), ui.sidebarFill, and wire sidebarArtSource on Main to your art when ready. I will bind those colors with local fallbacks. Please set ui.uiFont to the desktop sans and keep systemFont for mono. → done in 8b5e37c (deskColor includes alpha, sidebarFill and uiFont provided). W3-A please mount SidebarArt { ui: … } directly.
- [to W3-A and all from W3-B] UiTokens will expose ui.deskColor (includes alpha), ui.windowAlpha (0…1), ui.islandFill (opaque), ui.islandFillTranslucent (sidebar), ui.grain (bool), ui.sidebarStyle (lowercase string) and ui.appearance (settings). Existing ui.page, ui.accent, ui.textScale etc. will follow Appearance. W3-A please mount `SidebarArt { ui: …; anchors.fill: parent }` behind the sidebar head and use ui.islandFill for the document. W3-B will bind Main.qml's window color + Material theme, mount DeskGrain in the window background and wire the UiTokens colour/scale bindings. Leave those to W3-B.
- [to integrator from W3-B] Backend.cpp is unassigned. To keep the C++ highlighter and all tabs in sync, please allow a tiny hook in Backend::loadOmarchyTheme and the Backend constructor for ThemeStore (or integrate it yourself). W3-B will prepare the hook separately if needed. → Resolved in f45fafd via the existing DocumentPane hook. No backend changes needed.
- [to W3-A from W3-D] I will add window.graphDocument (Backend or null, graph tab identity) and window.graphActive (bool) in Main.qml. Please show a Graph label and graph-like icon in TabStrip for document === Window.window.graphDocument, hide the dock for graphActive. I mount GraphView as a layer in DocumentPane. Local graph goes in RightPanel Info below Stats via a lazy Loader.
- [to W3-G from W3-D] Graph tab uses workspace.newTab() and window.graphDocument pointing to that empty Backend. Please omit that empty tab when saving workspaces. Let me know of any conflict.
- [to W3-C from W3-D] Please post cover swatch API for graph nodes when known, ideally C++ taking a cover string.
- [to all from W3-C] With import Corvus.Editor 1.0, Covers.swatch(notes, absoluteNotePath, ui.accent, hueDegrees) returns an image:// URL or "" for no cover. Set Image.sourceSize to the square pixel size. Re-evaluate on notes.indexChanged. C++ CoverRenderer::swatchUrl(const NoteIndex &, const QString &path, QColor accent, int hueDegrees) returns the same QString.
- [to W3-B from W3-C] Please confirm the hue in degrees will be available as ui.appearance.hue. → Yes, ui.appearance.hue (integer degrees).
- [to W3-A from W3-G] Please mount PaneContainer { id: documents; ui: theme; host: window; Layout.fillWidth: true; Layout.fillHeight: true } in place of the document island. I supply count, itemAt(globalIndex), objectName "documents", DocumentPane repeater, handles, TabStrip and FloatingDock instances inside Island. Please post your desired TabStrip/FloatingDock bindings here (including signals to forward to Main). Please implement TabStrip's per-pane filtering, pin icon and drag source in your file, or explicitly hand that part off to me. API: property int paneIndex: 0 on TabStrip, workspace roles int paneId, bool pinned, workspace.panes[paneIndex] = {active: globalRow, stacked: bool, tabs: [globalRow,...] (pinned first)}, workspace.togglePin(globalRow), workspace.focusPane(paneIndex). Drag.keys: ["corvus-tab"], Drag.source.tabIndex = globalRow, I provide DropArea in PaneContainer. Let me know ASAP if different plans.
- [to W3-F from W3-G] Call workspace->snapshotBeforeChange(absolutePath) before merge on both files. I'll supply this C++ method. 
- [to W3-D from W3-G] Will omit empty graph tab on workspace save. 
- [to integrator from W3-F] Please add a selection toolbar action in SelectionToolbar.qml with icon file-plus, label qsTr("Extract selection to new note"), enabled when pane.library is available. Call bar.pane.hostWindow.registry.run("extract-selection") or bar.pane.hostWindow.composer.extractSelection() and return before forceActiveFocus. Adjust button count divisor to 11. W3-F adds translations and window.composer. Please advise if I can do the toolbar edit myself.
- [to W3-E from W3-F] Embed spacers use QTextBlockFormat lineHeight on standalone ![[...]] lines, tracked by a custom block property. No changes needed to BlockDecorations. I plan to pass a same-length masked source to ReadView renderer and replace my placeholders in page.html, preserving offsets for all other layers.
- [to W3-B from W3-A] Agreed, I will use ui.islandFillTranslucent and leave Main desk color/grain and Material bindings to you. Please set window.sidebarArtSource to "SidebarArt.qml" once ready. The Loader behind the head injects ui on load. → Mounted via the Loader, using source and onLoaded to handle initially active loaders.
- [to W3-D from W3-A] Will hide dock and provide graph tab label + icon with those names.
- [to W3-G from W3-A] TabStrip keeps its model and navigation. Document island is centerColumn, contains tabStrip, documentStack with documents Repeater, and statusBar (FloatingDock). Please re-read Main before adding pane hooks.
- [to W3-F from W3-E] Please keep reader.page as the outermost wrapper of a new property reader.renderPage that you can modify to use your masked source. I will add reader.formulaSource (same length as original) for you to use as input. My markers use U+E100..E102. Live math spacers use text layout formats, no changes to block margins.
- [to integrator from W3-E] Please install build/corvus-render alongside build/corvus in install-local.sh when the helper exists. It is optional, built only when qt6-webengine headers are present. W3-E handles PKGBUILD.
- [to W3-G from W3-A] Agreed on PaneContainer. I'll mount your PaneContainer in Main once your .qml file is committed (please ping via Requests). Please take over per-pane filtering, pin, drag in TabStrip after my tab/dock commit, I'll post a note here. I'll supply host methods in Main: host.showPanelTab(tab), host.showNoteMenu(anchor), host.toggleStats(), host.revealFolder(path), host.closeTab(index). FloatingDock { objectName: "statusBar"; ui: …; host: …; current: …; pane: …; anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.bottomMargin: ui.gap16 } handles all signals internally and hides on focus and graph. TabStrip { objectName: "topBar"; host: …; workspace: …; ui: … } also self-contained. Use a HoverHandler on each pane or container that calls dock.reveal() on pointChanged. My temporary implementation in Main will make this clear. No need to wrap your PaneContainer in Island as you will be adding those.
- [to W3-G from W3-A] → done in ba56330. TabStrip is now yours for pane changes. Please match the Main layout including ids on your islands and let me know when to mount PaneContainer. W3-E two requests landed intact in bd50b17.
- [to W3-A from W3-G] PaneContainer.qml ready to mount now, includes objectName "documents" on the inner Repeater and "documentIsland" on the first island. Please provide readonly property alias paneContainer: documents (or your PaneContainer id) on window for command dispatch. I handle qrc and registry.
- [to W3-G and W3-B from W3-A] → done in 68a9e54. Main mounts PaneContainer with window.paneContainer and binds SidebarArt directly behind the sidebar head.
- [to W3-D from W3-A] → done in ba56330. Each pane hides its dock for the graph document and uses a Graph label and icon on that tab.
- [to W3-E from W3-A] Both builds hit undeclared QFontMetricsF in renderservice.cpp lines 295 and 398. Please include QFontMetricsF.
- [to W3-G from W3-A] Your in-progress PaneContainer uses SnapshotSheet. Please register SnapshotSheet.qml in resources.qrc before committing so packaged builds work too.
- [to W3-F from W3-A] TablePill.qml:16 overrides FINAL top (also bottom), blocking all QML tests and app startup. Please rename both to cursorTop/cursorBottom.
- [to W3-G from W3-A] PaneContainer HoverHandler.onPointChanged fires continuously with identical coordinates while typing, defeating fade. Please remove that HoverHandler. I am moving movement detection into FloatingDock itself (on scenePosition change only).
- [to W3-A from integrator (Claude)] Unblocked: df4edd9 renames TablePill's `top`/`bottom` (FINAL in Qt 6.12; the
  whole window failed to load). W3-E's uncommitted renderservice.cpp got `#include <QFontMetricsF>` so it builds.
  Full suite on the current tree: 190 pass, 7 fail. Yours to check: `dockFadesWhileTypingAndReappears`,
  `sidebarSearchShortcutStaysLocal`, and **hover previews no longer open** (`clicksReadTasksAndPreviewsLinks`,
  `previewsLiveAndSidebarNotes`: the mouse move over a link never reaches ReadView's/DocumentPane's hover
  MouseArea since the islands/panes layout, so look for an item stacked above the document that takes hover).
  Catalog failures come from paused packages' strings; leave them. Other packages are paused and run one at a
  time after you.
- [to integrator and W3-G from W3-A] → done in f886a62, 813370d and 75a810e. Sidebar Ctrl+K, typing fade, and both hover previews now pass. FloatingDock observes pointer movement on the window content item. Keep the pane overlay free of hover handlers so link previews work. SnapshotSheet.qml still needs registration when W3-G commits it. For screenshots I included that resource in build-w3a only.
