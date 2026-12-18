#include "frontmatterwriter.h"
#include "markdownmetadata.h"
#include "noteindex.h"

#include <QAbstractTextDocumentLayout>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>

namespace {
const QRegularExpression closer(QStringLiteral("\n(?:---|\\.\\.\\.)[ \\t]*\\r?(?:\n|$)"));
const QRegularExpression number(QStringLiteral("^[-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?$"));

QVariantMap edit(int start, int end, const QString &replacement) {
    return {{"start", start}, {"end", end}, {"replacement", replacement}};
}

QString quoted(QString text, const QString &previous = {}) {
    if (previous.startsWith('"') || text.contains('\n') || text.contains('\t')) {
        const auto json = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(json.sliced(1, json.size() - 2));
    }
    static const QRegularExpression special(QStringLiteral(
        "^[-?:,\\[\\]{}#&*!|>'\"%@`~]|[:,\\[\\]{}]|\\s#|^(?:true|false|null|yes|no|on|off|[+-]?\\.(?:inf|nan))$|^\\d{4}-\\d\\d-\\d\\d"),
        QRegularExpression::CaseInsensitiveOption);
    if (previous.startsWith('\'') || text.isEmpty() || text.trimmed() != text
            || special.match(text).hasMatch() || number.match(text).hasMatch())
        return "'" + text.replace("'", "''") + "'";
    return text;
}

// Locate a delimiter outside a quoted scalar, including YAML's doubled
// apostrophes and backslash escapes. Apostrophes inside plain words are data.
int delimiter(const QString &text, int begin, QChar token) {
    QChar quote;
    for (int i = begin; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (!quote.isNull()) {
            if (quote == '"' && c == '\\') ++i;
            else if (c == quote) {
                if (quote == '\'' && text.mid(i, 2) == "''") ++i;
                else quote = {};
            }
        } else if (c == token && (c != '#' || i == begin || text.at(i - 1).isSpace())) {
            return i;
        } else if ((c == '\'' || c == '"') && (i == begin || text.at(i - 1).isSpace()
                                               || text.at(i - 1) == '[' || text.at(i - 1) == ',')) {
            quote = c;
        }
    }
    return text.size();
}

struct Line {
    int start, end, next;
    QString before, scalar, after;
};

Line lineAt(const QString &text, int start, int prefix) {
    int end = text.indexOf('\n', start);
    const int next = end + 1;
    if (end > start && text.at(end - 1) == '\r') --end;
    const QString line = text.mid(start, end - start);
    int first = prefix;
    while (first < line.size() && line.at(first).isSpace()) ++first;
    int last = delimiter(line, first, '#');
    while (last > first && line.at(last - 1).isSpace()) --last;
    return {start, end, next, line.left(first), line.mid(first, last - first), line.mid(last)};
}

QString updatedLine(const Line &line, QString prefix, const QString &scalar) {
    if (!scalar.isEmpty() && !prefix.back().isSpace()) prefix += ' ';
    if (!scalar.isEmpty() && line.after.startsWith('#')) return prefix + scalar + " " + line.after;
    return prefix + scalar + line.after;
}

// Adding one item must not change the spelling or escaping of its neighbours.
QString listItem(const QString &value, const QString &token, const QStringList &original, int i) {
    if (!token.isEmpty() && i < original.size() && original.at(i) == value)
        return token;
    return quoted(value, token);
}

QString flowList(const QStringList &items, const QString &old, const QStringList &original) {
    const QString inner = old.startsWith('[') && old.endsWith(']') ? old.mid(1, old.size() - 2) : QString();
    QString result = "[";
    int pos = 0;
    for (int i = 0; i < items.size(); ++i) {
        if (i) result += ',';
        const int end = delimiter(inner, pos, ',');
        const QString token = pos < inner.size() ? inner.mid(pos, end - pos) : QString();
        const QString previous = token.trimmed();
        const int left = token.indexOf(previous);
        if (i && token.isEmpty()) result += ' ';
        result += token.left(left) + listItem(items.at(i), previous, original, i) + token.mid(left + previous.size());
        pos = end + 1;
    }
    return result + "]";
}
}

QVariantMap FrontmatterWriter::change(const QString &text, const QString &oldKey, const QString &newKey,
                                       const QString &type, const QVariant &value) const {
    const bool adding = oldKey.isEmpty();
    const bool deleting = newKey.isEmpty();
    const bool list = type == "list" || type == "aliases" || type == "tags";
    const auto failure = [](const QString &message) { return QVariantMap{{"error", message}}; };
    if ((adding && deleting) || newKey != newKey.trimmed() || newKey.contains(QRegularExpression("[\\r\\n]")))
        return failure(tr("Enter a property name"));
    const int bom = text.startsWith(QChar::ByteOrderMark) ? 1 : 0;
    const int newline = text.indexOf('\n');
    const QString eol = newline > 0 && text.at(newline - 1) == '\r' ? "\r\n" : "\n";
    const bool opens = text.mid(bom, 3 + eol.size()) == "---" + eol;
    const auto end = opens ? closer.match(text, bom + 3) : QRegularExpressionMatch();
    const bool header = end.hasMatch();
    const int close = header ? end.capturedStart() + 1 : bom;
    const auto data = MarkdownMetadata::parse(text.mid(bom, header ? end.capturedEnd() - bom : 0));
    const MarkdownMetadata::Property *target = nullptr;
    for (const auto &prop : data.properties) {
        if (!adding && prop.key == oldKey && !target)
            target = &prop;
        else if ((!deleting && !prop.key.compare(newKey, Qt::CaseInsensitive)) || prop.key == oldKey)
            return failure(tr("Property already exists"));
    }
    if (!adding && !target)
        return failure(tr("Property no longer exists"));

    Line key{};
    QList<Line> lines;
    QString prefix = quoted(newKey) + ": ";
    if (target) {
        int start = bom;
        for (int i = 0; i < target->line; ++i) start = text.indexOf('\n', start) + 1;
        const QString line = text.mid(start, text.indexOf('\n', start) - start);
        const int colon = delimiter(line, 0, ':');
        if (colon == line.size()) return failure(tr("Edit this property in Source mode"));
        key = lineAt(text, start, colon + 1);
        prefix = key.before;
        if (!deleting && newKey != oldKey) {
            const QString name = line.left(colon).trimmed();
            prefix.replace(0, name.size(), quoted(newKey, name));
        }
        if (!deleting && type.isEmpty())
            return edit(start, start + key.before.size(), prefix);

        // Only flat lists are editable. Never consume nested YAML, block
        // scalars, anchors or aliases whose meaning the editor cannot preserve.
        static const QRegularExpression item(QStringLiteral("^[ \\t]*-(?:[ \\t]|$)"));
        static const QRegularExpression complex(QStringLiteral("^[|>{&*!]|^\\[(?!.*\\]$)"));
        if (complex.match(key.scalar).hasMatch()) return failure(tr("Edit this property in Source mode"));
        for (int pos = key.next; pos < close;) {
            const auto row = lineAt(text, pos, 0);
            pos = row.next;
            if (row.scalar.isEmpty()) continue;
            const auto match = item.match(text.mid(row.start, row.end - row.start));
            if (!match.hasMatch() && row.before.isEmpty()) break;
            if (!match.hasMatch() || !key.scalar.isEmpty())
                return failure(tr("Edit this property in Source mode"));
            const auto entry = lineAt(text, row.start, match.capturedEnd());
            const bool plain = !entry.scalar.startsWith('"') && !entry.scalar.startsWith('\'');
            if (complex.match(entry.scalar).hasMatch() || (plain && entry.scalar.contains(": ")))
                return failure(tr("Edit this property in Source mode"));
            lines.append(entry);
        }
    }

    QString scalar = value.toString();
    const auto original = target ? target->value.toStringList() : QStringList();
    QStringList items;
    if (!deleting) {
        bool ok = true;
        if (list) {
            items = value.toStringList();
            if (type == "tags")
                for (auto &tag : items)
                    if (tag.startsWith('#')) tag.remove(0, 1);
            scalar = lines.isEmpty() || items.isEmpty() ? flowList(items, key.scalar, original) : QString();
        } else if (type == "text") {
            scalar = quoted(scalar, adding && newKey == "source" ? QStringLiteral("\"") : key.scalar);
        } else if (type == "checkbox") {
            scalar = value.toBool() ? "true" : "false";
        } else if (type == "number") {
            const double parsed = scalar.toDouble(&ok);
            ok = ok && qIsFinite(parsed) && number.match(scalar).hasMatch();
        } else if (type == "date") {
            ok = scalar.size() == 10 && QDate::fromString(scalar, Qt::ISODate).isValid();
        } else if (type == "datetime") {
            ok = scalar.contains('T') && QDateTime::fromString(scalar, Qt::ISODate).isValid();
        } else ok = false;
        if ((type == "date" || type == "datetime") && (key.scalar.startsWith('"') || key.scalar.startsWith('\'')))
            scalar = quoted(scalar, key.scalar);
        if (!ok || scalar.contains('\r')) return failure(tr("Invalid property value"));
    }
    if (adding) {
        const QString row = prefix + scalar + eol;
        return edit(close, close, header ? row : "---" + eol + row + "---" + eol);
    }

    // Leave standalone comments, blank lines and trailing spaces in place.
    // Even a removed list item's comment stays with the surrounding notes.
    const auto removeLine = [&text](const Line &line) {
        return line.after.contains('#') ? line.after + text.mid(line.end, line.next - line.end) : QString();
    };
    QString result = deleting ? removeLine(key) : updatedLine(key, prefix, scalar);
    int stop = deleting ? key.next : key.end;
    for (int i = 0; i < lines.size(); ++i) {
        const auto &line = lines.at(i);
        result += text.mid(stop, line.start - stop);
        if (i < items.size() && !deleting) {
            result += updatedLine(line, line.before, listItem(items.at(i), line.scalar, original, i));
            stop = line.end;
        } else {
            result += removeLine(line);
            stop = line.next;
        }
    }
    if (!lines.isEmpty() && !deleting) {
        for (int i = lines.size(); i < items.size(); ++i)
            result += eol + lines.last().before + quoted(items.at(i));
    }
    return edit(key.start, stop, result);
}

QVariantList FrontmatterWriter::rows() const {
    QVariantList rows;
    const auto data = MarkdownMetadata::parse(m_header);
    for (const auto &prop : data.properties) {
        const auto text = prop.value.typeId() == QMetaType::QStringList
            ? prop.value.toStringList().join(", ") : prop.value.toString();
        rows.append(QVariantMap{{"key", prop.key}, {"type", NoteIndex::inferType(prop)},
                                {"value", prop.value}, {"text", text}});
    }
    return rows;
}

void FrontmatterWriter::attach(QQuickTextDocument *quick) {
    if (!quick || m_doc == quick->textDocument()) return;
    if (m_doc) {
        disconnect(m_doc, nullptr, this, nullptr);
        disconnect(m_doc->documentLayout(), nullptr, this, nullptr);
    }
    m_doc = quick->textDocument();
    connect(m_doc, &QTextDocument::contentsChange, this, [this](int start, int, int) {
        // A body edit cannot change a closed header. For an unfinished
        // block we still watch for a newly typed closing delimiter.
        if (start <= m_header.size() || (m_header.isEmpty() && m_doc->firstBlock().length() == 4))
            updateHeader();
    });
    connect(m_doc->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
            this, &FrontmatterWriter::updateGeometry, Qt::QueuedConnection);
    updateHeader();
}

void FrontmatterWriter::updateHeader() {
    QString header;
    if (m_doc->firstBlock().text() == "---") {
        for (auto block = m_doc->firstBlock().next(); block.isValid(); block = block.next()) {
            const auto line = block.text();
            if (!line.startsWith("---") && !line.startsWith("...")) continue;
            if (line.trimmed() != "---" && line.trimmed() != "...") continue;
            QTextCursor cursor(m_doc);
            cursor.setPosition(qMin(block.position() + block.length(), m_doc->characterCount() - 1),
                               QTextCursor::KeepAnchor);
            header = cursor.selectedText().replace(QChar::ParagraphSeparator, '\n');
            break;
        }
    }
    if (m_header == header) return;
    m_header = header;
    emit headerChanged();
    QTimer::singleShot(0, this, &FrontmatterWriter::updateGeometry);
}

void FrontmatterWriter::updateGeometry() {
    if (!m_doc) return;
    auto *layout = m_doc->documentLayout();
    const auto body = m_doc->findBlock(m_header.size());
    const qreal top = m_header.isEmpty() ? 0 : !m_header.endsWith('\n') ? layout->documentSize().height()
        : layout->blockBoundingRect(body).top();
    if (qFuzzyCompare(top + 1, m_bodyTop + 1)) return;
    m_bodyTop = top;
    emit geometryChanged();
}
