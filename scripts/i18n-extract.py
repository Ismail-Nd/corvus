#!/usr/bin/env python3
"""Write src/i18n/en.json from every qsTr("...") and tr("...") in the sources.

en.json lists each string the interface translates, so translators have one
file to work from and the catalog test can tell when a string is missing.
English text maps to itself, except counted strings (with %n or %Ln), which
carry their "one" and "other" forms. Existing plural forms are kept.

    scripts/i18n-extract.py          # rewrite src/i18n/en.json
    scripts/i18n-extract.py --check  # exit 1 if it is out of date
"""
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
CATALOG = SRC / "i18n" / "en.json"
SOURCES = ("*.qml", "*.js", "*.cpp", "*.h")


def literal(code, i):
    """The text of the string literal starting at code[i], and the index after it."""
    quote, i, text = code[i], i + 1, []
    while i < len(code) and code[i] != quote:
        if code[i] == "\\" and i + 1 < len(code):
            i += 1
            escaped = code[i]
            digits = 4 if escaped == "u" else 2 if escaped == "x" else 0
            try:
                unit = int(code[i + 1:i + 1 + digits], 16) if digits else None
            except ValueError:
                unit = None
            if unit is not None:
                text.append(chr(unit))
                i += digits
            else:
                text.append({"n": "\n", "t": "\t"}.get(escaped, escaped))
        else:
            text.append(code[i])
        i += 1
    return "".join(text), i + 1


def translatables(code):
    """Each literal handed to qsTr() or tr(), walking the code a token at a
    time so strings never hide comments or the other way round, and C++'s
    adjacent literals join, as the catalog test reads them."""
    i = 0
    while i < len(code):
        c = code[i]
        if code.startswith("//", i):
            i = code.find("\n", i)
            if i < 0:
                return
        elif code.startswith("/*", i):
            i = code.find("*/", i + 2)
            if i < 0:
                return
            i += 2
        elif c in "\"'":
            _, i = literal(code, i)
        elif c.isalpha() or c == "_":
            start = i
            while i < len(code) and (code[i].isalnum() or code[i] == "_"):
                i += 1
            word = code[start:i]
            while i < len(code) and code[i].isspace():
                i += 1
            if word not in ("qsTr", "tr") or i >= len(code) or code[i] != "(":
                continue
            i += 1
            while i < len(code) and code[i].isspace():
                i += 1
            if i >= len(code) or code[i] not in "\"'":
                continue
            text, i = literal(code, i)
            while True:
                while i < len(code) and code[i].isspace():
                    i += 1
                if i >= len(code) or code[i] != '"':
                    break
                part, i = literal(code, i)
                text += part
            yield text
        else:
            i += 1


def strings():
    found = set()
    for pattern in SOURCES:
        for path in sorted(SRC.glob(pattern)):
            found.update(translatables(path.read_text(encoding="utf-8")))
    return found


def build(existing):
    catalog = {}
    for text in sorted(strings(), key=lambda t: (t.lower(), t)):
        if "%n" in text or "%Ln" in text:
            previous = existing.get(text)
            catalog[text] = previous if isinstance(previous, dict) else {"one": text, "other": text}
        else:
            catalog[text] = text
    return catalog


def main():
    existing = json.loads(CATALOG.read_text(encoding="utf-8")) if CATALOG.exists() else {}
    catalog = build(existing)
    text = json.dumps(catalog, ensure_ascii=False, indent=2) + "\n"
    if "--check" in sys.argv:
        current = CATALOG.read_text(encoding="utf-8") if CATALOG.exists() else ""
        if current != text:
            print("src/i18n/en.json is out of date; run scripts/i18n-extract.py", file=sys.stderr)
            return 1
        return 0
    CATALOG.write_text(text, encoding="utf-8")
    print(f"{len(catalog)} strings in {CATALOG.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
