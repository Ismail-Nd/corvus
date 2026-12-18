# Icons

Research for the icon redesign on `redesign-monodrive`, December 2026. It goes with
`design-language.md` §2.8.

## What Monodrive ships

Read from a clone of `donnes/monodrive` (main, December 2026):

- Its UI icons are in `crates/monodrive/assets/icons/`, not `assets/icons/`. `assets/`
  holds the app icons and the sidebar art.
- 76 SVGs. About 50 are **Hugeicons Stroke Rounded** (`add-01`, `cancel-01`,
  `folder-01`, `sidebar-left`, `search`, `chevron-right`…), redrawn at
  **stroke-width 1.75**, `stroke="white"`, round caps and joins, `fill="none"`, on a
  24 × 24 viewBox. The rest are Lucide (`settings.svg`, also at 1.75), a few drawn in
  the same style (`clock`, `trash`, `pencil`, `link`), and filled brand marks for the
  coding agents (Lobe Icons).
- Stroke widths: 79 paths at 1.75, 20 at 1.5 (left as upstream), two heavier one-offs.
- `NOTICE`: "Hugeicons (crates/monodrive/assets/icons), MIT License", plus
  `hugeicons.LICENSE` next to the files; Lucide is credited separately under ISC.
  Monodrive itself is MIT. The style came from Monocode (MIT), which Monodrive
  credits for "icons".
- `DESIGN.md`: an icon button is a 24 pt circle with a 14 pt icon, or a 20 pt circle
  with a 12 pt icon inside a row; page-opening rows end in a 12 pt chevron; inspector
  sections lead with a 14 pt icon at 0.55. The design language adds 16 for list and
  sidebar rows.

So "the Monodrive look" is mostly Hugeicons Stroke Rounded at 1.75.

## The candidates

| Set | License | Grid / default stroke | Fit at 1.75 and 14–16 px | Coverage for a notes app |
|---|---|---|---|---|
| **Hugeicons free (Stroke Rounded)** | MIT, [license agreement](https://hugeicons.com/license-agreement); the npm package `@hugeicons/core-free-icons` 4.5.0 ships `LICENSE.md` (MIT, © 2025 Hugeicons) | 24, stroke 1.5 | Drawn with soft, squircle-like corners that hold up when thickened to 1.75. It is the set Monodrive uses, so it matches it exactly. | 6,000+ free glyphs: text bold, italic, Heading 1 and 2, bullet and check lists, source code, link, hashtag, pin, floppy disk, folders, sidebars, command line |
| Lucide | ISC | 24, stroke 2 ([docs](https://lucide.dev/guide/basics/stroke-width)) | Geometric, sharper corners; fine at 1.75 (Monodrive's `settings.svg` is one). | Very good; what [Obsidian ships](https://docs.obsidian.md/Plugins/User+interface/Icons) |
| Tabler | MIT | 24, stroke 2 | Strict geometric shapes; at 1.75 they read thinner and more technical than Monodrive. | Very good (5,000+) |
| Phosphor | MIT | 256 grid, six weights instead of a stroke | Its "light"/"regular" weights don't map to 1.75; mixing weights is easy to get wrong. | Good |
| Iconoir | MIT | 24, stroke 1.5 | Close in weight, but smaller coverage of text formatting. | Fair |

All five are permissive and compatible with Corvus's MIT license; each needs only
its notice kept with the files.

Notes apps for reference: Obsidian uses Lucide (its docs say so, and custom icons
should follow Lucide's guides). Bear, Craft and iA Writer lean on Apple's SF Symbols or
their own drawings, and Notion draws its own; none of those can be shipped by us. The
common treatment, which the Dribbble and Behance notes-app shots echo, is one stroke
family, monochrome, the selected row tinted with the accent, and icons kept to
chrome and rows rather than decoration. (The notes on Bear, Craft, Notion, iA Writer
and the shots come from earlier familiarity, not from pages read for this note.)

## Choice

**Hugeicons Stroke Rounded (free), normalised to stroke 1.75.** It is literally
Monodrive's set, so Corvus sits beside Monodrive and Monocode without a seam; it
covers every glyph Corvus needs, the formatting ones included; and it is MIT.
Lucide would be the fallback for anything missing (Monodrive does the same), but
nothing was.

How they are prepared (`src/icons/*.svg`): taken from `@hugeicons/core-free-icons`
4.5.0, read as data and written as plain SVG: 24 × 24 viewBox, `fill="none"`,
`stroke="#ffffff"`, `stroke-width="1.75"`, round caps and joins, nothing else. Each
file is named for what it does in Corvus (`save.svg`, not `floppy-disk.svg`); the
table below gives the upstream name. Only icons Corvus shows are included.

Rendering: `OutlineIcon.qml` keeps its `name`/`color` API and shows
`icons/<name>.svg` through `ColorImage` (from `QtQuick.Controls.impl`, the item Qt
Quick Controls tint their own icons with), with `sourceSize` set to the size shown.
Qt rasterizes SVG at that size times the screen's pixel ratio, so the icon is drawn
at the exact device size with no resampling; that is crisper than rendering at 2×
and scaling down, and cheaper than a `MultiEffect` layer per icon. The path is
relative (`Qt.resolvedUrl`) so the same file loads from the resources and from the
source tree the tests use. SVG support comes from `qt6-svg`'s image plugin, now in
the PKGBUILD's `depends`.

States, as in §2.8: ink 0.55 at rest, 1.0 on hover or when selected (current rows
take the accent at 1.0), 0.3 disabled. The status bar's buttons are already muted
text, so they rest at 0.85 of that.

## License and attribution

- `src/icons/LICENSE`: the MIT text from the Hugeicons package, copyright Hugeicons.
- README, Requirements: a line crediting Hugeicons and pointing at that file.

## Inventory

Sizes: **12** in small controls (tab close, search clear, section chevrons and
actions, row disclosure), **14** in chrome (top bar, formatting bar, inspector header,
status bar, find bar, sidebar search field), **16** in rows (sidebar, outline, palette).

| Where | Corvus name | Hugeicons glyph | Size |
|---|---|---|---|
| Top bar: show/hide sidebar | `sidebar` | `sidebar-left` | 14 |
| Top bar: commands | `command` | `command-line` | 14 |
| Top bar: show/hide inspector | `panel-right` | `sidebar-right` | 14 |
| Tab: close | `close` | `cancel-01` | 12 |
| Tab strip: new tab | `plus` | `add-01` | 14 |
| Sidebar header: today's note | `calendar` | `calendar-03` | 14 |
| Sidebar header: new note | `plus` | `add-01` | 14 |
| Sidebar header: new folder | `folder-plus` | `folder-add` | 14 |
| Sidebar search field | `search` | `search-01` | 14 |
| Sidebar search: clear | `close` | `cancel-01` | 12 |
| Section heading: fold | `chevron-right` / `chevron-down` | `arrow-right-01` / `arrow-down-01` | 12 |
| Section heading: action (clear recent) | `close` | `cancel-01` | 12 |
| Row disclosure (folders, outline) | `chevron-right` / `chevron-down` | `arrow-right-01` / `arrow-down-01` | 12 |
| Pinned row | `pin` | `pin` | 16 |
| Recent row | `clock` | `clock-01` | 16 |
| Folder row | `folder` | `folder-01` | 16 |
| Note row | `file` | `file-02` | 16 |
| Tag row | `hash` | `hashtag` | 16 |
| Formatting bar | `bold`, `italic`, `heading1`, `heading2`, `list`, `task`, `code`, `link` | `text-bold`, `text-italic`, `heading-01`, `heading-02`, `left-to-right-list-bullet`, `check-list`, `source-code`, `link-04` | 14 |
| Inspector: hide | `close` | `cancel-01` | 14 |
| Status bar: save, open, font | `save`, `open` → `folder-open`, `font` | `floppy-disk`, `folder-open`, `text-font` | 14 |
| Find bar: previous, next, close | `up` → `chevron-up`, `down` → `chevron-down`, `close` | `arrow-up-01`, `arrow-down-01`, `cancel-01` | 14 |
| Palette: note / create note | `file` / `file-plus` | `file-02` / `file-add` | 16 |
| Palette: commands | see below | | 16 |

Palette commands, each with its own glyph: New note `file-plus` (`file-add`), Open
today's note `calendar`, New tab `plus`, Open file `folder-open`, Save and Save as
`save`, Close tab `close`, Search all notes and Find in note `search`, Find and
replace `replace` (`search-replace`), Pin `pin`, Rename `edit` (`pencil-edit-02`),
Move to trash `trash` (`delete-02`), New folder `folder-plus`, Choose notes folder
`folder`, Sidebar `sidebar`, Inspector `panel-right`, Focus mode `focus`
(`center-focus`), Typewriter scrolling `typewriter` (`text-align-center`), Full
screen `fullscreen` (`full-screen`), Export as HTML/PDF `export` (`file-export`),
Print `print` (`printer`), Copy as HTML `copy` (`copy-01`), Choose font `font`,
Increase/Decrease text size `zoom-in`/`zoom-out`, Reset text size `text-size`
(`text`), New window `window` (`app-window`), Shortcuts `keyboard`, Quit `quit`
(`logout-03`); any other command shows `command`.

Every icon-only button has a tooltip. They keep Corvus's existing "Name · Shortcut"
form rather than §2.8's "Name (Shortcut)", because those strings are translated and
the catalogs are checked by the tests; changing the form is a separate, catalog-wide
change. The find bar's buttons gained tooltips from strings the catalogs already have
("Previous Match in Find", "Next Match in Find", "Close Find").

For the editor's / menu, which another change is building, the set also has
`heading3` (`heading-03`), `list-numbered` (`left-to-right-list-number`), `quote`
(`left-to-right-block-quote`), `table` (`table`), `divider` (`solid-line-01`) and
`image` (`image-01`), shown at 16 like the other rows.

The canvas glyphs `link-back`, `info`, `outline-list` and `sort` had no users and were
dropped.

## App icon

`pkgbuild/corvus.svg`: a dark page (#1c1d24) with a light rim at 22%, three lines
of text in #f2f2f2 and a blue (#7ba7f7, the Omarchy app family's blue) text cursor
after the last line. Flat, no tile, like Monologue, Hype and Omacalc beside it.
Drawn on a 512 grid that divides into 16, so the lines and cursor stay distinct at
16 px; the rim keeps the page visible on light panels and dark ones. A light page was
tried first and vanished on light backgrounds.
