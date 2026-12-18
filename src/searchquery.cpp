#include "searchquery.h"
#include <QtConcurrent/QtConcurrentMap>
#include "markdownhighlighter.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QScopeGuard>

SearchQuery::SearchQuery(QString text, bool sensitive, bool useRegex)
    : input(text.trimmed()), regex(useRegex) {
    if (input.isEmpty())
        return;
    predicate = expression(sensitive);
    if (pos != input.size())
        fail(QObject::tr("Unexpected closing bracket"));
}

SearchQuery::Predicate SearchQuery::fail(const QString &message) {
    if (m_error.isEmpty())
        m_error = message;
    return [](const Scope &, Hits &) { return false; };
}

void SearchQuery::skipSpace() {
    while (pos < input.size() && input.at(pos).isSpace())
        ++pos;
}

bool SearchQuery::eat(const QString &token) {
    skipSpace();
    if (!QStringView(input).mid(pos).startsWith(token))
        return false;
    pos += token.size();
    return true;
}

SearchQuery::Predicate SearchQuery::expression(bool sensitive) {
    QList<QList<Predicate>> alternatives;
    do {
        QList<Predicate> terms;
        skipSpace();
        while (pos < input.size() && input.at(pos) != ')' && input.at(pos) != ']') {
            if (!terms.isEmpty() && QStringView(input).mid(pos, 2) == u"OR"
                && (pos + 2 == input.size() || input.at(pos + 2).isSpace()))
                break;
            terms.append(atom(sensitive));
            if (!m_error.isEmpty())
                return fail(m_error);
            skipSpace();
        }
        if (terms.isEmpty())
            return fail(QObject::tr("Expected a search term"));
        alternatives.append(terms);
    } while (eat("OR"));

    return [alternatives](const Scope &scope, Hits &hits) {
        bool matched = false;
        for (const auto &terms : alternatives) {
            Hits found;
            if (std::all_of(terms.cbegin(), terms.cend(), [&](const auto &test) { return test(scope, found); })) {
                matched = true;
                hits += found;
            }
        }
        return matched;
    };
}

SearchQuery::Predicate SearchQuery::atom(bool sensitive) {
    ++depth;
    const auto pop = qScopeGuard([this] { --depth; });
    if (depth > 64)
        return fail(QObject::tr("Too many nested expressions"));
    if (eat("-")) {
        const auto child = atom(sensitive);
        return [child](const Scope &scope, Hits &) {
            Hits ignored;
            return !child(scope, ignored);
        };
    }
    if (eat("(")) {
        const auto child = expression(sensitive);
        if (!eat(")"))
            return fail(QObject::tr("Missing closing parenthesis"));
        return child;
    }
    if (eat("[")) {
        const int start = pos;
        while (pos < input.size() && input.at(pos) != ':' && input.at(pos) != ']')
            ++pos;
        const QString key = input.mid(start, pos - start).trimmed();
        if (key.isEmpty())
            return fail(QObject::tr("Expected a property name"));
        Predicate test;
        bool empty = false;
        if (eat(":")) {
            if (QStringView(input).mid(pos).startsWith(u"null]")) {
                pos += 4;
                empty = true;
            } else {
                test = expression(sensitive);
            }
        }
        if (!eat("]"))
            return fail(QObject::tr("Missing closing bracket"));
        return [key, test, empty](const Scope &scope, Hits &hits) {
            const auto *prop = scope.note.metadata.property(key);
            if (!prop)
                return false;
            const QString text = prop->value.typeId() == QMetaType::QStringList
                ? prop->value.toStringList().join(", ") : prop->value.toString();
            if (empty)
                return text.isEmpty();
            return !test || test({scope.note, text, -1, false}, hits);
        };
    }
    // is:orphan, notes with no links in or out; is:unresolved, notes with a
    // link to a note that does not exist yet, each such link a hit.
    if (eat("is:")) {
        if (eat("orphan"))
            return [](const Scope &s, Hits &) { return s.note.orphan(); };
        if (eat("unresolved")) {
            return [](const Scope &s, Hits &hits) {
                bool found = false;
                const int end = s.offset + int(s.text.size());
                for (int i = 0; i < s.note.metadata.links.size(); ++i) {
                    if (!s.note.unresolvedLink(i))
                        continue;
                    const auto &link = s.note.metadata.links.at(i);
                    if (s.offset < 0) {
                        found = true;
                    } else if (link.start >= s.offset && link.start + link.length <= end) {
                        hits.append({link.start, link.length});
                        found = true;
                    }
                }
                return found;
            };
        }
        return fail(QObject::tr("Use is:orphan or is:unresolved"));
    }
    static const QStringList fields{"match-case", "ignore-case", "content", "file", "path", "tag",
                                    "task", "task-todo", "task-done", "line", "block", "section"};
    for (const auto &field : fields) {
        if (!eat(field + ':'))
            continue;
        if (field.endsWith("-case"))
            return atom(field == "match-case");
        return scoped(field, atom(sensitive));
    }
    const bool quoted = eat("\"");
    const bool delimited = !quoted && eat("/");
    const QChar delim = quoted ? '"' : '/';
    QString term;
    if (quoted || delimited) {
        while (pos < input.size() && input.at(pos) != delim) {
            if (input.at(pos) == '\\' && pos + 1 < input.size()) {
                if (input.at(pos + 1) != delim)
                    term += '\\';
                ++pos;
            }
            term += input.at(pos++);
        }
        if (pos == input.size())
            return fail(QObject::tr("Missing closing quote or slash"));
        ++pos;
    } else {
        const int start = pos;
        while (pos < input.size() && !input.at(pos).isSpace() && input.at(pos) != ')' && input.at(pos) != ']')
            ++pos;
        term = input.mid(start, pos - start);
    }
    if (term.isEmpty())
        return fail(QObject::tr("Expected a search term"));
    const bool pattern = delimited || (regex && !quoted);
    QRegularExpression re;
    if (pattern) {
        re.setPattern(term);
        if (!sensitive)
            re.setPatternOptions(QRegularExpression::CaseInsensitiveOption);
        if (!re.isValid())
            return fail(re.errorString());
    } else if (!sensitive) {
        term = MarkdownHighlighter::searchFolded(term);
    }
    return [term, re, sensitive, pattern](const Scope &s, Hits &hits) {
        const auto matches = [&](QStringView value, int offset) {
            bool found = false;
            if (pattern) {
                auto iter = re.globalMatchView(value);
                while (iter.hasNext()) {
                    const auto m = iter.next();
                    found = true;
                    if (offset >= 0)
                        hits.append({offset + int(m.capturedStart()), int(m.capturedLength())});
                }
            } else {
                QString folded;
                if (!sensitive) {
                    if (offset >= 0) {
                        value = QStringView(s.note.foldedText).mid(offset, value.size());
                    } else {
                        folded = MarkdownHighlighter::searchFolded(value.toString());
                        value = folded;
                    }
                }
                if (s.tag)
                    return value == term || value == "#" + term;
                for (int at = value.indexOf(term); at >= 0; at = value.indexOf(term, at + term.size())) {
                    found = true;
                    if (offset >= 0)
                        hits.append({offset + at, int(term.size())});
                }
            }
            return found;
        };
        if (matches(s.text, s.offset))
            return true;
        if (!s.includeFile)
            return false;
        if (!pattern && !sensitive)
            return s.note.foldedFileName.contains(term);
        return matches(s.note.fileName, -1);
    };
}

SearchQuery::Predicate SearchQuery::scoped(const QString &name, Predicate child) {
    enum Field { File, Path, Tag, Content, Task, TaskTodo, TaskDone, Section, Block, Line };
    static const QHash<QString, Field> fields{
        {"file", File}, {"path", Path}, {"tag", Tag}, {"content", Content}, {"task", Task},
        {"task-todo", TaskTodo}, {"task-done", TaskDone}, {"section", Section}, {"block", Block}, {"line", Line}};
    const Field field = fields.value(name, Line);
    return [field, child](const Scope &s, Hits &hits) {
        const auto &note = s.note;
        if (field == File || field == Path)
            return child({note, field == File ? note.fileName : note.relativePath, -1, false}, hits);
        if (field == Tag) {
            for (const auto &tag : note.tagPaths) {
                const QString value = "#" + tag;
                if (child({note, value, -1, false, true}, hits))
                    return true;
            }
            return false;
        }
        if (field == Content)
            return child({note, s.text, s.offset, false}, hits);
        if (s.offset < 0)
            return false;
        bool matched = false;
        const int end = s.offset + s.text.size();
        const QStringView text(note.text);
        auto check = [&](int start, int stop) {
            if (start >= s.offset && stop <= end && start < stop)
                matched |= child({note, text.mid(start, stop - start), start, false}, hits);
        };
        if (field == Task || field == TaskTodo || field == TaskDone) {
            for (const auto &task : note.metadata.tasks)
                if (field == Task || task.done == (field == TaskDone))
                    check(task.position, task.position + task.length);
        } else if (field == Section) {
            int start = s.offset;
            for (const auto &heading : note.metadata.headings)
                if (heading.position > start && heading.position < end) {
                    check(start, heading.position);
                    start = heading.position;
                }
            check(start, end);
        } else {
            // Lines, or paragraphs: runs of lines up to a blank one.
            int start = s.offset;
            for (int at = start; at < end;) {
                int newline = text.indexOf(u'\n', at);
                if (newline < 0 || newline >= end)
                    break;
                if (field == Line) {
                    check(start, newline);
                    start = at = newline + 1;
                    continue;
                }
                int next = newline + 1;
                while (next < end && (text.at(next) == u' ' || text.at(next) == u'\t' || text.at(next) == u'\r'))
                    ++next;
                if (next < end && text.at(next) == u'\n') {
                    check(start, newline);
                    while (next < end && text.at(next).isSpace())
                        ++next;
                    start = next;
                }
                at = qMax(next, newline + 1);
            }
            check(start, end);
        }
        return matched;
    };
}

QVariantMap SearchQuery::match(const IndexedNote &note, bool pinned) const {
    Hits hits;
    if (!m_error.isEmpty() || !predicate || !predicate({note, note.text, 0, true}, hits))
        return {};
    std::sort(hits.begin(), hits.end());
    hits.erase(std::unique(hits.begin(), hits.end()), hits.end());
    QVariantList matches;
    const QStringView text(note.text);
    int line = 0, counted = 0;
    for (const auto &hit : std::as_const(hits)) {
        line += text.mid(counted, hit.first - counted).count(u'\n');
        counted = hit.first;
        matches.append(note.context(hit.first, hit.second, line));
        if (matches.size() == 50)
            break;
    }
    return note.grouped(matches, hits.size(), pinned);
}

NoteIndex::Rows SearchQuery::search(const NoteIndex &index) const {
    // Notes are independent and the predicate only reads, so every core helps.
    QList<const IndexedNote *> notes;
    notes.reserve(index.notes.size());
    for (const auto &note : index.notes)
        notes.append(&note);
    auto rows = QtConcurrent::blockingMapped<NoteIndex::Rows>(
        notes, [this](const IndexedNote *note) { return match(*note); });
    rows.removeIf([](const QVariantMap &row) { return row.isEmpty(); });
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        const auto left = a.value("matchCount").toInt(), right = b.value("matchCount").toInt();
        return left == right ? a.value("title").toString().compare(b.value("title").toString(), Qt::CaseInsensitive) < 0 : left > right;
    });
    return rows;
}
