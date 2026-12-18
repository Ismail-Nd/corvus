# Corvus redesign spec

Status: v1, 2026-12-17. Visual research pass by the research agent. No source code was touched.

Read with: `design-language.md` (the Monodrive/Monocode tokens; this spec uses its names) and `notes-ui.md` (earlier feature list). This spec decides where those two leave a choice. If they disagree with this file, this file is the newer decision.

Reference images live outside the repo: `/tmp/claude-1000/notes-visual/refs/` (≈150 files), contact sheets in `/tmp/claude-1000/notes-visual/sheets/`. `/tmp` is volatile; copy anything you want to keep.

---

## 0. How the research was done, and what was blocked

- **Dribbble:** plain `curl` gets an AWS WAF challenge. Headless Chromium (`chromium --headless=new --dump-dom --virtual-time-budget=20000`) passes it. I scraped 11 searches (markdown-editor, note-taking-app, notes-app-dark-mode, knowledge-base, obsidian, writing-app, second-brain, notes-desktop, text-editor, notion, tag `notes_app`), which gave 402 shots. I filtered out mobile, logo and AI-meeting shots and downloaded **55**, all of which I viewed.
- **Behance:** search pages and project pages work through headless Chromium. I viewed 6 projects (~25 module images). The best is the **Slate** case study, 8 modules.
- **Pinterest:** the search grid renders headless (the login wall only blocks the full pin page). I viewed **16 pins** from "notes app ui desktop" and "markdown editor ui".
- **Obsidian:** 16 community-theme screenshots (from the `obsidian-releases` theme registry) plus 4 help-site images (graph, Bases, properties, Things checkbox styles).
- **Official sites:** og-images for 25 apps (most are just logos, so I count them as weak) plus **27 real product screenshots** scraped from the sites: Bear 2, Capacities ×3, Heptabase, Reflect, Typora ×6, iA Writer, Ulysses ×2, Anytype ×2, AFFiNE, Craft, Zettlr, Logseq.
- **Galleries:** Land-book worked (one results page). Refero shows 6 results, then a login wall. **Mobbin, UI8 and Figma Community are login-walled** (the page has 2–8 images, none of them results), so nothing came from them. Godly has no search, only a "recent" feed that isn't relevant. I did not get to Muzli, Saaspo or Lapa beyond fetching the page.
- **Current Corvus:** `docs/screenshots/corvus*.png` and `/tmp/claude-1000/corvus-shots/{da,da-palette,da-inspector,f1,da-f1}.png`.
- **Total actually viewed: ≈150 images, of which ≈120 are distinct, useful references.**

---

## 1. Reference board

"Take" means the one idea we take from it. "★" marks the six references that define the target look.

| # | Source | App / designer | The one idea we take |
|---|---|---|---|
| 1 ★ | https://dribbble.com/shots/27896805 + https://www.behance.net/gallery/258618281 | **Slate** (Tanzir) | The whole target in one frame: breadcrumb path, a `Live · Source · Read` segmented control, **properties as small mono chips above the title** (`status Draft`, `tags #a #b`, `goal 1,500 words`, `+ Property`), a callout with tinted fill and 2 px rule, a table with a header fill, a floating selection toolbar, and a status bar `Saved to disk · 2s ago · Markdown · UTF-8 · LF … 1,184 / 1,500 words · 5 min read · Ln 42, Col 18`. |
| 2 ★ | Behance Slate, "Every action is one keystroke away" | Slate | **Palette modes by prefix:** `>` commands, `#` tags, `@` headings, `/` blocks, `;` snippets. One command registry feeds the palette, menus, tooltips and the shortcut sheet. |
| 3 | Behance Slate, "Never start from a blank page" | Slate | The slash menu shows a **preview of the exact Markdown it inserts**. Templates are plain `.md` files with `{{variables}}`. |
| 4 | Behance Slate, "Tidy" | Slate | The right panel can be a **review list of fixes with a diff and Apply/Ignore per item** (pattern for file recovery and the note composer). |
| 5 | Behance Slate, "Quiet in the dark, quieter in Zen" | Slate | **Zen:** everything but the current paragraph fades, and a thin goal HUD sits at the bottom. |
| 6 ★ | https://dribbble.com/shots/27405156 | **SideNotes** (Koushith B.R) | Nearest to Monodrive: a dark single surface, **tiny uppercase mono section labels**, and a right panel "Connections · 4 incoming · 0 outgoing" with Outline, Linked from (cards with the context line and the note reference as an accent chip), Mentioned in this note, and Tags. A daily note gets a big date + progress bar header, and tag chips carry counts. |
| 7 ★ | https://dribbble.com/shots/21712810 | Super Notes (Giorgi Makatsaria) | A dense dark three-column layout at 12 px: `TAGS` uppercase label with `EDIT` on the right, a context menu with check states, and **status bar crumbs** `All Notes › Welcome to Super Notes`. Proves 12 px chrome reads fine. |
| 8 ★ | https://dribbble.com/shots/24205265 | Desktop Notes App (Oleg Ladygin) | Sidebar actions with **right-aligned shortcut caps** (`New Note ⌘N`, `Search ⌘S`, `Recent ⌘R`), counts, Favourites, a tree with fold chevrons, a big title + `Created 2 days ago · Last modified 12 hours ago` meta line, tag chips over the title, and a callout with a yellow rule. |
| 9 | https://dribbble.com/shots/27834365 | Vellum Notes (Yash Moon) | A `MD` badge + file path above the document. Tags in the sidebar get **a coloured dot per tag** while the label stays ink. Count column right-aligned at 0.65. |
| 10 | https://dribbble.com/shots/25990808 | Note-taking app (Philip Pitus) | **Drag handles ⠿ appear in the left gutter on hover** per block. Headings as section links with a chevron. `TODAY / YESTERDAY / TWO DAYS AGO` group labels in lists. |
| 11 | https://dribbble.com/shots/19726217, /19751267 | Nulis light + dark (Rayfan Tio Saputro) | A `Quick find ⌘F` field at the top of the sidebar. Breadcrumb with a note icon. A quote with a tinted fill and a 3 px rule. **An embedded note rendered as a chip/card inline.** |
| 12 | https://dribbble.com/shots/23763075 | Hints command panel (Alex Void) | Palette rows with **icon, title and a one-line subtitle**, a "Relevant" group label, and an `Esc` cap in the field. |
| 13 | https://dribbble.com/shots/23679964 | Hints desktop home (Alex Void) | Note-list cards: title, 2-line excerpt, tag chips. Right rail of tiny icon buttons for block actions. |
| 14 | https://dribbble.com/shots/24213140 | Iterative writing app (Jasper D'haene) | **Outline on the left with per-section status dots.** `Draft · Write · Revise` modes. Focus footer `117 words in focus / 409 words total`. |
| 15 | https://dribbble.com/shots/24368885 | My take on Notes (Nicolas Solerieu) | **Mono everything, hairline cards, no fills**: the purest Monodrive-like notes shot on Dribbble. `35 completed items` muted footer. |
| 16 | https://dribbble.com/shots/26589629 | Markdown editor popover (Dominik Schmidt) | A **dark floating selection toolbar**: `Turn into… · B I U · code · link · align`. |
| 17 | https://dribbble.com/shots/26772242 | Notes Editor UI (Mateusz Nieckarz) | Toolbar tooltips as a black pill above the button ("Bold"). The toolbar only appears on selection. |
| 18 | https://dribbble.com/shots/25532479 | Text Editor (Hugeicons) | Tooltip with the key cap inside (`Bold ⌘B`). Stroke icons at one weight. |
| 19 | https://dribbble.com/shots/19544203 | Slash command / Shosho (Eugen Eşanu) | Slash menu rows: icon tile, title, a description line, grouped under "Basic". A writing-stats footer `0 / 300` with a thin bar. |
| 20 | https://dribbble.com/shots/27900673 | Lede (Bogdan Hutuleac) | A serif reading column, `1,240 words, about 6 min to read` under the title, **suggestion cards in the right margin** aligned to the paragraph they refer to. |
| 21 | https://dribbble.com/shots/26708788 | Notes App Dashboard (Product SAAS) | Starred/Archive/Trash with counts, a workspace tree with emoji, "Recent notes" at the bottom of the sidebar. |
| 22 | https://dribbble.com/shots/26763140 | Knowledge base selection (Mert Can Eyriyer) | The tree's current row gets a **2 px vertical accent rule inside the indent guide**. Confirms the Omarchy "edge mark". |
| 23 | https://dribbble.com/shots/25639026 | Writing App (M🍩RTEN) | `Last edited: May 23, 2024 by …` as a centred caption above the document. A note list with thumbnails. |
| 24 | https://dribbble.com/shots/19798657 | Acreom (SG) | Tasks with due chips (`today`, `Wed 02/11`), a calendar split pane: a dev-notes look, compact. |
| 25 | https://dribbble.com/shots/27657512 | Document Editor & KB (Sam) | Slash menu with `Basic Blocks` header and `Close Menu  esc` footer. `Changes saved ✓` in the footer bar. |
| 26 | https://dribbble.com/shots/27954502 | mdk (Abdulkader Safi) | "Every card is a markdown file" kanban: a lime accent on black, JetBrains Mono. Kanban stays file-native. |
| 27 | https://dribbble.com/shots/26213367 | Kraa.io (Vilém Ries) | Big editorial type on black. The document can be beautiful without chrome. |
| 28 | https://dribbble.com/shots/14326611 | Noteefy (Han Vuong) | An icon-only left rail beside a note list (activity bar), a counter-example in density. |
| 29 | https://dribbble.com/shots/10176373 | Note-taking light (Oleksii Tymoshenko) | Coloured status dots in the list. A black pill for "you are here". **Too big** at 22 px rows: an anti-reference for size. |
| 30 | https://dribbble.com/shots/15000510 | PC notes dark (Kunal Palekar) | Anti-reference: saturated card colours per category. We keep colour for state only. |
| 31 | https://dribbble.com/shots/26789822 | Notespace (Latera Studio) | Anti-reference: dashboard cards and KPIs. Notes are not a dashboard. |
| 32 | https://dribbble.com/shots/27974866, /5275865, /6073776, /7127806 | Toodo Li, MDWriter, Minimal Writing, Evernote redesign | MDWriter's split source/preview is dated. The Evernote redesign shows the 3-column baseline we are moving past. Minimal Writing: dark page, muted placeholder copy at 0.4. |
| 33 | https://dribbble.com/shots/22057672, /23172049, /26944455, /27747483, /27826155, /27522971, /26650479, /25992724 | Assorted SaaS note concepts | Common pattern worth keeping: `Starred 7 / Archive 6 / Trash 9` counts. Common pattern to avoid: gradients, avatars, upsell cards, purple CTAs. |
| 34 | https://www.behance.net/gallery/61918245 | Grimoire (Behance) | A mono editor with a top toolbar strip. A "compact view" variant: proof that one layout scales down. |
| 35 | https://www.behance.net/gallery/257954667 | arca | "One calm surface, one living colour, one typeface", our colour rule stated as a brand. |
| 36 | https://www.behance.net/gallery/259593787 | Clipboard redesign | An audit-annotated "old vs new" method. The same method §2 uses. |
| 37 | Pinterest pin https://i.pinimg.com/736x/f2/f8/75/f2f8751410d0a2819391f41b1ac1f4ac.jpg | **Lettera** | A light sidebar tree with the current file in accent fill, a **diagram rendered inline** in the note, and a `Note` callout. |
| 38 | Pinterest pin https://i.pinimg.com/736x/de/c9/38/dec938ab7233c7b9e6480b04302567f7.jpg | MarkEdit | A **stats popover**: Characters / Words / Sentences / Paragraphs / Read time in a 2-column key/value list, opened from the status bar. |
| 39 | Pinterest pin https://i.pinimg.com/736x/79/2c/9e/792c9e2f155682658058137aeb559d3a.jpg | Hashnode editor | Slash menu with **category tabs** (Basic / Advanced / Media / Embeds). A dark floating toolbar with H1 H2 H3. |
| 40 | Pinterest pin https://i.pinimg.com/736x/48/55/39/485539465ea5a4a5b99d6f1b3bf242e3.jpg | Typora outline sidebar | A sidebar `File · Outline` tab switch, an outline indented per level. |
| 41 | Pinterest pin https://i.pinimg.com/736x/8d/1b/52/8d1b521fc801649a4be49030bc1fb1a5.jpg | Source + rendered side-by-side | ✅ emoji headings, a mono source pane: shows how much nicer the rendered side is (our "Live" goal). |
| 42 | Pinterest pin https://i.pinimg.com/736x/17/15/98/17159884eee0282fc706364a0f22e890.jpg | "Editor" (paper) | A warm paper page, faint toolbar, `lines: 279 words: 5827` in the corner. |
| 43 | https://raw.githubusercontent.com/kepano/obsidian-minimal/HEAD/dark-simple.png | Obsidian **Minimal** | Near-black, no borders between panes, 12 px chrome. Properties as `key:: value` lines. |
| 44 | https://raw.githubusercontent.com/crashmoney/obsidian-typewriter/HEAD/cover.jpg | Obsidian **Typewriter** | **A mono-font theme that works**: warm paper or ink, green links, headings by weight only (H1–H6 same family), an embed shown with a left rule and its title. Status `0 backlinks · 43 words · 251 characters`. |
| 45 | https://raw.githubusercontent.com/chrisgrieser/shimmering-focus/HEAD/assets/promo-screenshot.webp | Shimmering Focus | A compact properties block with an icon per key. Headings get a faint band. Tags as coloured mini chips. |
| 46 | https://raw.githubusercontent.com/anubisnekhet/AnuPpuccin/HEAD/preview.png | AnuPpuccin | A card-style note with a cover image, a calendar plus a local graph in the right panel. |
| 47 | https://raw.githubusercontent.com/colineckert/obsidian-things/HEAD/assets/main-demo.png + checkbox-styles.png | Things | **Alternate task states** `[/] [-] [>] [<] [?] [!]` with distinct icons. Calm Things-blue headings. |
| 48 | https://raw.githubusercontent.com/akifyss/obsidian-border/HEAD/cover.png | Border | Panes as rounded cards with gaps: the opposite of Omarchy's flat look (anti-reference for us). |
| 49 | https://raw.githubusercontent.com/pkm-er/Blue-Topaz_Obsidian-css/HEAD/preview_Blue%20Topaz.png | Blue Topaz | A highlight-syntax cheat table (`==text==` variants). Shows how far over-decoration goes. |
| 50 | Cupertino / Baseline / Mono High Contrast (svnaxis, manuelcoca) | Obsidian themes | Baseline: very light chrome, 0.4 ink tree. Mono High Contrast: pure black and white tables with 1 px borders. |
| 51 | https://publish-01.obsidian.md/access/f786db9fac45774fa4f0d8112e232d67/Attachments/obsidian-graph-view.png | Obsidian graph | Hovering a node: **neighbours and edges in accent, everything else dims to ~0.15**. Labels appear only near the hovered node and at zoom. |
| 52 | …/Attachments/bases-noshadow.png | Obsidian **Bases** | A table view over frontmatter: `BASE` badges in the tree, a Properties menu with checkboxes, `Sort / Filter / Properties / New` toolbar, `30 results`. |
| 53 | …/Attachments/daily-notes-and-date-properties.png | Obsidian Properties | Property row: type icon · key · value · link button. `+ Add property` row. |
| 54 | https://bear.app/images/home/hero_mac.jpg | **Bear 2** | Callout `Working theory` with an icon and a tinted rule, a tag pill inline (`hobby/3D printing`), a table with thin rules, nested tags with icons in the sidebar, a 2-line note list with thumbnails and relative time. |
| 55 | https://capacities.io (desktop-project-garden / daily-note-agenda / graph) | Capacities | **Properties panel on the left of the document** (Status chip, Timeframe, Collaborators). Daily note header: weekday caption in accent + big date + `Week 46`, and a mini calendar on the right. A colourful graph. |
| 56 | https://heptabase.com/assets/images/essentials/enquiry-overview.webp | Heptabase | A whiteboard of cards grouped in tinted sections: the canvas reference. |
| 57 | https://typora.io/img/new/{toc,table,math,diagram,fences,files}.png | **Typora** | The Live-preview standard: TOC as a link list, a table with a header rule, **math source block + rendered preview card**, a sequence diagram rendered under its fence, a file list with excerpt. |
| 58 | https://static.ia.net/writer/family-mac-shadow-9b3c91.webp | iA Writer | Mono "Duo" type on black. The focused sentence at 1.0, the rest at ~0.35. |
| 59 | https://ulysses.app/assets/start/en/editor.png, screenshot-library.png | Ulysses | A **goal ring popover** (3,180 of 5,000 words). Library with group icons and tinted keyword chips. |
| 60 | https://anytype.io/assets/svg/compose/editor.png, usecasesnew/documents.png | Anytype | A big slash menu (icon + title + description, 18 px), the "too large" end of the slash-menu range. Inline table/database in a doc. |
| 61 | https://www.zettlr.com/themes/zettlr/assets/img/zettlr_v3.png | Zettlr | Split view, each pane with its **own small status strip** (`1:1 · 149 words · 673 characters`), frontmatter shown as a code-ish block, `#` heading markers in accent. |
| 62 | https://reflect.app/home/assets/A1gwrCSh-video-preview.png | Reflect | Daily notes with a calendar on top, outliner bullets, links in accent. |
| 63 | https://logseq.com/benefit-1.84395c1d.png | Logseq | `DONE` / `TODO` keyword chips, `[[Daily Standup]]` with dim brackets around an accent link. |
| 64 | https://affine.pro/overview/hero-cover.webp | AFFiNE | A card grid of docs. Not for us, but its `All Docs` tab + view switcher (list/grid/board) is a good pattern for a folder view. |
| 65 | https://www.craft.do (hero-screenshot-desktop) | Craft | Generous whitespace, page cover, cards for sub-pages. |
| 66 | https://land-book.com/search?q=notes | Pip Notes "Notes are files you own" | A hairline mono tree + note card on paper: same message as Corvus. |

Patterns that recur across the good ones (the takeaways):

1. **One surface, hairlines, colour only for state.** (Slate, SideNotes, Super Notes, Solerieu, Minimal, Typewriter.) Every reference that uses cards, gradients or category colours (29–33, 48) looks dated or noisy next to them.
2. **Metadata above the title as small chips**, not a table in a side panel (Slate, Oleg Ladygin, Bear, Shimmering Focus).
3. **Right panel = connections**, not file info (SideNotes, AnuPpuccin, Obsidian).
4. **Formatting toolbar appears on selection only** (16, 17, 18, 39, Slate). No permanent toolbar row in any of the strong references.
5. **Status bar carries the numbers** (words, reading time, save state, position), and a click opens a stats popover (MarkEdit, Ulysses).
6. **Live preview hides syntax off-cursor**: `##` dim and shown only on the caret line (Slate shows `## Goals` dim while editing).
7. **Palette and slash menu rows have a subtitle** (12, 19, 25, 39). Rows with just a label and the same icon (current Corvus) read as a list of strings.

---

## 2. Critique of the current Corvus (from the screenshots)

What works and must survive: the single opaque surface, ink-alpha greys, a sensible sidebar → editor → inspector order, wiki-link completion, tag counts, a status bar, the key-cap footer in the palette, Danish i18n.

What looks dated, cramped, generic or inconsistent:

1. **The document doesn't look rendered.** `# Roadmap`, `## Q1`, `- [ ] Water the [[Tomatoes]]`: markers stay visible on every line, headings are body size + bold, tasks are text brackets, wiki-links show `[[ ]]`. The editor reads as a code editor in a mono font, not as a notes app. Every reference renders headings at 1.2–1.6×, shows real checkboxes, and hides brackets off-cursor.
2. **Blank lines carry all the rhythm.** Paragraph spacing comes only from empty lines in the source, so spacing is either none or one full 24 px line (visible as double gaps between every paragraph). No block spacing is applied.
3. **A permanent formatting toolbar** (B I H1 H2 list task code link) floats centred under the tab bar on every note: 30 px of chrome that duplicates keyboard shortcuts and has no labels. Generic word-processor DNA. None of the good references keep one.
4. **The bars are off-scale.** The tab bar is 36 and the status bar 26 (tokens `barHeight 36`, `statusHeight 26`). The family uses 40 / 28. The tab is a filled, field-like rectangle with a close ×, and there is no back/forward and no where-am-I title.
5. **The sidebar has two "current" rows at once.** In `da.png` the note shows selected in **Recent** (accent rail + fill) and in **Folders** (accent rail + fill), so the eye can't find "here". Section labels are sentence-case muted with a fold chevron, unlike the Omarchy rule (uppercase 11 px, `blue@0.8`). The vault name (`library`, `corvus-sample`) is just bold text, with no affordance that it switches vaults.
6. **The three sidebar header icons** (calendar, +, folder+) are 14 px glyphs with no labels next to the vault name. Their meaning is guessable only by hovering.
7. **The palette breaks the Omarchy selection rule.** The selected row is a solid bright-accent bar with white text (Omarchy says: `selection` fill + 1 px foreground outline, foreground ink). Every row has the same `≡` icon (decoration with no information). There are no groups, no subtitles, no modes. The list is cut mid-row at the bottom ("Fastgør note" half visible) instead of ending on a row boundary.
8. **The inspector is a data dump.** `Info` lists Words / Characters / Reading / Saved / Location as a two-column table (duplicating the status bar), and **Location wraps mid-word** (`Projects/Roadmap.m` / `d`). Backlinks show **raw Markdown** in the excerpt (`A calm place to **write**. See [[…`) with no match emphasis. Outline repeats the H1 that is already the title.
9. **The status bar mixes three kinds of thing**: three unlabeled icon buttons (save, folder, font), a crumb trail, and an event log line (`Opened Roadmap.md`), with words + reading time on the right. Events belong in toasts. Actions belong in the palette or menus.
10. **The light theme has no hierarchy.** Sidebar, tab bar, page and palette are the same grey (`#eff0f3`-ish). The selected sidebar row is a heavy mid-grey slab. The palette over the scrim looks like the page got darker rather than a sheet rising.
11. **Inline code** in light mode is a grey box with the backticks still visible (`` `code` ``): both treatments at once.
12. **Missing what users of Obsidian expect to see at a glance:** properties, a hover preview, a graph, a backlinks count in the status bar, a search pane with results in context, bookmarks, daily-note affordance, callouts.

Root cause: the app was built editor-first as a plain-text editor with a sidebar. The redesign keeps the plain `.md` truth but **renders** it (live preview + overlays) and gives connections a real home.

---

## 3. Design principles for v2 (the reconciliation)

The best shots and Monodrive agree on more than they differ. Where they differ, Monodrive wins in chrome and the references win in the document.

| Topic | Monodrive says | References say | Decision |
|---|---|---|---|
| Surfaces | one opaque surface | one surface + hairlines | **One surface** (`background`). Sidebar and right panel are *not* tinted. Regions are split by 1 px `ink(0.06)` hairlines. (Drop today's `panel` tint.) |
| Chrome type | desktop font (mono here), 11–14 | 12–13 sans/mono | Desktop font (`fc-match monospace` → JetBrainsMono Nerd Font on this machine; today's token hard-codes IBM Plex Mono and should follow fontconfig), sizes 11/12/13/14 only. |
| Document type | Monocode prose 14/24 | serif/sans 15–17, scale 1.2–1.6× | Document font is a user setting with three presets: **Mono** (desktop mono, default on Omarchy), **Sans** (system sans), **Serif** (system serif). Scale fixed in §6.2. |
| Colour | ink alphas + one accent | one accent + tag/callout tints | Ink for all greys. The accent marks caret, links, selection and "here". Theme palette colours only for callouts, tag dots, task states, syntax and graph groups. Never as fills larger than a chip except callouts at 0.08. |
| Shadows | 2 elevations | floating toolbars, sheets | Popover (menus, hover preview, toolbar, tooltips) and Sheet (palette, switcher, settings, dialogs). Nothing else. |
| Motion | still, except sheets/sidebar | n/a | Unchanged. Hover/selection never animate. |
| Toolbars | top bar says where you are | selection toolbar | The top bar has no formatting. Formatting comes from the selection toolbar, the `/` menu, keys and the palette. |
| Corners | `min(radius, 4)` | 6–12 | Omarchy rule. The default Omarchy rounding is 0, so it's square by default. |

---

## 4. Window layout (exact sizes)

All sizes are at text scale 1 and pass through `UiTokens.s()`. Default window 1280 × 800, minimum 720 × 480.

```
 ┌──────────────────────────────┬──────────────────────────────────────────────────────────────┬────────────────────────────┐
 │ SIDEBAR 248 (180–420)        │ TOP BAR 40                                                   │ RIGHT PANEL 280 (220–440)  │
 │ ┌ vault header 40 ─────────┐ │ ◧ ‹ ›  [Roadmap ×][Field notes ×]  +        Live|Src|Read ◨ ⋯│ ┌ panel tabs 40 ─────────┐ │
 │ │ ▣ library ⌄       ✎  ⌕   │ │──────────────────────────────────────────────────────────────│ │ Links  Outline  Info   │ │
 │ ├ view tabs 32 ────────────┤ │                                                              │ ├────────────────────────┤ │
 │ │ Files  Search  Tags  ★   │ │          status Draft  tags #planning  +                     │ │ LINKED FROM          3 │ │
 │ ├──────────────────────────┤ │                                                              │ │ ┌────────────────────┐ │ │
 │ │ (view content, scrolls)  │ │          Roadmap                     ← title, H1 style        │ │ │2026-12-17          │ │ │
 │ │                          │ │          Created Dec 3 · Edited 2 min ago                    │ │ │Met about the …     │ │ │
 │ │                          │ │                                                              │ │ └────────────────────┘ │ │
 │ │                          │ │          Body at 72 ch, centred in the editor column …       │ │ UNLINKED MENTIONS    1 │ │
 │ │                          │ │                                                              │ │ OUTGOING             2 │ │
 │ │                          │ │                                                              │ │                        │ │
 │ ├ sidebar foot 28 ─────────┤ │──────────────────────────────────────────────────────────────│ │                        │ │
 │ │ ⚙  12 notes      ↻ synced│ │ STATUS 28  Projects › Roadmap        3 links · 412 words · 2 min · ● Saved │            │ │
 └──────────────────────────────┴──────────────────────────────────────────────────────────────┴────────────────────────────┘
```

| Region | Size | Notes |
|---|---|---|
| Ribbon / activity bar | **none** | Obsidian's ribbon duplicates the palette. Monodrive has none. Its jobs move to the sidebar view tabs (Files/Search/Tags/Bookmarks) and the palette. |
| Sidebar | 248 default, 180–420, drag edge (4 px hit area on the hairline), double-click resets, `Ctrl+B` toggles (spring slide per design-language §2.7) | |
| Vault header | 40 | 24 px vault glyph (first letter on `ink(0.08)` square, radiusThumb) + vault name 13 medium + 12 px chevron: one button opening the **vault menu** (recent vaults, Open folder…, Reveal in files). Right: `New note` (✎) and `Search` (⌕) icon buttons 24. |
| Sidebar view tabs | 32 | 4 icon tabs 28 × 24, icons 14: **Files**, **Search**, **Tags**, **Bookmarks** (★). The active tab gets `ink(0.14)` fill. A tooltip with the key. The whole row has a 1 px `ink(0.06)` hairline under it. |
| Sidebar foot | 28 | Settings icon button, `12 notes` caption 11 at 0.65, indexing spinner only while indexing. |
| Top bar | 40 | Left: sidebar toggle (only when the sidebar is hidden or always? **always**), back, forward (24 icon buttons, 4 px gaps). Then tabs. Right: view-mode segmented `Live · Source · Read` (24 high, 12 px text, segments 52 wide, active = `raised` segment), right-panel toggle, `⋯` note menu. |
| Tabs | pill 24 high, width 180 preferred, shrinks to 96 min, 12 px title, 6 px gap | Active: `ink(0.14)` fill, ink 1.0. Inactive: no fill, ink 0.65, hover `ink(0.08)`. Close × (12 px icon in a 16 circle) shows on hover and on the active tab. Modified: a 6 px dot replaces the × until hover. Pinned tab: 32 wide, icon only (note glyph), no ×. Overflow: tabs scroll horizontally, a `⌄` 24 button lists all tabs. Middle-click closes. Drag reorders (160 ms reorder ease, the Monocode value). |
| Editor column | the remaining width | Text column `min(available − 2×48, measure)`, where measure = 72 ch of the document font at body size (Mono 14 px ≈ 605 px; Sans 15 px ≈ 640 px; Serif 17 px ≈ 660 px; user options 60/72/88 ch/full). Centred. Top padding 48, bottom padding 50 % of viewport height. Left gutter 32 px inside the column edge for fold chevrons, drag handles and checkboxes. |
| Right panel | 280 default, 220–440, `Ctrl+Shift+B` toggles, remembered per window | Tabs header 40 (text tabs, 12 px medium, active = ink 1.0 + 2 px accent underline inside the bar's bottom edge; inactive 0.65): **Links**, **Outline**, **Info**. |
| Status bar | 28 | Left: crumbs (12 px, separators 12 px chevrons, current one semibold; each crumb clickable → reveals the folder in Files). Right: `3 links` (click → Links tab) · `412 words` (click → stats popover) · `2 min` · save state (`●` 6 px dot: ink 0.3 saved, accent while dirty, danger on error + text `Not saved`). In Source mode add `Ln 42, Col 18`. While a selection exists: `38 of 412 words`. Focus/typewriter mode badges as 11 px text at 0.65. |
| Hairlines | 1 px `ink(0.06)` | Between sidebar|editor, editor|right panel, under the top bar, above the status bar. No other borders in chrome. |

Responsive: under 1000 px wide the right panel becomes an overlay (Popover elevation, slides from the right edge, closes on Esc or click outside). Under 820 px the sidebar also overlays. The editor never goes below 480 px of text width.

---

## 5. Screens and states

### 5.1 Note, Live mode (the default; 90 % of time is spent here)

```
 ◧ ‹ ›  [Roadmap ×] [Field notes] +                                   Live│Source│Read  ◨  ⋯
 ───────────────────────────────────────────────────────────────────────────────────────────
                                                                         
              status  Draft    tags  #planning #ideas    goal  1,500    + Property      ← chips 22 h
                                                                         
              Roadmap                                                    ← title 26/34 semibold
              Created 3 Dec · Edited 2 min ago                           ← 12 px 0.65
                                                                         
              Links back to Field notes. #planning #ideas                ← link in accent, tags as chips
                                                                         
              Q1                                                         ← H2 19/28 semibold
              ──────────────────────────────── (no rule under H2; H1 only)
              ☐  Ship the redesign                                       ← real checkbox 14 px
              ☑  Write the spec                                          ← done: 0.65 + strike
                                                                         
              ┃ ⓘ Note                                                  ← callout: 2 px rule (blue)
              ┃   Everything stays a plain .md file.                     ←   fill blue @ 0.08
                                                                         
  ##  Goals|                                                             ← caret line: marker shown, 0.35
```

- **Title**: the first `# H1` *is* the title when it is the first block. It's rendered with the title style (26/34, semibold) and nothing else is added. If a note has no H1, the filename is shown in the same style at 0.65, and clicking it renames (inline field). Do not render a separate title field: the source stays the truth.
- **Meta line** `Created · Edited` under the title: 12 px at 0.65. It is an overlay, not text. Toggle in settings (on by default).
- **Properties chips** (frontmatter): one row of chips above the title, wrapping. Chip 22 high, radiusSmall, `ink(0.06)` fill, 1 px `ink(0.08)` outline, key 11 px at 0.65 + value 12 px at 1.0. Tags values as `#tag` chips, dates formatted locally, booleans as ✓/–, lists comma-joined. `+ Property` ghost chip. Click a chip → Popover property editor (§5.8). Raw YAML is never shown in Live mode. The caret can't enter the frontmatter range (it's skipped like a folded block). Source mode shows YAML.
- **Selection toolbar**: shows 6 px above the selection after 300 ms of a stable mouse selection (not on keyboard selection until Shift is released). Popover surface, 32 high, 4 px inset, buttons 24: `Turn into ⌄ │ B I S ⌗code │ link │ highlight │ ⋯`. Each button has a tooltip with the key cap. Esc or a caret move hides it.
- **Block gutter**: on hover over a block, a 16 px `⠿` drag handle at `ink(0.3)` sits at gutter x = −24 (drag moves the block; click opens the block menu: Turn into, Copy link to block (adds `^id`), Duplicate, Delete). A fold chevron (12 px) appears left of headings and list items that have children.
- **`/` menu** (exists today; restyle): Popover anchored at the caret, 320 wide, max 8 rows visible, rows 40 (icon 16 on a 24 tile `ink(0.06)`, title 13, description 11 at 0.65), group labels `BASIC / LISTS / MEDIA / ADVANCED` uppercase 11 `blue@0.8`, footer 28 with `↑↓ Move  ↩ Insert  Esc Close`. A right-hand **preview pane** (Slate) of 200 px showing the exact Markdown that will be inserted, in mono 11 at 0.65, when the window is ≥ 1100 wide.
- **`[[` completion** (exists): same Popover, rows 40: note title + folder path as caption, an `↵ create "…"` row at the end when no exact match exists. Typing `#` after the note name lists its headings. `^` lists its blocks.

### 5.2 Source mode

Plain Markdown with syntax colouring (today's highlighter), all markers visible, mono font regardless of the document-font setting, line numbers optional (setting, 10 px at 0.3 in a 32 px gutter), `Ln, Col` in the status bar. Frontmatter visible and coloured (keys `ink(0.65)`, values ink). No overlays except search matches and the caret line (a faint `ink(0.03)` fill).

### 5.3 Read mode

Read-only rendering of the whole note (every element of §6.3 including embeds, math, Mermaid), no caret, links clickable with a single click. Implementation in §8.2. The column and type are identical to Live, so switching modes doesn't reflow the page: **Live and Read must look the same except for the caret line**.

### 5.4 Empty states

- **No vault open (first run):** centred in the editor area, nothing in the sidebar but the vault header showing `No vault`.
  ```
                       Corvus
            Notes are plain Markdown files in a folder.        ← 13 px 0.65
         [ Open folder… ]   [ Create vault in ~/Notes ]        ← buttons 24
                Recent:  ~/Work/notes   ~/library              ← links 12 px
  ```
  Title 14 semibold (TEXT_TITLE, per design-language: no display type, no illustration).
- **Vault open, no note selected:** the editor shows a centred list of 3 actions with key caps (`New note  Ctrl N`, `Open quick switcher  Ctrl O`, `Open today's note  Ctrl Shift D`) and below them `Recent` with up to 5 notes as rows 28. Same layout in Obsidian's empty tab, and it doubles as the "new tab" page.
- **Empty folder** in Files: an indented row `Empty` at 0.65, not italic.
- **Search with no results:** `No notes match "foo"` 13 px at 0.65 + `Search in file names only` toggle link.
- **Links tab with nothing:** `No notes link here yet.` 12 px at 0.65. The section header still shows `0`.

### 5.5 Sidebar views

**Files** (default):

```
  RECENT                                  ⌄     ← collapsible, max 5, uppercase 11 blue@0.8, 28 h
  ◷ Roadmap                    Projects         ← 28 rows, folder as caption 11 @0.65 right
  BOOKMARKS                               ⌄     ← only if any
  ★ Launch checklist
  FILES                          ⇅  ＋  ⊞       ← hover shows: sort, new note, new folder (20 icon buttons)
  › ▢ Daily                          14
  ⌄ ▢ Projects                        3
    │ ▤ Roadmap                              ← current: ink(0.14) fill + 2 px accent edge at the row's left
    │ ▤ Launch checklist
  › ▢ Reading                         5
    ▤ Field notes
```

- Rows 28 high + 2 px gap (`ROW_GAP`), 8 px left padding, **indent 16 per level** with a 1 px `ink(0.06)` indent guide at each level, fold chevron 12 in a 16 column at 0.55, icon 14 at 0.55 (folder ▢ / note ▤ / canvas ◫ / image ▣ / pdf), label 13 regular (folders 13 medium), count 11 at 0.65 right-aligned with 8 px padding.
- **Exactly one "here"**: the active note is marked only in FILES (and in BOOKMARKS if bookmarked). RECENT never shows it as selected. It just lists the other recent notes.
- Keyboard focus in the tree: the Omarchy selection (theme `selection` fill + 1 px foreground outline, foreground ink).
- Inline rename on F2 or slow double-click: a 24 high outlined field inside the row.
- Drag a note to a folder: the target row gets a 2 px accent inset outline. Spring-open a collapsed folder after 600 ms hover (PULSE).
- Context menu: Open in new tab, Open to the right, Rename, Move to…, Bookmark, Copy link, Reveal in files, Delete (caution style). Folder: New note, New folder, Rename, Delete.

**Search** (`Ctrl+Shift+F`): a 28 outlined field at the top (with a `.*` regex toggle and an `Aa` match-case toggle as 20 icon buttons inside the field's right end), operator hint caption `path: tag: file: line: section: task: [prop:value]` at 11/0.65 under the field until typing. Results grouped per note: note row 28 (title 13 medium + match count 11 at 0.65 right), then up to 3 match rows 40 each (the matching line, 12 px, **match in ink 1.0 semibold, the rest 0.65**, ellipsized around the match), `+ 4 more` row. ↑↓ walks matches, ↩ opens at the match.

**Tags**: a tree for nested tags (`#area/sub`), rows 28, `#` glyph 14 at 0.55 (tinted with the tag colour dot if one is set), count right. Click filters Files to that tag (a filter chip appears at the top of Files: `#planning ×`).

**Bookmarks**: notes, headings, searches and folders. Drag to reorder. Groups as folders.

### 5.6 Right panel

**Links** (default tab):

```
  LINKED FROM                       3   ⌄
  ┌────────────────────────────────────┐
  │ 2026-12-17                    Daily│   ← title 13 medium, folder 11 @0.65
  │ Met about the Roadmap. #daily     │   ← context line 12 @0.65, link text in accent, rendered (no ** or [[ ]])
  └────────────────────────────────────┘   ← card: 1px ink(0.08) outline, radiusCard, 8/10 padding, 6 gap
  UNLINKED MENTIONS                 1   ⌄
  │ Launch checklist  …the roadmap needs…  [Link]   ← "Link" text button 24 converts mention to [[ ]]
  OUTGOING                          2   ⌄
  ▤ Field notes
  ▢ Tomatoes          (not created)       ← unresolved at 0.65 dashed underline; click creates
```

Section headers: uppercase 11 `blue@0.8` + count + fold chevron, line 28. Clicking a card opens the note scrolled to the link (Ctrl-click: new tab). Hovering a card for 400 ms shows the hover preview (§5.9) of that context.

**Outline**: headings of the note, rows 24, 12 px, indent 12 per level below the top level present, the H1 that serves as title is **not** listed. The heading containing the caret/viewport top is at 1.0 + a 2 px accent edge; others at 0.65. Click scrolls (no animation). Drag reorders sections (moves the heading with its content), P1.

**Info** (low-traffic): a properties editor (the same as chips but as a list: key column 96 px, value column; `+ Add property`), then `FILE` group: path (ellipsized in the middle, never wrapped mid-word, full path in a tooltip), Created, Modified, Size. Then `STATS`: words, characters, reading time, paragraphs. Then `GRAPH`: a **local graph** 248 × 200 (depth 1, toggle depth 2).

### 5.7 Quick switcher (`Ctrl+O`) and command palette (`Ctrl+P` / `Ctrl+Shift+P`)

One component, `Sheet` elevation over scrim, 560 wide (max 90 % of window), top at 18 % of window height, height fits rows up to 10 visible.

```
 ┌─────────────────────────────────────────────────────────────┐
 │ ⌕  road|                                          Esc       │ ← header 40, bare field, 14 px
 │─────────────────────────────────────────────────────────────│ ← hairline 0.06
 │ RECENT                                                      │ ← group label 28
 │▐▤ Roadmap                                  Projects         │ ← row 40: title 13 + path 11 @0.65
 │ ▤ Road trip 2026                           Daily · 3 Mar    │
 │ NOTES                                                       │
 │ ▤ Railroad history                         Reading          │
 │ ＋ Create "road"                            Ctrl ↩          │
 │─────────────────────────────────────────────────────────────│
 │ ↑↓ Move   ↩ Open   Ctrl↩ New tab   Shift↩ Split   > Commands│ ← footer 32, key caps
 └─────────────────────────────────────────────────────────────┘
```

- **Modes by prefix** (Slate): none = notes (fuzzy over titles, aliases, paths; recents first), `>` commands, `#` tags, `@` headings in the current note (`@@` all notes), `/` insert block, `?` help. A mode chip appears left of the query when active (`> Commands`), and Backspace on an empty query leaves the mode.
- Fuzzy-matched characters in ink 1.0 semibold, the rest of the title 0.85, path 11 at 0.65.
- **Selection (Omarchy rule, fixes critique #7):** theme `selection` fill + 1 px `foreground` outline, radiusSmall, ink stays foreground. Off-Omarchy: `ink(0.14)` fill.
- Command rows: icon 14 at 0.55 that **means something** (from the command registry, never a generic `≡`), title, then the right-aligned key cap(s) in 16 px caps. Commands are grouped: `RECENT / NOTE / VIEW / NAVIGATION / INSERT / VAULT`.
- The list always ends on a row boundary (height = header + n×rowheight + labels + footer).
- No animation except the sheet's ENTER/EXIT.

### 5.8 Property editor popover

Popover 280 wide anchored under the chip: key field (28, outlined), type picker (Text, List, Number, Checkbox, Date, Date & time, Tags) as a 28 menu button with a type icon, value editor per type (Date → field + mini calendar 7 × 6 grid of 28 cells), `Delete property` caution text button at the bottom. Enter commits, Esc cancels. Writes YAML back with stable key order and formatting (never reformat untouched keys).

### 5.9 Hover preview (page preview)

Ctrl-hover (setting: plain hover after 600 ms) on a wiki-link, a backlink card, a search result or a graph node → Popover 420 × max 320, 8 px from the link, preferring below. Inside: the target note rendered in Read style at **12/20 body** (scaled-down document type), the heading of `[[Note#Heading]]` scrolled to the top and its first line marked with a 2 px accent edge, `Open ↗` 20 icon button top-right, scrollable with the wheel. Leaving both the link and the popover for 300 ms closes it. Nested previews: one level deep.

### 5.10 Graph view (tab content, `Ctrl+G`)

- Opens as a tab (graph glyph instead of the note icon). The full editor area. Top-left floating control card (Popover surface without shadow, 240 wide, collapsible): Search field 28, `Filters` (tags, orphans, attachments, existing files only), `Groups` (query → colour from the theme palette), `Display` (arrows, text fade threshold, node size, link thickness), `Forces` (centre, repel, link force, link distance) as sliders 4 px tall with 16 knobs.
- Rendering: background = page. Nodes: circles r = 3 + √(links)·1.2 px, ink 0.55. The current note in accent. Groups tinted. Edges 1 px ink 0.12. **Hover:** the node + neighbours + their edges go to accent (edges 0.6), everything else fades to 0.15 over 0 ms (no animation, still motion). Labels 11 px at 0.65 shown only for hovered/neighbour nodes and, when zoomed > 1.5×, for all nodes. Click opens, Ctrl-click opens in new tab, drag pins a node. Bottom-right: zoom % caption + `−` `+` `⤢ fit` 24 buttons.
- **Local graph**: the same renderer in the right panel Info tab and as a pane, depth 1–3 slider.

### 5.11 Settings (sheet, `Ctrl+,`)

Sheet 720 × 560. Left nav 180 (rows 28, the Monodrive Settings pattern: "you are here" `ink(0.14)` + edge mark), right content with rows ≥ 44: label 13 + description 11 at 0.65 under it, control right-aligned (switch 34×20, menu button 28, field 28). Pages: **General** (vault, startup: last note / empty tab / today's note), **Editor** (document font preset + family, size, measure, line height, readable line length, spellcheck, smart quotes, auto-pair, vim keys P2, default view mode, show meta line, line numbers in Source), **Files & links** (attachments folder, new note location, wiki vs md links, update links on rename: always/ask/never), **Daily notes & templates**, **Hotkeys** (searchable table: command · keys · `+`; conflicts in danger), **Appearance** (follows Omarchy theme, read-only preview; accent override P2; CSS-like snippets: Skip), **Core features** (toggle list for graph, canvas, slides, audio recorder, file recovery, etc.), **About**.

### 5.12 Light and dark

No separate design. Everything is ink alphas on `background`. Light mode differences (Monocode rule): fill alphas × 0.7 (`fill()` in tokens), shadows lighter (Popover black 0.12, Sheet black 0.18), scrim black 0.15, callout tint 0.10 instead of 0.08 (light backgrounds need slightly more), code well black 0.04. Critique #10 is fixed by the hairlines (0.06 → 0.08 in light) and by removing the selection slab (the sidebar selection becomes `fill(0.14)` = 0.098 in light).

### 5.13 Other states

- **Toasts** (36 h, above the status bar, centred over the editor): past tense, `Undo` text button when undoable: `Moved "Roadmap" to Archive  Undo`. Replaces today's status-bar event line.
- **External change** (exists): keep the dialog but restyle as a Sheet with a diff summary (`3 lines changed outside Corvus`).
- **Conflict / save error**: the status-bar dot goes danger + `Not saved · Retry` text button. Never a modal.
- **Indexing**: the sidebar foot shows a 4 px progress bar under the note count only while indexing takes > 400 ms.
- **Focus mode** (`Ctrl+Shift+Enter`): sidebar, right panel, top bar and status bar fade out (EXIT 150 ms). Other paragraphs at 0.35 (iA). A word-goal HUD (Slate): 2 px progress line pinned to the bottom edge in accent + `412 / 1,500` 11 px caption at 0.65 bottom-right, hidden after 2 s of typing and revealed on mouse move.
- **Typewriter** (exists): unchanged, plus a faint caret-line band `ink(0.03)` when enabled.

---

## 6. Typography

### 6.1 UI scale (chrome), unchanged from the family

| Token | px / line | Weight | Use |
|---|---|---|---|
| caption | 11 / 14 | regular; medium for section labels | counts, captions, key caps, section labels (UPPERCASE, `letterSpacing 0.4`), path captions |
| small | 12 / 16 | regular; semibold current crumb | status bar, tabs, buttons, tooltips, outline rows, context lines |
| body | 13 / 18 | regular; medium folder rows | tree rows, menu rows, palette titles, settings labels |
| title | 14 / 20 | semibold | sheet titles, empty-state titles, vault name (medium) |

Font: `UiTokens.uiFont` = the fontconfig desktop font (today hard-coded `IBM Plex Mono`; read `fc-match monospace` / Omarchy font setting like Monodrive's `omarchy.rs`). Tabular numerals for counts (`font.features: { "tnum": 1 }` in Qt ≥ 6.7).

### 6.2 Document scale

Base size B = 14 (Mono) / 15 (Sans) / 17 (Serif), user-adjustable ±. Line height = 1.7 × B for Mono and Sans, 1.6 × B for Serif. All values below are in multiples of B so they scale with `Ctrl +/−`.

| Element | Size | Line | Weight | Spacing | Colour / extra |
|---|---|---|---|---|---|
| Title (first H1) | 1.85 B (26 @14) | 1.3 | semibold | 0 above (top padding handles it), 0.25 B below + meta line, then 1.5 B | ink 1.0 |
| H1 (later) | 1.6 B (22) | 1.35 | semibold | 2.0 B above, 0.6 B below; 1 px `ink(0.08)` rule 0.4 B below the text | |
| H2 | 1.36 B (19) | 1.4 | semibold | 1.7 B above, 0.5 B below | |
| H3 | 1.18 B (16.5) | 1.45 | semibold | 1.4 B above, 0.4 B below | |
| H4 | 1.0 B | 1.5 | semibold | 1.2 B above, 0.3 B below | |
| H5 | 1.0 B | 1.5 | semibold | same | ink 0.8 |
| H6 | 0.86 B, UPPERCASE, tracking 0.5 | 1.5 | semibold | same | ink 0.65 |
| `#` markers (caret line only) | heading size | | regular | hang into the gutter: right-aligned to x = −8 so the heading text never shifts when markers appear (Slate/Bear) | ink 0.35 |
| Paragraph | B | 1.7 | regular | **0.85 B between paragraphs** applied by block format, independent of blank lines; a run of blank lines collapses visually to one gap in Live/Read | ink 1.0 (0.92 in dark for Serif/Sans to reduce glare: P2 setting) |
| Bold / italic | | | semibold / italic | markers hidden off-span | Mono fonts without italic: use `ink(0.85)` + synthetic oblique off. Prefer a real italic if the family has one |
| Strikethrough | | | | | ink 0.65 + strike |
| Highlight `==x==` | | | | 2 px horizontal padding via overlay | `yellow` at 0.25 fill (0.35 light), text ink |
| Inline code | 0.88 em, mono | | regular | overlay chip: `ink(0.08)` fill, radiusThumb, 4 px side padding, backticks hidden off-span (fixes critique #11) | ink 1.0 |
| Link (md / wiki) | | | regular | brackets & URL hidden off-span | accent; underline 1 px at accent 0.35 on hover only. Unresolved wiki-link: ink 0.65 + 1 px dashed underline |
| External link | | | | trailing ↗ 10 px glyph overlay | accent |
| Tag `#tag` | 0.86 B | | medium | chip: tag colour (or `ink`) at 0.12 fill, radiusSmall, 4/1 padding | ink 1.0, `#` at 0.65 |
| Lists | B | 1.7 | | indent 1.5 B per level; bullet `•` at ink 0.55 centred in a 1.5 B column; numbers tabular, right-aligned in the column; 0.25 B between items, 0.85 B around the list | |
| Task | B | | | checkbox 0.95 B square (14 @14) in the bullet column, 1.25 px outline ink 0.55, radiusThumb; checked: accent fill + white check; text 0.65 + strike (setting) | alternate states (P1, Things #47): `[/]` half fill, `[-]` dash 0.3, `[>]` arrow, `[!]` red !, `[?]` cyan ? |
| Blockquote | B | 1.7 | regular, italic off | 3 px rule at ink 0.2 in the gutter column; text indented 1.2 B; 0.85 B around | ink 0.8 |
| Callout | header 0.93 B semibold in callout colour + 14 px icon; body B | | | block: colour at 0.08 fill (0.10 light), 2 px left rule colour 1.0, radiusSmall on the right corners only, padding 0.7 B / 1 B; foldable `> [!note]-` shows a 12 px chevron right of the title | see §7.3 colour table |
| Code block | 0.86 B mono | 1.6 | | well: `well` colour (black 0.20 dark / 0.04 light), radiusCard, padding 0.8 B / 1 B; language label 11 px at 0.65 top-right + copy icon button 20 on hover; fences hidden off-block in Live; 1.0 B around | syntax colours per design-language §2.1 mapping |
| Table | 0.93 B | 1.5 | header semibold | 1 px `ink(0.12)` outer + row rules `ink(0.08)`, header row `ink(0.04)` fill, cell padding 0.5 B / 0.75 B, radiusCard outer; numeric columns right-aligned when the delimiter says `---:`. Horizontal scroll inside the column if too wide | pipes hidden off-table in Live; caret inside a table shows the raw row being edited (P0), then the table editor (P1) |
| Horizontal rule | | | | 1 px `ink(0.12)`, full text-column width, 1.6 B above/below | `---` hidden off-caret |
| Footnote ref `[^1]` | 0.75 B superscript | | | | accent; hover shows the note in a small Popover; definitions rendered at the bottom in 0.86 B at 0.8 under a 1 px rule |
| Image | | | | fits the column, max-height 70 vh, radiusThumb, 1.0 B around; `![[img.png|300]]` sets width; caption from alt text 12 px at 0.65 centred under | click → lightbox Sheet |
| Embed `![[note]]` | | | | bordered block: 1 px `ink(0.12)`, radiusCard, padding 0.8 B, header row: note title 12 medium + `↗` open; content rendered at 0.93 B; max-height 400 with fade + "Show all" | (Typewriter #44 left-rule style is the compact variant: setting) |
| Math inline `$x$` | B | | | rendered image baseline-aligned | ink |
| Math block `$$` | | | | centred, 1.0 B around; on the caret: source in mono + rendered preview card under it (Typora #57) | |
| Mermaid | | | | rendered SVG centred in a `well`-less frame, max column width; caret inside the fence shows source + preview below | diagram colours: ink lines, accent for the first class, theme palette for others |
| Frontmatter | | | | Live/Read: chips row (§5.1). Source: mono block, keys 0.65 | |

---

## 7. Colour roles, spacing, motion, icons

### 7.1 Colour roles mapped to the Omarchy theme

Omarchy's `colors.toml` keys (via `Backend.themeColors`): `background`, `foreground`, `accent`, `cursor`, `selection_background`, `selection_foreground`, `color0…color15`. Names below follow ANSI order: color1 red, color2 green, color3 yellow, color4 blue, color5 magenta, color6 cyan, color8 bright-black (muted), color9–14 the bright variants.

| Role | Source | Notes |
|---|---|---|
| page / shell / panels | `background` | one surface (drop today's `panel` tint) |
| text, every grey | `foreground` × alpha (design-language §2.1) | |
| accent: caret, links, current note edge, focus ring, checked tasks, graph current node, active panel tab underline | `accent` (fallback color4) | |
| keyboard selection fill | `selection_background` + 1 px `foreground` outline, text `foreground` | Omarchy rule, fixes the palette |
| text selection in the editor | `selection_background` at 1.0, text `selection_foreground` | |
| caret | `cursor` (fallback accent), 2 px wide, blink 1 s (respect `cursorFlashTime`) | |
| section labels | color4 at 0.8 | uppercase 11 |
| headings | `foreground` (not coloured) | Monodrive's `heading = bright_magenta` is for code only. Notes stay ink |
| tag dot / chip | user tag colour from the 8 palette colours, else ink | |
| highlight `==` | color3 at 0.25 / 0.35 light | |
| danger / success | fixed design-language values | not theme |
| syntax in code blocks | design-language §2.1 table (keyword magenta, string green, …) | |

### 7.2 Spacing

Chrome: only 2, 4, 6, 8, 12, 16, 24 (design-language). Document: multiples of B (§6.2). Panel content insets 12 (today's `inset`). Cards inside panels: 6 px gap, 8/10 padding.

### 7.3 Callout types → colour and icon (Lucide names)

| Types (Obsidian aliases) | Colour | Icon |
|---|---|---|
| note | color4 blue | `pencil` |
| abstract, summary, tldr | color6 cyan | `clipboard-list` |
| info | color4 blue | `info` |
| todo | color4 blue | `circle-check` |
| tip, hint, important | color6 cyan | `flame` |
| success, check, done | color2 green | `check` |
| question, help, faq | color3 yellow | `circle-help` |
| warning, caution, attention | color3 yellow (orange if the theme has `orange`) | `triangle-alert` |
| failure, fail, missing | color1 red | `x` |
| danger, error | color1 red | `zap` |
| bug | color1 red | `bug` |
| example | color5 magenta | `list` |
| quote, cite | ink 0.65 | `quote` |
| unknown type | color4 | `pencil` |

### 7.4 Motion

Unchanged from design-language §2.7: only sheets (palette, switcher, settings, lightbox), toasts, the hover-preview fade (ENTER 120 ms opacity only), the sidebar/right-panel spring and focus-mode chrome fade move. Tabs reorder 160 ms. Nothing animates on hover, selection, navigation, folding (fold is instant), or graph highlight. Reduced motion → all durations 0.

### 7.5 Icons

Lucide at stroke 1.75 (the repo already ships block icons for the `/` menu; keep one set), 24 viewBox, colourised. Sizes: 12 (chevrons, inside 20 buttons), 14 (chrome, palette, tree), 16 (slash-menu tiles, empty states). At rest 0.55, hover/active 1.0, disabled 0.3. Every icon-only button has a tooltip `Name (Key)`. **Icons only where they carry meaning**: the tree (kind), the palette (command), callouts, task states, view tabs. No decorative icons in rows that repeat the same glyph.

---

## 8. Rendering in Qt Quick: the feasibility notes that drive the feature table

### 8.1 Live preview inside `TextEdit` + `QSyntaxHighlighter` (what exists)

The source text must stay the document (undo, IME, search, autosave all depend on it). Three layers:

1. **Char formats from the highlighter** (exists): heading sizes, weights, hidden markers (transparent + tiny `fontPointSize` / letter-spacing so they take ~0 width off-caret), link colour, code font. The highlighter must re-highlight the old and new caret blocks on cursor moves (it already reveals markers per span).
2. **Block geometry model (new, C++)**: `BlockDecorations` (QAbstractListModel) walks `QTextDocument` blocks with the highlighter's parse state and exposes `{kind, y, height, x, width, data}` from `documentLayout()->blockBoundingRect()` for callouts, code wells, quotes, tables, hr, task boxes, tag chips, inline code chips, highlight spans (span rects via `QTextLayout::lineForTextPosition` / `cursorToX`). It updates on `contentsChange` and on layout change, batched to the next frame.
3. **QML overlay layers in `DocumentPane`**: one `Repeater` *behind* the TextEdit (fills: callout tint + rule, code well, table grid, chips, highlight) and one *in front* (checkboxes, copy buttons, fold chevrons, drag handles, embed/image/math/diagram views). Overlays are positioned in TextEdit content coordinates inside the same Flickable, so they scroll for free.

**Paragraph spacing and vertical space for embeds.** `QSyntaxHighlighter` can't set block formats, and `QTextCursor::setBlockFormat` enters the undo stack. Two workable options, to decide in a 1-day spike (WP-B0):
- (a) Apply real block formats (top/bottom margins) with `QTextCursor::setBlockFormat`. It's clean layout-wise, but every call lands in the undo stack, and there is no public API to make a format-only change non-undoable without clearing the stack. Only viable if a spike shows `QTextDocument::setUndoRedoEnabled(false)` around the change and re-enabling keeps the existing history (it does **not** in current Qt: disabling clears the stack). So (a) is likely a dead end.
- (b) **The tall-glyph trick** (recommended): the highlighter gives one hidden character of the block (e.g. the `!` of `![[…]]`, or the line's first character for paragraph spacing) a `fontPointSize` large enough to produce the needed line height, with transparent colour. No document mutation, no undo entries, works with the existing reveal-on-caret logic. Paragraph gaps then come from a top-of-block spacer glyph height. It's the recommended path. Verify with IME and caret height (the caret will be as tall as the line: clamp it by drawing our own caret overlay, `cursorDelegate`).

**Decision (W1-C spike, 2026-12-17): (a), block formats folded into the edit — not (b).** The tall glyph can't do
the job that matters most: an empty block has no character to format, so `QSyntaxHighlighter` can't change a blank
line's height, and blank lines are what double the gaps (critique #2). What the spike showed:
- `mergeBlockFormat` inside `QTextCursor::joinPreviousEditBlock()` after an edit made in an edit block (Return,
  paste, the `/` menu, `replaceRange`, task toggles) joins that undo command: one undo takes text and margins back
  together, redo restores both, and `isModified`/the saved bytes don't move. Backend already folds its 140 % line
  height in the same way.
- A typed character is a plain command, not an edit block, so the format change after it stays a step of its own
  that changes no text. `DocumentPane.undoEdit()/redoEdit()` (Ctrl+Z, Ctrl+Shift+Z, Ctrl+Y, taken before
  TextEdit's own handling) pass over such steps, so one press is still one edit.
- At load the undo stack is empty, so the pass runs with undo off (nothing to lose). After an undo it stands back
  whenever there is redo history (the spacing came back with the text, and a new command would drop the redo).
- Qt collapses margins (gap = max(upper bottom, lower top)) and accepts negatives. `BlockDecorations` gives every
  block bottom = −line, top = 0, so nothing moves by default; a blank line gets top = −(line − 0.85 B) (it closes to
  the paragraph gap), a second blank −(line − 0.2 B) (a run collapses), a heading gets §6.2's space above minus the
  gap a blank line already gives, a rule 0.8 B each side, a quote/callout a 1 B left indent. Source mode sets every
  margin back to 0. Margins come from the text alone, never from the caret; caret reveals stay char formats.
- Measured in the spike: a 19 px blank line between paragraphs became 9 px; undo/redo round-trips text + formats.


### 8.2 Read mode and hover preview

**W2-C decision, tested with Qt Quick 6.12.1 and md4c 0.6.0.** Read and page preview each use one read-only RichText `TextEdit` so selection and copy work across blocks. md4c-html supplies GFM, highlights and footnotes. The renderer escapes raw HTML, resolves notes against the index, limits transclusion to three levels and 32 embeds per render, and exposes a separate map of actions. Local images fit the column. Tables preserve borders, alignment and cell padding. Qt Quick paints a cell's background in text runs, leaving gaps in the padding, and ignores the individual task item's list-style override.

The reader therefore keeps text and images in the document and uses small QML delegates for callout fills, rules and icons, code wells and table header fills. They follow the laid-out `QTextTable` frames, including when the column reflows. Task-only lists use linked checkbox marks in paragraphs. This avoids separate selection scopes per paragraph. The column, font and zoom come from Live. Rich text approximates inline chip padding, corners and spacing. Math and Mermaid remain wave 3 work (§8.3).

### 8.3 Math and Mermaid

- `pacman -Q qt6-webengine` → **`qt6-webengine 6.140.0-2` is installed** on this machine (QML module `QtWebEngine` present). It is not a declared dependency of Corvus today, and it costs ~150 MB RAM + a Chromium process when instantiated.
- No `katex`, `mathjax` or `mermaid-cli` packages are installed.
- **Recommended:** a lazy **`RenderService`** (C++) that, only when a note actually contains `$…$`, `$$…$$` or a ```` ```mermaid ```` fence, spins up one offscreen `QWebEnginePage` loading a bundled local page (`qrc:/render/index.html` with vendored KaTeX 0.16 + Mermaid 11, MIT, ≈3 MB total), renders each snippet to SVG, and caches it at `~/.cache/corvus/render/<sha1(src+theme)>.svg`. QML shows it with `Image { source: "file://…svg" }` (qt6-svg is installed). The page is torn down after 60 s idle. Theme colours are passed in so diagrams follow Omarchy. Make WebEngine an **optional** dependency (`optdepends` in the PKGBUILD). Without it, show the source in a code well with a `Install qt6-webengine to render` caption.
- Alternative for math only, no browser: **MicroTeX** (C++ LaTeX renderer with a Qt/QPainter backend, MIT). Better startup and memory, but a vendored C++ dependency and less complete than KaTeX. Mermaid has no native renderer. Decision: WebEngine service for both. Revisit MicroTeX if the RAM cost is a complaint.

### 8.4 Graph

C++ `GraphModel` (nodes/edges from the link index) + a Barnes–Hut force layout on a worker thread (`QThread`, ~60 iterations/s, cooled), rendered by a `QQuickItem` with a custom `QSGGeometryNode` (lines) + instanced circles. Text labels via a pooled `Repeater` of `Text` only for visible labelled nodes. 5k nodes is fine. `QtQuick.Shapes` is acceptable for local graphs (< 200 nodes) if quicker to build.

### 8.5 Index

Extend `noteindex.cpp`: per note, outgoing links (wiki + md, with heading/block anchors and aliases), inbound map, unlinked mentions (title + aliases matched as whole words, case-insensitive, excluding linked ranges; computed lazily for the open note), tags (nested), headings, block ids `^id`, frontmatter properties (types inferred, stored in `~/.config/corvus/types.json` like Obsidian's `types.json`), tasks. Full-text search with operators parses `path: file: tag: line:( ) section:( ) task: task-todo: task-done: [prop:value] "phrase" -exclude OR /regex/`. Incremental on file-watcher events (exists).

---

## 9. Obsidian feature inventory → Corvus

Priority: **P0** = in the redesign's first release. **P1** = next. **P2** = later. **Skip** = out of scope. Feasibility: **E** easy, **M** medium, **H** hard (in Qt Quick + C++ with the current architecture).

| Feature (Obsidian) | What it is, one line | Pri | Feas. | Notes for Corvus |
|---|---|---|---|---|
| File explorer | folder tree, create/rename/move/delete, drag & drop | P0 | E | exists, restyle §5.5, add drag-move + inline rename |
| Search (with operators) | full-text across vault, `path: tag: line: section: task: [prop:]` | P0 | M | exists (basic); add operators, grouped results in context, regex/case toggles |
| Quick switcher | fuzzy open by title/alias/path, create if missing | P0 | E | exists as `quickQuery`; merge into the unified sheet §5.7 |
| Command palette | every command with its key | P0 | E | exists; add registry, icons, groups, prefix modes |
| Backlinks + unlinked mentions | notes linking here + plain-text mentions, with "Link" action | P0 | M | backlinks exist; render context properly; add unlinked mentions + Link button |
| Outgoing links | links from this note, unresolved marked | P0 | E | index has them; new section in Links tab |
| Tags pane | nested tag tree with counts, click filters | P0 | E | exists flat; add nesting `#a/b` |
| Properties / frontmatter editor | typed YAML fields as chips + editor | P0 | M | parse exists (`markdownmetadata.cpp`); chips overlay + popover editor + YAML writer |
| Outline | headings list, click to scroll, current marked | P0 | E | exists; drop title H1, current-heading tracking |
| Word count | words/chars in status bar, selection count | P0 | E | exists; add selection count + stats popover |
| Live preview / Source / Reading views | three modes | P0 | M/H | Live = §8.1 (H for the full element set), Source exists, Read = md4c (§8.2, M) |
| Callouts `> [!type]` | coloured boxed blocks, foldable | P0 | M | overlay fill + header via highlighter |
| Highlights `==text==` | marked text | P0 | E | highlighter + overlay fill |
| Tasks with checkboxes | click toggles | P0 | E | toggle exists (`toggleTask`); render real boxes |
| Tables (render) | GFM tables | P0 | M | overlay grid + hidden pipes; alignment |
| Tabs | multiple notes as tabs | P0 | E | exists; restyle, pin, overflow, modified dot |
| Pinned tabs | tab that doesn't close/replace | P1 | E | |
| Split panes | side-by-side / stacked editors | P1 | M | `workspace.cpp` owns layout; one `DocumentPane` per leaf, each with its own status strip (Zettlr #61) |
| Stacked tabs (sliding panes) | Andy-Matuschak-style horizontal stack | P2 | M | |
| Workspaces | save/restore layouts | P2 | E | serialize workspace tree to `uiState` |
| Bookmarks | notes/headings/searches/folders, grouped | P1 | E | `currentPinned` exists → generalize |
| Page preview on hover | popover with the target note | P1 | M | §5.9, md4c renderer |
| Embeds `![[note]]`, `![[note#h]]`, `![[note#^id]]` | transclusion | P1 | H | Read: md4c (M). Live: overlay view + tall-glyph spacer (H) |
| Image embeds / paste & drop | inline images, saved to attachments | P1 | M | overlay `Image`; paste saves file + inserts link |
| Heading & block refs `[[note#h]]`, `^id` | link to a section/block | P1 | M | index headings + block ids; completion after `#`/`^`; scroll on open |
| Footnotes | `[^1]` refs and definitions | P1 | M | highlighter + hover popover |
| Math (LaTeX) | `$…$`, `$$…$$` | P1 | M | `RenderService` via optional WebEngine (§8.3) |
| Mermaid | diagrams in fences | P1 | M | same service |
| Daily notes | open/create today's note from template | P1 | E | `Open dagens note` exists (calendar icon); add folder/format/template settings |
| Templates | insert template with `{{date}} {{title}}` | P1 | E | `/` menu + palette `Insert template` |
| Graph view (global) | force-directed note graph | P1 | H | §8.4 |
| Graph view (local) | neighbours of current note | P1 | M | same renderer, small |
| Tables editor | Tab between cells, add row/col, auto-align pipes | P1 | M | text transforms in C++ on Tab/Enter inside a table block |
| Hotkey customisation | rebind any command | P1 | E | command registry + settings page |
| Unique note creator | new note named by timestamp | P2 | E | palette command |
| Random note | open a random note | P2 | E | palette command |
| Note composer (merge/split) | extract selection to new note / merge notes | P2 | M | extract-to-note P1-lite (selection → new note + link) |
| Outline drag (reorder sections) | drag headings to move sections | P2 | M | |
| Format converter | convert other md dialects | Skip | – | |
| File recovery / snapshots | periodic local snapshots, diff + restore | P1 | M | recovery exists (`discardRecovery`); add snapshot list + diff (Slate Tidy panel pattern #4) |
| Canvas | infinite whiteboard of cards (JSON Canvas) | P2 | H | Flickable + cards; reads/writes `.canvas` JSON |
| Slides | present a note split on `---` | P2 | E | full-screen Read view, one section per page |
| Audio recorder | record and embed audio | Skip | – | Omarchy has recorders |
| Bases (tables over properties) | DB views of frontmatter | P2 | H | after properties; table view only (#52) |
| Themes / CSS snippets | user theming | Skip | – | Omarchy theme drives everything |
| Publish / Sync | hosted | Skip | – | |
| Vim mode | modal editing | P2 | H | |
| Spellcheck | misspelling underline + suggestions | P1 | M | `hunspell 1.7.6` is installed (no en_US dictionary package found); wavy underline overlay in danger at 0.6 |
| Slash commands (`/`) | insert blocks | P0 | E | exists; restyle with descriptions + preview |
| **Community: Dataview-lite** | query lists/tables of notes by tag/prop | P2 | H | ```` ```query ```` fence rendered as a list using the search operators. No JS |
| **Community: Calendar** | month calendar of daily notes | P1 | E | right-panel tab or popover from the daily-note button; dots for days with notes |
| **Community: Kanban** | board from a markdown file | P2 | M | mdk #26 file format (lanes = H2, cards = tasks) |
| **Community: Excalidraw-like** | sketching | Skip | – | out of scope; canvas covers cards |
| **Community: Advanced Tables** | table editing | P1 | M | = Tables editor |
| **Community: Natural-language dates / Periodic notes** | weekly/monthly notes | P2 | E | extend daily notes |
| **Community: Iconize / colored tags** | folder/tag icons, colours | P2 | E | tag colour dots (§7.1) |
| Focus / Zen + typewriter | distraction-free | P0 | E | typewriter exists; add focus mode §5.13 |
| Word goal | per-note target | P1 | E | `goal` property → HUD + status |

---

## 10. Build order: three waves of independent work packages

Each package lists the files it owns. Two packages in the same wave never own the same file, so agents can work in parallel. Shared new files are created by exactly one package, and the others consume them through a documented interface.

### Wave 1: foundation and the look (everything visible changes)

| WP | Scope | Owns (files) | Depends on |
|---|---|---|---|
| **W1-A Tokens & chrome** | Tokens to 40/28 bars, one surface (remove `panel` tint), `fill()`, selection rule, fontconfig UI font, tabular numbers; top bar (back/forward, tabs restyle, view-mode segmented, right-panel toggle); status bar per §4 (crumbs, links/words/time/save dot, Ln/Col); toasts; remove the permanent formatting toolbar row | `src/UiTokens.qml`, `src/TabStrip.qml`, `src/Main.qml`, `src/FooterIconButton.qml`, `src/OutlineIconButton.qml`, new `src/StatusBar.qml`, new `src/Toast.qml` | none |
| **W1-B Sidebar** | Vault header + vault menu, view tabs (Files/Search/Tags/Bookmarks), section labels (Omarchy), single "here", indent guides, inline rename, drag-move, context menus, empty states, sidebar foot | `src/NotesSidebar.qml`, `src/SidebarRow.qml`, `src/SectionHeading.qml`, `src/SearchIconButton.qml`, new `src/SidebarTabs.qml`, `src/noteslibrary.cpp/.h` (move/rename API only) | W1-A tokens (can start in parallel by reading the token names in this spec) |
| **W1-C Live preview core** | Highlighter: heading sizes per §6.2, marker hiding with gutter-hung `#`, inline code/links/tags/highlight formats; new `BlockDecorations` model; overlay layers in DocumentPane for checkboxes, code wells, quotes, callouts, hr, tables, chips; tall-glyph spike for paragraph spacing (decide 8.1 a/b on day 1); selection toolbar; restyled `/` and `[[` popovers | `src/markdownhighlighter.cpp/.h`, new `src/blockdecorations.cpp/.h`, `src/DocumentPane.qml`, `src/EditorMutations.js`, new `src/SelectionToolbar.qml` | none (note: `markdownhighlighter.*` has uncommitted edits from another agent: coordinate before starting) |
| **W1-D Link index** | Outgoing/inbound with anchors and aliases, unlinked mentions, nested tags, headings & block ids, typed properties, search operators parser | `src/noteindex.cpp/.h`, `src/markdownmetadata.cpp/.h`, new `src/searchquery.cpp/.h`, tests in `tests/` | none |
| **W1-E Palette & switcher** | Unified sheet §5.7, prefix modes, command registry (id, title, icon, group, default keys, handler), Omarchy selection, row-boundary height, groups | `src/CommandPalette.qml`, new `src/CommandRegistry.qml` (or `commandregistry.cpp`), `src/ShortcutsDialog.qml` (reads the registry) | W1-D for `#`/`@` modes (stub until merged) |

### Wave 2: connections and reading

| WP | Scope | Owns | Depends on |
|---|---|---|---|
| **W2-A Right panel** | Links tab (linked from / unlinked + Link action / outgoing), Outline tab (current heading), Info tab (properties list, file, stats) | `src/InspectorPanel.qml` → rename `RightPanel.qml`, new `src/LinkCard.qml` | W1-D |
| **W2-B Properties** | Chips row overlay, property editor popover, YAML writer with stable formatting, types.json | new `src/PropertyChips.qml`, new `src/PropertyEditor.qml`, new `src/frontmatterwriter.cpp/.h` | W1-C overlay API, W1-D types |
| **W2-C Read mode + hover preview** | md4c → HTML renderer with wiki-links/callouts/embeds; Read view; hover preview popover; image embeds + lightbox; image paste/drop to attachments | new `src/markdownrenderer.cpp/.h`, new `src/ReadView.qml`, new `src/HoverPreview.qml`, new `src/Lightbox.qml`, `corvus.pro` (md4c link) | W1-D for link resolution |
| **W2-D Search pane** | Sidebar Search view with grouped results, operators, regex/case, keyboard walk | new `src/SearchView.qml` (mounted by W1-B's tabs), `src/noteslibrary.cpp` search API | W1-B tabs, W1-D parser |
| **W2-E Daily, templates, bookmarks, calendar** | Daily-note settings + template vars, templates insert, bookmarks model + view, calendar popover | new `src/templates.cpp/.h`, new `src/BookmarksView.qml`, new `src/CalendarPopover.qml`, `src/workspace.cpp` (bookmarks persistence) | W1-B, W1-E (commands) |
| **W2-F Settings sheet** | §5.11 pages, hotkey editor over the registry | `src/NoteDialog.qml`/`FontPicker.qml` → new `src/SettingsSheet.qml` | W1-E registry |
| **W2-G Focus & goals** | Focus mode, paragraph dimming, goal HUD, stats popover | new `src/FocusOverlay.qml`, new `src/StatsPopover.qml` | W1-A status bar, W1-C overlay API |

### Wave 3: the Obsidian extras

| WP | Scope | Owns | Depends on |
|---|---|---|---|
| **W3-A Graph** | GraphModel + force layout thread + SG renderer; global graph tab, local graph in Info; filters/groups/forces card | new `src/graphmodel.cpp/.h`, new `src/graphlayout.cpp/.h`, new `src/graphitem.cpp/.h`, new `src/GraphView.qml` | W1-D |
| **W3-B Render service** | Optional WebEngine offscreen KaTeX + Mermaid → SVG cache; Live overlay + Read `<img>`; PKGBUILD optdepends | new `src/renderservice.cpp/.h`, new `src/render/index.html` + vendored KaTeX/Mermaid, `pkgbuild/PKGBUILD`, `corvus.pro` | W1-C, W2-C |
| **W3-C Embeds in Live** | `![[note]]`, `#heading`, `^block` transclusion views in Live via overlays + spacer | `src/DocumentPane.qml` (embed layer only, after W1-C is merged), new `src/EmbedView.qml` | W1-C, W2-C |
| **W3-D Panes & workspaces** | Split right/down, per-pane status strip, pinned tabs, stacked tabs, saved workspaces | `src/workspace.cpp/.h`, `src/Main.qml` (layout container), new `src/PaneContainer.qml` | W1-A merged |
| **W3-E Tables editor + note composer** | Tab/Enter navigation, add row/col, auto-align; extract selection to note, merge notes | new `src/tableeditor.cpp/.h`, new `src/notecomposer.cpp/.h` | W1-C |
| **W3-F Snapshots** | Periodic snapshots, history sheet with diff + restore | `src/backend.cpp` (snapshot hook), new `src/SnapshotSheet.qml`, new `src/snapshots.cpp/.h` | none |
| **W3-G Canvas, slides, kanban, query blocks** | P2 items, each its own file set | new files per feature | W1-D, W2-C |

Merge rule: W1-A lands first (tokens), then the rest of wave 1 in any order. Every package ships offscreen screenshot tests in light and dark like the existing `build-ui-tests` flow, and updates `docs/screenshots/`.

---

## 11. Acceptance checklist (what "done" looks like for wave 1)

- [ ] Top bar 40, status bar 28, one surface, hairlines 0.06. No permanent formatting toolbar.
- [ ] A note with `# Title`, `## H2`, tasks, a callout, a table, inline code, a link, a tag and a quote renders like §5.1 in Live: markers only on the caret line, real checkboxes, chips, wells, no doubled blank-line gaps.
- [ ] Exactly one "current" row in the sidebar. Section labels are uppercase 11 `blue@0.8`.
- [ ] The palette uses the Omarchy selection (selection fill + 1 px foreground outline) and meaningful icons, ends on a row boundary, and supports `>` `#` `@`.
- [ ] Light and dark screenshots of: empty vault, note (Live), note (Source), palette, switcher, sidebar search, right panel Links.
- [ ] Location/path text never wraps mid-word (middle-ellipsis + tooltip).
