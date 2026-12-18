#pragma once

#include "noteindex.h"
#include <QColor>

// A compact, immutable frame for the layout and scene graph. Keys survive
// filtering and reindexing. Only Note keys can be sent to the editor.
struct GraphData {
    enum Kind { Note, Tag, Missing, Attachment };
    struct Node {
        QString key, title;
        Kind kind;
        QColor color;
        int degree = 0;
    };
    struct Edge {
        int from, to;
        bool operator==(const Edge &other) const { return from == other.from && to == other.to; }
    };
    QList<Node> nodes;
    QList<Edge> edges;
    QString error;
};

// Used on the layout thread. Snapshot strings and resolved link lists are
// implicitly shared. No document text goes to the render thread.
class GraphModel {
public:
    GraphData update(const NoteIndex &index, const QVariantMap &options);

private:
    struct Source {
        QString text;
        QStringList resolved;
        GraphData::Node node;
        QList<GraphData::Node> targets;
        bool included = false;
    };
    QHash<QString, Source> m_sources;
    QVariantMap m_options;
};
