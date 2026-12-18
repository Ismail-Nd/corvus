#include "tableeditor.h"
#include "markdownhighlighter.h"
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextDocument>

namespace {
struct Row {
    QStringList values;
    QList<int> starts, ends;
};

Row split(const QString &line, int offset) {
    Row row;
    int start = 0;
    auto append = [&](int end) {
        int left = start, right = end;
        while (left < end && line[left].isSpace()) ++left;
        while (right > left && line[right - 1].isSpace()) --right;
        row.values << line.mid(left, right - left);
        row.starts << offset + (left == end ? (start + end) / 2 : left);
        row.ends << offset + end;
    };
    for (int i = 0; i < line.size(); ++i) {
        if (line[i] == '\\') { ++i; continue; }
        if (line[i] != '|') continue;
        if (start || !line.left(i).trimmed().isEmpty()) append(i);
        start = i + 1;
    }
    if (!start) return {};
    if (!line.mid(start).trimmed().isEmpty()) append(line.size());
    return row;
}

bool separator(const Row &row) {
    static const QRegularExpression rule("^:?-{2,}:?$");
    if (row.values.isEmpty()) return false;
    for (const auto &value : row.values)
        if (!rule.match(value).hasMatch()) return false;
    return true;
}

QString alignRule(const QString &value, int width) {
    const bool left = value.startsWith(':'), right = value.endsWith(':');
    return (left ? ":" : "") + QString(width - left - right, '-') + (right ? ":" : "");
}
}

QVariantMap TableEditor::transform(const QString &source, int caret, const QString &action) {
    if (caret < 0 || caret > source.size()) return {};
    const auto lines = source.split('\n');
    QList<Row> rows;
    QList<int> offsets;
    int position = 0, current = 0;
    for (const auto &line : lines) {
        if (position <= caret) current = rows.size();
        offsets << position;
        rows << split(line, position);
        position += line.size() + 1;
    }
    int first = current;
    while (first && !separator(rows[first]) && !rows[first].values.isEmpty()) --first;
    if (separator(rows[first])) --first;
    else first = current;
    if (first < 0 || first + 1 >= rows.size() || !separator(rows[first + 1])) return {};
    const int columns = rows[first + 1].values.size();
    if (rows[first].values.size() != columns || separator(rows[first])) return {};
    int last = first + 1;
    while (last + 1 < rows.size() && rows[last + 1].values.size() == columns
           && !separator(rows[last + 1])) ++last;
    if (current < first || current > last) return {};
    int column = 0;
    while (column + 1 < columns && caret > rows[current].ends[column]) ++column;
    const int start = offsets[first], end = offsets[last] + lines[last].size();
    QVariantMap result{{"start", start}, {"end", end}, {"columns", columns}, {"rows", last - first}};
    if (action.isEmpty()) return result;

    QStringList rules = rows[first + 1].values;
    QList<QStringList> data;
    for (int r = first; r <= last; ++r)
        if (r != first + 1) data << rows[r].values;
    int row = qMax(0, current - first - 1);
    const QStringList blank(columns, QString());
    if (action == "next" || action == "previous" || action == "enter") {
        if (action == "enter") ++row;
        else if (action == "previous") {
            if (column) --column;
            else if (row) { --row; column = columns - 1; }
        } else if (++column == columns) { ++row; column = 0; }
        if (row < data.size()) {
            result["cursor"] = rows[first + row + (row > 0)].starts[column];
            return result;
        }
        data << blank;
    } else if (action == "above" || action == "below") {
        if (action == "below") ++row;
        data.insert(row, blank);
    } else if (action == "before" || action == "after") {
        if (action == "after") ++column;
        rules.insert(column, "---");
        for (auto &cells : data) cells.insert(column, QString());
    } else if (action == "deleteRow" && data.size() > 1) {
        data.removeAt(row);
        row = qMin(row, int(data.size()) - 1);
    } else if (action == "deleteColumn" && columns > 1) {
        rules.removeAt(column);
        for (auto &cells : data) cells.removeAt(column);
        column = qMin(column, columns - 2);
    } else if (action == "left") rules[column] = ":---";
    else if (action == "center") rules[column] = ":---:";
    else if (action == "right") rules[column] = "---:";
    else if (action != "format") return {};

    QList<int> widths;
    for (int c = 0; c < rules.size(); ++c) {
        int width = 3 + rules[c].startsWith(':') + rules[c].endsWith(':');
        for (const auto &cells : std::as_const(data)) width = qMax(width, int(cells[c].size()));
        widths << width;
        rules[c] = alignRule(rules[c], width);
    }
    data.insert(1, rules);
    const auto indent = lines[first].left(lines[first].indexOf(QRegularExpression("\\S")));
    QString out;
    for (int r = 0; r < data.size(); ++r) {
        if (r) out += '\n';
        out += indent + "|";
        for (int c = 0; c < widths.size(); ++c) {
            if (r == row + (row > 0) && c == column) result["cursor"] = start + out.size() + 1;
            out += " " + data[r][c].leftJustified(widths[c]) + " |";
        }
    }
    if (out != source.mid(start, end - start)) result["replacement"] = out;
    return result;
}

QVariantMap TableEditor::at(QObject *document, int caret, const QString &action) const {
    auto *quick = qobject_cast<QQuickTextDocument *>(document);
    if (!quick || !quick->textDocument()) return {};
    auto block = quick->textDocument()->findBlock(caret);
    auto candidate = [](const QTextBlock &b) {
        return b.isValid() && b.userState() < MarkdownHighlighter::InsideFence && b.text().contains('|');
    };
    if (!candidate(block)) return {};
    while (candidate(block.previous())) block = block.previous();
    const int base = block.position();
    QStringList lines;
    while (candidate(block)) {
        lines << block.text();
        block = block.next();
    }
    auto result = transform(lines.join('\n'), caret - base, action);
    for (const auto &key : {"start", "end", "cursor"})
        if (result.contains(key)) result[key] = result.value(key).toInt() + base;
    return result;
}
