#include "pdftext.h"

#include "noteindex.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtConcurrent>

#include <algorithm>

PdfText::PdfText(QObject *parent) : QObject(parent) {
    connect(&m_scan, &QFutureWatcher<QVariantList>::finished, this, &PdfText::finishScan);
}

PdfText::~PdfText() {
    m_scan.waitForFinished();
}

void PdfText::setSource(const QUrl &source) {
    if (source == m_source)
        return;
    m_source = source;
    m_document.close();
    if (source.isLocalFile())
        m_document.load(source.toLocalFile());
    emit sourceChanged();
    rescan();
}

void PdfText::setVault(const QString &vault) {
    if (vault == m_vault)
        return;
    m_vault = vault;
    emit vaultChanged();
    rescan();
}

QList<QRectF> PdfText::lineBands(QList<QRectF> boxes) {
    boxes.erase(std::remove_if(boxes.begin(), boxes.end(), [](const QRectF &box) { return box.isEmpty(); }),
                boxes.end());
    QList<QRectF> lines;
    for (const auto &box : std::as_const(boxes)) {
        // A box belongs to a line it overlaps by more than half its height:
        // glyphs of one line differ in height, separate lines barely touch.
        auto line = std::find_if(lines.begin(), lines.end(), [&](const QRectF &l) {
            const qreal overlap = qMin(l.bottom(), box.bottom()) - qMax(l.top(), box.top());
            return overlap > 0.5 * qMin(l.height(), box.height());
        });
        if (line == lines.end())
            lines.append(box);
        else
            *line = line->united(box);
    }
    std::sort(lines.begin(), lines.end(), [](const QRectF &a, const QRectF &b) {
        return qFuzzyCompare(a.top(), b.top()) ? a.left() < b.left() : a.top() < b.top();
    });
    return lines;
}

QVariantList PdfText::bandList(int page, int start, int end, QString *text) {
    QVariantList result;
    if (m_document.status() != QPdfDocument::Status::Ready || page < 0 || page >= m_document.pageCount()
        || end <= start)
        return result;
    const auto selection = m_document.getSelectionAtIndex(page, start, end - start);
    if (text)
        *text = selection.text();
    QList<QRectF> boxes;
    for (const auto &polygon : selection.bounds())
        boxes.append(polygon.boundingRect());
    for (const auto &band : lineBands(boxes))
        result.append(band);
    return result;
}

QVariantMap PdfText::select(int page, const QPointF &from, const QPointF &to) {
    if (m_document.status() != QPdfDocument::Status::Ready || page < 0 || page >= m_document.pageCount())
        return {};
    const auto selection = m_document.getSelection(page, from, to);
    if (selection.text().trimmed().isEmpty())
        return {};
    const int start = qMin(selection.startIndex(), selection.endIndex());
    // Qt's end index is the last selected character; a range ends after it.
    const int end = qMax(selection.startIndex(), selection.endIndex()) + 1;
    // Ask for the same characters by index, so the passage a link names is
    // exactly the passage that was selected.
    QString text;
    const auto bands = bandList(page, start, end, &text);
    if (text.trimmed().isEmpty())
        return {};
    return {{"page", page}, {"start", start}, {"end", end}, {"text", text}, {"bands", bands}};
}

QVariantMap PdfText::range(int page, int start, int end) {
    QString text;
    const auto bands = bandList(page, start, end, &text);
    return {{"text", text}, {"bands", bands}};
}

QString PdfText::highlightsPath(const QString &pdfPath) {
    const QFileInfo info(pdfPath);
    return info.dir().filePath(info.completeBaseName() + QStringLiteral(" (highlights).md"));
}

QString PdfText::appendHighlight(const QString &markdown) {
    if (!m_source.isLocalFile())
        return {};
    const QString pdfPath = m_source.toLocalFile();
    const QString path = highlightsPath(pdfPath);
    QByteArray before;
    {
        QFile existing(path);
        if (existing.open(QIODevice::ReadOnly))
            before = existing.readAll();
    }
    if (before.trimmed().isEmpty())
        before = QStringLiteral("# %1\n").arg(QFileInfo(pdfPath).fileName()).toUtf8();
    while (before.endsWith('\n'))
        before.chop(1);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(before + "\n\n" + markdown.toUtf8() + "\n");
    if (!file.commit())
        return {};
    rescan();
    return path;
}

static QString quoteAround(const QString &text, qsizetype at) {
    const qsizetype lineStart = text.lastIndexOf('\n', at > 0 ? at - 1 : 0) + 1;
    qsizetype lineEnd = text.indexOf('\n', at);
    if (lineEnd < 0)
        lineEnd = text.size();
    static const QRegularExpression link(R"(\[\[[^\]]*\]\]|\[[^\]]*\]\([^)]*\))");
    static const QRegularExpression lead(R"(^[>\s]*(?:[—–-]\s*)?)");
    QString line = text.mid(lineStart, lineEnd - lineStart);
    QString quote = QString(line).remove(link).remove(lead).trimmed();
    // A quote made in Corvus puts the link on its own "> — " line, under the
    // passage.
    if (quote.isEmpty() && lineStart > 1) {
        const qsizetype previousStart = text.lastIndexOf('\n', lineStart - 2) + 1;
        quote = text.mid(previousStart, lineStart - 1 - previousStart).remove(lead).trimmed();
    }
    if (quote.size() > 240)
        quote = quote.left(239).trimmed() + QChar(0x2026);
    return quote;
}

QVariantList PdfText::findCitations(const QString &text, const QString &notePath, const QString &pdfPath,
                                    const QString &vault) {
    QVariantList result;
    static const QRegularExpression wiki(R"(\[\[([^\[\]|#]+?\.pdf)#([^\[\]|]*)(?:\|[^\[\]]*)?\]\])",
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression markdown(R"(\]\(<?([^()\s<>]+?\.pdf)#([^()\s<>]*)>?\))",
                                             QRegularExpression::CaseInsensitiveOption);
    const QString target = QDir::cleanPath(pdfPath);
    const QString fileName = QFileInfo(pdfPath).fileName();
    const QDir noteDir = QFileInfo(notePath).absoluteDir();
    const auto add = [&](const QRegularExpressionMatch &match, bool isWiki) {
        const auto fragment = NoteIndex::pdfFragment(match.captured(2));
        if (fragment.value("end").toInt() <= fragment.value("start").toInt())
            return;
        QString name = match.captured(1).trimmed();
        bool same = false;
        if (isWiki) {
            same = (!vault.isEmpty() && QDir::cleanPath(QDir(vault).absoluteFilePath(name)) == target)
                || QDir::cleanPath(noteDir.absoluteFilePath(name)) == target
                || (!name.contains('/') && name.compare(fileName, Qt::CaseInsensitive) == 0);
        } else {
            const QUrl url(name);
            const QString path = url.isLocalFile() ? url.toLocalFile() : url.path();
            same = QDir::cleanPath(noteDir.absoluteFilePath(path)) == target;
        }
        if (!same)
            return;
        QVariantMap mark = fragment;
        mark.insert("note", notePath);
        mark.insert("url", QUrl::fromLocalFile(notePath));
        mark.insert("noteName", QFileInfo(notePath).completeBaseName());
        mark.insert("position", match.capturedStart(0));
        mark.insert("length", match.capturedLength(0));
        mark.insert("quote", quoteAround(text, match.capturedStart(0)));
        result.append(mark);
    };
    for (auto it = wiki.globalMatch(text); it.hasNext();)
        add(it.next(), true);
    for (auto it = markdown.globalMatch(text); it.hasNext();)
        add(it.next(), false);
    return result;
}

void PdfText::rescan() {
    if (!m_source.isLocalFile() || m_vault.isEmpty()) {
        if (!m_marks.isEmpty()) {
            m_marks.clear();
            emit marksChanged();
        }
        return;
    }
    if (m_scan.isRunning()) {
        m_rescanQueued = true;
        return;
    }
    const QString pdfPath = QDir::cleanPath(m_source.toLocalFile());
    const QString vault = m_vault;
    m_scan.setFuture(QtConcurrent::run([pdfPath, vault] {
        QVariantList found;
        QDirIterator files(vault, {QStringLiteral("*.md"), QStringLiteral("*.markdown")}, QDir::Files,
                           QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QString path = files.next();
            const QString relative = QDir(vault).relativeFilePath(path);
            if (relative.startsWith('.') || relative.contains(QStringLiteral("/.")))
                continue;
            QFile file(path);
            if (file.size() > 4 * 1024 * 1024 || !file.open(QIODevice::ReadOnly))
                continue;
            const QByteArray bytes = file.readAll();
            if (!bytes.contains("chars="))
                continue;
            found += findCitations(QString::fromUtf8(bytes), path, pdfPath, vault);
        }
        return found;
    }));
    emit scanningChanged();
}

void PdfText::finishScan() {
    QVariantList marks;
    for (auto value : m_scan.result()) {
        auto mark = value.toMap();
        const int page = mark.value("page").toInt() - 1;
        QString text;
        mark.insert("pageIndex", page);
        mark.insert("bands", bandList(page, mark.value("start").toInt(), mark.value("end").toInt(), &text));
        mark.insert("text", text);
        marks.append(mark);
    }
    m_marks = marks;
    emit marksChanged();
    emit scanningChanged();
    if (m_rescanQueued) {
        m_rescanQueued = false;
        rescan();
    }
}
