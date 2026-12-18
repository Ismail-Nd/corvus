# Local maths and diagram rendering

The vendored files are unmodified npm distribution files. To refresh them,
use `npm pack katex@0.16.47` (dist/katex.min.js, dist/katex.min.css and
dist/fonts/*.woff2) and `npm pack mermaid@11.17.2` (dist/mermaid.min.js).
Both MIT licences are included here. Chromium uses the WOFF2 fonts.

`qmake6 -query` and `pacman -Q` on the Arch development host show Qt 6.12,
Qt SVG and Qt WebEngine 6.140. A QJSEngine alone has no browser DOM or
font layout, both of which Mermaid uses. KaTeX emits HTML and Mermaid
uses CSS, markers and sometimes HTML labels which Qt SVG cannot reproduce
directly. The helper prints the laid-out content in memory and pipes it
through Poppler's pdftocairo, giving Qt portable vector paths with embedded
glyph outlines. There is no network access or remote script dependency.

qmake builds corvus-render next to the editor if the WebEngineCore module
is present. Use `CONFIG+=no_webengine` to omit it. Install the two binaries
together. Only the helper links WebEngine. Without the helper, its runtime
libraries or pdftocairo, the editor shows the original snippets as code.
