# Modern Markdown notes app: features and calm UI, adapted to the Monodrive look

For Corvus's redesign. Read alongside `~/Work/docs/research/design-language.md`, which defines the tokens (`Tokens.ink(a)`, sizes 11/12/13/14, rows 28/32/40, bars 40/28, radii clamped to `min(hyprRadius, 4)` on Omarchy, two shadows, still motion). This file uses those token names.

References studied: Obsidian, Bear 2, Craft, Notion, Typora, iA Writer, Ulysses, Logseq, Reflect, Capacities, Apple Notes, NotePlan, Zettlr, MarkText, plus Monocode Native's own Notes split view (`crates/monocode-gpui/src/notes.rs`, `markdown.rs`), which is the closest thing to a "Monodrive-family notes app" that already exists. A web search for Dribbble/Behance shots came back thin (mostly GitHub repos), so the shot-level trends below come from the real apps and well-known patterns, not from specific Dribbble pieces.

---

## 1. Features, ranked

P0 = without it, it doesn't feel like a modern notes app. P1 = expected by people coming from Obsidian/Bear; do next. P2 = nice to have, or for later.

### P0
| Feature | Notes / reference behaviour |
|---|---|
| Plain `.md` files in a folder (vault) | Obsidian, Zettlr, iA Writer, MarkText. Never lock notes into a database; watch the folder for outside changes. |
| Notes sidebar with folders | Tree with fold chevrons, note count at the end; drag to move; rename inline in the row. |
| Note list or tree, sorted | Modified (default), name, created. Bear/Apple Notes style middle list optional (see layout B). |
| Fast search across all notes | Full-text, results show the matching line with the match bold (Monodrive content-search style), instant as you type. |
| Quick switcher (Ctrl+O / Ctrl+P) | Fuzzy over titles and paths, recents first; ↩ opens, Ctrl+↩ opens in a new tab/split, typing a name that doesn't exist offers "Create". Obsidian, Reflect, NotePlan. |
| Live-preview Markdown styling | Typora / Obsidian Live Preview / Bear: headings, bold, italic, code, links, quotes styled in place; **syntax markers dim off-cursor and show on the cursor's line/span**. Most-loved feature in the category. |
| Autosave | No Save button; save on pause (~500 ms) and on blur. Small "Saved" status only when it matters. Undo history per note. |
| Task lists | `- [ ]` renders a real checkbox, click toggles, done items at 0.65 with strikethrough optional. |
| Word count + reading time | In the status bar: `1,248 words · 6 min read`; selection count when text is selected. |
| Light/dark from the Omarchy theme | Live theme switching. |
| Keyboard-first | Every action reachable by key; shortcuts listed in menus and a shortcuts sheet. |
| New note in one key (Ctrl+N) | Title from the first `# heading` or first line; filename follows title. |

### P1
| Feature | Notes |
|---|---|
| Command palette (Ctrl+Shift+P / Ctrl+K) | Every command with its key cap; Monodrive palette recipe. |
| Wiki-links `[[Note]]` + autocomplete | Popover of matching notes as you type `[[`; `[[Note#Heading]]`, `[[Note|alias]]`. Unresolved links dimmed/dashed, click creates. |
| Backlinks panel | Right panel or bottom of note: "Linked mentions" with context line, and "Unlinked mentions" (Obsidian, Reflect, Logseq). |
| Outline (table of contents) | Right panel listing headings, indented by level, click scrolls, current heading highlighted while scrolling. |
| Tags | `#tag` and nested `#area/sub` (Bear). Tags section in the sidebar; click filters. Inline tag chips styled as small pills. |
| Pinned / favourites | Pin notes to a sidebar section; Ctrl+1…9 opens them (Monodrive favourites pattern). |
| Recent notes | Sidebar section or quick-switcher default list. |
| Focus mode | Hide sidebars & bars (Ctrl+Shift+F / F11), dim all paragraphs but the current one (iA Writer sentence/paragraph focus). |
| Typewriter mode | Keep the caret line vertically centred (iA Writer). Separate toggle from focus. |
| Image paste & drop | Save to `attachments/` (configurable), insert `![](…)`, render inline with radius `radiusThumb`, click opens lightbox. |
| Tables | Render GFM tables; Tab moves between cells; auto-align pipes on leaving the table (Typora/Obsidian Advanced Tables). |
| Slash menu (`/` at line start) | Insert heading, list, task, table, code block, quote, divider, image, date (Notion, Craft, Bear 2). Popover anchored at the caret. |
| Tabs | Multiple notes open as tabs in the 40 px title bar (Monodrive tab pills). |
| Export | Markdown copy, HTML, PDF (print stylesheet). |
| Code blocks with syntax highlight | Theme palette mapping from §3 of design-language (keyword=magenta, string=green…). |
| Find & replace in note | Ctrl+F bar under the title bar, not a floating dialog. |

### P2
| Feature | Notes |
|---|---|
| Daily note | Ctrl+D opens/creates `Daily/2026-12-17.md` from a template; calendar popover (NotePlan, Logseq, Obsidian). |
| Templates | Folder of templates, insert via palette/slash, variables `{{date}}`, `{{title}}`. |
| Split view | Side-by-side notes (Ctrl+\), each pane its own status bar; 8 px gap or hairline divider. |
| Graph view | Low value per cost; skip or do late. |
| Front-matter properties | YAML shown as a compact properties block (Obsidian Properties, Capacities). |
| Math (KaTeX) & Mermaid | Render on leaving the block. |
| Callouts `> [!note]` | Coloured left rule using palette tint, icon + title. |
| Footnotes, highlights `==text==` | |
| Version history | Local snapshots per note, diff view. |
| Spell check | Hunspell; wavy underline in `danger` at 0.6. |
| Smart typography | Smart quotes, en/em dashes, auto-pair brackets & `**`. |
| Publish / share | Out of scope. |

---

## 2. What makes the good ones feel calm

Patterns common to iA Writer, Bear, Ulysses, Craft, Typora and Obsidian's default theme:

1. **The text is the interface.** Chrome is ~10% of visual weight: low-contrast sidebars, hairlines not boxes, icons at 0.55, no coloured panels. Hierarchy from weight and alpha, not colour (same as Monodrive).
2. **A constrained measure.** iA Writer limits line width to 64, 72 or 80 characters (user setting); Obsidian's "Readable line length" defaults to 700 px (`--file-line-width`); Monocode's reading column is 832 px with 23 px padding. Target **~68–72 ch**, centred, with generous side space that grows with the window.
3. **Generous line height for prose, tight for chrome.** Prose 1.6–1.7; chrome rows fixed-height.
4. **A modest heading scale.** Good apps use ~1.15–1.6× not 2–3×: Monocode 14 → 16/18/22; Bear ~1.2–1.6×; iA Writer even keeps headings the same size and marks them with weight and `#`.
5. **Syntax recedes.** Markdown markers at low alpha (0.3–0.45 is acceptable here because they're decoration, not content), fully hidden off-cursor in live preview.
6. **No modal interruptions.** Autosave, inline rename, popovers at the caret, a status bar instead of dialogs.
7. **Focus tools are one key away** and fully remove chrome, with nothing animating except a brief fade.
8. **Consistent quiet colour use.** Accent only for caret, selection, links (or links in `blue`), active state. Bear uses one accent (red) sparingly; Ulysses none.

---

## 3. Layout, in the Monodrive look

### Layout A (default, Obsidian/Monodrive): sidebar + editor
```
┌──────────────┬───────────────────────────────────────────────┬──────────────┐
│ ◧  Search ⌃K │ ‹ ›  Note title (semibold)   [tab][tab] +   ⋯ │  (optional)  │ 40
│──────────────│───────────────────────────────────────────────│  Outline /   │
│ ⌂ Inbox    12│                                               │  Backlinks   │
│ ☆ Today      │            # Heading                          │  260 px      │
│ ⏲ Recent     │            Body text at 68–72ch, centred …    │              │
│ PINNED       │                                               │              │
│  ▸ Projects 4│                                               │              │
│ FOLDERS      │                                               │              │
│  ▾ Work    23│                                               │              │
│    ▸ Ideas  5│                                               │              │
│ TAGS         │                                               │              │
│  # reading   │                                               │              │
│──────────────│───────────────────────────────────────────────│              │
│ ⚙        +   │ Work › Ideas › Note.md      1,248 words · 6 min│              │ 28/40
└──────────────┴───────────────────────────────────────────────┴──────────────┘
```

### Layout B (Bear/Apple Notes): sidebar + note list + editor
Add a 280 px middle list (Monocode notes list default 280, resizable, double-click resets) of two-line rows. Offer as a setting; A is the default because it is closer to Monodrive.

### Sizes

| Element | Value |
|---|---|
| Sidebar | 240 default, 160–400, drag edge, double-click resets, Ctrl+B / Ctrl+\\ hides (spring slide, ~130 ms look-done, 280 ms settle; contents fade) |
| Sidebar top | 40 px: sidebar toggle (24 icon button) + outlined 28 px search field with `Ctrl+K` cap |
| Section labels | PINNED / FOLDERS / TAGS / RECENT: 28 px line, uppercase 11 px medium `blue@0.8` (Omarchy), fold chevron 12 px, trailing `+` row icon button on hover |
| Sidebar row (folder/note) | 32 px + 2 px gap, icon 16 at 0.55, label 14 px medium (13 px for compact density), count 11 px 0.65 right; tree indent **16 px per level**; fold chevron 12 px in a 16 px column at 0.55 |
| Current note | `ink(0.14)` + 2 px accent edge mark (Omarchy) |
| Note list row (layout B) | 40 px two-line (title 13 medium / snippet or date 11 px 0.65), or 56 px three-line with snippet; padding 10–12, gap 2, `radiusRow`. Monocode uses 10 px h-padding, 8 px v-padding, title 0.8, meta 11 px 0.45 — **raise meta to 0.65** for our contrast floor. |
| Title bar | 40 px: back/forward, note title 13–14 semibold (editable on double-click), tabs as 24 px pills (180 / min 96), right: outline/backlinks toggle, `⋯` menu |
| Right panel | 260 px (Monodrive inspector width), toggle Ctrl+Shift+O; header 28 px segmented "Outline · Backlinks"; outline rows 24–28 px, 12–13 px, indent 12 px per heading level, current heading 1.0 ink, rest 0.65 |
| Status bar | 28 px, 16 px insets: breadcrumb path left (12 px, current semibold), right `1,248 words · 6 min read` (12 px 0.65, tabular numbers), plus mode indicators (Focus, Typewriter) as 11 px 0.65 text; selection: `42 of 1,248 words` |
| Editor top padding | 48–64 px above the first line; bottom padding = 50% of viewport (so last line can scroll to centre; required for typewriter mode) |

### Editor typography

Desktop font on Omarchy is monospace (JetBrains Mono here), and Monodrive's Omarchy preset uses it everywhere. For the editor, offer a choice and default sensibly:

| Setting | Default |
|---|---|
| Editor font | Follow Corvus's existing font picker; default to the desktop font (mono is very iA Writer) with a proportional option (e.g. Inter/IBM Plex Sans/Source Serif) |
| Body size | **15 px** proportional / **14 px** mono (Monocode prose is 14/24). Ctrl+= / Ctrl+− steps 13–20 |
| Line height | **1.65** proportional (15 → 25 px), **1.7** mono (14 → 24 px) |
| Measure | **max-width 72ch** of the body font (iA Writer 64/72/80 options: expose as Narrow 64 / Normal 72 / Wide 80 / Full) ≈ 680–760 px; centred; min side padding 32 px (Monocode notes reading pad 32 px, max 1024) |
| Paragraph spacing | 0.75 em (≈ 12 px) between paragraphs; no first-line indent |
| H1 | 1.6× (22–24 px), semibold, line-height 1.3, 1.6 em space above, 0.5 em below |
| H2 | 1.3× (18–20 px), semibold, 1.4 em above, 0.4 em below |
| H3 | 1.15× (16–17 px), semibold |
| H4–H6 | body size, semibold; H6 0.65 ink |
| Heading markers `#` | shown in the left gutter at 0.3 when the caret is on the line (Bear/iA style) or hidden; never change the text's x position |
| Bold / italic | 600 / true italic; markers `**` `_` at 0.3 on the caret span, hidden elsewhere |
| Inline code | mono 0.88 em, `ink(0.08)` background, 4 px h-padding, radius `radiusThumb` (Monocode: 0.8 em in a 24 px chip, 6 px pad) |
| Code block | mono 13 px / 20 px, `well` background, radius `radiusCard`, 12–16 px padding, language label 11 px 0.65 top-right, copy row icon button on hover |
| Blockquote | 2 px left rule `ink(0.2)` (or accent), 14 px left padding, text 0.8 → use 1.0 with italic off; keep contrast |
| Lists | 1.5 em indent per level, bullets at 0.55, 4 px between items |
| Task checkbox | 14 px (design-language checkbox), aligned to the text's x-height; done: text 0.65 + strikethrough `ink(0.3)` |
| Links | `blue` (theme) or accent, no underline at rest, underline on hover; wiki-links same colour, unresolved at 0.55 with dashed underline |
| Tags `#tag` | 20 px pill, `ink(0.08)` fill, 12 px, 0.8 ink (or tinted by tag colour at 0.14 fill) |
| Horizontal rule | 1 px `ink(0.1)`, 24 px vertical margin (Monocode rule) |
| Tables | 13 px / 20 px, header semibold with `ink(0.03)` band, 1 px `ink(0.06)` row lines, 8 × 12 cell padding, outer radius `radiusCard`, horizontal scroll if wide (Monocode min column 160) |
| Images | max width = measure, radius `radiusThumb`, 12 px vertical margin, caption 12 px 0.65 |
| Selection | accent at 0.35 dark / 0.20 light (Monocode `text_selection`) |
| Caret | 2 px, accent, steady (no blink, or 1 s blink) — avoid the blink animation per "nothing moves continuously" |
| Current line | no highlight by default (calm); optional `ink(0.03)` |

### Live-preview rules (hide syntax off-cursor)
- Render styles always; show raw markers only for the **span** (inline) or **line** (block) containing the caret or selection. Marker colour `ink(0.3)` when shown.
- Never reflow other lines when markers appear: reserve marker width only on the active line; heading `#` goes in a gutter so text doesn't jump.
- Links show their text; the `(url)` appears only with the caret inside; Ctrl+click follows.
- Images/tables/math render as blocks; caret entering them reveals source (Obsidian), or click "Edit source" for tables.
- A "Source mode" toggle (Ctrl+E) shows plain Markdown with syntax colouring (no hiding) for people who want it, à la Obsidian/Zettlr.

### Focus & typewriter
- **Focus mode**: sidebars, title bar and status bar disappear (fade 150 ms), measure stays the same, window background unchanged. Optional paragraph dimming: non-current paragraphs at 0.35 ink (decoration, exempt from the 0.65 floor while the mode is on). Exit with Esc or the same key. Moving the pointer to the top edge reveals the title bar (no animation beyond a 150 ms fade).
- **Typewriter mode**: caret line held at ~45% of viewport height; scroll follows typing instantly (no smooth scroll lag).

### Popovers in the editor
- `[[` link picker, `/` slash menu, `#` tag picker: Popover surface, 280 px wide, anchored 4 px below the caret line (flip above near the bottom), rows 28 px (40 with path subtitle), inset 6, gap 2, max 8 visible, highlighted row `selected`. Footer hints optional. Opens instantly; Esc closes; Tab/↩ accepts.
- Slash menu rows: 16 px icon at 0.55 in the lead column, label 13 px, hint (e.g. `# `) 11 px 0.65 on the right. Filter as you type after `/`.

### Quick switcher & palette
Monodrive palette recipe: Sheet, 640 px wide, 96 px from the top, bare 14 px field in a 40 px header, results 40 px rows (title 13 px with matched characters semibold, path 11 px 0.65), 32 px key-hint footer (`↑↓ Navigate · ↩ Open · Ctrl+↩ New tab · Esc Close`). Empty query = recent notes. No match = a single row "Create "Query"" with a `+` icon.

### Search results
Left sidebar switches to results while a search is active (Monodrive: search lives in the sidebar): each note a 32 px row with title + match count, up to 3 matching lines underneath at 28 px, 12 px mono-or-body at 0.65 with the match in 1.0 semibold, line number 11 px 0.65. ↑↓ step through notes; ↩ opens and scrolls to the first match with all matches highlighted (accent at 0.25). Esc leaves search.

### Empty states
- No vault: centred title "Open a folder of notes" (14 medium), one line 13 px 0.65, buttons [Open Folder…] (primary) [Create Vault…].
- Empty note: placeholder "Untitled" in H1 style at 0.3, body placeholder "Start writing, or type / for commands" at 0.3 (placeholder text is the one allowed exception to the 0.65 floor, as in every OS).
- Empty folder: `No notes` at 0.65 in the list.

### Toasts (36 px, above the status bar)
"Moved to Trash" + Undo · "Exported to ~/Documents/Note.pdf" + Show · "Renamed to "Ideas"". Past tense, no apology.

---

## 4. Do / don't specific to notes

**Do**
- Keep the editor surface the same `bg` as the sidebar (Omarchy: one surface), separated by a 1 px `ink(0.06)` hairline.
- Keep the text column centred and capped at ~72ch; let whitespace grow, never the measure.
- Put word count, reading time, path and modes in the 28 px status bar.
- Make every popover keyboard-complete (↑↓ ↩ Tab Esc) and show key caps.
- Dim Markdown markers, don't delete them; show them where the caret is.
- Use the theme palette for syntax, tags, callouts; accent only for caret/selection/links/active.

**Don't**
- Don't use a toolbar of formatting buttons (B / I / H1…) across the top — Typora, Bear 2, iA, Obsidian don't. Use keys, the slash menu, and an optional selection popover.
- Don't use card-style notes with shadows in lists, coloured folder icons by default, or emoji-heavy chrome.
- Don't animate typing, scrolling (smooth-scroll beyond the platform's), panel toggles beyond the sidebar spring, or caret.
- Don't make headings huge (no 32 px+ H1) or use more than one accent hue.
- Don't show "Saved" toasts on every autosave.
- Don't exceed the design-language scales for chrome: the editor body may use 14–20 px (user setting), chrome stays 11/12/13/14.

---

Sources consulted on the web: [Obsidian forum: adjustable readable line length (700 px default)](https://forum.obsidian.md/t/adjustable-readable-line-length/7564), [Obsidian forum: optional full-width note](https://forum.obsidian.md/t/optional-full-width-note-css/15444), [iA Writer Mac settings (line width 64/72/80)](https://ia.net/writer/support/basics/settings/settings-mac), [iA Writer focus & typewriter modes](https://ia.net/?p=15120), [iA Writer responsive type](https://ia.net/?p=252). Code: `hardbeat920/monocode` `crates/monocode-gpui/src/{notes.rs,markdown.rs,theme.rs}`, `donnes/monodrive` `DESIGN.md`, `crates/monodrive/src/theme.rs`.
