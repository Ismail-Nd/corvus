#include "graphmodel.h"
#include "searchquery.h"
#include "coverrenderer.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>

namespace {

// Every tag keeps one colour from session to session: its hue comes from the
// tag's top-level name, so #work and #work/client share a family.
QColor tagColor(const QString &tag) {
    const QString root = tag.section(QLatin1Char('/'), 0, 0).toLower();
    const uint hue = qHash(root, 0x5eed) % 360;
    return QColor::fromHsl(int(hue), 170, 150);
}
using Node = GraphData::Node;

void addTarget(QList<Node> &targets, const QString &root, const IndexedNote &note,
               QString target, bool attachments, bool missing) {
    if (target.isEmpty() || target.startsWith("//") || !QUrl(target).scheme().isEmpty())
        return;
    target = QUrl::fromPercentEncoding(target.toUtf8());
    const QString ext = QFileInfo(target).suffix().toLower();
    if (!ext.isEmpty() && ext != "md" && ext != "markdown") {
        if (!attachments)
            return;
        // Only resolve files inside the vault. An attachment is a leaf, never
        // opened as a Markdown document or passed to an external viewer.
        for (const auto &dir : {QFileInfo(note.path).absolutePath(), root}) {
            const QString path = QDir::cleanPath(QDir(dir).absoluteFilePath(target));
            if (!NoteIndex::inside(root, path))
                continue;
            const QFileInfo file(path);
            if (file.isFile() && NoteIndex::inside(root, file.canonicalFilePath())) {
                targets.append({path, file.fileName(), GraphData::Attachment, {}});
                return;
            }
        }
    } else if (missing) {
        targets.append({"?" + target.toCaseFolded(), target, GraphData::Missing, {}});
    }
}

GraphData subset(const GraphData &all, const QString &center, int depth, bool orphans) {
    if (depth == 0 && orphans)
        return all;
    QList<int> ids(all.nodes.size(), -1);
    if (depth > 0) {
        for (int i = 0; i < all.nodes.size(); ++i)
            if (all.nodes[i].key == center)
                ids[i] = 0;
        // Walk both incoming and outgoing edges, one layer per pass.
        for (int d = 0; d < depth; ++d) {
            for (const auto edge : all.edges) {
                if (ids[edge.from] == d && ids[edge.to] < 0)
                    ids[edge.to] = d + 1;
                if (ids[edge.to] == d && ids[edge.from] < 0)
                    ids[edge.from] = d + 1;
            }
        }
    }
    GraphData graph;
    graph.error = all.error;
    for (int i = 0; i < all.nodes.size(); ++i) {
        if (depth ? ids[i] < 0 : !all.nodes[i].degree)
            continue;
        ids[i] = graph.nodes.size();
        auto node = all.nodes[i];
        node.degree = 0;
        graph.nodes.append(node);
    }
    for (const auto edge : all.edges) {
        const int a = ids[edge.from], b = ids[edge.to];
        if (a >= 0 && b >= 0) {
            graph.edges.append({a, b});
            ++graph.nodes[a].degree;
            ++graph.nodes[b].degree;
        }
    }
    return graph;
}
}

GraphData GraphModel::update(const NoteIndex &index, const QVariantMap &options) {
    GraphData graph;
    auto filters = options;
    const QString center = filters.take("center").toString();
    const int depth = qBound(0, filters.take("depth").toInt(), 3);
    const bool orphans = filters.contains("orphans") ? filters.take("orphans").toBool() : true;
    const bool tags = filters.value("tags").toBool(), attachments = filters.value("attachments").toBool();
    const bool missing = filters.value("missing").toBool();
    const QString query = filters.value("query").toString().trimmed();
    const SearchQuery search(query);
    if (!query.isEmpty())
        graph.error = search.error();
    QList<QPair<SearchQuery, QColor>> groups;
    for (const auto &entry : filters.value("groups").toList()) {
        const auto group = entry.toMap();
        const QString term = group.value("query").toString().trimmed();
        if (!term.isEmpty())
            groups.append({SearchQuery(term), group.value("color").value<QColor>()});
    }

    if (m_options != filters) {
        m_sources.clear();
        m_options = filters;
    }
    m_sources.removeIf([&](auto it) { return !index.notes.contains(it.key()); });
    QHash<QString, QColor> swatches;
    QHash<QString, int> ids;
    for (const auto &note : index.notes) {
        auto &source = m_sources[note.path];
        // A change of target names can re-resolve links even in untouched
        // notes. Conversely, typing elsewhere keeps the same shared strings.
        if (source.node.key.isEmpty() || source.text.constData() != note.text.constData()
            || source.resolved != note.resolved || source.node.title != note.title) {
            source = {note.text, note.resolved, {note.path, note.title, GraphData::Note, {}}, {}};
            source.included = query.isEmpty() || !search.match(note).isEmpty();
            if (!source.included)
                continue;
            for (const auto &group : std::as_const(groups)) {
                if (!group.first.match(note).isEmpty()) {
                    source.node.color = group.second;
                    break;
                }
            }
            if (!source.node.color.isValid() && note.metadata.property("cover")) {
                // Sample the same gradient/image renderer as the document.
                // Repeated presets only need one thumbnail per update.
                auto cover = CoverRenderer().parse(note.text.left(note.metadata.body));
                const auto spec = cover.value("cover").toString();
                if (!spec.isEmpty()) {
                    auto &swatch = swatches[spec];
                    if (!swatch.isValid()) {
                        cover.insert("accent", filters.value("accent"));
                        cover.insert("hue", filters.value("hue"));
                        cover.insert("root", index.root);
                        cover.remove("cover-grain");
                        cover.remove("cover-blur");
                        swatch = CoverRenderer::render(cover, {9, 9}).pixelColor(4, 4);
                    }
                    source.node.color = swatch;
                }
            }
            for (int i = 0; i < note.metadata.links.size(); ++i) {
                const auto &link = note.metadata.links[i];
                if (const auto path = note.resolved.value(i); !path.isEmpty())
                    source.targets.append({path, {}, GraphData::Note, {}});
                else if (attachments || missing)
                    addTarget(source.targets, index.root, note, link.target, attachments, missing);
            }
            if (attachments) {
                // The metadata index deliberately omits Markdown images.
                static const QRegularExpression image(R"re(!\[[^\]\n]*\]\(\s*(?:<([^>]+)>|([^\s)]+)))re");
                auto matches = image.globalMatch(note.text, note.metadata.body);
                while (matches.hasNext()) {
                    const auto match = matches.next();
                    if (std::any_of(note.metadata.code.begin(), note.metadata.code.end(), [&](auto span) {
                            return match.capturedStart() >= span.start && match.capturedStart() < span.start + span.length;
                        }))
                        continue;
                    addTarget(source.targets, index.root, note, match.captured(1) + match.captured(2), true, false);
                }
            }
            if (tags)
                for (const auto &tag : note.metadata.tags)
                    source.targets.append({"#" + tag, "#" + tag, GraphData::Tag, tagColor(tag)});
        }
        if (source.included) {
            ids.insert(note.path, graph.nodes.size());
            graph.nodes.append(source.node);
        }
    }

    const int count = graph.nodes.size();
    for (int from = 0; from < count; ++from) {
        QSet<int> seen;
        const auto &targets = m_sources.constFind(graph.nodes.at(from).key)->targets;
        for (const auto &target : targets) {
            int to = ids.value(target.key, -1);
            if (to < 0 && target.kind != GraphData::Note) {
                to = graph.nodes.size();
                ids.insert(target.key, to);
                graph.nodes.append(target);
            }
            if (to < 0 || from == to || seen.contains(to))
                continue;
            seen.insert(to);
            graph.edges.append({from, to});
            ++graph.nodes[from].degree;
            ++graph.nodes[to].degree;
        }
    }
    return subset(graph, center, depth, orphans);
}
