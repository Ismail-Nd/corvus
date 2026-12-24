#include "markdownmetadata.h"
#include "markdownhighlighter.h"

#include <QRegularExpression>
#include <QUrl>

namespace {
void addTags(QStringList &tags, const QString &value) {
    static const QRegularExpression tagPattern(QStringLiteral("[\\p{L}\\p{N}_][\\p{L}\\p{M}\\p{N}_/-]*"));
    auto it = tagPattern.globalMatch(value);
    while (it.hasNext()) {
        QString tag = it.next().captured().toCaseFolded();
        while (tag.endsWith('/'))
            tag.chop(1);
        if (!tag.isEmpty() && !tags.contains(tag))
            tags.append(tag);
    }
}

// --- A small YAML subset: what front matter holds in practice. ---------------

QString unquote(QString value) {
    value = value.trimmed();
    if (value.size() >= 2 && value.startsWith('"') && value.endsWith('"')) {
        QString out;
        for (int i = 1; i < value.size() - 1; ++i) {
            if (value.at(i) == '\\' && i + 1 < value.size() - 1) {
                const QChar next = value.at(++i);
                out += next == 'n' ? QChar('\n') : next == 't' ? QChar('\t') : next;
            } else {
                out += value.at(i);
            }
        }
        return out;
    }
    if (value.size() >= 2 && value.startsWith('\'') && value.endsWith('\''))
        return value.mid(1, value.size() - 2).replace("''", "'");
    return value;
}

// Drops a " # comment" outside quotes.
QString stripComment(const QString &value) {
    QChar quote;
    for (int i = 0; i < value.size(); ++i) {
        const QChar c = value.at(i);
        if (!quote.isNull()) {
            if (c == quote)
                quote = QChar();
        } else if ((c == '"' || c == '\'') && (i == 0 || value.at(i - 1).isSpace() || value.at(i - 1) == '[' || value.at(i - 1) == ',')) {
            quote = c;
        } else if (c == '#' && i > 0 && value.at(i - 1).isSpace()) {
            return value.left(i).trimmed();
        }
    }
    return value.trimmed();
}

QStringList splitFlow(const QString &inner) {
    QStringList items;
    QString current;
    QChar quote;
    for (const QChar c : inner) {
        if (!quote.isNull()) {
            current += c;
            if (c == quote)
                quote = QChar();
        } else if (c == '"' || c == '\'') {
            quote = c;
            current += c;
        } else if (c == ',') {
            items.append(unquote(current));
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.trimmed().isEmpty() || !items.isEmpty())
        items.append(unquote(current));
    items.removeIf([](const QString &item) { return item.isEmpty(); });
    return items;
}

QVariant scalar(const QString &raw) {
    const QString value = stripComment(raw);
    if (value.isEmpty() || value == "~" || value.compare("null", Qt::CaseInsensitive) == 0)
        return QVariant();
    if (value.startsWith('[') && value.endsWith(']'))
        return splitFlow(value.mid(1, value.size() - 2));
    if (value.startsWith('"') || value.startsWith('\''))
        return unquote(value);
    if (value.compare("true", Qt::CaseInsensitive) == 0)
        return true;
    if (value.compare("false", Qt::CaseInsensitive) == 0)
        return false;
    static const QRegularExpression number(QStringLiteral("^[-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?$"));
    if (number.match(value).hasMatch()) {
        bool ok = false;
        const double parsed = value.toDouble(&ok);
        if (ok)
            return parsed;
    }
    return value;
}

void parseFrontMatter(MarkdownMetadata &data, const QString &text, int end) {
    static const QRegularExpression keyLine(QStringLiteral(
        R"(^("[^"]*"|'[^']*'|[^\s#:\-][^:]*?|-[^\s:][^:]*?)[ \t]*:(?:[ \t]+(.*))?[ \t]*$)"));
    MarkdownMetadata::Property *open = nullptr;
    QStringList items, nested;
    const auto finish = [&] {
        if (!open)
            return;
        if (!items.isEmpty())
            open->value = items;
        else if (!nested.isEmpty())
            open->value = nested.join('\n');
        open = nullptr;
        items.clear();
        nested.clear();
    };
    int line = 1;
    for (int start = text.indexOf('\n') + 1, next; start > 0 && start < end; start = next, ++line) {
        const int newline = text.indexOf('\n', start);
        next = newline < 0 ? text.size() : newline + 1;
        QString content = text.mid(start, (newline < 0 ? text.size() : newline) - start);
        if (content.endsWith('\r'))
            content.chop(1);
        if (next >= end && (content.startsWith("---") || content.startsWith("...")))
            break;
        const QString trimmed = content.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith('#'))
            continue;
        const bool indented = content.at(0).isSpace();
        const auto key = keyLine.match(content);
        if (!indented && key.hasMatch()) {
            finish();
            data.properties.append({unquote(key.captured(1)), QVariant(), line});
            const QString rest = key.captured(2);
            if (rest.trimmed().isEmpty() || rest.trimmed().startsWith('#'))
                open = &data.properties.last();
            else
                data.properties.last().value = scalar(rest);
        } else if (open && (trimmed == "-" || trimmed.startsWith("- "))) {
            const QVariant item = scalar(trimmed.mid(1));
            if (item.isValid())
                items.append(item.metaType().id() == QMetaType::QStringList ? item.toStringList().join(", ")
                                                                           : item.toString());
        } else if (open && indented) {
            nested.append(trimmed);
        }
    }
    finish();

    for (const auto &property : std::as_const(data.properties)) {
        const QString key = property.key.toCaseFolded();
        const QStringList values = property.value.metaType().id() == QMetaType::QStringList
            ? property.value.toStringList() : QStringList{property.value.toString()};
        if (key == "tags" || key == "tag") {
            for (const QString &value : values)
                addTags(data.tags, value);
        } else if (key == "aliases" || key == "alias") {
            for (const QString &value : values)
                if (!value.trimmed().isEmpty() && !data.aliases.contains(value.trimmed()))
                    data.aliases.append(value.trimmed());
        }
    }
}

// --- Prose: links, tags, block ids, tasks, URLs. ----------------------------

void parseProse(MarkdownMetadata &data, QString line, int start, int lineNumber) {
    static const QRegularExpression task(QStringLiteral(R"(^\s*(?:[-*+]|\d+[.)])\s+\[(.)\](?:\s|$))"));
    const auto isTask = task.match(line);
    if (isTask.hasMatch()) {
        const QChar status = isTask.captured(1).at(0);
        data.tasks.append({start, int(line.size()), lineNumber, !status.isSpace()});
    }
    if (!line.contains('`') && !line.contains('[') && !line.contains('#') && !line.contains('^') && !line.contains("://"))
        return;
    for (const auto &span : MarkdownHighlighter::codeSpans(line)) {
        data.code.append({start + span.start, span.length});
        line.replace(span.start, span.length, QString(span.length, ' '));
    }

    // Keep the exact target offsets so a rename can preserve aliases, fragments,
    // indentation and surrounding Markdown without reserializing the document.
    static const QRegularExpression links(QStringLiteral(
        R"re((?<!\\)(?<embed>!?)\[\[\s*(?<wiki>[^\]\[|#^]*?)\s*(?:(?<sep>#\^?|\^)(?<anchor>[^\]|]*?))?\s*(?:\|(?<alias>[^\]]*))?\]\])re"
        R"re(|(?<![!\\])\[(?<text>[^\]]*)\]\(\s*(?:<(?<angle>[^>]+)>|(?<plain>(?:\\.|\([^()]*\)|[^()])+?))(?:\s+"[^"]*")?\s*\))re"));
    auto matches = links.globalMatch(line);
    while (matches.hasNext()) {
        const auto match = matches.next();
        MarkdownMetadata::Link link;
        link.start = start + int(match.capturedStart());
        link.length = int(match.capturedLength());
        link.line = lineNumber;
        if (match.capturedStart("wiki") >= 0) {
            link.wiki = true;
            link.target = match.captured("wiki");
            link.position = start + int(match.capturedStart("wiki"));
            link.embed = !match.captured("embed").isEmpty();
            const QString sep = match.captured("sep");
            link.anchor = (sep.endsWith('^') ? QStringLiteral("^") : QString()) + match.captured("anchor").trimmed();
            if (link.anchor == "^")
                link.anchor.clear();
            link.display = match.captured("alias").trimmed();
            if (link.target.isEmpty() && link.anchor.isEmpty())
                continue;
        } else {
            const QString group = match.capturedStart("angle") >= 0 ? QStringLiteral("angle") : QStringLiteral("plain");
            QString destination = match.captured(group);
            link.wiki = false;
            link.position = start + int(match.capturedStart(group));
            link.display = match.captured("text").trimmed();
            const int hash = destination.indexOf('#');
            if (hash >= 0 && !destination.contains("://")) {
                link.anchor = QUrl::fromPercentEncoding(destination.mid(hash + 1).toUtf8());
                destination.truncate(hash);
            }
            link.target = destination;
            if (link.target.isEmpty() && link.anchor.isEmpty())
                continue;
        }
        data.links.append(link);
    }
    static const QRegularExpression tags(QStringLiteral(
        R"((?:^|[\s(,>])#([\p{L}\p{N}_][\p{L}\p{M}\p{N}_/-]*))"));
    matches = tags.globalMatch(line);
    while (matches.hasNext())
        addTags(data.tags, matches.next().captured(1));
    static const QRegularExpression urls(QStringLiteral(R"(\b[a-zA-Z][a-zA-Z0-9+.-]*://[^\s<>()\[\]]+)"));
    matches = urls.globalMatch(line);
    while (matches.hasNext()) {
        const auto match = matches.next();
        data.code.append({start + int(match.capturedStart()), int(match.capturedLength())});
    }
}
}

const MarkdownMetadata::Property *MarkdownMetadata::property(const QString &key) const {
    for (const auto &item : properties)
        if (item.key.compare(key, Qt::CaseInsensitive) == 0)
            return &item;
    return nullptr;
}

MarkdownMetadata MarkdownMetadata::parse(const QString &text, bool outlineOnly) {
    MarkdownMetadata result;
    static const QRegularExpression frontMatterEnd(QStringLiteral("\n(?:---|\\.\\.\\.)[ \\t]*\\r?(?:\n|$)"));
    static const QRegularExpression heading(QStringLiteral("^ {0,3}(#{1,6})[ \\t]+(.+?)(?:[ \\t]+#+)?[ \\t]*$"));
    static const QRegularExpression underline(QStringLiteral("^ {0,3}(=+|-+)[ \\t]*$"));
    static const QRegularExpression blockId(QStringLiteral("(?:^|\\s)\\^([A-Za-z0-9-]+)[ \\t]*$"));
    int body = 0;
    if (text.startsWith("---\n") || text.startsWith("---\r\n")) {
        const auto end = frontMatterEnd.match(text);
        if (end.hasMatch())
            body = end.capturedEnd();
    }
    result.body = body;
    if (body && !outlineOnly)
        parseFrontMatter(result, text, body);

    int fence = 0, fenceStart = 0;
    QChar marker;
    QString preceding;
    int precedingStart = 0, precedingLine = 0;
    int lineNumber = 0;
    for (int start = 0, next; start < text.size(); start = next, ++lineNumber) {
        const int newline = text.indexOf('\n', start);
        next = newline < 0 ? text.size() : newline + 1;
        if (start < body)
            continue;
        QString line = text.mid(start, newline < 0 ? -1 : newline - start);
        if (line.endsWith('\r'))
            line.chop(1);
        if (fence) {
            if (MarkdownHighlighter::closesFence(line, fence, marker)) {
                fence = 0;
                if (!outlineOnly)
                    result.code.append({fenceStart, start + int(line.size()) - fenceStart});
            }
            continue;
        }
        fence = MarkdownHighlighter::openingFenceLength(line);
        if (fence) {
            marker = line.trimmed().front();
            fenceStart = start;
            preceding.clear();
            continue;
        }
        const auto title = heading.match(line);
        const auto setext = underline.match(line);
        if (title.hasMatch()) {
            const QString text = title.captured(2).trimmed();
            const int level = int(title.capturedLength(1));
            result.outline.append(QVariantMap{{"title", text}, {"level", level}, {"position", start}});
            result.headings.append({text, level, start, lineNumber});
            preceding.clear();
        } else if (setext.hasMatch() && !preceding.isEmpty()) {
            const int level = setext.captured(1).startsWith('=') ? 1 : 2;
            result.outline.append(QVariantMap{{"title", preceding}, {"level", level}, {"position", precedingStart}});
            result.headings.append({preceding, level, precedingStart, precedingLine});
            if (result.snippet == preceding)
                result.snippet.clear();
            preceding.clear();
        } else {
            const QString trimmed = line.trimmed();
            if (!outlineOnly && line.contains('^')) {
                const auto id = blockId.match(line);
                if (id.hasMatch()) {
                    QString blockText = line.left(id.capturedStart()).trimmed();
                    int position = start, at = lineNumber;
                    if (blockText.isEmpty() && !preceding.isEmpty()) {
                        blockText = preceding;
                        position = precedingStart;
                        at = precedingLine;
                    }
                    result.blocks.append({id.captured(1), blockText, position, at});
                }
            }
            preceding = trimmed;
            precedingStart = start;
            precedingLine = lineNumber;
            if (!outlineOnly && result.snippet.isEmpty())
                result.snippet = preceding.left(180);
        }
        if (!outlineOnly)
            parseProse(result, line, start, lineNumber);
    }
    if (fence && !outlineOnly)
        result.code.append({fenceStart, int(text.size()) - fenceStart});
    return result;
}

QString withLineBreaks(const QString &markdown) {
    static const QRegularExpression fence(QStringLiteral(R"(^[\s>]*(`{3,}|~{3,})([^`]*)$)"));
    QStringList lines = QString(markdown).replace(QLatin1String("\r\n"), QLatin1String("\n")).split(QLatin1Char('\n'));
    QString open;
    for (int i = 0; i + 1 < lines.size(); ++i) {
        const auto match = fence.match(lines.at(i));
        if (match.hasMatch()) {
            const QString marks = match.captured(1);
            if (open.isEmpty())
                open = marks;
            else if (marks.startsWith(open) && match.captured(2).trimmed().isEmpty())
                open.clear();
            continue;
        }
        if (open.isEmpty() && !lines.at(i).trimmed().isEmpty() && !lines.at(i + 1).trimmed().isEmpty()
                && !lines.at(i).endsWith(QLatin1Char('\\')))
            lines[i] += QStringLiteral("  ");
    }
    return lines.join(QLatin1Char('\n'));
}
