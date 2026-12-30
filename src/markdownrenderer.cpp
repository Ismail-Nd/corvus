#include "markdownrenderer.h"
#include "noteslibrary.h"

#include <md4c-html.h>
#include <QAbstractTextDocumentLayout>
#include <QTextTable>
#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextBlock>
#include <QTextDocument>
#include <QUuid>

namespace {
using Match = QRegularExpressionMatch;

QString decode(QString text) {
    return text.replace("&quot;", "\"").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
}

QString blend(QColor base, QColor ink, double opacity) {
    return QColor::fromRgbF(base.redF() + (ink.redF() - base.redF()) * opacity,
                            base.greenF() + (ink.greenF() - base.greenF()) * opacity,
                            base.blueF() + (ink.blueF() - base.blueF()) * opacity).name();
}

QString section(const IndexedNote &note, int start, bool block) {
    if (block) {
        for (const auto &b : note.metadata.blocks)
            if (b.position == start)
                return b.text;
        return {};
    }
    int level = 0;
    for (const auto &h : note.metadata.headings) {
        if (h.position == start)
            level = h.level;
        else if (h.position > start && h.level <= level)
            return note.text.mid(start, h.position - start);
    }
    return note.text.mid(start);
}

QString htmlOf(const QString &source) {
    const auto bytes = source.toUtf8();
    QByteArray html;
    md_html(bytes.constData(), bytes.size(), [](const char *data, MD_SIZE size, void *out) {
        static_cast<QByteArray *>(out)->append(data, size);
    }, &html, (MD_DIALECT_GITHUB & ~MD_FLAG_ADMONITIONS) | MD_FLAG_NOHTML | MD_FLAG_HIGHLIGHT
        | MD_FLAG_HARD_SOFT_BREAKS, 0);
    return QString::fromUtf8(html);
}

// Only operate on md4c output. User HTML is escaped by MD_FLAG_NOHTML.
// A replacement is never scanned again, including a nested note's links.
template<typename F>
QString rewrite(const QString &text, const QRegularExpression &re, F replace) {
    QString out;
    qsizetype start = 0;
    auto matches = re.globalMatch(text);
    while (matches.hasNext()) {
        const auto m = matches.next();
        out += QStringView(text).sliced(start, m.capturedStart() - start);
        out += replace(m);
        start = m.capturedEnd();
    }
    out += QStringView(text).sliced(start);
    return out;
}

struct Reader {
    const NoteIndex &index;
    const QVariantMap &options;
    const QVariantMap palette = options.value("palette").toMap();
    const QColor bg = options.value("background", "#171717").value<QColor>();
    const QColor fg = options.value("foreground", "#eeeeee").value<QColor>();
    const QColor accent = options.value("accent", "#5584aa").value<QColor>();
    const bool light = options.value("light").toBool();
    const int base = options.value("size", 14).toInt();
    const int width = qMax(1, options.value("width", 600).toInt());
    const QString muted = blend(bg, fg, 0.65);
    const QString rule = blend(bg, fg, 0.12);
    const QStringList folds = options.value("folds").toStringList();
    QVariantMap actions;
    QStringList images;
    QSet<QString> ancestors;
    int embeds = 0, callouts = 0, documents = 0;

    Reader(const NoteIndex &notes, const QVariantMap &style) : index(notes), options(style) {}

    QColor color(int ansi) const {
        if (!ansi) return QColor(muted);
        static const QStringList names = {"", "red", "green", "yellow", "blue", "magenta", "cyan"};
        const auto value = palette.value("color" + QString::number(ansi), palette.value(names[ansi])).value<QColor>();
        return value.isValid() ? value : accent;
    }

    int px(double factor) const { return qRound(base * factor); }

    QString css() const {
        return QString("<style>body {color:%1;font-size:%2px;} p {margin:0 0 %3px 0;line-height:%4px;}"
                       "a {color:%5;text-decoration:none;} strong,b,th {font-weight:600;}"
                       "s {color:%6;} code {font-family:monospace;font-size:%7px;background-color:%8;}"
                       "pre {margin:0;line-height:%9px;} li {margin-bottom:%10px;}"
                       "th,td {font-size:%11px;} th {background-color:%12;}</style>")
            .arg(fg.name(), QString::number(base), QString::number(options.value("paragraphGap", px(.85)).toInt()),
                 QString::number(options.value("lineHeight", px(1.7)).toInt()), accent.name(), muted,
                 QString::number(px(.88)), blend(bg, fg, .08), QString::number(px(1.5)),
                 QString::number(px(.25)), QString::number(px(.93)), blend(bg, fg, .04));
    }

    QString link(QVariantMap action, const QString &label, const QString &style = {}) {
        const QString id = "corvus:" + QString::number(actions.size());
        actions.insert(id, action);
        return "<a href=\"" + id + "\" style=\"color:" + (style.isEmpty() ? accent.name() : style)
            + ";text-decoration:none;\">" + label + "</a>";
    }

    QString image(const QString &file, const QString &path, const QString &alt, int depth) {
        const QString local = QUrl::fromPercentEncoding(file.toUtf8());
        const QString dir = QFileInfo(path).absolutePath();
        const QString root = index.root.isEmpty() ? dir : index.root;
        const QString folder = options.value("attachments", "attachments").toString();
        if (!path.isEmpty() || !index.root.isEmpty()) {
            const auto found = MarkdownRenderer::findAttachment(root, dir, folder, local);
            for (const auto &canonical : found.isEmpty() ? QStringList() : QStringList{found}) {
                QImageReader reader(canonical);
                const auto size = reader.size();
                if (!size.isValid() || !reader.canRead()) continue;
                const int requested = alt.toInt();
                const int available = qMax(1, width - depth * px(2));
                const auto bounds = size.scaled(qMin(available, requested > 0 ? requested : size.width()),
                    options.value("maxHeight", 600).toInt(), Qt::KeepAspectRatio);
                const auto src = QUrl::fromLocalFile(canonical).toString(QUrl::FullyEncoded);
                const auto tag = QString("<img src=\"%1\" width=\"%2\" height=\"%3\">")
                    .arg(src.toHtmlEscaped()).arg(bounds.width()).arg(bounds.height());
                const int number = images.size();
                images.append(src);
                return link({{"image", number}}, tag) + (alt.isEmpty() || requested > 0 ? QString()
                    : "<br><span style=\"color:" + muted + ";font-size:12px\">" + alt.toHtmlEscaped() + "</span>");
            }
        }
        return "<span style=\"color:" + muted + "\">" + file.toHtmlEscaped() + "</span>";
    }

    QString noteLink(const QString &target, const QString &path, const QString &label,
                     bool wiki, bool embed, int depth) {
        const auto pdf = NoteIndex::pdfLink(target, path, index.root, wiki);
        if (!pdf.isEmpty())
            return link({{"pdf", pdf}}, label);
        const QString resolved = index.resolve(target, path, wiki);
        if (resolved.isEmpty())
            return link({{"missing", target}}, "<u>" + label + "</u>", muted);

        const auto &note = *index.notes.constFind(resolved);
        const QString fragment = target.contains('#') ? target.mid(target.indexOf('#'))
            : target.contains('^') ? "#" + target.mid(target.indexOf('^')) : QString();
        const int position = fragment.isEmpty() ? 0
            : index.resolveAnchor(index.linkTextFor(resolved) + fragment, path).value("position").toInt();
        const auto header = link({{"path", resolved}, {"url", QUrl::fromLocalFile(resolved)},
                                  {"position", position}, {"section", !fragment.isEmpty()}}, label);
        // A section of the page itself may be shown; the page whole may not.
        if (!embed || depth >= 3 || (ancestors.contains(resolved) && fragment.isEmpty()) || embeds >= 32)
            return header;

        ++embeds;
        const auto text = fragment.isEmpty() ? note.text : section(note, position, fragment.startsWith("#^"));
        const auto body = render(resolved, text, depth + 1);
        return "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"" + QString::number(px(.8))
            + "\" style=\"border:1px solid " + rule + "\"><tr><td><b>" + header
            + " ↗</b>" + body + "</td></tr></table>";
    }

    QString wiki(const MarkdownMetadata::Link &item, const QString &path, int depth) {
        static const QRegularExpression picture("\\.(png|jpe?g|webp|gif|bmp|svg|avif)$", QRegularExpression::CaseInsensitiveOption);
        if (item.embed && item.target.contains(picture)) return image(item.target, path, item.display, depth);
        const auto target = item.target + (item.anchor.isEmpty() ? QString() : "#" + item.anchor);
        const auto label = item.display.isEmpty() ? (item.target.isEmpty() ? item.anchor : target) : item.display;
        return noteLink(target, path, label.toHtmlEscaped(), true, item.embed, depth);
    }

    QString quotes(const QString &html) {
        static const QRegularExpression quote(R"(<blockquote>\s*<p>\[!([\w-]+)\]([+-]?)[ \t]*(.*?)(?:</p>|(?:<br>)?\n)|</?blockquote>)");
        static const QHash<QString, int> types = {
            {"abstract",6}, {"summary",6}, {"tldr",6}, {"tip",6}, {"hint",6}, {"important",6},
            {"success",2}, {"check",2}, {"done",2}, {"question",3}, {"help",3}, {"faq",3},
            {"warning",3}, {"caution",3}, {"attention",3}, {"failure",1}, {"fail",1},
            {"missing",1}, {"danger",1}, {"error",1}, {"bug",1}, {"example",5}, {"quote",0}, {"cite",0}
        };
        QString out;
        QList<QString> ends;
        qsizetype start = 0;
        int skip = 0;
        for (const auto &m : quote.globalMatch(html)) {
            if (!skip) out += QStringView(html).sliced(start, m.capturedStart() - start);
            start = m.capturedEnd();
            if (m.captured() == "</blockquote>") {
                if (skip) {
                    if (--skip) continue;
                }
                if (!ends.isEmpty()) out += ends.takeLast();
            } else if (skip) {
                ++skip;
            } else if (m.captured(1).isEmpty()) {
                out += "<blockquote>";
                ends.append("</blockquote>");
            } else {
                const QString type = m.captured(1).toLower();
                const int ansi = types.value(type, 4);
                const auto tint = color(ansi);
                const QString id = QString::number(callouts++);
                const bool folded = (m.captured(2) == "-") != folds.contains(id);
                QString title = m.captured(3).trimmed();
                if (title.isEmpty()) {
                    title = type;
                    title[0] = title[0].toUpper();
                }
                if (!m.captured(2).isEmpty())
                    title = link({{"fold", id}}, title + (folded ? "  ›" : "  ⌄"), tint.name());
                out += "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"" + QString::number(px(.7))
                    + "\"><tr><td bgcolor=\"" + blend(bg, tint, light ? .1 : .08)
                    + "\" style=\"border-left:2px solid " + tint.name() + "\"><b style=\"color:"
                    + tint.name() + "\"><a name=\"callout-" + type + "\"></a>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;" + title + "</b>";
                ends.append("</td></tr></table>");
                if (folded) skip = 1;
                else if (m.captured().endsWith('\n')) out += "<p>";
            }
        }
        out += QStringView(html).sliced(start);
        return out;
    }

    // Carry source offsets through md4c, which otherwise drops task positions
    // and treats ![[...]] as the start of a Markdown image.
    QString markedSource(const QString &source, const MarkdownMetadata &meta) {
        struct Edit { int length; QString text; };
        QMap<int, Edit> edits;
        for (int i = 0; i < meta.links.size(); ++i) {
            const auto &item = meta.links.at(i);
            if (item.wiki) edits.insert(item.start, {item.length, u'\ue000' + QString::number(i) + u'\ue001'});
        }
        static const QRegularExpression task(R"(^\s*(?:[-*+]|\d+[.)])\s+\[[ xX]\](?:[ \t]+|$))");
        for (const auto &item : meta.tasks) {
            const auto match = task.matchView(QStringView(source).sliced(item.position, item.length));
            if (match.hasMatch())
                edits.insert(item.position + match.capturedEnd(),
                    {0, " " + QString(u'\ue002') + QString::number(item.position) + u'\ue003'});
        }
        QString out;
        int start = meta.body;
        for (auto it = edits.cbegin(); it != edits.cend(); ++it) {
            if (it.key() < start) continue;
            out += QStringView(source).sliced(start, it.key() - start);
            out += it->text;
            start = it.key() + it->length;
        }
        out += QStringView(source).sliced(start);
        return out;
    }

    QString render(const QString &path, const QString &source, int depth = 0) {
        ancestors.insert(path);
        const QString prefix = QString::number(documents++) + "-";
        const auto meta = MarkdownMetadata::parse(source);
        auto html = htmlOf(markedSource(source, meta));
        static const QRegularExpression task(
            R"re(<li class="task-list-item"><input [^>]+>\s*(?:\x{e002}(\d+)\x{e003})?([\s\S]*?)(?=</li>|<[uo]l>))re");
        html = rewrite(html, task, [&](const Match &m) {
            const bool done = m.captured().section('>', 1, 1).contains("checked");
            const QString mark = done ? "☑︎" : "☐";
            const auto box = depth || m.captured(1).isEmpty() ? mark
                : link({{"task", m.captured(1).toInt()}}, mark, done ? accent.name() : muted);
            const auto label = done ? "<s>" + m.captured(2) + "</s>" : m.captured(2);
            return "<li style=\"list-style-type:none\">" + box + "&nbsp; " + label;
        });
        // QTextDocument ignores list-style-type:none on individual li
        // elements. A task-only list already has its own markers.
        static const QRegularExpression tasksOnly(
            R"re(<ul>\s*((?:<li style="list-style-type:none">(?:(?!<ul>|</li>)[\s\S])*</li>\s*)+)</ul>)re");
        html = rewrite(html, tasksOnly, [&](const Match &m) {
            return m.captured(1).replace("<li style=\"list-style-type:none\">",
                "<p style=\"margin-bottom:" + QString::number(px(.25)) + "px\">").replace("</li>", "</p>");
        });
        html.remove(QRegularExpression(R"(\x{e002}\d+\x{e003})"));
        html = quotes(html);

        // Match a whole code span or an HTML tag before looking for a tag
        // chip. This keeps fragments inside URLs and code samples literal.
        static const QRegularExpression tokens(QStringLiteral(
            R"re((?<pre><pre><code[^>]*>[\s\S]*?</code></pre>)|(?<code><code>[\s\S]*?</code>))re"
            R"re(|<img src="(?<src>[^"]*)" alt="(?<alt>[^"]*)"[^>]*>)re"
            R"re(|<a href="(?<url>[^"]*)"(?<attr>[^>]*)>(?<label>[\s\S]*?)</a>)re"
            R"re(|\x{e000}(?<wiki>\d+)\x{e001}|<h(?<level>[1-6])>|<li id="(?<fn>fn-\d+)">)re"
            R"re(|<[^>]+>|(?<![\w/#&])#[\p{L}\p{N}_][\p{L}\p{N}_/-]*)re"));
        int heading = 0;
        const QString result = rewrite(html, tokens, [&](const Match &m) -> QString {
            auto raw = m.captured();
            if (!m.captured("pre").isEmpty()) {
                const auto well = blend(bg, Qt::black, light ? .04 : .20);
                raw.replace("\n</code></pre>", "</code></pre>");
                return "<table width=\"100%\" cellpadding=\"" + QString::number(px(.8))
                    + "\" cellspacing=\"0\"><tr><td bgcolor=\"" + well + "\">"
                    + raw.replace(QRegularExpression("<code[^>]*>"), "<code style=\"background-color:" + well + "\">")
                    + "</td></tr></table>";
            }
            if (m.capturedStart("wiki") >= 0) {
                const int i = m.captured("wiki").toInt();
                return i < meta.links.size() ? wiki(meta.links.at(i), path, depth) : raw;
            }
            if (m.capturedStart("src") >= 0)
                return image(decode(m.captured("src")), path, decode(m.captured("alt")), depth);
            if (m.capturedStart("url") >= 0) {
                const auto url = decode(m.captured("url"));
                const auto label = m.captured("label");
                if (label.contains("<img ")) {
                    static const QRegularExpression linkedImage(R"re(<img src="([^"]*)" alt="([^"]*)")re");
                    const auto picture = linkedImage.match(label);
                    return image(decode(picture.captured(1)), path, decode(picture.captured(2)), depth);
                }
                if (actions.contains(url) && m.captured("attr").startsWith(" style=")) return raw;
                if (url.startsWith("#fn-") || url.startsWith("#fnref-")) {
                    const auto id = m.captured("attr").section('"', 1, 1);
                    const auto name = id.startsWith("fnref-") ? "<a name=\"" + prefix + id + "\"></a>" : QString();
                    return name + link({{"anchor", prefix + url.mid(1)}}, label);
                }
                const QUrl address(url);
                if ((address.isLocalFile() || address.isRelative()) && NoteIndex::isPdf(url))
                    return noteLink(url, path, label, false, false, depth);
                if (address.isRelative())
                    return noteLink(QUrl::fromPercentEncoding(url.toUtf8()), path, label, false, false, depth);
                // Web and mail open straight away; other apps' addresses ask
                // first in the reading view. Scripts and data never link.
                static const QStringList refused{"javascript", "data", "file", "vbscript"};
                if (address.isValid() && !address.scheme().isEmpty()
                    && !refused.contains(address.scheme().toLower()))
                    return link({{"external", url}}, label + " ↗");
                return label;
            }
            if (!m.captured("fn").isEmpty())
                return "<li><a name=\"" + prefix + m.captured("fn") + "\"></a>";
            if (m.capturedStart("level") >= 0) {
                const int level = m.captured("level").toInt();
                const int offset = heading < meta.headings.size() ? meta.headings.at(heading++).position : 0;
                const bool first = m.capturedStart() == 0;
                const bool title = level == 1 && first && !depth;
                static const double scales[] = {1.85, 1.6, 1.36, 1.18, 1, 1, .86};
                const auto size = px(scales[title ? 0 : level]);
                const auto ink = level == 6 ? muted : level == 5 ? blend(bg, fg, .8) : fg.name();
                return raw.chopped(1) + " style=\"font-size:" + QString::number(size)
                    + "px;font-weight:600;color:" + ink + ";margin-top:" + QString::number(first ? 0 : px(1.4))
                    + "px;margin-bottom:" + QString::number(px(.5)) + "px\"><a name=\"" + prefix
                    + "source-" + QString::number(offset) + "\"></a>";
            }
            if (raw.startsWith('#'))
                return "<span style=\"font-size:" + QString::number(px(.86)) + "px;background-color:"
                    + blend(bg, fg, light ? .085 : .12) + "\">&nbsp;" + raw + "&nbsp;</span>";
            if (raw == "<table>") return "<table width=\"100%\" cellspacing=\"0\" cellpadding=\""
                + QString::number(px(.5)) + "\" style=\"border-collapse:collapse;border:1px solid " + rule + "\">";
            if (raw.startsWith("<th>") || raw.startsWith("<th ") || raw == "<td>" || raw.startsWith("<td align"))
                return raw.chopped(1) + " style=\"border:1px solid " + rule + "\">";
            if (raw == "<mark>") return "<span style=\"background-color:" + blend(bg, color(3), light ? .35 : .25) + "\">";
            if (raw == "</mark>") return "</span>";
            if (raw == "<del>") return "<s>";
            if (raw == "</del>") return "</s>";
            if (raw.startsWith("<section")) return "<hr>";
            if (raw == "</section>") return {};
            return raw;
        });
        ancestors.remove(path);
        return result;
    }
};
} // namespace

QVariantMap MarkdownRenderer::renderNote(const NoteIndex &index, const QString &path, const QString &source,
                                         const QVariantMap &options) const {
    Reader reader(index, options);
    auto html = reader.css() + reader.render(path, source);
    // Rich text collapses the space between consecutive table frames.
    // This also affects wells and callouts, which use one-cell tables.
    static const QRegularExpression adjacent(R"(</table>\s*(?:<p>)?(?=<table ))");
    html.replace(adjacent, "</table><p style=\"margin:0;font-size:1px;line-height:"
        + QString::number(reader.px(.85)) + "px\">&nbsp;</p>");
    return {{"html", html}, {"actions", reader.actions}, {"images", reader.images}};
}

QVariantMap MarkdownRenderer::render(QObject *library, const QUrl &url, const QString &source,
                                     const QVariantMap &options) const {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    return notes ? renderNote(notes->index(), url.toLocalFile(), source, options)
                 : renderNote({}, url.toLocalFile(), source, options);
}

QVariantMap MarkdownRenderer::preview(QObject *library, const QString &path, int position) const {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    if (!notes || !notes->index().notes.contains(path)) return {};
    const auto &note = *notes->index().notes.constFind(path);
    // A backlink is positioned at the link itself. Show the surrounding
    // sentence, while preserving the exact offset for click-through.
    const int start = position > 0 ? note.text.lastIndexOf('\n', position - 1) + 1 : 0;
    return {{"url", QUrl::fromLocalFile(path)}, {"text", start > 0 ? section(note, start, false) : note.text}};
}

// Qt Quick paints cell backgrounds in text runs, leaving holes in the
// padding. Use the actual layout boxes so the underlays follow reflow and
// selection can still cross callouts, tables and code in one TextEdit.
QVariantList MarkdownRenderer::decorations(QObject *document) const {
    auto *quick = qobject_cast<QQuickTextDocument *>(document);
    if (!quick || !quick->textDocument()) return {};
    auto *doc = quick->textDocument();
    auto *layout = doc->documentLayout();
    QVariantList result;
    auto pending = doc->rootFrame()->childFrames();
    while (!pending.isEmpty()) {
        auto *frame = pending.takeFirst();
        pending.append(frame->childFrames());
        auto *table = qobject_cast<QTextTable *>(frame);
        if (!table) continue;
        const auto first = table->cellAt(0, 0);
        const auto fill = first.format().background();
        if (fill.style() == Qt::NoBrush) continue;
        const auto block = first.firstCursorPosition().block();
        auto bounds = layout->frameBoundingRect(table);
        // Qt positions a table at the first cell’s inner corner.
        const auto inset = table->format().cellPadding() + table->format().border();
        bounds.translate(-inset, -inset);
        if (table->columns() > 1 || table->rows() > 1)
            bounds.setHeight(layout->blockBoundingRect(block).height() + table->format().cellPadding() * 2);
        QString type;
        if (!block.begin().atEnd()) {
            const auto names = block.begin().fragment().charFormat().anchorNames();
            for (const auto &name : names)
                if (name.startsWith("callout-")) type = name.mid(8);
        }
        result.append(QVariantMap{{"bounds", bounds}, {"color", fill.color()}, {"type", type},
                                  {"position", block.position()}});
    }
    return result;
}

int MarkdownRenderer::anchorPosition(QObject *document, const QString &name) const {
    auto *quick = qobject_cast<QQuickTextDocument *>(document);
    if (!quick || !quick->textDocument()) return 0;
    int closest = 0;
    for (auto block = quick->textDocument()->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            for (const auto &anchor : fragment.charFormat().anchorNames()) {
                if (anchor == name) return fragment.position();
                if (name.startsWith("0-source-") && anchor.startsWith("0-source-")
                    && anchor.mid(9).toInt() <= name.mid(9).toInt())
                    closest = fragment.position();
            }
        }
    }
    return closest;
}

QString MarkdownRenderer::pasteImage(const QString &root, const QString &folder) {
    const auto *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime) return {};
    if (mime->hasImage()) return saveImage(root, folder, qvariant_cast<QImage>(mime->imageData()));
    if (mime->hasUrls() && mime->urls().size() == 1) return dropImage(root, folder, mime->urls().first());
    return {};
}

QString MarkdownRenderer::dropImage(const QString &root, const QString &folder, const QUrl &url) {
    if (!url.isLocalFile() || !QFileInfo(url.toLocalFile()).isFile()) return {};
    QImageReader reader(url.toLocalFile());
    if (!reader.canRead()) return {};
    reader.setAutoTransform(true);
    return saveImage(root, folder, reader.read());
}

QString MarkdownRenderer::dropData(const QString &root, const QString &folder, const QByteArray &data) {
    return saveImage(root, folder, QImage::fromData(data));
}

QString MarkdownRenderer::findAttachment(const QString &root, const QString &noteDir,
                                         const QString &folder, const QString &name) {
    if (name.trimmed().isEmpty() || root.isEmpty()) return {};
    const QString file = QUrl::fromPercentEncoding(name.trimmed().toUtf8());
    for (const auto &base : {noteDir, root, QDir(root).filePath(folder)}) {
        if (base.isEmpty()) continue;
        const QFileInfo info(QDir(base), file);
        const auto canonical = info.canonicalFilePath();
        if (info.isFile() && NoteIndex::inside(root, canonical)) return canonical;
    }
    // By its name anywhere in the vault, the nearest folder first. A short
    // cache keeps a page full of pictures from walking the vault each time.
    if (file.contains('/')) return {};
    static QHash<QString, QString> cache;
    const QString key = root + '\n' + file;
    const auto hit = cache.constFind(key);
    if (hit != cache.cend() && (hit->isEmpty() || QFileInfo(*hit).isFile())) {
        if (!hit->isEmpty()) return *hit;
    }
    QString best;
    int scanned = 0;
    QDirIterator it(root, {file}, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && ++scanned < 50000) {
        const auto candidate = QFileInfo(it.next());
        if (candidate.absoluteFilePath().mid(root.size()).contains("/.")) continue;   // .git, .trash, .corvus
        if (candidate.fileName().compare(file, Qt::CaseInsensitive)) continue;
        const auto canonical = candidate.canonicalFilePath();
        if (!NoteIndex::inside(root, canonical)) continue;
        if (best.isEmpty() || canonical.count('/') < best.count('/')) best = canonical;
    }
    cache.insert(key, best);
    return best;
}

QVariantMap MarkdownRenderer::resolveFile(QObject *library, const QUrl &note, const QString &target,
                                          const QString &folder) const {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    const QString notePath = note.isLocalFile() ? note.toLocalFile() : QString();
    const QString root = notes && !notes->rootPath().isEmpty() ? notes->rootPath() : QFileInfo(notePath).absolutePath();
    QString name = target.section('|', 0, 0).trimmed();
    if (name.startsWith('<') && name.endsWith('>')) name = name.mid(1, name.size() - 2);
    if (name.isEmpty()) return {};
    const QUrl address(name);
    if (address.scheme() == "http" || address.scheme() == "https")
        return {{"url", address}, {"path", QString()}, {"picture", true}, {"remote", true}, {"width", 0}, {"height", 0}};
    const auto path = findAttachment(root, notePath.isEmpty() ? QString() : QFileInfo(notePath).absolutePath(),
                                     folder.isEmpty() ? QStringLiteral("attachments") : folder, name);
    if (path.isEmpty()) return {};
    QImageReader reader(path);
    const auto size = reader.size();
    const bool picture = size.isValid() && reader.canRead();
    return {{"url", QUrl::fromLocalFile(path)}, {"path", path}, {"picture", picture},
            {"width", picture ? size.width() : 0}, {"height", picture ? size.height() : 0}};
}

bool MarkdownRenderer::attachmentsDir(const QString &root, const QString &folder, QDir &dir) const {
    if (root.isEmpty() || !QFileInfo(root).isDir() || QDir::isAbsolutePath(folder))
        return false;
    dir = QDir(root);
    for (const auto &part : folder.split('/', Qt::SkipEmptyParts)) {
        if (part == ".." || QFileInfo(dir.filePath(part)).isSymLink()
            || (!dir.exists(part) && !dir.mkdir(part)) || !dir.cd(part)
            || !NoteIndex::inside(root, dir.canonicalPath())) return false;
    }
    return true;
}

QString MarkdownRenderer::importFile(const QString &root, const QString &folder, const QUrl &url) {
    const auto fail = [&] { emit attachmentError(); return QString(); };
    if (!url.isLocalFile()) return fail();
    const QFileInfo info(url.toLocalFile());
    if (!info.isFile()) return fail();
    static const QStringList pictures{"png", "jpg", "jpeg", "gif", "webp", "bmp", "svg", "avif", "tif", "tiff"};
    const QString suffix = info.suffix().toLower();
    // Pictures are shown in the note; any other file is linked.
    const bool picture = pictures.contains(suffix) || (suffix.isEmpty() && QImageReader(info.filePath()).canRead());
    const QString open = picture ? QStringLiteral("![[") : QStringLiteral("[[");
    const QString source = info.canonicalFilePath();
    if (!root.isEmpty() && NoteIndex::inside(root, source)) {
        QString relative = QDir(QFileInfo(root).canonicalFilePath()).relativeFilePath(source);
        if (!picture && (suffix == "md" || suffix == "markdown")) relative.chop(suffix.size() + 1);
        return open + relative + "]]";
    }
    QDir dir;
    if (!attachmentsDir(root, folder, dir)) return fail();
    // The picture keeps its name; a different picture of that name gets a
    // number, and the very same file is not copied twice.
    QString base = info.completeBaseName().simplified();
    static const QRegularExpression unsafe(QStringLiteral(R"([\\/:*?"<>|\[\]#^]+)"));
    base.replace(unsafe, QStringLiteral("-"));
    if (base.isEmpty()) base = QStringLiteral("image");
    const QString ext = suffix.isEmpty() ? QStringLiteral("png") : suffix;
    QByteArray original;
    for (int n = 1; n < 1000; ++n) {
        const QString name = n == 1 ? base + "." + ext : QStringLiteral("%1 %2.%3").arg(base).arg(n).arg(ext);
        const QString target = dir.filePath(name);
        if (QFileInfo::exists(target)) {
            QFile a(source), b(target);
            if (QFileInfo(target).size() == info.size() && a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly)) {
                if (original.isNull()) original = a.readAll();
                if (b.readAll() == original) return open + name + "]]";
            }
            continue;
        }
        if (!QFile::copy(source, target)) return fail();
        QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
        return open + name + "]]";
    }
    return fail();
}

QString MarkdownRenderer::saveImage(const QString &root, const QString &folder, const QImage &image) {
    const auto fail = [&] { emit attachmentError(); return QString(); };
    if (image.isNull()) return fail();
    QDir dir;
    if (!attachmentsDir(root, folder, dir)) return fail();
    const QString name = "image-" + QUuid::createUuid().toString(QUuid::Id128) + ".png";
    QSaveFile file(dir.filePath(name));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) return fail();
    return "![[" + name + "]]";
}
