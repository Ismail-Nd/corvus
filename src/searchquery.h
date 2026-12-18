#pragma once

#include "noteindex.h"
#include <functional>

// Parse once per query. The predicate may narrow evaluation to a line, task,
// paragraph or section while retaining document-relative highlight positions.
class SearchQuery {
public:
    explicit SearchQuery(QString input, bool matchCase = false, bool regex = false);
    QString error() const { return m_error; }
    QVariantMap match(const IndexedNote &note, bool pinned = false) const;
    NoteIndex::Rows search(const NoteIndex &index) const;

private:
    struct Scope {
        const IndexedNote &note;
        QStringView text;
        int offset; // -1 for non-document fields
        bool includeFile;
        bool tag = false;
    };
    using Hits = QList<QPair<int, int>>;
    using Predicate = std::function<bool(const Scope &, Hits &)>;
    Predicate expression(bool sensitive);
    Predicate atom(bool sensitive);
    Predicate scoped(const QString &field, Predicate child);
    Predicate fail(const QString &error);
    bool eat(const QString &token);
    void skipSpace();
    QString input, m_error;
    int pos = 0, depth = 0;
    bool regex;
    Predicate predicate;
};
