#include "typography.h"
#include "blockdecorations.h"
#include "embedlayout.h"
#include <QHash>
#include <QSet>
#include "backend.h"
#include "markdownhighlighter.h"

#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QGuiApplication>
#include <QTextBlock>
#include <QTextLayout>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QTextCursor>

#include <algorithm>

namespace {
enum Roles { Kind = Qt::UserRole + 1, Geometry, Position, Detail };
const QRegularExpression task(QStringLiteral(R"(^(\s*)(?:[-+*]|\d+[.)])\s+\[([ xX])\](?=\s|$))"));
const QRegularExpression heading(QStringLiteral(R"(^(#{1,6})\s+)"));
const QRegularExpression quote(QStringLiteral(R"(^\s*>\s*)"));
const QRegularExpression callout(QStringLiteral(R"(^\s*>\s*\[!([\w-]+)\])"));
const QRegularExpression separator(QStringLiteral(R"(^\s*\|?\s*:?-{2,}:?\s*(?:\|\s*:?-{2,}:?\s*)+\|?\s*$)"));

QStringList cells(QString line) {
    line = line.trimmed();
    if (line.startsWith('|')) line.remove(0, 1);
    if (line.endsWith('|')) line.chop(1);
    auto parts = line.split('|');
    for (auto &part : parts) part = part.trimmed();
    return parts;
}
}

BlockDecorations::BlockDecorations(QObject *parent) : QAbstractListModel(parent) {
    m_batch.setSingleShot(true);
    connect(&m_batch, &QTimer::timeout, this, &BlockDecorations::refresh);
    m_spacing.setSingleShot(true);
    connect(&m_spacing, &QTimer::timeout, this, &BlockDecorations::applySpacing);
}

void BlockDecorations::attach(QQuickTextDocument *quick) {
    if (!quick || !quick->textDocument() || quick->textDocument() == m_doc)
        return;
    if (m_doc) {
        disconnect(m_doc, nullptr, this, nullptr);
        disconnect(m_doc->documentLayout(), nullptr, this, nullptr);
    }
    m_doc = quick->textDocument();
    connect(m_doc, &QTextDocument::contentsChanged, this, [this] { m_batch.start(); });
    // Any change of text asks for spacing (typing merges into one undo
    // command, so the command's arrival alone is not enough). After an undo
    // the pass stands back: the spacing came back with the text, and a new
    // command would throw the redo history away. Restyling alone (the
    // highlighter's caret reveals) changes no length and asks nothing.
    connect(m_doc, &QTextDocument::contentsChange, this, [this](int, int removed, int added) {
        if (!m_applyingSpacing && removed != added)
            scheduleSpacing();
    });
    m_folds.clear();
    connect(m_doc, &QTextDocument::contentsChange, this, [this](int, int removed, int added) {
        // An edit can delete a folded heading or demote it: check after it.
        if (m_applyingFolds || m_folds.isEmpty() || m_foldQueued || (removed == added && removed == 0)) return;
        m_foldQueued = true;
        QMetaObject::invokeMethod(this, [this] {
            m_foldQueued = false;
            pruneFolds();
            applyFolds();
        }, Qt::QueuedConnection);
    });
    connect(m_doc, &QTextDocument::undoCommandAdded, this, [this] {
        if (!m_applyingSpacing) scheduleSpacing();
    });

    connect(m_doc->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
            this, [this] { m_batch.start(); });
    applyMode();
    updateLocation();
}

void BlockDecorations::applyMode() {
    if (!m_doc) return;
    if (auto *highlighter = m_doc->findChild<MarkdownHighlighter *>())
        highlighter->setViewMode(m_mode);
    scheduleSpacing();
    m_batch.start();
}

void BlockDecorations::setParagraphSpacing(qreal ems) {
    ems = qBound<qreal>(0, ems, 3);
    if (qFuzzyCompare(ems + 1, m_paragraphSpacing + 1)) return;
    m_paragraphSpacing = ems;
    scheduleSpacing();
    emit paragraphSpacingChanged();
}

void BlockDecorations::setMode(const QString &mode) {
    if (mode == m_mode) return;
    m_mode = mode;
    applyMode();
    emit modeChanged();
}

int BlockDecorations::headingLevel(const QTextBlock &block) const {
    if (!block.isValid() || block.userState() >= MarkdownHighlighter::InsideFence
            || block.previous().userState() >= MarkdownHighlighter::InsideFence)
        return 0;
    const auto marker = heading.match(block.text());
    return marker.hasMatch() ? marker.capturedLength(1) : 0;
}

int BlockDecorations::headingAt(int position) const {
    if (!m_doc) return -1;
    for (auto block = m_doc->findBlock(qBound(0, position, m_doc->characterCount() - 1)); block.isValid(); block = block.previous())
        if (headingLevel(block)) return block.position();
    return -1;
}

void BlockDecorations::pruneFolds() {
    QSet<int> seen;
    for (auto it = m_folds.begin(); it != m_folds.end();) {
        const auto block = it->block();
        if (it->isNull() || !headingLevel(block) || seen.contains(block.blockNumber())) it = m_folds.erase(it);
        else { seen.insert(block.blockNumber()); ++it; }
    }
}

bool BlockDecorations::isFolded(int position) const {
    if (!m_doc) return false;
    const auto block = m_doc->findBlock(position);
    return std::any_of(m_folds.begin(), m_folds.end(), [&](const QTextCursor &c) { return c.block() == block; });
}

bool BlockDecorations::toggleFold(int position) {
    if (!m_doc) return false;
    const auto block = m_doc->findBlock(position);
    if (!headingLevel(block)) return false;
    const auto it = std::find_if(m_folds.begin(), m_folds.end(), [&](const QTextCursor &c) { return c.block() == block; });
    if (it != m_folds.end()) m_folds.erase(it);
    else m_folds.append(QTextCursor(block));
    applyFolds();
    m_batch.start();
    emit foldsChanged();
    return true;
}

void BlockDecorations::setAllFolded(bool folded) {
    if (!m_doc) return;
    m_folds.clear();
    if (folded)
        for (auto block = m_doc->begin(); block.isValid(); block = block.next())
            if (headingLevel(block)) m_folds.append(QTextCursor(block));
    applyFolds();
    revealCaret();
    emit foldsChanged();
}

QStringList BlockDecorations::foldedHeadings() const {
    QStringList titles;
    for (const auto &cursor : m_folds) titles << cursor.block().text().trimmed();
    return titles;
}

void BlockDecorations::restoreFolds(const QStringList &headings) {
    if (!m_doc) return;
    m_folds.clear();
    QStringList wanted = headings;
    for (auto block = m_doc->begin(); block.isValid() && !wanted.isEmpty(); block = block.next())
        if (headingLevel(block) && wanted.removeOne(block.text().trimmed())) m_folds.append(QTextCursor(block));
    applyFolds();
    revealCaret();
    emit foldsChanged();
}

void BlockDecorations::applyFolds() {
    if (!m_doc) return;
    QSet<int> folded;
    for (const auto &cursor : m_folds) folded.insert(cursor.block().blockNumber());
    int hiddenBelow = 0; // the level of the folded heading in force, or 0
    int from = -1, to = -1;
    for (auto block = m_doc->begin(); block.isValid(); block = block.next()) {
        const int level = headingLevel(block);
        if (level && hiddenBelow && level <= hiddenBelow) hiddenBelow = 0;
        const bool visible = hiddenBelow == 0 && !EmbedLayout::covered(block);
        if (block.isVisible() != visible) {
            block.setVisible(visible);
            if (from < 0) from = block.position();
            to = block.position() + block.length();
        }
        if (visible && level && folded.contains(block.blockNumber())) hiddenBelow = level;
    }
    if (from < 0) return;
    // Visibility is layout state: tell the layout and the editor, which only
    // redraws what a change names, without touching a character.
    m_applyingFolds = true;
    const int length = qMin(to, m_doc->characterCount()) - from;
    m_doc->markContentsDirty(from, length);
    emit m_doc->contentsChange(from, length, length);
    emit m_doc->contentsChanged();
    m_applyingFolds = false;
    m_batch.start();
}

void BlockDecorations::revealCaret() {
    if (!m_doc || m_folds.isEmpty()) return;
    auto block = m_doc->findBlock(qBound(0, m_caret, m_doc->characterCount() - 1));
    if (block.isVisible()) return;
    // Open every folded heading the caret sits under.
    int below = 7;
    bool opened = false;
    for (; block.isValid() && below > 1; block = block.previous()) {
        const int level = headingLevel(block);
        if (!level || level >= below) continue;
        below = level;
        const auto it = std::find_if(m_folds.begin(), m_folds.end(), [&](const QTextCursor &c) { return c.block() == block; });
        if (it != m_folds.end()) { m_folds.erase(it); opened = true; }
    }
    if (opened) { applyFolds(); emit foldsChanged(); }
}

void BlockDecorations::setCaret(int position) {
    if (position == m_caret) return;
    m_caret = position;
    revealCaret();
    updateLocation();
    m_batch.start();
    emit caretChanged();
}

void BlockDecorations::updateLocation() {
    if (!m_doc) return;
    const auto block = m_doc->findBlock(m_caret);
    if (!block.isValid()) return;
    const QPoint next(m_caret - block.position() + 1, block.blockNumber() + 1);
    if (next == m_location) return;
    m_location = next;
    emit locationChanged();
}

void BlockDecorations::setViewport(const QRectF &rect) {
    if (m_viewport == rect) return;
    m_viewport = rect;
    m_batch.start();
    emit viewportChanged();
}

int BlockDecorations::words(const QString &text) const {
    return Backend::countWords(text);
}

void BlockDecorations::copyCode(int position) const {
    if (!m_doc) return;
    auto block = m_doc->findBlock(position);
    if (!block.isValid() || !MarkdownHighlighter::openingFenceLength(block.text())) return;
    QStringList lines;
    for (block = block.next(); block.isValid() && block.userState() >= MarkdownHighlighter::InsideFence;
         block = block.next())
        lines.append(block.text());
    QGuiApplication::clipboard()->setText(lines.join('\n'));
}

int BlockDecorations::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_rows.size();
}

QHash<int, QByteArray> BlockDecorations::roleNames() const {
    return {{Kind, "kind"}, {Geometry, "bounds"}, {Position, "offset"}, {Detail, "detail"}};
}

QVariant BlockDecorations::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case Kind: return row.kind;
    case Geometry: return row.rect;
    case Position: return row.position;
    case Detail: return row.detail;
    default: return {};
    }
}

void BlockDecorations::refresh() {
    if (!m_doc) return;
    updateLocation();
    QList<Row> rows;
    auto *layout = m_doc->documentLayout();
    // Only materialize visible decorations plus a small scroll buffer.
    const qreal top = qMax(0., m_viewport.top() - 120.);
    const qreal bottom = m_viewport.bottom() + 120.;
    const int first = layout->hitTest(QPointF(0, top), Qt::FuzzyHit);
    auto block = m_doc->findBlock(qMax(0, first));
    const auto active = m_mode == "live" ? m_doc->findBlock(m_caret) : QTextBlock();
    // Recover context when scrolled into a quote or table.
    while (block.previous().isValid() && block.previous().userState() <= 0
           && (quote.match(block.previous().text()).hasMatch() || block.previous().text().contains('|')))
        block = block.previous();
    QString calloutType;
    QStringList alignment;
    int tableHeader = -1;
    for (; m_mode != "source" && block.isValid(); block = block.next()) {
        if (!block.isVisible()) continue;
        QRectF box = layout->blockBoundingRect(block);
        if (box.top() > bottom) break;
        // The native rect covers glyphs only. Include the line-height leading
        // on both sides so adjacent fills meet even at fractional zoom.
        // The editor spaces lines at 140 % of their height, and the last
        // line's share of that falls outside the native rect. (The next
        // block's top can't say how much: block margins overlap blocks.)
        const auto next = block.next();
        if (const int lines = block.layout()->lineCount()) {
            const qreal leading = (Typography::lineRatio() - 1) * block.layout()->lineAt(lines - 1).height();
            box.adjust(0, -leading / 2, 0, leading / 2);
        }
        const QString line = block.text();
        const int pos = block.position();
        const bool editing = block == active;
        const bool inside = block.previous().userState() >= MarkdownHighlighter::InsideFence;
        const bool fenced = block.userState() >= MarkdownHighlighter::InsideFence;
        // A fence whose lines a card covers (a ```base block) is drawn by the card.
        if (fenced && !inside && EmbedLayout::covered(block.next())) continue;
        if (inside || fenced) {
            calloutType.clear();
            alignment.clear();
            rows.append({"well", box, pos, {}});
            if (!inside && !editing)
                rows.append({"language", box, pos, line.trimmed().mid(MarkdownHighlighter::openingFenceLength(line)).trimmed()});
            continue;
        }
        const auto marker = heading.match(line);
        if (marker.hasMatch() && box.bottom() >= top && block.layout()->lineCount()) {
            const auto firstLine = block.layout()->lineAt(0);
            const QRectF lineBox(box.left(), layout->blockBoundingRect(block).y() + firstLine.y(), box.width(), firstLine.height());
            rows.append({"fold", lineBox, pos, QVariantMap{{"folded", isFolded(pos)}, {"level", int(marker.capturedLength(1))},
                                                           {"right", firstLine.naturalTextWidth()},
                                                           {"title", line.mid(marker.capturedEnd()).trimmed()}}});
        }
        if (editing && marker.hasMatch() && m_caret - pos >= marker.capturedEnd())
            rows.append({"heading", box, pos, marker.captured(1)});
        if (quote.match(line).hasMatch()) {
            const auto type = callout.match(line);
            if (type.hasMatch()) calloutType = type.captured(1).toLower();
            rows.append({"quote", box, pos, calloutType});
            if (type.hasMatch() && !editing) {
                static const QRegularExpression header(QStringLiteral(R"(^\s*>\s*\[!([\w-]+)\]([-+]?)\s*(.*)$)"));
                const auto parts = header.match(line);
                QString title = parts.captured(3);
                if (title.isEmpty()) {
                    title = parts.captured(1).toLower();
                    title[0] = title[0].toUpper();
                }
                rows.append({"callout", box, pos,
                             QVariantMap{{"type", calloutType}, {"title", title},
                                         {"fold", parts.captured(2)}}});
            }
        } else {
            calloutType.clear();
        }
        if (!line.contains('|') || line.contains("\\|")) {
            alignment.clear();
        } else if (separator.match(block.next().text()).hasMatch() && !separator.match(line).hasMatch()) {
            alignment = cells(block.next().text());
            tableHeader = pos;
        }
        if (!alignment.isEmpty()) {
            const auto values = cells(line);
            if (values.size() != alignment.size()) alignment.clear();
            else if (!editing && box.bottom() >= top) {
                // The delimiter contributes padding to the header rather
                // than displaying as an extra empty row.
                const bool rule = separator.match(line).hasMatch();
                if (rule && block.previous() != active) continue;
                if (pos == tableHeader && next != active)
                    box.setBottom(layout->blockBoundingRect(next).bottom()
                                  + (box.height() - layout->blockBoundingRect(block).height()) / 2);
                const QVariantMap detail{{"header", pos == tableHeader}, {"values", values},
                                         {"alignment", alignment}, {"rule", rule}};
                rows.append({"table", box, pos, detail});
            }
        }
        if (box.bottom() < top || editing) continue;
        if (MarkdownHighlighter::isThematicBreak(line))
            rows.append({"rule", box, pos, {}});
        // Indentation guides: a hairline under each parent item's marker,
        // down the nested items, so the levels of a list read at a glance.
        static const QRegularExpression itemRe(QStringLiteral(R"(^((?: {4}|\t)+)(?:[-+*]|\d+[.)])\s)"));
        if (const auto nested = itemRe.match(line); nested.hasMatch() && block.layout()->lineCount()) {
            const QString lead = nested.captured(1);
            const auto firstLine = block.layout()->lineAt(0);
            const QRectF native = layout->blockBoundingRect(block);
            int column = 0;
            for (int i = 0; i < lead.size();) {
                const int width = lead.at(i) == QLatin1Char('\t') ? 1 : 4;
                const qreal x = box.left() + firstLine.cursorToX(i) + 0.5 * (firstLine.cursorToX(i + 1) - firstLine.cursorToX(i));
                rows.append({"guide", QRectF(x, native.top() - 2, 1, native.height() + 4), pos + i, column++});
                i += width;
            }
        }
        static const QRegularExpression bulletRe(QStringLiteral(R"(^(\s*)[-+*]\s+(?!\[[ xX]\](?:\s|$)))"));
        const auto bullet = bulletRe.match(line);
        if (bullet.hasMatch() && !MarkdownHighlighter::isThematicBreak(line) && block.layout()->lineCount()) {
            const auto firstLine = block.layout()->lineAt(0);
            const int at = bullet.capturedEnd(1);
            const qreal left = box.left() + firstLine.cursorToX(at);
            const qreal right = box.left() + firstLine.cursorToX(at + 1);
            rows.append({"bullet", QRectF(left, layout->blockBoundingRect(block).y() + firstLine.y(),
                                          right - left, firstLine.height()), pos + at, {}});
        }
        const auto check = task.match(line);
        if (check.hasMatch() && block.layout()->lineCount()) {
            const auto firstLine = block.layout()->lineAt(0);
            const qreal x = box.left() + firstLine.cursorToX(check.capturedEnd(1));
            rows.append({"task", QRectF(x, layout->blockBoundingRect(block).y() + firstLine.y(), 0, firstLine.height()),
                         int(pos + check.capturedStart(2)), check.captured(2) != " "});
        }
    }
    {
        QHash<QString, int> seen;
        for (auto &row : rows) {
            const auto base = row.kind + u':' + QString::number(m_doc->findBlock(row.position).blockNumber());
            row.key = base + u':' + QString::number(seen[base]++);
        }
    }
    // Keep delegates (and their hover/press state) alive when the caret
    // moves inside a line or a scroll leaves the same blocks in view.
    if (rows.size() == m_rows.size()
            && std::equal(rows.cbegin(), rows.cend(), m_rows.cbegin(),
                          [](const auto &a, const auto &b) { return a.kind == b.kind; })) {
        for (int i = 0; i < rows.size(); ++i) {
            const auto &a = rows.at(i);
            m_rows[i].key = a.key;
            const auto &b = m_rows.at(i);
            if (a.kind == b.kind && a.rect == b.rect && a.position == b.position && a.detail == b.detail) continue;
            m_rows[i] = a;
            emit dataChanged(index(i), index(i));
        }
        return;
    }
    // Otherwise scrolling brings rows in at one end and takes them away at
    // the other: remove and insert only those, so the rest keep their
    // delegates instead of every decoration being made again each step.
    QSet<QString> wanted;
    for (const auto &row : std::as_const(rows)) wanted.insert(row.key);
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        if (wanted.contains(m_rows.at(i).key)) continue;
        beginRemoveRows({}, i, i);
        m_rows.removeAt(i);
        endRemoveRows();
    }
    QHash<QString, int> kept;
    for (int i = 0; i < m_rows.size(); ++i) kept.insert(m_rows.at(i).key, i);
    // Kept rows must still be in document order; if not, start over.
    int last = -1;
    bool ordered = true;
    for (const auto &row : std::as_const(rows)) {
        const int at = kept.value(row.key, -1);
        if (at < 0) continue;
        if (at < last) { ordered = false; break; }
        last = at;
    }
    if (!ordered) {
        beginResetModel();
        m_rows.swap(rows);
        endResetModel();
        return;
    }
    for (int i = 0; i < rows.size(); ++i) {
        const auto &a = rows.at(i);
        if (i < m_rows.size() && m_rows.at(i).key == a.key) {
            const auto &b = m_rows.at(i);
            if (a.rect == b.rect && a.position == b.position && a.detail == b.detail) continue;
            m_rows[i] = a;
            emit dataChanged(index(i), index(i));
            continue;
        }
        beginInsertRows({}, i, i);
        m_rows.insert(i, a);
        endInsertRows();
    }
}

void BlockDecorations::scheduleSpacing() {
    m_spacing.start(0);
}

void BlockDecorations::settleSpacing() {
    // An undo has put the old spacing back itself.
    if (!m_doc || !m_spacing.isActive() || m_doc->isRedoAvailable()) return;
    m_spacing.stop();
    applySpacing();
}

void BlockDecorations::applySpacing() {
    if (!m_doc || m_applyingSpacing)
        return;
    const QFont font = m_doc->defaultFont();
    const qreal base = font.pixelSize() > 0 ? font.pixelSize() : QFontInfo(font).pixelSize();
    // The editor's lines are 140 % of the font's height (Backend's typography).
    const qreal line = QFontMetricsF(font).height() * Typography::lineRatio();
    const bool live = m_mode != QLatin1String("source");
    // Qt collapses margins: the gap between two blocks is the larger of the
    // upper one's bottom and the lower one's top. Every block's bottom margin
    // is a large negative number, so a top margin of 0 leaves lines as they
    // were.
    const qreal floor = -line;

    struct Spacing { qreal top, bottom, left; };
    QList<std::pair<QTextBlock, Spacing>> changes;
    bool previousBlank = false;
    bool firstContent = true;
    for (QTextBlock block = m_doc->begin(); block.isValid(); block = block.next()) {
        Spacing want{0, 0, 0};
        const QString text = block.text();
        const bool fenced = block.userState() >= MarkdownHighlighter::InsideFence
            || block.previous().userState() >= MarkdownHighlighter::InsideFence;
        const bool blank = !fenced && text.trimmed().isEmpty();
        if (live) {
            want.bottom = floor;
            // A blank line is as tall as a written one, so the caret on it stands
            // where its first letter will and nothing moves when typing starts.
            if (!blank && !fenced) {
                const auto marker = heading.match(text);
                if (marker.hasMatch()) {
                    static constexpr qreal above[] = {0, 2.0, 1.7, 1.4, 1.2, 1.2, 1.2};
                    const qreal gap = firstContent ? 0 : above[marker.capturedLength(1)] * base;
                    // A blank line above gives some of the room already.
                    want.top = qMax<qreal>(0, gap - (previousBlank ? 0.85 * base : 0));
                } else if (MarkdownHighlighter::isThematicBreak(text)) {
                    want.top = 0.8 * base;
                    want.bottom = 0.8 * base;
                } else if (quote.match(text).hasMatch()) {
                    want.left = base;
                }
            }
        }
        // The blank line that separates two paragraphs takes the extra room.
        if (blank && !firstContent && m_paragraphSpacing > 0)
            want.top = qMax(want.top, m_paragraphSpacing * base);
        if (!blank)
            firstContent = false;
        previousBlank = blank;
        const QTextBlockFormat format = block.blockFormat();
        if (!qFuzzyCompare(format.topMargin() + 1, want.top + 1)
                || !qFuzzyCompare(format.bottomMargin() + 1, want.bottom + 1)
                || !qFuzzyCompare(format.leftMargin() + 1, want.left + 1))
            changes.append({block, want});
    }
    if (changes.isEmpty())
        return;

    // A change now would throw the redo history away; the next edit catches up.
    const bool fresh = m_doc->availableUndoSteps() == 0;
    if (!fresh && m_doc->availableRedoSteps() > 0)
        return;

    m_applyingSpacing = true;
    QTextCursor cursor(m_doc);
    if (fresh)
        m_doc->setUndoRedoEnabled(false);
    else
        cursor.joinPreviousEditBlock();
    for (const auto &[block, want] : std::as_const(changes)) {
        QTextBlockFormat format;
        format.setTopMargin(want.top);
        format.setBottomMargin(want.bottom);
        format.setLeftMargin(want.left);
        cursor.setPosition(block.position());
        cursor.mergeBlockFormat(format);
    }
    if (fresh)
        m_doc->setUndoRedoEnabled(true);
    else
        cursor.endEditBlock();
    m_applyingSpacing = false;
    m_batch.start();
}
