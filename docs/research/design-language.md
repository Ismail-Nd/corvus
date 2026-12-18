# Design language: the Monodrive / Monocode family, for Qt Quick

This is the design system both Omarchy Qt Quick apps (Omaplay, Corvus) should follow so they look like they belong with **Monodrive** (Rust + GPUI file manager, `donnes/monodrive`) and **Monocode Native** (Rust + GPUI "GUI for your coding agents", `hardbeat920/monocode`, the `crates/monocode-gpui` crate; the user's `~/Applications/MonocodeNative.AppImage` is this project's Native preview).

Sources, read from code, not guessed:

- Monodrive `DESIGN.md` (the authoritative spec, 324 lines), `crates/monodrive/src/theme.rs` (tokens and primitives), `motion.rs`, `palettes.rs` (how the Omarchy theme maps in), `monodrive-core/src/omarchy.rs` (reads `colors.toml`, Hyprland `decoration:rounding`, fontconfig font), `assets/icons/*.svg`.
- Monocode `crates/monocode-gpui/src/theme.rs`, `markdown.rs`, `notes.rs`, and the web app's `src/styles/index.css` (the two front ends share tokens).
- Screenshots: `public/monodrive-omarchy-*-columns.webp`, `public/monodrive-macos-*.webp`, Monocode `docs/screenshot.jpg`.

Monodrive's own design doc explicitly says its sidebar motion copies Monocode's, its light-theme opacity rule copies Monocode's, and both use the same "content ink at a fixed alpha" color model. They are one family; Monodrive's spec is the more rigorous one, so it is the base here and Monocode fills gaps (prose typography, tabs, notes).

---

## 1. The idea in five lines

1. **One ink, many alphas.** Every grey is the theme's foreground at a fixed alpha over the background. No hand-picked greys, ever.
2. **Three radii and a pill.** Row 8, card 14, thumb 4, controls fully round. *On Omarchy everything inside the window clamps to `min(theme.radius, 4)`.*
3. **Small, fixed sizes.** Text 11/12/13/14 (+22 once). Buttons 24, fields 28, rows 28/32/40, bars 40/28. Never a one-off.
4. **Two elevations only.** Popover and Sheet. Nothing else casts a shadow.
5. **Stillness.** Hover, selection, menus, navigation never animate. Only sheets, toasts and the sidebar move, briefly, on a quintic ease-out.

---

## 2. Extracted tokens

### 2.1 Color model

Monodrive `theme.rs`:

```
content(alpha) = theme.ink.opacity(alpha)        // the only way to make a grey
accent()       = theme accent
selection()    = accent, or on the Omarchy preset the theme's `selection` color
on_accent()    = black or white by WCAG luminance (L > 0.179 → black)
```

Monocode `index.css` does the same with `color-mix(in srgb, var(--color-content) N%, transparent)`.

#### Ink alpha scale (Monodrive DESIGN.md "Color")

| Alpha | Use |
|---|---|
| 1.00 | Primary text, hovered/selected icon |
| 0.65 | Muted text. **The lowest alpha text may use** (≈4.5:1 on both themes) |
| 0.55 | Icons at rest, meter fills (3:1) |
| 0.30 | Disabled text and icons only |
| 0.20 | Pressed fill, switch-off track |
| 0.14 | Hovered button, selected row (keys elsewhere), progress track, active tab pill |
| 0.12 | Outline of fields and floating surfaces, separators |
| 0.08 | Button at rest, hovered row, key-cap fill |
| 0.06 | Hairlines between regions, Settings rows |
| 0.03 | List stripes, Settings plates |

Monocode's equivalents (dark / light): stroke 7%, selection-subtle 8/5%, selection 10/6%, selection-strong 12/7%, selection-hover 15/10%, selection-emphasis 20/14%. Light mode uses *gentler* fills. Adopt: in light themes multiply fill alphas (not text alphas) by ~0.7.

#### Surfaces

| Token | Monodrive default (dark) | Light | Omarchy preset |
|---|---|---|---|
| shell (window/sidebar) | hsl(240, 0%, 9%) = `#171717` (glass at 0.85 on macOS) | hsl(·,·,97%) = `#f7f7f7` | `background`, opaque |
| pane (content) | shell.l × 0.45 ≈ `#0a0a0a` | `#ffffff` | **= shell** ("one surface throughout") |
| card_fill | shell.l + 0.03 | white | background + 3% L |
| floating (menu/popover) | shell at 0.6 + 24px backdrop blur (macOS only) | opaque pane | **opaque shell** (Linux never blurs) |
| scrim behind sheets | black 0.30 | black 0.15 | same |
| well (code bg) | black 0.20 | black 0.04 | same |
| knob | white | white | white |
| raised segment | content 0.20 | white | content 0.20 |

Monocode defaults: chat `#141414`, text `#ebebeb`, muted `#969696`, accent `#4da3f5` (same accent as Monodrive). Monocode inset panel dark `#0d0d0d`/`#060606`, light `#f5f5f5`/`#ffffff`.

#### Status colors (fixed, tuned for contrast; not from theme)

| Token | Dark | Light |
|---|---|---|
| danger (ink) | `#ff453a` | `#dc2626` |
| danger_fill (destructive bg) | `#dc2626` | `#dc2626` |
| on_danger | white | white |
| success | `#10b981` | `#059669` |
| tints: blue / cyan / green / orange / purple / pink / indigo / yellow | `#60a5fa` `#22d3ee` `#4ade80` `#f0954f` `#b18cf2` `#f07ab0` `#818cf8` `#facc15` | `#2563eb` `#0e7490` `#15803d` `#c2620e` `#8250df` `#c4307e` `#4f46e5` `#a16207` |

On Omarchy, prefer the theme's palette over these for tints (see §3 mapping), but keep danger/success semantic.

#### How Monodrive maps Omarchy `colors.toml` (palettes.rs `omarchy_palette`)

| Monodrive role | colors.toml key (fallback) |
|---|---|
| surface (shell = pane) | `background` |
| content ink | `foreground` |
| accent | `accent` |
| selection fill | `selection` (fallback `background`) |
| light/dark | `mode`, else background luminance (299R+587G+114B > 127 500) |
| keyword / callable / string / type | `magenta` / `blue` / `green` / `cyan` |
| tag / number / comment / property | `red` / `orange`(`yellow`) / `muted` / `bright_blue`(`blue`) |
| meta / invalid / heading | `yellow` / `bright_red`(`red`) / `bright_magenta`(`magenta`) |
| corners | `hyprctl getoption decoration:rounding` (here: **12**) |
| font | fontconfig desktop font (here: **JetBrainsMono Nerd Font**) |

### 2.2 The Omarchy preset (what changes on Linux/Omarchy)

From DESIGN.md "Shape" + `theme.rs`. **This is the look in the user's screenshots and the one our Qt apps should wear.**

- Window corners = Hyprland rounding. **Everything inside** (cards, menus, rows, pills, buttons, fields) = `min(radius, 4)`. Thumbnails/checkbox boxes = `min(radius, 2)`. True circles (icon-button hovers, dots, knobs) stay round. A square-cornered desktop (radius 0) gets square everything.
- Text in the **desktop font** (monospace on this machine). Code font = same/mono.
- One opaque surface: pane = shell = `background`. No glass.
- **Selection with keys = `selection` color fill + 1 px `foreground` outline** (left/right always; top/bottom at the ends of a block of selected rows). Text stays `foreground` (not on_accent).
- **Sidebar "you are here"**: 0.14 fill + accent mark along the row's edge.
- **Section labels**: UPPERCASE, 11 px, medium, in theme `blue` at 0.8 (instead of sentence-case 12 px at 0.65).
- Sidebar icons: theme color for their kind at 1.0 selected / 0.8 at rest; hidden/unavailable rows at content 0.3.
- Floating surfaces opaque (`background`), 1 px content-0.12 border, the Popover shadow.

### 2.3 Typography

| Size px | Monodrive const | Use |
|---|---|---|
| 11 | TEXT_CAPTION | Shortcuts, captions, descriptions under a label, key caps, Omarchy section labels |
| 12 | TEXT_SMALL | Buttons, section labels, column titles, messages, tooltips, path bar |
| 13 | TEXT_BODY | Rows, body copy, Settings labels, menu rows |
| 14 | TEXT_TITLE | Sidebar rows, card titles, typed fields, inspector name |
| 22 | TEXT_DISPLAY | The one big figure (semibold) |

Weights: regular default; **medium** for section labels, sidebar rows, primary buttons, selected items; **semibold** for the current location title and group headings. Never bold in chrome.

Fonts: system UI font (`.SystemUIFont`; on Omarchy the desktop font). Mono = Menlo / desktop mono, only for code, paths in code boxes, tool names, matching lines.

Monocode prose (markdown.rs, the reading surface): body **14 px / 24 px line**; H1 22/30, H2 18/27, H3+ 16/27, all semibold; inline code 0.8 em on a 24 px-tall chip, 6 px side padding; code blocks 12 px / 20 px, line numbers 10 px in a 24 px gutter; tables 12/18 px with 10 px cell padding, min column 160 px, 10 px outer radius; rule = 1 px at content 0.1. Reading column max **832 px** with 23 px side padding. Web app: `--code-font-size: 12.5px`, label line-height 1.4.

Line-heights for chrome (derived; GPUI uses font metrics): caption 14, small 16, body 18, title 20. In QML set `lineHeightMode: Text.FixedHeight` only for multi-line prose; single-line chrome text should be vertically centered in its fixed-height row.

### 2.4 Spacing, sizes, radii

Spacing scale: **2, 4, 6, 8, 12, 16, 24**. Nothing else.

| Constant | px | Meaning |
|---|---|---|
| ROW_GAP | 2 | Gap under each stacked highlightable row (belongs to the row above; hit area includes it) |
| CRUMB_INSET | 4 | Breadcrumb side padding |
| CARD_INSET | 6 | Rows sit 6 px inside a card's outer edge on every side (concentric corners: 14 − 6 = 8) |
| CARD_PADDING | 5 | CARD_INSET minus the 1 px border |
| CARD_TEXT_PADDING | 13 (≈14 from outer edge) | Non-row text in a card starts where row text starts |
| PANE_INSET | 16 | Text/controls in pane top/bottom bars sit 16 px from pane edges |

| Element | Height px |
|---|---|
| Title bar / top bar, sheet header, sidebar foot, Trash/Recents bars | **40** |
| Monocode pane header | 36 |
| Path bar (status bar), column titles | **28** |
| Toast | 36 |
| Text button | **24** (12 side padding; ghost 8) |
| Icon button | **24** circle, 14 icon; inside a row **20** circle, 12 icon |
| Outlined text field | **28** |
| Menu / picker / popover row | **28**, or **40** with subtitle |
| Sidebar row | **32**, or 40 with capacity bar/subtitle |
| File row (user setting) | 24 / **28** / 34 |
| Tab pill (Monodrive) | 24, 180 wide, shrinks to 96 |
| Tab plate (Monocode) | 27, title text 13 px, max 224 wide |
| Settings row | ≥ 44 |
| Sheet footer with key hints | 32 |
| Key cap | 16 (min width 16, 4 side padding, 11 px text) |
| Section label line | 28, 8 px top margin, 8 px side padding |
| Switch | 34 × 20, knob 16 at 2 px inset |
| Checkbox | 14 box, 12 check icon |
| Progress bar | 4 |
| Column (Finder column view) | 220, last ≥ 280 |
| Inspector panel | 260 |

| Width | px |
|---|---|
| Sidebar | default **240**, range **160–400** |
| Monocode notes list | default 280, resizable, double-click resets |
| Popovers | 240 (token menu), 280, 320 (activity), 360 (search menu, updates), 420 (path completions) |
| Split divider stops | 240 from each side |

| Radius | Default (macOS) | Omarchy preset |
|---|---|---|
| Window | 14 | Hyprland rounding (12 here) |
| Card: sheets, popovers, menus, toasts, content pane, plates, code boxes | 14 | min(r, 4) |
| Row: list/menu/sidebar rows, every highlight | 8 | min(r, 4) |
| Thumb: thumbnails, swatches, checkbox boxes | 4 | min(r, 2) |
| Pill: buttons, fields, segmented, chips, badges, progress | full | min(r, 4) |
| Icon button | circle | circle |
| Marquee | 0 | 0 |

Borders: always **1 px**. Field outline content 0.12 → accent with keys → danger when invalid. Floating surfaces content 0.12. Region hairlines content 0.06 (Monocode 0.07). Drop target 2 px accent *inside* the edge. Focus ring **2.5 px accent outside** the shape.

### 2.5 States

| State | Look |
|---|---|
| Hover | Filled button 0.08 → 0.14 (accent/red buttons → opacity 0.9). Bare control gains 0.08 fill. Rows gain 0.08. Icon ink 0.55 → 1.0. |
| Pressed | Buttons only: 0.20 fill, or opacity 0.8 |
| Keyboard focus | 2.5 px accent ring outside; fields show an accent outline. Every Tab stop shows one. |
| Selected, keys here | Accent fill + on_accent ink. **Omarchy: `selection` fill + 1 px foreground outline, foreground ink** |
| Selected, keys elsewhere | 0.14 fill, primary ink |
| You are here (sidebar/settings page) | 0.14 fill, primary ink (+ accent edge mark on Omarchy) |
| Disabled | 0.30 ink, no hover, no pointer cursor; still says what it does |
| Destructive | Filled red only for the final irreversible confirm. "Caution" = danger at 0.14 fill, danger text (hover 0.22, press 0.30) for the button leading there |

### 2.6 Elevation (the only two shadows)

| Level | Shadow | Use |
|---|---|---|
| Popover | y 8, blur 24, spread −4, black 0.25 | menus, popovers, toasts, tooltips, drag pill |
| Sheet | y 16, blur 40, spread −8, black 0.30, over scrim | dialogs/sheets, command palette |
| (knob) | y 1 blur 3 black 0.3 + 0.5 spread black 0.1 | switch/slider knob only |
| (raised) | y 1 blur 2 black 0.15 | selected segment only |

Monocode light-mode composer: y 1 blur 2 black 0.04 + y 6 blur 20 spread −4 black 0.07.

### 2.7 Motion (motion.rs)

| Name | Value | For |
|---|---|---|
| ENTER | 200 ms, ease-out quintic `cubic-bezier(0.22, 1, 0.36, 1)` | sheet/toast appearing (fade + rise 8 px) |
| EXIT | 150 ms, same curve | leaving (fade + sink 4 px) |
| PULSE | 150 ms linear | drop-target dip before spring-open |
| RISE | 8 px | rise distance |
| Slide | critically damped spring, ω = 34 opening / 40 closing; looks done ~130 ms, settled ~280 ms, no overshoot, reversible mid-flight | sidebar open/close |
| Monocode | reorder 160 ms, tab close 200 ms, feedback 120 ms; tab ease `cubic-bezier(0.3333, 0.6667, 0.6667, 1)`; theme colour tween 360 ms | |

Rules: never animate hover, press, selection, navigation, list changes, menus or the command palette. Animate only opacity and offset, never width/height/padding (except the sidebar edge). Nothing eases in. No continuous animation (no spinners that run forever except real progress). Honour reduced motion (Qt: no system flag on Linux; add a setting).

### 2.8 Icons

- Hugeicons-style **stroke** icons, 24 × 24 viewBox, **stroke-width 1.75**, round caps and joins, no fills, tinted by text colour (SVGs are drawn white and recoloured).
- Sizes: **12** inside small controls/rows (chevrons, row icon buttons), **14** in chrome and fields, **16** in list rows/sidebar.
- At rest content 0.55, hover/selected 1.0, disabled 0.3.
- Every icon-only button has a tooltip: title-case name, optional key in parens: `Close (Esc)`. Tooltip = Popover surface, 8 px h-padding, 4 px v-padding, 12 px text, 4 px from the button, above (below in the top bar).
- Chevrons are 12 px: submenu, page-opening rows, section fold, breadcrumb separator (1 px padding each side).
- QML: use the `lucide`/Hugeicons SVGs from Monodrive's `assets/icons` style (or Lucide at stroke 1.75) in an `Image` + `MultiEffect`/`ColorOverlay` colorization, `sourceSize` set to 2× for crispness.

### 2.9 Other components (from DESIGN.md)

- **Scrollbars**: Monocode hides native scrollbars app-wide; only editor/terminal get custom thin overlay ones. → QML: `ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }` styled as a 6 px overlay, content 0.2 handle (0.35 hover), no track, fades out when idle. No arrows.
- **Menus / context menus**: Popover surface, rows 28 px inset 6 px (CARD_INSET), 2 px row gap, 16 px lead column for check/icon (keep it for every row if any row has one), shortcut right-aligned in caption 0.65, submenu 12 px chevron instead of shortcut, opens on hover instantly, overlaps parent by 2 px, closes 200 ms after the pointer settles elsewhere. Destructive rows: danger text; highlighted → danger_fill + white.
- **Command palette / quick sheets**: Sheet elevation over scrim. Header is a **bare field with no outline** (Spotlight style) in a 40 px header. Rows 28/40. 32 px footer under a 0.06 hairline listing keys: each key in a 16 px pill cap at 0.08, then its meaning in caption at 0.65. Rows that open a sub-page end in a 12 px chevron; the page name becomes a back button in the header; Esc / ← (empty query) goes back.
- **Toasts**: 36 px, Popover surface, sit above the status bar, rise in 200 ms, sink out 150 ms. Past tense ("Renamed to "Notes""), offer Undo when possible. A new toast replaces the words of the current one without re-animating.
- **Empty / error states**: centered in the pane: title in TEXT_TITLE, one line why in 0.65, then buttons. Simple muted lines: `Empty folder` at 0.65. No illustrations, no apology.
- **Copy rules**: sentence case for sentences/labels/errors; title case for commands. Errors in one line, no apology. No hint text that repeats what a disabled control already shows.
- **Top bar discipline**: the 40 px bar says *where you are* (back/forward, current title semibold, tabs, at most one or two actions). Status goes in the bottom 28 px bar, never in the top bar.
- **Status bar (path bar)**: 28 px, 16 px insets, crumbs left (12 px small text, current one semibold, 12 px chevrons), status right `1 of 7 selected · 49.6 GB free` in small 0.65.

---

## 3. QML-ready tokens

Assumes a C++ `Theme` singleton exposing Omarchy colours (Omaplay already has `Theme.background/foreground/accent/accentForeground/colors/light/radius`; Corvus exposes `themeBackground/Foreground/Accent/Selection`). Wrap them like this:

```qml
// Tokens.qml  — pragma Singleton
pragma Singleton
import QtQuick

QtObject {
    id: t
    // ---- inputs from the Omarchy theme ----
    readonly property color bg:        Theme.background
    readonly property color fg:        Theme.foreground
    readonly property color accent:    Theme.accent
    readonly property color selectionColor: Theme.colors["selection"] !== undefined ? Theme.colors["selection"] : bg
    readonly property bool  light:     Theme.light
    readonly property int   hyprRadius: Theme.radius            // decoration:rounding

    // ---- ink: the ONLY way to make a grey ----
    function ink(a)    { return Qt.rgba(fg.r, fg.g, fg.b, a) }
    function solid(a)  { return Qt.tint(bg, ink(a)) }           // opaque mix, for surfaces that must not show through
    function fill(a)   { return ink(light ? a * 0.7 : a) }      // gentler fills in light mode (Monocode rule)

    readonly property color text:       ink(1.0)
    readonly property color textMuted:  ink(0.65)   // floor for any readable text
    readonly property color iconRest:   ink(0.55)
    readonly property color disabled:   ink(0.30)
    readonly property color pressed:    fill(0.20)
    readonly property color hoverStrong: fill(0.14) // hovered button, selected-unfocused row, active tab
    readonly property color outline:    ink(0.12)   // fields, floating borders, separators
    readonly property color rest:       fill(0.08)  // button at rest, hovered row, key cap
    readonly property color hairline:   ink(0.06)   // between regions
    readonly property color stripe:     ink(0.03)

    // ---- surfaces (Omarchy preset: one opaque surface) ----
    readonly property color shell:      bg
    readonly property color pane:       bg
    readonly property color card:       light ? Qt.tint(bg, Qt.rgba(1, 1, 1, 0.6)) : solid(0.03)
    readonly property color floating:   bg                       // opaque; Linux never blurs
    readonly property color well:       Qt.rgba(0, 0, 0, light ? 0.04 : 0.20)
    readonly property color scrim:      Qt.rgba(0, 0, 0, light ? 0.15 : 0.30)
    readonly property color knob:       "white"
    readonly property color raised:     light ? "white" : ink(0.20)

    // ---- semantic ----
    readonly property color onAccent:   luminance(accent) > 0.179 ? "black" : "white"
    readonly property color selected:   selectionColor           // keys-here selection fill (Omarchy)
    readonly property color onSelected: text
    readonly property color danger:     light ? "#dc2626" : "#ff453a"
    readonly property color dangerFill: "#dc2626"
    readonly property color success:    light ? "#059669" : "#10b981"
    readonly property color sectionLabel: Qt.rgba(blue.r, blue.g, blue.b, 0.8)
    readonly property color blue:    Theme.colors["blue"]    || "#60a5fa"
    readonly property color green:   Theme.colors["green"]   || "#4ade80"
    readonly property color red:     Theme.colors["red"]     || "#ff453a"
    readonly property color yellow:  Theme.colors["yellow"]  || "#facc15"
    readonly property color magenta: Theme.colors["magenta"] || "#b18cf2"
    readonly property color cyan:    Theme.colors["cyan"]    || "#22d3ee"
    readonly property color orange:  Theme.colors["orange"]  || yellow

    function luminance(c) {
        function lin(v) { return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
        return 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b)
    }

    // ---- shape ----
    readonly property int radiusWindow: hyprRadius
    readonly property int radiusCard:   Math.min(hyprRadius, 4)   // 14 off-Omarchy
    readonly property int radiusRow:    Math.min(hyprRadius, 4)   // 8 off-Omarchy
    readonly property int radiusThumb:  Math.min(hyprRadius, 2)   // 4 off-Omarchy
    function pill(h) { return Math.min(hyprRadius, 4) }           // h/2 off-Omarchy
    readonly property int border: 1
    readonly property real focusRing: 2.5

    // ---- type ----
    readonly property string fontFamily: Qt.application.font.family   // desktop font via fontconfig
    readonly property string monoFamily: "monospace"
    readonly property int caption: 11
    readonly property int small:   12
    readonly property int body:    13
    readonly property int title:   14
    readonly property int display: 22
    readonly property int wRegular: Font.Normal
    readonly property int wMedium:  Font.Medium
    readonly property int wSemi:    Font.DemiBold

    // ---- spacing ----
    readonly property int s2: 2;  readonly property int s4: 4;  readonly property int s6: 6
    readonly property int s8: 8;  readonly property int s12: 12; readonly property int s16: 16
    readonly property int s24: 24
    readonly property int rowGap: 2
    readonly property int cardInset: 6
    readonly property int cardTextPad: 14
    readonly property int paneInset: 16

    // ---- sizes ----
    readonly property int titleBar: 40
    readonly property int statusBar: 28
    readonly property int toastH: 36
    readonly property int buttonH: 24
    readonly property int iconButton: 24
    readonly property int rowIconButton: 20
    readonly property int fieldH: 28
    readonly property int rowH: 28
    readonly property int rowTallH: 40
    readonly property int sidebarRowH: 32
    readonly property int sidebarW: 240
    readonly property int sidebarMin: 160
    readonly property int sidebarMax: 400
    readonly property int keyCapH: 16
    readonly property int footerH: 32
    readonly property int iconSm: 12
    readonly property int iconMd: 14
    readonly property int iconLg: 16

    // ---- elevation (use MultiEffect shadow) ----
    readonly property var shadowPopover: ({ y: 8,  blur: 24, spread: -4, opacity: 0.25 })
    readonly property var shadowSheet:   ({ y: 16, blur: 40, spread: -8, opacity: 0.30 })

    // ---- motion ----
    readonly property int enterMs: 200
    readonly property int exitMs:  150
    readonly property int pulseMs: 150
    readonly property int rise:    8
    // Easing.Bezier with [0.22,1, 0.36,1, 1,1]  (quintic ease-out). Easing.OutQuint is an acceptable stand-in.
    readonly property var easeOut: [0.22, 1.0, 0.36, 1.0, 1.0, 1.0]
    property bool reduceMotion: false
}
```

Notes for implementers:
- `Qt.tint(base, overlay)` composites `overlay` (with its alpha) over `base` → an opaque colour. Use it when a translucent fill would stack badly (overlapping rows, popovers over content).
- Off-Omarchy fallback (if `Theme.radius` is unavailable): radiusCard 14, radiusRow 8, radiusThumb 4, pill = height/2.
- Animations in QML: `NumberAnimation { duration: Tokens.enterMs; easing.type: Easing.Bezier; easing.bezierCurve: Tokens.easeOut }`. Sidebar: `SpringAnimation { spring: 5; damping: 1.0; epsilon: 0.25 }` or a 220 ms OutQuint as an approximation; must be reversible mid-flight (`Behavior` on x/width does this).
- Hover states: no `Behavior on color`. Instant.

---

## 4. Component recipes (exact)

All dimensions in px. "ink(x)" = foreground at alpha x.

### Sidebar
- Width 240 (160–400, drag edge, double-click resets). Same `bg` as pane on Omarchy, separated by a 1 px `ink(0.06)` hairline (or no line + 8 px gap with the pane as a card off-Omarchy).
- Top: 40 px area aligned with the title bar (search field or app title).
- Section label: 28 px line, 8 px top margin, 8 px side padding; Omarchy: UPPERCASE 11 px medium `blue@0.8`, letter-spacing ~0.5; trailing "Edit" ghost text 11 px 0.65 at right; fold chevron 12 px after the label.
- **Sidebar row**: height 32 + 2 px gap below (hit area includes gap). Horizontal margin 8 from sidebar edges, internal padding 8. Icon 16 px at 0.55 (Omarchy: theme colour @0.8), 8 px gap, label 14 px medium (Monodrive TEXT_TITLE). Trailing: count/caption 11 px 0.65 or a 20 px row icon button that appears on hover. Radius `radiusRow`.
  - hover: `ink(0.08)` fill. current: `ink(0.14)` fill, icon 1.0, + on Omarchy a 2 px accent bar flush with the row's left edge (full row height, radius 1).
- Foot: 40 px, icon buttons (24 circle) at 16 px inset.

### Toolbar / title bar (40)
- Content 16 px from edges, items vertically centered, 4 px between icon buttons, 8–12 px between groups.
- Left: sidebar toggle, back/forward icon buttons; then current title 13–14 px **semibold**.
- Right: at most 2–3 icon buttons; window controls on Linux (min/max/close as 24 px icon buttons with 12–14 px glyphs, as in Monodrive's Omarchy shot).
- Whole empty area is a window drag region; keep ≥ 24 px of it free.

### Icon button
- 24 × 24 circle; icon 14 px at 0.55; hover fill `ink(0.08)`, icon → 1.0; pressed `ink(0.14)`; disabled icon 0.3 no hover. Tooltip mandatory.
- In a row: 20 × 20, icon 12, hover `ink(0.14)`, pressed `ink(0.20)`.

### Text button (24 high)
| Look | Fill | Text | Hover | Press |
|---|---|---|---|---|
| Secondary | ink 0.08 | ink 1, 12 px regular | 0.14 | 0.20 |
| Primary | accent | onAccent, 12 px **medium** | opacity 0.9 | 0.8 |
| Ghost | none (8 px padding) | 0.65 | 0.08 fill, text 1.0 | 0.14 |
| Caution | danger @0.14 | danger | @0.22 | @0.30 |
| Destructive | dangerFill | white medium | 0.9 | 0.8 |
| Disabled | 0.08 | 0.30 | – | – |
Side padding 12, radius pill. Icon+label gap 4. Buttons sit at the end of a card, primary last.

### Segmented control
- Track: height 24 (28 when standing alone in a toolbar), fill `ink(0.08)`, radius pill, 2 px inner padding.
- Segments: height 20, padding 10–12, text 12 px; selected segment fill `raised` (ink 0.20 dark / white light) with the raised shadow (y1 blur2 black 0.15) and medium weight; unselected text 0.65, hover text 1.0. No animation of the thumb (or ≤ 120 ms if it must move).
- Alternative (Monodrive tabs/options): independent 24 px pills, active one `ink(0.14)` + semibold, others none + 0.65.

### Slider (derive from switch/progress primitives)
- Track 4 px, radius pill, `ink(0.14)`; filled part accent (or `ink(0.55)` for neutral meters like volume when accent would shout).
- Knob 16 px white circle, knob shadow; on hover/drag knob grows nothing (no scale animation) — show a value tooltip (Popover, 12 px) above while dragging.
- Hit area 24 px tall. Disabled: opacity 0.4.
- Seek bars in a media player: 4 px track that becomes 6 px on hover is acceptable only without animation; buffered range `ink(0.30)`.

### Switch
34 × 20 pill, off `ink(0.20)`, on accent, knob 16 white at 2 px inset (x 2 → 16), knob shadow. Disabled opacity 0.4.

### Checkbox
14 px box, radius `radiusThumb`; off: 1 px `ink(0.30)` border; on: accent fill + 12 px check in onAccent. Lives inside a ghost button with its label.

### Menu / context menu
- Popover surface: `floating` fill, 1 px `ink(0.12)` border, radius `radiusCard`, Popover shadow. Min width ~200, max ~320.
- Content inset 6 px (5 inside the border) all sides.
- Row 28, gap 2, radius `radiusRow`, padding 8, 8 px gap between columns: [16 px lead column: check or 14–16 icon] [label 13 px] [spacer] [shortcut 11 px 0.65 or 12 px chevron 0.55].
- Highlight (hover or keys): `selected` fill (Omarchy selection colour; else accent + onAccent). Separators: 1 px `ink(0.06)` with 4 px vertical margin, inset 8 px.
- Section heading inside menus: 11 px 0.65 (Omarchy: uppercase blue@0.8), 28 px.
- Appears instantly (no animation). Esc closes all; ← closes submenu.

### Popover
Same surface as menu. Width from the set {240, 280, 320, 360, 420}. Header text at 14 px from the edge (`cardTextPad`), title 14 px medium. Anchored 4–6 px from its trigger, flips at window edges with 8 px margin. Opens instantly.

### Tooltip
Popover surface, padding 8 × 4, 12 px, no wrap, 4 px from target, appears after the platform delay (~500 ms), no fade.

### Toast
- 36 px tall, Popover surface, radius `radiusCard`, padding 14 h, 13 px text, optional trailing ghost "Undo" button (24).
- Bottom-centered, 8 px above the status bar. Enter: opacity 0→1 + y +8→0 in 200 ms easeOut; exit: 1→0 + y 0→+4 in 150 ms. Auto-dismiss ~4 s; replacing text does not re-animate.

### Dialog / sheet
- Scrim black 0.30 (0.15 light), fades with the sheet.
- Sheet: floating fill, 1 px `ink(0.12)`, radius `radiusCard`, Sheet shadow. Width 400–520 for confirms, 640 for palettes.
- Header 40 (title 14 px semibold at 16 px inset) or for confirms: title 14 semibold + body 13 px 0.65, 16–24 px padding.
- Footer: buttons right-aligned, 8 px apart, primary last; ↩ = primary, Esc = cancel. Optional 32 px key-hint footer under a 0.06 hairline.
- Enter 200 ms (fade + rise 8), exit 150 ms.

### Command palette / quick switcher
Sheet 640 wide, top third of the window. 40 px header: 14 px search icon at 0.55 then a bare 14 px text field, no outline, placeholder 0.65. 1 px hairline. List of 28 px rows (40 with path subtitle), inset 6, gap 2, max ~10 visible; highlighted row `selected`. Right side of each row: shortcut key caps. 32 px footer: `↑↓ Navigate  ↩ Open  Esc Close` as 16 px caps (fill 0.08, 11 px 0.65) + 11 px 0.65 labels, 16 px from edges. No open animation besides the sheet's 200 ms (Monodrive keeps the palette still; fine to show instantly).

### List row (content list, e.g. playlist / notes list)
- 28 px default (24 compact, 34 roomy as a setting). Rows in a virtualized `ListView` touch (no gap) like Finder; stacked non-virtual lists use the 2 px gap.
- Padding 8–16 (first text aligned with the pane's 16 px inset). Icon 16, gap 8, title 13 px, secondary columns 12–13 px 0.65, right-aligned numbers with `font.features: {"tnum": 1}`.
- hover `ink(0.08)`; selected+focused `selected` + 1 px fg outline (Omarchy) / accent; selected unfocused `ink(0.14)`. Optional zebra `ink(0.03)`.
- Two-line row: 40 px, title 13 px + subtitle 11–12 px 0.65, lines 16 px each.
- Row actions appear on hover as 20 px row icon buttons, taking no space when hidden (absolute-positioned) so nothing shifts.

### Search field
- Outlined variant (in sidebar/toolbar): 28 px, radius pill, 1 px `ink(0.12)` border, transparent fill (or `ink(0.03)`), 14 px search icon at 0.55 with 8 px left padding, text 13–14 px, placeholder 0.65, trailing 11 px key hint cap (e.g. `Ctrl+F`) or a 20 px ✕ row icon button when non-empty. Focused: border accent (no glow, no ring added on top).
- Bare variant (palette header): no outline, 40 px row.
- Tokens/chips inside: 20 px pill at `ink(0.14)`, 12 px.

### Tab
- Monodrive: in the 40 px title bar, 24 px pills, 180 wide (min 96), active `ink(0.14)` fill + semibold, inactive no fill + 0.65 text, hover 0.08; hover shows a 20 px ✕ over the name's end. `+` icon button after the last.
- Monocode: tab plates 27 px tall, 13 px title, max 224 wide, optional 10–11 px second line in 0.65; active plate `ink(0.10)`.
- Tabs never animate on select; reorder may slide 160 ms.

### Status bar / path bar
28 px, 16 px insets, top hairline `ink(0.06)` (or none if the bar sits on the pane). Left: crumbs 12 px 0.65, current semibold 1.0, 12 px chevrons at 0.55 with 1 px padding. Right: status 12 px 0.65, tabular numbers. Toasts float above it.

### Progress / meters
4 px track `ink(0.14)` pill, fill accent. Ring progress for background jobs, 12–16 px, `ink(0.55)`.

### Key cap
16 px tall, min 16 wide, 4 px side padding, pill, `ink(0.08)` fill, 11 px regular 0.65. Use real glyphs: ⌃ ⇧ ↩ ⌫ Esc, or "Ctrl" on Linux.

### Empty state
Centered column: optional 32–48 px icon at 0.3, title 14 px medium, one line 13 px 0.65, then one or two text buttons. 8 px between lines, 16 px before buttons.

---

## 5. Do / don't

**Do**
- Make every grey `Tokens.ink(alpha)` from the 10-step scale. Muted text = 0.65, never lower.
- Snap every size to the tables: text 11/12/13/14, buttons 24, fields 28, rows 28/32/40, bars 40/28, spacing 2/4/6/8/12/16/24.
- Inset rows 6 px inside their card so corners are concentric; align card text at 14 px; align bar text at 16 px with the list's first text column.
- Keep a 2 px gap between stacked highlightable rows so hover and selection never merge.
- Use the desktop font and clamp radii to 4 inside the window on Omarchy; use `selection` + 1 px outline for focused selections; uppercase blue section labels.
- One hairline weight (1 px) at 0.06 between regions; 0.12 around floating things and fields.
- Put status in the bottom bar; keep the top bar for "where am I".
- Use exactly two shadows (Popover, Sheet).
- Show keyboard affordances: key caps in menus and palette footers; a visible focus ring on every Tab stop.
- Light themes: opaque surfaces, gentler fills.

**Don't**
- Don't invent radii (5, 6, 7, 10…) or text sizes (12.5…), or hand-tune a button height.
- Don't use faint text (0.35–0.5) for anything readable; don't use accent for errors; don't add local reds/greens.
- Don't animate hover, selection, menus, list updates, tab switches or the palette. Don't ease in. Don't scale-pop things. No infinite animations.
- Don't add gradients, glows, glass/blur, coloured panels, or drop shadows on ordinary cards.
- Don't use bold (700) in chrome; medium for emphasis, semibold for the one title.
- Don't crowd the title bar or put explanatory hint text next to disabled controls.
- Don't use filled/duotone icons or mixed stroke weights; don't ship an icon-only button without a tooltip.
- Don't add borders around every panel — regions separate by a single 0.06 hairline or by spacing.
- Don't shift layout on hover (reserve space or overlay row actions).

---

## 6. Quick visual reference (what the screenshots show)

- **Monodrive on Omarchy (Tokyo Night)**: one flat dark surface, window border from Hyprland; monospace desktop font everywhere at ~13–14 px; sidebar 240 with a 28 px outlined search field (`Ctrl+F` hint at the end), rows with 16 px outline icons; uppercase blue `FAVORITES` / `LOCATIONS` labels with right-aligned `Edit`; drive rows with 4 px capacity bars; columns separated by faint hairlines; selected-unfocused rows grey `0.14`, focused selection = selection colour + thin light outline; 28 px path bar with crumbs left and `1 of 8 selected, 207 KB · 212.71 GB free` right. Window controls are small 12–14 px glyphs top-right.
- **Monocode (macOS)**: 40 px title bar with tab plates (two-line titles 13/11 px), sessions sidebar with segmented "Sessions | Files" header, 28–36 px pane headers with ✕ at right, prose at 14/24, composer as a frosted 3% card with a row of 24 px pill chips (model, effort, mode) and a round primary send button, changes panel with coloured +/− counts. Very little chrome contrast; hierarchy from weight and alpha, not colour.
