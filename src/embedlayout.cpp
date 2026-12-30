#include "typography.h"
#include "embedlayout.h"
#include "boarditem.h"
#include "noteslibrary.h"
#include <QAbstractTextDocumentLayout>
#include <QQuickTextDocument>
#include <QTextLayout>
#include <QFontMetricsF>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>
#include <QRegularExpression>
#include <algorithm>

QVariantMap EmbedLayout::scan(const QString &source, bool reading) const {
    QVariantList cards;
    QString masked = source;
    if (source.contains("![[")) {
        const auto meta = MarkdownMetadata::parse(source);
        static const QRegularExpression picture("\\.(png|jpe?g|webp|gif|bmp|svg|avif)$", QRegularExpression::CaseInsensitiveOption);
        for (const auto &link : meta.links) {
            const bool board = BoardItem::isBoard(link.target);
            const bool image = !board && link.target.contains(picture);
            // Pictures show in the reading view's own text; the live editor
            // draws them as cards.
            if (!link.embed || (image && reading)) continue;
            const int start = link.start ? source.lastIndexOf('\n', link.start - 1) + 1 : 0;
            const int stop = link.start + link.length;
            int end = source.indexOf('\n', stop);
            if (end < 0) end = source.size();
            // An overlay can replace only a complete line. Keep inline links,
            // fenced examples, and image attachments in the normal renderer.
            if (!source.mid(start, link.start - start).trimmed().isEmpty()
                    || !source.mid(stop, end - stop).trimmed().isEmpty()) continue;
            const QString marker = u'\ue110' + QString::number(cards.size(), 36) + u'\ue111';
            QVariantMap card{{"start", start}, {"end", end}, {"target", link.target},
                             {"anchor", link.anchor}, {"marker", marker}, {"board", board}};
            // ![[Books.base]] or ![[Books.base#View]] shows the base itself.
            if (link.target.endsWith(QLatin1String(".base"), Qt::CaseInsensitive)) card["base"] = true;
            if (image) {
                card["picture"] = link.target;
                card["size"] = link.display.trimmed().toInt();   // ![[x.png|300]]
            }
            cards << card;
            // Keep all following source offsets intact (tasks, folds, jumps).
            if (reading) masked.replace(link.start, link.length, marker.leftJustified(link.length));
        }
    }
    // A line that is only ![alt](picture) shows the picture in the live editor.
    if (!reading && source.contains(QLatin1String("]("))) {
        static const QRegularExpression markdownPicture(QStringLiteral(
            R"re(^[ \t]*!\[([^\]\n]*)\]\(\s*(<[^>\n]+>|[^\s)]+)(?:\s+"[^"\n]*")?\s*\)[ \t]*$)re"),
            QRegularExpression::MultilineOption);
        static const QRegularExpression pictureFile("\\.(png|jpe?g|webp|gif|bmp|svg|avif)(\\?.*)?$", QRegularExpression::CaseInsensitiveOption);
        const auto meta = MarkdownMetadata::parse(source);
        for (auto it = markdownPicture.globalMatch(source); it.hasNext();) {
            const auto match = it.next();
            QString file = match.captured(2);
            if (file.startsWith('<')) file = file.mid(1, file.size() - 2);
            if (!file.contains(pictureFile)) continue;
            const int start = int(match.capturedStart()), end = int(match.capturedEnd());
            if (std::any_of(meta.code.begin(), meta.code.end(), [&](const auto &span) {
                    return start >= span.start && start < span.start + span.length; }))
                continue;
            const QString marker = u'\ue110' + QString::number(cards.size(), 36) + u'\ue111';
            const QString alt = match.captured(1);
            cards << QVariantMap{{"start", start}, {"end", end}, {"target", file}, {"anchor", QString()},
                                 {"marker", marker}, {"board", false}, {"picture", file},
                                 {"size", alt.trimmed().toInt()}, {"alt", alt.trimmed().toInt() > 0 ? QString() : alt}};
        }
    }
    // A line that is only a YouTube link, bare or as ![](…), shows the video.
    if (source.contains(QLatin1String("youtu"))) {
        static const QRegularExpression video(QStringLiteral(
            R"re(^[ \t]*(?:!\[[^\]\n]*\]\()?<?(https?://(?:www\.|m\.|music\.)?(?:youtube\.com/(?:watch\?[^\s)>]*?v=|shorts/|embed/|live/)|youtu\.be/)([\w-]{11})[^\s)>]*)>?\)?[ \t]*$)re"),
            QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
        // Fenced code stays literal: note where each fence starts and ends.
        QList<QPair<int, int>> fences;
        static const QRegularExpression fenceRe(QStringLiteral(R"(^ {0,3}(`{3,}|~{3,}))"), QRegularExpression::MultilineOption);
        int open = -1;
        QString opener;
        for (auto it = fenceRe.globalMatch(source); it.hasNext();) {
            const auto fence = it.next();
            if (open < 0) { open = int(fence.capturedStart()); opener = fence.captured(1); }
            else if (fence.captured(1).startsWith(opener.left(3)) && fence.captured(1).size() >= opener.size()) {
                fences.append({open, int(fence.capturedEnd())});
                open = -1;
            }
        }
        if (open >= 0) fences.append({open, int(source.size())});
        auto matches = video.globalMatch(source);
        while (matches.hasNext()) {
            const auto match = matches.next();
            const int start = int(match.capturedStart()), end = int(match.capturedEnd());
            if (std::any_of(fences.begin(), fences.end(), [&](const auto &span) { return start >= span.first && start < span.second; }))
                continue;
            const QString marker = u'\ue110' + QString::number(cards.size(), 36) + u'\ue111';
            cards << QVariantMap{{"start", start}, {"end", end}, {"target", match.captured(1)}, {"anchor", QString()},
                                 {"marker", marker}, {"board", false}, {"video", match.captured(2)}};
            if (reading) masked.replace(start, end - start, marker.leftJustified(end - start));
        }
    }
    // A ```base block holds a base's YAML and shows that base.
    if (source.contains(QLatin1String("```base")) || source.contains(QLatin1String("~~~base"))) {
        static const QRegularExpression opener(QStringLiteral(R"(^ {0,3}(`{3,}|~{3,})base[ \t]*$)"),
                                               QRegularExpression::MultilineOption);
        for (auto it = opener.globalMatch(source); it.hasNext();) {
            const auto open = it.next();
            const int start = int(open.capturedStart());
            const QString fence = open.captured(1);
            const int bodyStart = int(open.capturedEnd()) + 1;
            const QRegularExpression closer(QStringLiteral("^ {0,3}%1%2*[ \t]*$")
                                                .arg(QRegularExpression::escape(fence), QRegularExpression::escape(fence.left(1))),
                                            QRegularExpression::MultilineOption);
            const auto close = closer.match(source, qMin(bodyStart, int(source.size())));
            if (!close.hasMatch()) break; // still being written
            const int end = int(close.capturedEnd());
            const QString marker = u'\ue110' + QString::number(cards.size(), 36) + u'\ue111';
            cards << QVariantMap{{"start", start}, {"end", end}, {"target", QString()}, {"anchor", QString()},
                                 {"marker", marker}, {"board", false}, {"base", true},
                                 {"definition", source.mid(bodyStart, close.capturedStart() - bodyStart)}};
            // The whole block becomes one marker line; following offsets stay put.
            if (reading) masked.replace(start, end - start, marker.leftJustified(end - start));
            it = opener.globalMatch(source, end);
        }
    }
    return {{"cards", cards}, {"source", masked}};
}

QString EmbedLayout::basePath(QObject *library, const QUrl &origin, const QString &target) const {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    const QString root = notes ? notes->rootPath() : QString();
    QString name = target.section('#', 0, 0).section('|', 0, 0).trimmed();
    if (name.isEmpty()) return {};
    if (!name.endsWith(QLatin1String(".base"), Qt::CaseInsensitive)) name += QLatin1String(".base");
    QStringList candidates;
    if (origin.isLocalFile()) candidates << QDir(QFileInfo(origin.toLocalFile()).absolutePath()).absoluteFilePath(name);
    if (!root.isEmpty()) candidates << QDir(root).absoluteFilePath(name.startsWith('/') ? name.mid(1) : name);
    for (const auto &path : std::as_const(candidates)) {
        const QString clean = QDir::cleanPath(path);
        if (QFileInfo(clean).isFile() && (root.isEmpty() || NoteIndex::inside(root, clean))) return clean;
    }
    // Like a wiki link, a bare name finds the file anywhere in the vault:
    // the shortest path wins.
    if (root.isEmpty() || name.contains('/')) return {};
    QString best;
    QDirIterator files(root, {name}, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next();
        if (QDir(root).relativeFilePath(path).startsWith('.') || path.contains(QLatin1String("/."))) continue;
        if (best.isEmpty() || path.size() < best.size()) best = path;
    }
    return best;
}

QVariantMap EmbedLayout::content(QObject *library, const QUrl &origin, const QString &target,
                                 const QString &anchor, const QVariant &buffer) const {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    if (!notes) return {};
    const auto &index = notes->index();
    const auto path = index.resolve(target, origin.toLocalFile());
    auto it = index.notes.constFind(path);
    if (it == index.notes.cend()) return {{"title", target}, {"missing", true}};
    const auto url = QUrl::fromLocalFile(path);
    QVariantMap result{{"title", QFileInfo(path).completeBaseName()}, {"path", path}, {"url", url}, {"position", 0}};
    if (url == origin && anchor.isEmpty()) {
        result["cycle"] = true;
        return result;
    }
    const auto source = buffer.isNull() ? it->text : buffer.toString();
    const auto meta = buffer.isNull() ? it->metadata : MarkdownMetadata::parse(source);
    QString excerpt;
    if (anchor.isEmpty()) {
        excerpt = source.mid(meta.body);
        if (!meta.headings.isEmpty() && meta.headings.first().position == meta.body
                && meta.headings.first().title == it->title)
            excerpt = excerpt.section('\n', 1);
    } else {
        bool found = false;
        if (anchor.startsWith('^')) {
            for (const auto &block : meta.blocks) {
                if (block.id != anchor.mid(1)) continue;
                result["position"] = block.position;
                excerpt = block.text;
                found = true;
                break;
            }
        } else {
            const int at = NoteIndex::findHeading(meta.headings, anchor.section('#', -1));
            if (at >= 0) {
                const auto &heading = meta.headings[at];
                result["position"] = heading.position;
                excerpt = source.mid(heading.position);
                found = true;
                for (int i = at + 1; i < meta.headings.size(); ++i)
                    if (meta.headings[i].level <= heading.level) {
                        excerpt.truncate(meta.headings[i].position - heading.position);
                        break;
                    }
            }
        }
        if (!found) result["missingAnchor"] = true;
    }
    // Block ids (`text ^id`) are addresses, not content; the card shows text only.
    static const QRegularExpression blockId(QStringLiteral("[ \\t]+\\^[A-Za-z0-9-]+[ \\t]*$"),
                                            QRegularExpression::MultilineOption);
    excerpt.remove(blockId);
    // The nested Markdown renderer guards its own ancestor stack. Also
    // include the containing page, which sits outside that renderer.
    if (excerpt.contains("![[")) {
        const auto links = MarkdownMetadata::parse(excerpt).links;
        for (auto link = links.crbegin(); link != links.crend(); ++link)
            if (link->embed && index.resolve(link->target, path) == origin.toLocalFile())
                excerpt.remove(link->start, 1);
    }
    result["text"] = excerpt.trimmed();
    return result;
}

namespace {
QTextDocument *textDocument(QObject *object) {
    auto *quick = qobject_cast<QQuickTextDocument *>(object);
    return quick ? quick->textDocument() : qobject_cast<QTextDocument *>(object);
}
}

qreal EmbedLayout::top(QObject *document, int position) const {
    auto *doc = textDocument(document);
    if (!doc || position < 0 || position >= doc->characterCount()) return -1;
    return doc->documentLayout()->blockBoundingRect(doc->findBlock(position)).top();
}

bool EmbedLayout::hidden(QObject *document, int position) const {
    auto *doc = textDocument(document);
    if (!doc || position < 0 || position >= doc->characterCount()) return false;
    return !doc->findBlock(position).isVisible();
}

namespace {
struct CoveredByCard : QTextBlockUserData {};
}

bool EmbedLayout::covered(const QTextBlock &block) {
    return block.isValid() && dynamic_cast<CoveredByCard *>(block.userData());
}

bool EmbedLayout::space(QObject *document, const QVariantList &cards) {
    auto *doc = textDocument(document);
    if (!doc) return false;
    if (cards.isEmpty() && spaced.isEmpty()) return false;
    bool changed = false;
    if (observed != doc) {
        observed = doc;
        connect(doc->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
                this, &EmbedLayout::reflow);
    }
    // Additional layout formats do not change text, undo history or the dirty
    // flag. They can be discarded by a highlight pass, so restore on reflow.
    constexpr int key = QTextFormat::UserProperty + 374;
    QList<QTextBlock> next;
    auto setHeight = [&](QTextBlock block, int height) {
        if (!block.isValid() || !block.layout()) return;
        auto *layout = block.layout();
        auto formats = layout->formats();
        formats.removeIf([&](const auto &range) { return range.format.hasProperty(key); });
        if (height > 0) {
            QTextCharFormat format;
            format.setProperty(key, true);
            format.setForeground(Qt::transparent);
            format.setFontStretch(1);
            format.setProperty(QTextFormat::FontPixelSize, 1);
            formats.append({0, block.length() - 1, format});
            QFont font = doc->defaultFont();
            font.setPixelSize(100);
            const auto size = qMax(1, qCeil(height * 100 / (Typography::lineRatio() * QFontMetricsF(font).height())));
            format.setProperty(QTextFormat::FontPixelSize, size);
            formats.append({0, 1, format});
            next << block;
        }
        if (layout->formats() == formats) return;
        changed = true;
        layout->setFormats(formats);
        doc->markContentsDirty(block.position(), block.length());
    };
    // A card over several lines (a ```base block) keeps its first line for
    // the space and hides the rest; visibility is layout state, like folds.
    QList<QTextBlock> cover;
    int from = -1, to = -1;
    const auto touch = [&](const QTextBlock &block) {
        if (from < 0 || block.position() < from) from = block.position();
        to = qMax(to, block.position() + block.length());
    };
    for (const auto &card : cards) {
        const auto item = card.toMap();
        auto block = doc->findBlock(item["start"].toInt());
        if (!block.isValid()) continue;
        const QString line = block.text().trimmed();
        const bool fenced = item["base"].toBool() && (line.startsWith("```") || line.startsWith("~~~"));
        if (!line.startsWith("![") && item["video"].toString().isEmpty() && !fenced) continue;
        spaced.removeAll(block);
        setHeight(block, item["height"].toInt());
        if (!fenced) continue;
        const int end = item["end"].toInt();
        for (auto rest = block.next(); rest.isValid() && rest.position() < end; rest = rest.next()) {
            cover << rest;
            if (!covered(rest)) rest.setUserData(new CoveredByCard);
            if (rest.isVisible() && block.isVisible()) {
                rest.setVisible(false);
                touch(rest);
            }
        }
    }
    for (auto block : std::as_const(spaced)) setHeight(block, 0);
    spaced = next;
    // Lines no card covers any more show again, unless a fold above hides them.
    for (auto block : std::as_const(hiddenBlocks)) {
        if (!block.isValid() || cover.contains(block)) continue;
        block.setUserData(nullptr);
        auto above = block.previous();
        while (above.isValid() && covered(above)) above = above.previous();
        const bool visible = !above.isValid() || above.isVisible();
        if (block.isVisible() != visible) {
            block.setVisible(visible);
            touch(block);
        }
    }
    hiddenBlocks = cover;
    if (from >= 0) {
        const int length = qMin(to, doc->characterCount()) - from;
        doc->markContentsDirty(from, length);
        emit doc->contentsChange(from, length, length);
        changed = true;
    }
    return changed;
}
