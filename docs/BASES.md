# Bases

A base is a saved view of notes chosen and laid out by their properties: a
table or cards, filtered, sorted and grouped, with computed columns. Editing a
cell writes the note's front matter. Bases are `.base` files in the vault,
written in the same YAML shape Obsidian uses, so a vault reads the same in
both apps.

```yaml
filters:
  and:
    - file.hasTag("book")
    - 'status != "dropped"'
formulas:
  pages_left: pages - read
properties:
  status:
    displayName: Status
views:
  - type: table
    name: Reading
    order: [file.name, author, status, formula.pages_left]
    sort:
      - property: status
        direction: ASC
    groupBy:
      property: status
      direction: ASC
    limit: 100
  - type: cards
    name: Shelf
    image: cover
```

## How it is built

No library offers Bases as a whole, so the parts come from what Corvus already
ships:

| Part | Piece | Notes |
|---|---|---|
| Reading `.base` files | `src/baseyaml.cpp` | A small parser for the YAML subset bases use: block maps and lists, flow `[a, b]` and `{k: v}`, quoted and plain scalars, comments. No new dependency. |
| Choosing notes | `src/basequery.cpp` | Runs over the library's `NoteIndex` snapshot, which already has every note's properties, tags, links, folder and dates. |
| Filters and formulas | `QJSEngine` (Qt QML) | Obsidian's expression syntax is close to JavaScript. Each expression compiles once into a function and runs per note, with `file`, `note`, `formula` and helpers such as `today()`, `date()`, `if()` and `link()`. |
| Writing cells | `FrontmatterWriter::change` + `NotesLibrary::replaceInNote` | The same code as the property editor. A note open in a tab is edited in its editor, so the change joins its undo history. |
| Showing it | `BasePane.qml` | A new tab kind, `base`, beside `pdf` and `image` in `Workspace::referenceKind`. |

Expressions are evaluated on the GUI thread when the index or the `.base` file
changes, only for bases on screen. With the per-note cache that is about a
tenth of a second for 5000 notes. Moving it to a worker with its own engine
is the step to take if vaults grow well past that.

## Properties a base can use

- `file.name`, `file.basename`, `file.path`, `file.folder`, `file.ext`,
  `file.size`, `file.ctime`, `file.mtime`, `file.tags`, `file.links`
- `file.hasTag(...)`, `file.inFolder(...)`, `file.hasLink(...)`, `file.hasProperty(...)`
- `note.key`, or the bare `key` when the name is a valid identifier
- `formula.name` for a formula defined in the base
- Helpers: `today()`, `now()`, `date(text)`, `number(x)`, `if(cond, a, b)`,
  `link(path)`, `list(x)`, `min`, `max`, and the usual JavaScript operators and
  string and list methods (`contains` works on both).

Dates are JavaScript dates, so `due < today()` works. Subtracting two dates
gives milliseconds; `days(a - b)` turns that into whole days. A property a
note lacks is `null`, and JavaScript treats `null` as 0 in `<` and `>`, so
guard comparisons with the property itself: `due && due < today()`.

Editing a cell for a property no note has yet infers its type from what was
typed (`5` is a number, `true` a checkbox, `2026-01-05` a date), as the
property editor does.

## Phases

1. **Engine and table** (this change): YAML reader, query engine, a `.base` tab
   with a table, click a header to sort, edit a cell to write the front matter,
   a source view to edit the YAML, and a **New base** command. Tests for the
   parser, filters, formulas, sorting and cell writes.
2. **Editing views and summaries**: columns, sort, grouping, limit, filters,
   formulas, column names and views changed from the tab and written back to
   the `.base` file, plus a summary row (Sum, Average, Median, Min, Max,
   Range, Earliest, Latest, Count, Empty, Filled, Unique, Checked,
   Unchecked). Summaries cover every row the filters keep, beyond the limit.
   Writing a change rewrites the file in a fixed key order and drops its
   comments, as Obsidian does.
3. **Embeds**: a line that is only `![[Reading.base]]` (or
   `![[Reading.base#View]]` for one view) shows the base inside the note, and
   so does a ```` ```base ```` block holding the YAML itself. In an embed,
   `this` is the note that shows it, so `file.hasLink(this.file)` lists the
   notes that link here; in a base opened on its own, `this` is the `.base`
   file. A base written in a note is changed in the note's text, not from its
   card. In the live editor the card covers the block's lines, which show
   again when the caret comes in.
4. **Polish**: a point-and-click filter builder, a README section, Danish,
   and speed. Each note's JavaScript objects are built once and kept until
   the note, what its links reach or the property types change; dates are
   made in JavaScript, not as time-zone-aware `QDateTime`s. Over 5000 notes a
   base now takes about 0.2 s the first time and 0.1 s after (from about 1.1
   s and 0.9 s). A base that is not on screen (a background tab, a folded or
   hidden card) skips index changes and catches up when it shows again.
