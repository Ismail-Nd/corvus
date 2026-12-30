#include "legacy.h"
#include "noteindex.h"
#include "backend.h"
#include "markdownhighlighter.h"

#include <QDir>
#include <QFile>
#include <QUrl>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QtConcurrent/QtConcurrentMap>
#include <tuple>

namespace {
QString stem(QString name) {
    if (name.endsWith(".md", Qt::CaseInsensitive))
        name.chop(3);
    return name;
}

int subsequence(const QString &text, const QString &query) {
    if (query.isEmpty())
        return 0;
    const int contiguous = text.indexOf(query);
    if (contiguous >= 0)
        return text == query ? 10000 : contiguous == 0 ? 8000 : 6000 - qMin(contiguous, 999);

    int score = 3000;
    int from = 0;
    for (const QChar c : query) {
        const int at = text.indexOf(c, from);
        if (at < 0)
            return -1;
        if (at == 0 || !text.at(at - 1).isLetterOrNumber())
            score += 20;
        if (at == from)
            score += 10;
        score -= qMin(at - from, 100);
        from = at + 1;
    }
    return qBound(0, score, 4999);
}
}

int IndexedNote::score(const QString &query) const {
    int byTitle = subsequence(MarkdownHighlighter::searchFolded(title), query);
    for (const auto &alias : metadata.aliases)
        byTitle = qMax(byTitle, subsequence(MarkdownHighlighter::searchFolded(alias), query));
    const int byPath = subsequence(MarkdownHighlighter::searchFolded(relativePath), query);
    return qMax(byTitle >= 0 ? byTitle + 1000 : -1, byPath);
}

QVariantMap IndexedNote::row(bool pinned) const {
    QStringList links;
    for (const auto &link : metadata.links)
        links.append(link.target);
    return {{"path", path}, {"url", QUrl::fromLocalFile(path)}, {"relativePath", relativePath},
            {"folder", folder}, {"fileName", QFileInfo(path).fileName()}, {"title", title},
            {"snippet", metadata.snippet}, {"modified", modified}, {"wordCount", words},
            {"tags", metadata.tags}, {"links", links}, {"pinned", pinned}};
}

bool NoteIndex::inside(const QString &root, const QString &path) {
    return !root.isEmpty() && !path.isEmpty() &&
           (root == path || path.startsWith(root == "/" ? root : root + "/"));
}

struct LoadedNote {
    bool ok = false;
    IndexedNote note;
    QString error;
};

namespace {
// Pure, so a full scan can read and parse the notes on every core.
LoadedNote load(const QString &root, const QString &path) {
    LoadedNote result;
    const QFileInfo info(path);
    if (!info.isFile() || info.canonicalFilePath() != path ||
        info.suffix().compare("md", Qt::CaseInsensitive) != 0)
        return result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        result.error = QObject::tr("Could not read %1.").arg(path);
        return result;
    }
    IndexedNote &note = result.note;
    note.path = path;
    note.relativePath = QDir(root).relativeFilePath(path);
    note.folder = note.relativePath.section('/', 0, -2);
    note.fileName = info.fileName();
    note.foldedFileName = MarkdownHighlighter::searchFolded(note.fileName);
    note.modified = info.lastModified();
    note.created = info.birthTime();
    note.size = info.size();
    note.text = QString::fromUtf8(file.readAll());
    if (file.error() != QFileDevice::NoError) {
        result.error = QObject::tr("Could not read %1.").arg(path);
        return result;
    }
    note.foldedText = MarkdownHighlighter::searchFolded(note.text);
    note.metadata = MarkdownMetadata::parse(note.text);
    note.title = note.metadata.outline.value(0).toMap().value("title").toString();
    if (note.title.isEmpty())
        note.title = info.completeBaseName();
    note.words = Backend::countWords(note.text);
    note.tagPaths = note.allTags().values();
    note.names = qHashMulti(0, note.path, note.title.toCaseFolded(),
                            note.metadata.aliases.join(QChar(0x1f)).toCaseFolded());
    result.ok = true;
    return result;
}
}

void NoteIndex::store(const QString &path, const LoadedNote &loaded) {
    const auto old = notes.constFind(path);
    if (old != notes.cend() && !previous.contains(path))
        previous.insert(path, old->resolved);
    notes.remove(path);
    touched.insert(path);
    if (!loaded.error.isEmpty())
        error = loaded.error;
    if (loaded.ok)
        notes.insert(path, loaded.note);
}

void NoteIndex::readNote(const QString &path) {
    store(path, load(root, path));
}

void NoteIndex::update(const QSet<QString> &files, const QSet<QString> &directories) {
    error.clear();
    if (root.isEmpty())
        return;
    QSet<QString> pending = directories;
    if (files.isEmpty() && directories.isEmpty()) {
        notes.clear();
        folders.clear();
        attachmentsByFolder.clear();
        pending.insert(root);
        linked = false;
    }
    QStringList reads(files.cbegin(), files.cend());

    // Directory events report only the parent. Compare its immediate children,
    // descending into new folders only. Direct file events always re-read, even
    // for same-size edits inside a filesystem timestamp tick.
    while (!pending.isEmpty()) {
        const QString path = *pending.cbegin();
        pending.remove(path);
        const QFileInfo directory(path);
        if (!directory.isDir() || directory.canonicalFilePath() != path) {
            attachmentsByFolder.removeIf([&](auto it) { return inside(path, it.key()); });
            folders.removeIf([&](const QString &folder) { return inside(path, folder); });
            notes.removeIf([&](auto it) { return inside(path, it.key()); });
            if (path == root)
                error = QObject::tr("The notes folder is unavailable.");
            continue;
        }
        folders.insert(path);
        int attachments = 0;
        QSet<QString> children;
        const auto entries = QDir(path).entryInfoList(
            QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::NoSort);
        for (const auto &info : entries) {
            const QString child = info.absoluteFilePath();
            children.insert(child);
            if (info.isDir()) {
                if (!folders.contains(child))
                    pending.insert(child);
            } else if (info.suffix().compare("md", Qt::CaseInsensitive) == 0) {
                const auto previous = notes.constFind(child);
                if (previous == notes.cend() || previous->modified != info.lastModified() ||
                    previous->size != info.size())
                    reads.append(child);
            } else {
                ++attachments;
            }
        }
        attachmentsByFolder[path] = attachments;
        if (directories.isEmpty())
            continue;
        for (const QString &folder : std::as_const(folders))
            if (folder != root && QFileInfo(folder).absolutePath() == path && !children.contains(folder))
                pending.insert(folder);
        notes.removeIf([&](auto it) {
            return QFileInfo(it.key()).absolutePath() == path && !children.contains(it.key());
        });
    }

    reads.removeDuplicates();
    if (reads.size() > 16) {
        const QString base = root;
        const auto loaded = QtConcurrent::blockingMapped<QList<LoadedNote>>(
            reads, [base](const QString &path) { return load(base, path); });
        for (int i = 0; i < reads.size(); ++i)
            store(reads.at(i), loaded.at(i));
    } else {
        for (const QString &path : std::as_const(reads))
            readNote(path);
    }
    buildMetadata();
}

bool IndexedNote::noteLink(int i) const {
    if (i < 0 || i >= metadata.links.size())
        return false;
    if (!resolved.value(i).isEmpty())
        return true;
    const auto &target = metadata.links.at(i).target;
    const auto suffix = QFileInfo(target).suffix().toLower();
    return !target.isEmpty() && !target.startsWith(QStringLiteral("//")) && QUrl(target).scheme().isEmpty()
        && (suffix.isEmpty() || suffix == QStringLiteral("md") || suffix == QStringLiteral("markdown"));
}

bool IndexedNote::orphan() const {
    if (linked)
        return false;
    for (int i = 0; i < metadata.links.size(); ++i)
        if (noteLink(i))
            return false;
    return true;
}

bool IndexedNote::hasTag(const QString &tag) const {
    for (const auto &t : metadata.tags)
        if (t == tag || t.startsWith(tag + '/'))
            return true;
    return false;
}

QSet<QString> IndexedNote::allTags() const {
    QSet<QString> result;
    for (QString tag : metadata.tags) {
        while (!tag.isEmpty() && !result.contains(tag)) {
            result.insert(tag);
            const int slash = tag.lastIndexOf('/');
            if (slash < 0)
                break;
            tag.truncate(slash);
        }
    }
    return result;
}

// Context positions and ranges use the same UTF-16 offsets as the editor.
QVariantMap IndexedNote::context(int position, int length, int line) const {
    const int first = position ? text.lastIndexOf('\n', position - 1) + 1 : 0;
    const int start = qMax(first, position - 52);
    const int newline = text.indexOf('\n', position + length);
    const int end = qMin(start + 160, newline < 0 ? int(text.size()) : newline);
    const QString prefix = first < start ? QStringLiteral("…") : QString();
    const QString excerpt = prefix + text.mid(start, end - start).replace('\n', ' ');
    if (line < 0)
        line = QStringView(text).left(position).count('\n');
    QVariantList ranges{QVariantMap{{"start", position - start + prefix.size()},
                                    {"length", qMin(length, end - position)}}};
    return {{"position", position}, {"length", length}, {"line", line},
            {"context", excerpt}, {"ranges", ranges}};
}

QVariantMap IndexedNote::grouped(const QVariantList &matches, int count, bool pinned) const {
    auto result = row(pinned);
    result.insert("matches", matches);
    result.insert("matchCount", count);
    const auto first = matches.value(0).toMap();
    result.insert("matchStart", first.value("position", 0));
    result.insert("matchLength", first.value("length", 0));
    QVariantList ranges;
    if (count > 0) {
        result.insert("snippet", first.value("context"));
        for (const auto &hit : matches) {
            const auto entry = hit.toMap();
            if (entry.value("line") != first.value("line"))
                break;
            const int start = entry.value("position").toInt() - first.value("position").toInt()
                + first.value("ranges").toList().first().toMap().value("start").toInt();
            const int length = entry.value("length").toInt();
            if (start + length <= first.value("context").toString().size())
                ranges.append(QVariantMap{{"start", start}, {"length", length}});
        }
    }
    result.insert("matchRanges", ranges);
    return result;
}

QString NoteIndex::inferType(const MarkdownMetadata::Property &prop) {
    const QString key = prop.key.toCaseFolded();
    if (key == "tags" || key == "tag")
        return "tags";
    if (key == "alias" || key == "aliases")
        return "aliases";
    switch (prop.value.typeId()) {
    case QMetaType::QStringList: return "list";
    case QMetaType::Bool: return "checkbox";
    case QMetaType::Double: return "number";
    default: break;
    }
    const QString text = prop.value.toString();
    if (QDate::fromString(text, Qt::ISODate).isValid() && text.size() == 10)
        return "date";
    if (text.contains('T') && QDateTime::fromString(text, Qt::ISODate).isValid())
        return "datetime";
    return "text";
}

namespace {
QString typesFile(const QString &root) {
    if (root.isEmpty())
        return {};
    const QString path = Legacy::vaultDir(root) + "/types.json";
    if (QFileInfo(path).isSymLink() || QFileInfo(QFileInfo(path).absolutePath()).isSymLink())
        return {};
    return path;
}

const QStringList allowedTypes{"text", "number", "checkbox", "date", "datetime", "list", "tags", "aliases"};
}

QStringList NoteIndex::resolveLinks(const IndexedNote &note) const {
    QStringList result;
    result.reserve(note.metadata.links.size());
    for (const auto &link : note.metadata.links)
        result.append(resolve(link.target, note.path, link.wiki));
    return result;
}

void NoteIndex::buildMetadata() {
    registeredTypes.clear();
    inferredTypes.clear();
    keys.clear();
    tags.clear();
    const auto fileName = typesFile(root);
    QFile file(fileName);
    if (!fileName.isEmpty() && file.open(QIODevice::ReadOnly)) {
        auto obj = QJsonDocument::fromJson(file.readAll()).object();
        if (obj.value("types").isObject())
            obj = obj.value("types").toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it)
            if (allowedTypes.contains(it.value().toString()))
                registeredTypes.insert(it.key().toCaseFolded(), it.value().toString());
    }

    // What links can reach: paths, titles and aliases. While these stay the
    // same, an edit changes only the edited notes' own links.
    size_t signature = 0;
    for (const auto &note : std::as_const(notes))
        signature = qHashMulti(signature, note.names);
    const bool renamed = !linked || signature != names;
    if (renamed) {
        aliases.clear();
        titles.clear();
        paths.clear();
        suffixes.clear();
        for (const auto &note : std::as_const(notes)) {
            titles.insert(note.title.toCaseFolded(), note.path);
            for (const auto &alias : note.metadata.aliases)
                aliases.insert(alias.toCaseFolded(), note.path);
            QString suffix = stem(note.relativePath).toCaseFolded();
            paths.insert(suffix, note.path);
            while (!suffix.isEmpty()) {
                suffixes[suffix].append(note.path);
                const int slash = suffix.indexOf('/');
                if (slash < 0)
                    break;
                suffix.remove(0, slash + 1);
            }
        }
    }
    const auto link = [this](const IndexedNote &note) {
        for (int i = 0; i < note.resolved.size(); ++i) {
            const QString &target = note.resolved.at(i);
            if (!target.isEmpty() && target != note.path)
                incoming[target][note.path].append(i);
        }
    };
    if (renamed) {
        incoming.clear();
        const QList<QString> all = notes.keys();
        const auto resolved = QtConcurrent::blockingMapped<QList<QStringList>>(
            all, [this](const QString &path) { return resolveLinks(*notes.constFind(path)); });
        for (int i = 0; i < all.size(); ++i) {
            auto &note = notes[all.at(i)];
            note.resolved = resolved.at(i);
            link(note);
        }
    } else {
        for (const QString &path : std::as_const(touched)) {
            for (const QString &target : previous.value(path)) {
                const auto it = incoming.find(target);
                if (it == incoming.end())
                    continue;
                it->remove(path);
                if (it->isEmpty())
                    incoming.erase(it);
            }
            const auto it = notes.find(path);
            if (it == notes.end())
                continue;
            it->resolved = resolveLinks(*it);
            link(*it);
        }
    }
    for (auto &note : notes)
        note.linked = incoming.contains(note.path);
    touched.clear();
    previous.clear();
    names = signature;
    linked = true;

    QMap<QString, int> counts, own, properties;
    QSet<QString> parents;
    for (const auto &note : std::as_const(notes)) {
        for (const auto &tag : note.metadata.tags)
            ++own[tag];
        for (const auto &tag : note.tagPaths) {
            ++counts[tag];
            if (tag.contains('/'))
                parents.insert(tag.section('/', 0, -2));
        }
        for (const auto &prop : note.metadata.properties) {
            const QString key = prop.key.toCaseFolded();
            if (!inferredTypes.contains(key) && prop.value.isValid())
                inferredTypes[key] = inferType(prop);
            ++properties[key];
        }
    }
    QStringList sorted = counts.keys();
    // Compare segment by segment, so a-b never separates a from a/b.
    std::sort(sorted.begin(), sorted.end(), [](const QString &a, const QString &b) {
        return a.split('/') < b.split('/');
    });
    for (const auto &tag : std::as_const(sorted))
        tags.append({{"tag", tag}, {"name", tag.section('/', -1)}, {"parent", tag.section('/', 0, -2)},
                     {"depth", tag.count('/')}, {"noteCount", counts.value(tag)}, {"ownCount", own.value(tag)},
                     {"hasChildren", parents.contains(tag)}});
    for (auto it = properties.cbegin(); it != properties.cend(); ++it)
        keys.append({{"key", it.key()}, {"type", propertyType(it.key())}, {"noteCount", it.value()},
                     {"inferred", !registeredTypes.contains(it.key())}});
}

bool NoteIndex::isPdf(const QString &target) {
    return target.section('#', 0, 0).trimmed().endsWith(".pdf", Qt::CaseInsensitive);
}

QVariantMap NoteIndex::pdfLink(const QString &target, const QString &source, const QString &root, bool wiki) {
    if (!isPdf(target))
        return {};
    const QUrl url(target);
    if (!url.isRelative() && !url.isLocalFile())
        return {};
    const auto name = wiki && !url.isLocalFile() ? target.section('#', 0, 0).trimmed() : url.path();
    const QDir base(source.isEmpty() ? root : QFileInfo(source).absolutePath());
    QString path = QDir::cleanPath(base.absoluteFilePath(name));
    // Generated wiki links are vault-relative, Markdown destinations note-relative.
    if (wiki && !root.isEmpty() && !url.isLocalFile()) {
        const auto vaultPath = QDir::cleanPath(QDir(root).absoluteFilePath(name));
        if (QFileInfo(vaultPath).isFile() || !QFileInfo(path).isFile())
            path = vaultPath;
    }
    const QFileInfo file(path);
    QVariantMap link = pdfFragment(wiki ? target.section('#', 1).section('|', 0, 0) : url.fragment());
    link.insert("url", QUrl::fromLocalFile(path));
    link.insert("name", file.fileName());
    link.insert("path", path);
    link.insert("exists", file.isFile());
    return link;
}

QVariantMap NoteIndex::pdfFragment(const QString &fragment) {
    int page = 0, start = 0, end = 0;
    QString color;
    for (const auto &part : fragment.split('&', Qt::SkipEmptyParts)) {
        const auto key = part.section('=', 0, 0).trimmed();
        const auto value = part.section('=', 1).trimmed();
        if (key == "page") {
            page = qMax(0, value.toInt());
        } else if (key == "chars") {
            start = qMax(0, value.section('-', 0, 0).toInt());
            end = qMax(start, value.section('-', 1, 1).toInt());
        } else if (key == "color") {
            static const QRegularExpression name("^[A-Za-z]{1,16}$");
            if (name.match(value).hasMatch())
                color = value.toLower();
        }
    }
    return {{"page", page}, {"start", start}, {"end", end}, {"color", color}};
}

QString NoteIndex::resolve(QString target, const QString &source, bool wiki) const {
    if (target.startsWith("[[") && target.endsWith("]]"))
        target = target.mid(2, target.size() - 4);
    target = target.section('#', 0, 0).section('|', 0, 0).trimmed();
    if (isPdf(target))
        return {};
    if (wiki)
        target = target.section('^', 0, 0).trimmed();
    if (!wiki) {
        const QUrl url(target);
        if (!url.isRelative() && !url.isLocalFile())
            return {};
        target = url.isLocalFile() ? url.toLocalFile() : url.path();
    }
    if (target.isEmpty())
        return notes.contains(source) ? source : QString();
    if (target.startsWith('/') && !inside(root, target))
        target = QDir(root).filePath(target.mid(1));
    const QDir base(source.isEmpty() ? root : QFileInfo(source).absolutePath());
    const QString path = QDir::cleanPath(base.absoluteFilePath(target));
    if (notes.contains(path))
        return path;
    if (notes.contains(path + ".md"))
        return path + ".md";
    const QString relative = stem(QDir(root).relativeFilePath(path)).toCaseFolded();
    if (paths.contains(relative))
        return paths.value(relative);
    if (!wiki)
        return {};
    const auto key = stem(target).toCaseFolded();
    if (paths.contains(key))
        return paths.value(key);
    // Obsidian's rule for a name several notes share: the source's own folder
    // first, then the shortest path, then the first in path order.
    const auto candidates = suffixes.value(key);
    if (!candidates.isEmpty()) {
        const QString folder = source.isEmpty() ? root : QFileInfo(source).absolutePath();
        const auto rank = [&](const QString &path) {
            return std::make_tuple(QFileInfo(path).absolutePath() == folder ? 0 : 1, path.size(), path);
        };
        return *std::min_element(candidates.cbegin(), candidates.cend(),
            [&](const auto &a, const auto &b) { return rank(a) < rank(b); });
    }
    return aliases.value(key, titles.value(key));
}

QString NoteIndex::linkTextFor(const QString &path) const {
    const auto it = notes.constFind(path);
    if (it == notes.cend())
        return {};
    const QString name = stem(it->relativePath);
    for (int i = -1;; --i) {
        const auto suffix = name.section('/', i);
        if (suffix.size() >= name.size() || suffix.isEmpty())
            return name;
        if (suffixes.value(suffix.toCaseFolded()).size() == 1)
            return suffix;
    }
}

bool NoteIndex::linksTo(const IndexedNote &source, const QString &target) const {
    const auto it = incoming.constFind(target);
    return it != incoming.cend() && it->contains(source.path);
}

NoteIndex::Rows NoteIndex::outgoing(const QString &path) const {
    Rows rows;
    QHash<QString, int> seen;
    const auto note = notes.value(path);
    for (int i = 0; i < note.metadata.links.size(); ++i) {
        const auto &link = note.metadata.links.at(i);
        if (isPdf(link.target))
            continue;
        const auto to = i < note.resolved.size() ? note.resolved.at(i) : resolve(link.target, path, link.wiki);
        const auto id = to.isEmpty() ? link.target : to;
        if (seen.contains(id)) {
            auto &row = rows[seen.value(id)];
            row["count"] = row.value("count").toInt() + 1;
            continue;
        }
        seen[id] = rows.size();
        const auto dest = notes.value(to);
        rows.append({{"path", to}, {"url", QUrl::fromLocalFile(to)}, {"title", dest.title},
                     {"relativePath", dest.relativePath}, {"resolved", !to.isEmpty()}, {"target", link.target},
                     {"position", link.start}, {"length", link.length}, {"line", link.line},
                     {"anchor", link.anchor}, {"display", link.display}, {"wiki", link.wiki},
                     {"embed", link.embed}, {"count", 1}});
    }
    return rows;
}

NoteIndex::Rows NoteIndex::inbound(const QString &path) const {
    Rows rows;
    const auto refs = incoming.value(path);
    for (auto it = refs.cbegin(); it != refs.cend(); ++it) {
        const auto note = notes.value(it.key());
        QVariantList matches;
        for (int i : it.value()) {
            const auto &link = note.metadata.links.at(i);
            auto hit = note.context(link.start, link.length, link.line);
            hit.insert("display", link.display);
            hit.insert("anchor", link.anchor);
            hit.insert("embed", link.embed);
            matches.append(hit);
            if (matches.size() == 50)
                break;
        }
        rows.append(note.grouped(matches, it.value().size()));
    }
    return rows;
}

NoteIndex::Rows NoteIndex::mentions(const QString &path) const {
    Rows rows;
    if (!notes.contains(path))
        return rows;
    const auto current = notes.value(path);
    auto names = current.metadata.aliases;
    names << current.title << QFileInfo(path).completeBaseName();
    names.removeAll("");
    names.removeDuplicates();
    std::sort(names.begin(), names.end(), [](const auto &a, const auto &b) { return a.size() > b.size(); });
    for (auto &name : names)
        name = QRegularExpression::escape(name);
    const QRegularExpression pattern("(?<!\\w)(?:" + names.join('|') + ")(?!\\w)",
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    for (const auto &note : notes) {
        if (note.path == path)
            continue;
        QVariantList matches;
        int count = 0, line = 0, counted = 0;
        auto iter = pattern.globalMatch(note.text, note.metadata.body);
        while (iter.hasNext()) {
            const auto hit = iter.next();
            const auto &meta = note.metadata;
            const auto overlaps = [&](const auto &range) {
                return range.start < hit.capturedEnd() && range.start + range.length > hit.capturedStart();
            };
            if (std::any_of(meta.code.cbegin(), meta.code.cend(), overlaps)
                || std::any_of(meta.links.cbegin(), meta.links.cend(), overlaps))
                continue;
            if (++count <= 50) {
                line += QStringView(note.text).mid(counted, hit.capturedStart() - counted).count(u'\n');
                counted = int(hit.capturedStart());
                matches.append(note.context(hit.capturedStart(), hit.capturedLength(), line));
            }
        }
        if (count)
            rows.append(note.grouped(matches, count));
    }
    return rows;
}

NoteIndex::Rows NoteIndex::headings(const QString &path) const {
    Rows rows;
    const auto note = notes.value(path);
    for (const auto &h : note.metadata.headings)
        rows.append({{"title", h.title}, {"position", h.position}, {"level", h.level}, {"line", h.line}});
    return rows;
}

NoteIndex::Rows NoteIndex::blocks(const QString &path) const {
    Rows rows;
    const auto note = notes.value(path);
    for (const auto &b : note.metadata.blocks)
        rows.append({{"id", b.id}, {"text", b.text}, {"position", b.position}, {"line", b.line}});
    return rows;
}

int NoteIndex::findHeading(const QList<MarkdownMetadata::Heading> &headings, const QString &anchor) {
    const QString wanted = anchor.trimmed();
    if (wanted.isEmpty()) return -1;
    for (int i = 0; i < headings.size(); ++i)
        if (!headings[i].title.trimmed().compare(wanted, Qt::CaseInsensitive)) return i;
    static const QRegularExpression numbering(QStringLiteral("^\\s*(?:\\d+(?:\\.\\d+)*[.)]?|[IVXivx]+[.)])\\s+"));
    for (int i = 0; i < headings.size(); ++i) {
        QString title = headings[i].title.trimmed();
        title.remove(numbering);
        if (!title.compare(wanted, Qt::CaseInsensitive)) return i;
    }
    return -1;
}

QVariantMap NoteIndex::resolveAnchor(QString target, const QString &from) const {
    if (target.startsWith("[[") && target.endsWith("]]"))
        target = target.mid(2, target.size() - 4);
    const auto path = resolve(target, from);
    if (path.isEmpty())
        return {};
    target = target.section('|', 0, 0);
    static const QRegularExpression separator("[#^]");
    const auto start = target.indexOf(separator);
    const auto anchor = start < 0 ? QString() : target.mid(start).trimmed();
    const auto note = notes.value(path);
    const auto result = [&](int position, int line) {
        return QVariantMap{{"path", path}, {"url", QUrl::fromLocalFile(path)}, {"position", position}, {"line", line}};
    };
    if (anchor.startsWith('^') || anchor.startsWith("#^")) {
        for (const auto &block : note.metadata.blocks)
            if (block.id == anchor.section('^', -1))
                return result(block.position, block.line);
    } else if (!anchor.isEmpty()) {
        const int found = findHeading(note.metadata.headings, anchor.section('#', -1));
        if (found >= 0)
            return result(note.metadata.headings[found].position, note.metadata.headings[found].line);
    }
    return result(0, 0);
}

QString NoteIndex::propertyType(const QString &key) const {
    const auto normalized = key.toCaseFolded();
    return registeredTypes.value(normalized, inferredTypes.value(normalized, "text"));
}

bool NoteIndex::setPropertyType(const QString &key, const QString &type) {
    const auto path = typesFile(root);
    if (!allowedTypes.contains(type) || key.trimmed().isEmpty() || path.isEmpty()
            || !QDir(root).mkpath(".corvus"))
        return false;
    // Obsidian's shape, {"types": {key: type}}, keeping any other keys as found.
    QJsonObject document;
    QFile existing(path);
    if (existing.exists()) {
        if (!existing.open(QIODevice::ReadOnly))
            return false;
        const auto doc = QJsonDocument::fromJson(existing.readAll());
        if (!doc.isObject())
            return false;
        document = doc.object();
    }
    QJsonObject types = document.value("types").toObject();
    if (!document.contains("types")) {
        // A flat file from an earlier build: move its entries under "types".
        for (auto it = document.begin(); it != document.end();)
            if (it.value().isString()) {
                types.insert(it.key(), it.value());
                it = document.erase(it);
            } else {
                ++it;
            }
    }
    types.insert(key.toCaseFolded(), type);
    document.insert("types", types);
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const auto data = QJsonDocument(document).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return false;
    registeredTypes.insert(key.toCaseFolded(), type);
    for (auto &row : keys)
        if (row.value("key").toString() == key.toCaseFolded()) {
            row["type"] = type;
            row["inferred"] = false;
        }
    return true;
}

NoteIndex::Rows NoteIndex::properties(const QString &path) const {
    Rows rows;
    const auto note = notes.value(path);
    for (const auto &prop : note.metadata.properties) {
        const QString text = prop.value.typeId() == QMetaType::QStringList
            ? prop.value.toStringList().join(", ") : prop.value.toString();
        rows.append({{"key", prop.key}, {"value", prop.value}, {"text", text}, {"type", propertyType(prop.key)},
                     {"inferred", !registeredTypes.contains(prop.key.toCaseFolded())}});
    }
    return rows;
}

QVariantMap NoteIndex::graph() const {
    QVariantList nodes, edges;
    QHash<QString, int> degree;
    for (const auto &note : notes) {
        const auto sources = incoming.value(note.path);
        for (auto it = sources.cbegin(); it != sources.cend(); ++it) {
            edges.append(QVariantMap{{"source", it.key()}, {"target", note.path}});
            ++degree[note.path];
            ++degree[it.key()];
        }
    }
    for (const auto &note : notes)
        nodes.append(QVariantMap{{"path", note.path}, {"title", note.title}, {"tags", note.metadata.tags},
                                 {"links", degree.value(note.path)}});
    return {{"nodes", nodes}, {"edges", edges}};
}
