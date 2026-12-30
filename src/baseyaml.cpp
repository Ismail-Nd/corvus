#include "baseyaml.h"

#include <QRegularExpression>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace {

struct Line {
    int indent;
    QString text; // without indentation or trailing comment
    int number;   // one-based, for errors
};

// Cuts a trailing comment that is outside quotes.
QString stripComment(const QString &line) {
    QChar quote;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (!quote.isNull()) {
            if (c == quote) {
                if (quote == '\'' && i + 1 < line.size() && line.at(i + 1) == '\'') ++i;
                else quote = QChar();
            } else if (c == '\\' && quote == '"') ++i;
        } else if (c == '"' || c == '\'') {
            if (i == 0 || line.at(i - 1).isSpace() || QStringLiteral("[{,:-").contains(line.at(i - 1)))
                quote = c;
        } else if (c == '#' && (i == 0 || line.at(i - 1).isSpace())) {
            return line.left(i);
        }
    }
    return line;
}

QString unquote(const QString &text, bool *quoted = nullptr) {
    if (quoted) *quoted = false;
    if (text.size() >= 2 && text.front() == '\'' && text.back() == '\'') {
        if (quoted) *quoted = true;
        return text.mid(1, text.size() - 2).replace("''", "'");
    }
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        if (quoted) *quoted = true;
        QString out;
        const QString body = text.mid(1, text.size() - 2);
        for (int i = 0; i < body.size(); ++i) {
            if (body.at(i) == '\\' && i + 1 < body.size()) {
                const QChar n = body.at(++i);
                out += n == 'n' ? QChar('\n') : n == 't' ? QChar('\t') : n;
            } else out += body.at(i);
        }
        return out;
    }
    return text;
}

QVariant scalar(const QString &raw) {
    const QString text = raw.trimmed();
    bool quoted = false;
    const QString value = unquote(text, &quoted);
    if (quoted) return value;
    if (text.isEmpty() || text == "~" || text == "null") return QVariant();
    if (text == "true") return true;
    if (text == "false") return false;
    static const QRegularExpression number(QStringLiteral("^[-+]?(\\d+\\.?\\d*|\\.\\d+)([eE][-+]?\\d+)?$"));
    if (number.match(text).hasMatch()) return text.toDouble();
    return text;
}

// Splits flow content at top-level commas.
QStringList splitFlow(const QString &body) {
    QStringList parts;
    int depth = 0, start = 0;
    QChar quote;
    for (int i = 0; i < body.size(); ++i) {
        const QChar c = body.at(i);
        if (!quote.isNull()) {
            if (c == quote) quote = QChar();
            else if (c == '\\' && quote == '"') ++i;
        } else if (c == '"' || c == '\'') quote = c;
        else if (c == '[' || c == '{') ++depth;
        else if (c == ']' || c == '}') --depth;
        else if (c == ',' && depth == 0) {
            parts.append(body.mid(start, i - start));
            start = i + 1;
        }
    }
    const QString last = body.mid(start);
    if (!last.trimmed().isEmpty() || !parts.isEmpty()) parts.append(last);
    return parts;
}

// Where a "key: value" splits, or -1. The colon must be followed by a space
// or end the text, and sit outside quotes and brackets.
int keyColon(const QString &text) {
    QChar quote;
    int depth = 0;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (!quote.isNull()) {
            if (c == quote) quote = QChar();
            else if (c == '\\' && quote == '"') ++i;
        } else if (c == '"' || (c == '\'' && (i == 0 || text.at(i - 1).isSpace() || text.at(i - 1) == '(')))
            quote = c;
        else if (c == '[' || c == '{' || c == '(') ++depth;
        else if (c == ']' || c == '}' || c == ')') --depth;
        else if (c == ':' && depth == 0 && (i + 1 == text.size() || text.at(i + 1).isSpace()))
            return i;
    }
    return -1;
}

QVariant flow(const QString &raw, QString *error);

QVariant value(const QString &raw, QString *error) {
    const QString text = raw.trimmed();
    if (text.startsWith('[') || text.startsWith('{')) return flow(text, error);
    return scalar(text);
}

QVariant flow(const QString &text, QString *error) {
    const QChar open = text.front();
    const QChar close = open == '[' ? ']' : '}';
    if (text.back() != close) {
        if (error && error->isEmpty()) *error = QStringLiteral("Unclosed %1").arg(open);
        return {};
    }
    const QStringList parts = splitFlow(text.mid(1, text.size() - 2));
    if (open == '[') {
        QVariantList list;
        for (const auto &part : parts) list.append(value(part, error));
        return list;
    }
    QVariantMap map;
    for (const auto &part : parts) {
        const QString item = part.trimmed();
        const int colon = keyColon(item);
        if (colon < 0) {
            if (!item.isEmpty()) map.insert(unquote(item), QVariant());
            continue;
        }
        map.insert(unquote(item.left(colon).trimmed()), value(item.mid(colon + 1), error));
    }
    return map;
}

class Parser {
public:
    Parser(const QList<Line> &lines, QString *error) : m_lines(lines), m_error(error) {}
    QVariant block(int indent) {
        if (m_pos >= m_lines.size()) return {};
        const Line &first = m_lines.at(m_pos);
        if (first.indent < indent) return {};
        if (isItem(first.text)) return list(first.indent);
        return map(first.indent);
    }
    bool done() const { return m_pos >= m_lines.size(); }
    int line() const { return m_pos < m_lines.size() ? m_lines.at(m_pos).number : 0; }

private:
    static bool isItem(const QString &text) { return text == "-" || text.startsWith("- "); }

    void fail(const QString &message) {
        if (m_error && m_error->isEmpty())
            *m_error = QStringLiteral("Line %1: %2").arg(line()).arg(message);
        m_pos = m_lines.size();
    }

    QVariant list(int indent) {
        QVariantList items;
        while (m_pos < m_lines.size()) {
            const Line &line = m_lines.at(m_pos);
            if (line.indent < indent || (line.indent == indent && !isItem(line.text))) break;
            if (line.indent > indent) {
                fail(QStringLiteral("Unexpected indentation"));
                break;
            }
            const QString rest = line.text.mid(1).trimmed();
            ++m_pos;
            if (rest.isEmpty()) {
                items.append(m_pos < m_lines.size() && m_lines.at(m_pos).indent > indent
                                 ? block(indent + 1) : QVariant());
                continue;
            }
            // "- key: value" opens a map whose further keys sit under the key.
            const int colon = (rest.startsWith('[') || rest.startsWith('{')) ? -1 : keyColon(rest);
            if (colon >= 0) {
                const int inner = indent + int(line.text.indexOf(rest));
                QVariantMap item;
                entry(item, rest, colon, inner);
                while (m_pos < m_lines.size() && m_lines.at(m_pos).indent == inner
                       && !isItem(m_lines.at(m_pos).text)) {
                    const Line &next = m_lines.at(m_pos);
                    const int c = keyColon(next.text);
                    if (c < 0) { fail(QStringLiteral("Expected key: value")); break; }
                    ++m_pos;
                    entry(item, next.text, c, inner);
                }
                items.append(item);
                continue;
            }
            items.append(value(rest, m_error));
        }
        return items;
    }

    QVariant map(int indent) {
        QVariantMap result;
        while (m_pos < m_lines.size()) {
            const Line &line = m_lines.at(m_pos);
            if (line.indent < indent) break;
            if (line.indent > indent) { fail(QStringLiteral("Unexpected indentation")); break; }
            if (isItem(line.text)) break;
            const int colon = keyColon(line.text);
            if (colon < 0) { fail(QStringLiteral("Expected key: value")); break; }
            ++m_pos;
            entry(result, line.text, colon, indent);
        }
        return result;
    }

    // One "key: value" line at `indent`; an empty value takes the block below.
    void entry(QVariantMap &map, const QString &text, int colon, int indent) {
        const QString key = unquote(text.left(colon).trimmed());
        const QString rest = text.mid(colon + 1).trimmed();
        if (rest == "|" || rest == ">" || rest.startsWith("|-") || rest.startsWith(">-")
            || rest.startsWith('&') || rest.startsWith('*') || rest.startsWith('!')) {
            fail(QStringLiteral("Block scalars, anchors and tags are not supported"));
            return;
        }
        if (!rest.isEmpty()) {
            map.insert(key, value(rest, m_error));
            return;
        }
        if (m_pos < m_lines.size()) {
            const Line &next = m_lines.at(m_pos);
            // A list may sit at the key's own indentation.
            if (next.indent > indent || (next.indent == indent && isItem(next.text))) {
                map.insert(key, block(next.indent));
                return;
            }
        }
        map.insert(key, QVariant());
    }

    const QList<Line> &m_lines;
    QString *m_error;
    int m_pos = 0;
};

bool plainSafe(const QString &text) {
    if (text.isEmpty() || text != text.trimmed()) return false;
    static const QRegularExpression unsafe(QStringLiteral("^[-?:,\\[\\]{}#&*!|>'\"%@`]|: | #|^(true|false|null|~)$"));
    if (unsafe.match(text).hasMatch()) return false;
    static const QRegularExpression number(QStringLiteral("^[-+]?(\\d+\\.?\\d*|\\.\\d+)([eE][-+]?\\d+)?$"));
    return !number.match(text).hasMatch() && !text.endsWith(':');
}

QString scalarText(const QVariant &value) {
    switch (value.typeId()) {
    case QMetaType::UnknownType: return QStringLiteral("null");
    case QMetaType::Bool: return value.toBool() ? "true" : "false";
    case QMetaType::Double:
    case QMetaType::Int:
    case QMetaType::LongLong: return QString::number(value.toDouble(), 'g', 15);
    default: break;
    }
    const QString text = value.toString();
    if (plainSafe(text)) return text;
    if (!text.contains('\'') && !text.contains('\n')) return '\'' + text + '\'';
    QString escaped = text;
    escaped.replace("\\", "\\\\").replace("\"", "\\\"").replace("\n", "\\n");
    return '"' + escaped + '"';
}

bool isList(const QVariant &v) { return v.typeId() == QMetaType::QVariantList || v.typeId() == QMetaType::QStringList; }
bool isMap(const QVariant &v) { return v.typeId() == QMetaType::QVariantMap; }

void writeValue(QString &out, const QVariant &value, int indent);

// Keys a base reads as a sentence come first, in this order; any others
// follow alphabetically, as the map holds them.
QStringList orderedKeys(const QVariantMap &map) {
    static const QStringList preferred{"type", "name", "filters", "and", "or", "not", "formulas",
                                       "properties", "displayName", "order", "sort", "property",
                                       "direction", "groupBy", "limit", "image", "summaries", "views"};
    QStringList keys;
    for (const auto &key : preferred)
        if (map.contains(key)) keys.append(key);
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        if (!preferred.contains(it.key())) keys.append(it.key());
    return keys;
}

void writeMap(QString &out, const QVariantMap &map, int indent, bool firstInline) {
    bool first = true;
    for (const auto &key : orderedKeys(map)) {
        if (!(first && firstInline)) out += QString(indent, ' ');
        first = false;
        out += scalarText(key) + ':';
        writeValue(out, map.value(key), indent + 2);
    }
}

void writeList(QString &out, const QVariantList &list, int indent) {
    for (const auto &item : list) {
        out += QString(indent, ' ') + '-';
        if (isMap(item) && !item.toMap().isEmpty()) {
            out += ' ';
            writeMap(out, item.toMap(), indent + 2, true);
        } else if (isList(item) && !item.toList().isEmpty()) {
            out += '\n';
            writeList(out, item.toList(), indent + 2);
        } else {
            out += ' ' + (isList(item) ? QStringLiteral("[]") : isMap(item) ? QStringLiteral("{}") : scalarText(item)) + '\n';
        }
    }
}

void writeValue(QString &out, const QVariant &value, int indent) {
    if (isMap(value) && !value.toMap().isEmpty()) {
        out += '\n';
        writeMap(out, value.toMap(), indent, false);
    } else if (isList(value) && !value.toList().isEmpty()) {
        const QVariantList list = value.toList();
        bool simple = list.size() <= 8;
        for (const auto &item : list) simple = simple && !isList(item) && !isMap(item);
        if (simple) {
            QStringList parts;
            for (const auto &item : list) {
                QString text = scalarText(item);
                static const QRegularExpression flowUnsafe(QStringLiteral("[,\\[\\]{}]"));
                if (flowUnsafe.match(text).hasMatch() && !text.startsWith('\'') && !text.startsWith('"'))
                    text = text.contains('\'') ? '"' + QString(text).replace("\\", "\\\\").replace("\"", "\\\"") + '"'
                                              : '\'' + text + '\'';
                parts.append(text);
            }
            out += " [" + parts.join(", ") + "]\n";
        } else {
            out += '\n';
            writeList(out, list, indent);
        }
    } else if (isList(value)) {
        out += " []\n";
    } else if (isMap(value)) {
        out += " {}\n";
    } else if (value.isNull()) {
        out += '\n';
    } else {
        out += ' ' + scalarText(value) + '\n';
    }
}

} // namespace

QVariant BaseYaml::parse(const QString &text, QString *error) {
    if (error) error->clear();
    QList<Line> lines;
    const QStringList raw = QString(text).remove(QChar::ByteOrderMark).replace("\r\n", "\n").split('\n');
    for (int i = 0; i < raw.size(); ++i) {
        QString line = raw.at(i);
        if (line.trimmed() == "---" || line.trimmed() == "...") continue;
        if (line.contains('\t') && line.left(line.size() - line.trimmed().size()).contains('\t')) {
            if (error) *error = QStringLiteral("Line %1: Use spaces, not tabs, to indent").arg(i + 1);
            return {};
        }
        line = stripComment(line);
        const QString body = line.trimmed();
        if (body.isEmpty()) continue;
        int indent = 0;
        while (indent < line.size() && line.at(indent) == ' ') ++indent;
        lines.append({indent, body, i + 1});
    }
    if (lines.isEmpty()) return QVariantMap();
    // A single flow or scalar document.
    if (lines.size() == 1 && keyColon(lines.first().text) < 0 && !lines.first().text.startsWith("- "))
        return value(lines.first().text, error);
    Parser parser(lines, error);
    const QVariant result = parser.block(lines.first().indent);
    if (!parser.done() && error && error->isEmpty())
        *error = QStringLiteral("Line %1: Unexpected indentation").arg(parser.line());
    return result;
}

QString BaseYaml::write(const QVariant &value) {
    QString out;
    if (isMap(value)) writeMap(out, value.toMap(), 0, false);
    else if (isList(value)) writeList(out, value.toList(), 0);
    else out = scalarText(value) + '\n';
    return out;
}
