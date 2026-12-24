<p align="center"><img src="pkgbuild/corvus.svg" width="128" alt="Corvus"></p>

# Corvus

Markdown notes on islands, for Omarchy. Built with Qt Quick and C++. Your notes stay ordinary `.md` files in a folder you choose; links, backlinks, a graph, note covers and themes live around them.

![Corvus with the notes sidebar, a note, and the inspector](docs/screenshots/corvus.png)

The window has three zones, all following the Omarchy theme (light or dark), its window rounding, and the desktop's text size and language, live:

- **The notes sidebar** (`Ctrl+\` hides it): the notes folder's name, a search view that searches every note's text with operators (`Ctrl+Shift+F`), then **Recent**, **Pinned**, the **Folders** tree and **Tags**, each folding under its heading. Picking a tag narrows the list to its notes. Drag a note onto a folder to move it, or onto the folder's name at the top to move it back to the top level. Right-click a note to pin, rename (links to it are updated) or move it to the trash. The calendar button opens today's note (`Ctrl+Shift+D`), from `Templates/Daily.md` when there is one.
- **The editor**: open notes as thin tabs, a centered column of about 70 characters, Markdown styled as you type, and a thin status bar with where the note lives, its word count and reading time. A quiet formatting bar sits above the text. Markers recede as in a live preview: a heading's `#`s show only on the caret's line, and `**`, `_`, backticks, link addresses and a wiki link's brackets only where the caret is, while the file keeps every byte as written.
- **Links and inserts**: typing `[[` lists your notes as you type; `Enter` writes `[[Note title]]`, and a name no note has yet becomes a link drawn dashed until the note exists. `Ctrl+click` or `Ctrl+Enter` on a link opens its note, asking before creating a missing one. Typing `/` at the start of a line or after a space opens an insert menu (headings, task, bullet and numbered lists, quote, code block, table, divider, link, image, date and time) that filters as you type; `Esc` leaves the `/` as typed. Click a task's `[ ]`, or press `Ctrl+Enter` on its line, to tick it.
- **Boards**: `/board` puts a drawing board in the note. Draw freehand or highlight, add shapes, sticky notes, text, pictures (paste or drop) and cards that open other notes. Hover a shape and click a dot beside it for a connected one, or drag the dot for an arrow; arrows follow their shapes, bend, and take labels. A small bar by the selection has colour, line style, grouping and lining up; `?` on a board lists its keys. Rename a note and its cards follow, when links are set to update. Each board is an ordinary picture, `Name.board.svg`, in the attachments folder, so other programs can show it.
- **The inspector** (`Ctrl+Shift+I`): the note's outline (click a heading to go there), its backlinks, and words, characters, reading time and location.

- **Tab groups**: right-click a tab for **New group…**, then name it and pick a colour. Click a group's name to fold it, double-click to rename it, and drag a tab onto a group to add it. Hold **Ctrl** and click tabs, files in the sidebar, or cards in the note list to select several in one place. Click again with Ctrl to deselect. Drag any selected item onto the group name or one of its tabs. Grouping leaves the files in their folders.
- **Split panes** — Drag a tab or file toward the left, right, top or bottom of the editor. Release when the half you want lights up. Dragging a file opens a second view. Dragging a tab moves its editor, keeping its undo history. If it is the only tab in the pane, a saved note opens in both panes.
- **New notes** save themselves, named by their first line, in the folder last clicked in the sidebar or the open note's folder; with neither, at the top of the vault. Settings › Files & links can fix one place instead.
- **Titles**: click the title on a note's cover to rename the note. A top heading that matches the note's name and the name change together.

`Ctrl+P` is the quick switcher: type part of a note's name and press `Enter`, or create the note if it isn't there. `Ctrl+Shift+P` is the command palette, with every command and its shortcut. **Focus mode** (`Ctrl+Shift+Enter`, `Esc` to leave) hides everything but the text, and **typewriter scrolling** (from the palette) keeps the line you're writing in the middle of the window.

The sidebar and its folded sections, the inspector and typewriter scrolling are as you left them when Corvus opens again; focus mode always starts off.

Tabs keep their own cursor, scroll position, undo history, file watchers, draft recovery and autosave. Closing a modified tab asks before discarding changes. Files outside the notes folder can still be opened in tabs.

To read a PDF or image beside a note, click the file in the sidebar, drop it on the window, or run **Open reference beside…** from the command palette. Hold Shift while dropping an image into the editor to embed it instead. Corvus restores splits containing references when you reopen the vault.

Use Ctrl+wheel or Ctrl+= and Ctrl+- to zoom. Click the PDF page number to jump to a page. Drag a zoomed image to pan, or double-click to switch between fit and 100%.

![The quick switcher in a light theme](docs/screenshots/corvus-light.png)

## Install

```sh
./bin/build          # builds build/corvus
./bin/test           # runs the test suite offscreen
./install-local.sh   # installs to ~/.local/bin with a launcher entry
```

The first run carries over settings, history and each vault's `.omawrite` folder from Omawrite, leaving the originals untouched.

## Command line

`corvus` restores a reference session or starts with an empty document.
`corvus FILE` opens a note or reference.
`corvus --help` and `corvus --version` answer in the terminal without opening a window.

## Accessibility

`F6` and `Shift+F6` go between the note, the sidebar, the note list and the inspector; `Tab` and the arrows work inside each, and `Menu` or `Shift+F10` opens a row's menu. A board can be drawn from the keyboard: pick a tool by its letter, `Enter` puts it down, `Tab` goes from item to item, and arrows move or, with `Alt`, resize. Controls, rows and board items carry names for screen readers. Settings › Appearance › Accessibility has larger icons, higher contrast and reduced motion. In the graph, arrows go from note to note, `Shift` and arrows follow links, `Enter` opens (`Ctrl+Enter` in a new tab), `Space` previews, `Home` returns to the current note, `Ctrl` and arrows move a note, `+`, `-` and `0` zoom, and typing a name finds it.

## Shortcuts

| Keys | Action |
|---|---|
| `Ctrl+P` | Go to note (quick switcher) |
| `Ctrl+Shift+P` | Command palette |
| `Ctrl+Shift+F` | Search all notes |
| `Ctrl+Shift+D` | Today's note |
| `F2` | Rename note |
| `Ctrl+\` | Show or hide the sidebar |
| `Ctrl+Shift+I` | Show or hide the inspector |
| `Ctrl+Shift+Enter` | Focus mode (`Esc` leaves) |
| `Ctrl+N` / `Ctrl+W` | New tab / close tab |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Next / previous tab |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / save as (through the desktop portal) |
| `Ctrl+O` | Open a Markdown file |
| `Ctrl+Shift+O` | Choose the notes folder |
| `Ctrl+Shift+N` | New window |
| `Ctrl+Alt+P` | Print |
| `Ctrl+Z` / `Ctrl+Shift+Z` or `Ctrl+Y` | Undo / redo |
| `Ctrl+F` / `Ctrl+H` | Find / find and replace (`Enter` or `Ctrl+G` next, `Shift+Enter` previous) |
| `Ctrl+B` / `Ctrl+I` / `Ctrl+Shift+X` | Bold / italic / strikethrough |
| `Ctrl+K` | Insert a link |
| `[[` / `/` | Link to a note / insert menu (`↑` `↓` `Enter` or `Tab`, `Esc`) |
| `Ctrl+Enter`, `Ctrl+click` | Open the `[[link]]` at the caret, or tick the task on its line |
| `Ctrl+Shift+C` | Copy the rendered note as HTML |
| `Ctrl+=` / `Ctrl+-` / `Ctrl+0`, `Ctrl+scroll` | Text size |
| `F11` or `Super+F` | Full screen |
| `F6`, `Shift+F6` | Next or previous area |
| `F1`, `Ctrl+?` or `Ctrl+/` | Keyboard shortcuts |
| `Ctrl+Q` | Quit (asks about unsaved changes) |

In the unsaved-changes dialog, `Alt` with the underlined letter chooses Cancel, Discard or Save.

Once a document has been saved to a file, edits are auto-saved to that file a
moment after you stop typing, so `Ctrl+S` is rarely needed. A new note saves itself in the
notes folder, named by its first line; without a notes folder it waits for an
explicit save. Unsaved drafts are recovered after an abnormal exit. Corvus also
watches open files and warns before an external change can replace local work;
auto-save pauses until you reload, keep your version, or save. A recovered draft
is never auto-saved over its file — save it to keep it.

The font button in the status bar picks the writing font from any installed text font,
and Corvus remembers the choice. IBM Plex Mono is the default.

Text follows the desktop text size — `omarchy display text size`, or GNOME's
`text-scaling-factor` — and re-flows without a restart. The default of 12px leaves
Corvus at the size it is designed around; larger and smaller sizes scale from there.
`Ctrl+=`, `Ctrl+-`, and `Ctrl+scroll` set your own size on top of that, from 50% to
300% in browser-sized steps. It is remembered for the next window you open.

## Translations

Corvus follows the language picked under Setup > Region > Language. Every
string in the interface is listed in `src/i18n/en.json`; a translation is
`src/i18n/<code>.json` with the same keys, and counted strings carry their
plural forms (`{"one": "%Ln word", "other": "%Ln words"}`). After changing a
string in the QML, run `scripts/i18n-extract.py` to bring `en.json` up to date
(`--check` fails when it isn't), and add the new catalog to `src/resources.qrc`.

## Requirements

- Qt 6: `qt6-base`, `qt6-declarative` (which includes Qt Quick Controls) and
  `qt6-svg`, which draws the icons
- `qt6-imageformats` for WebP images
- Optional `qt6-webengine` for reading PDFs
- `xdg-desktop-portal` and a portal backend

The IBM Plex Mono font is bundled under the SIL Open Font License 1.1; see
`fonts/OFL.txt`. The font is copyright IBM Corp.

The interface icons are from Hugeicons' free Stroke Rounded set, under the MIT
License; see `src/icons/LICENSE`. They are copyright Hugeicons.

## Build and install

For a local build, install the Qt requirements above, a C++17 compiler such as
`gcc`, and `make`. The build scripts use `qmake6` (or `qmake`), and the tests use
QtTest; both ship in `qt6-base`.

```sh
./bin/build
./bin/test
./build/corvus
```

`bin/test` runs the Qt test suite with the offscreen platform, so it does not
require an active graphical session. To open a file with the local build:

```sh
./build/corvus path/to/document.md
```

On Arch Linux or Omarchy, install `base-devel` for the packaging tools, then
build and install the package:

```sh
./bin/install
```

This runs the local build and `makepkg -fsi`, which installs the package through
pacman and may ask for authentication. To build a package archive for inspection
without installing it:

```sh
cd pkgbuild
makepkg -f
```

## Credits

Corvus started from [Omawrite](https://github.com/omacom/omawrite) (MIT) and keeps its license notice.
