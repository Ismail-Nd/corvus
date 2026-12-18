#include "homestats.h"
#include "noteslibrary.h"
#include "snapshots.h"
#include "workspace.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <QRegularExpression>
#include <QSettings>
#include <QtConcurrent/QtConcurrentRun>
#ifdef QT_PDF_LIB
#include <QPdfDocument>
#endif

namespace {
// A note's first line as plain words: no list or task markers, emphasis,
// code ticks or link syntax, so a card reads like a sentence.
QString plainExcerpt(QString text)
{
    static const QList<std::pair<QRegularExpression, QString>> rules{
        {QRegularExpression(QStringLiteral("^\\s*(?:[-*+]|\\d+[.)])\\s+(?:\\[[ xX]\\]\\s+)?")), QString()},
        {QRegularExpression(QStringLiteral("^\\s*(?:#{1,6}|>)\\s*")), QString()},
        {QRegularExpression(QStringLiteral("!\\[\\[[^\\]]*\\]\\]|!\\[[^\\]]*\\]\\([^)]*\\)")), QString()},
        {QRegularExpression(QStringLiteral("\\[\\[(?:[^\\]|]*\\|)?([^\\]]*)\\]\\]")), QStringLiteral("\\1")},
        {QRegularExpression(QStringLiteral("\\[([^\\]]*)\\]\\([^)]*\\)")), QStringLiteral("\\1")},
        {QRegularExpression(QStringLiteral("(\\*\\*|__|~~|`)")), QString()},
        {QRegularExpression(QStringLiteral("(^|\\s)[*_]([^*_]+)[*_](?=\\s|[.,;:!?]|$)")), QStringLiteral("\\1\\2")},
    };
    for (const auto &[re, with] : rules)
        text.replace(re, with);
    return text.simplified();
}
}

HomeStats::HomeStats(NotesLibrary *library) : QObject(library), m_library(library) {
    connect(library, &NotesLibrary::rootPathChanged, this, [this] {
        m_summary.clear();
        m_edits.clear();
        emit changed();
        refresh();
    });
    connect(&m_worker, &QFutureWatcher<Result>::finished, this, [this] {
        m_busy = false;
        if (m_pending) {
            m_pending = false;
            return refresh();
        }
        auto result = m_worker.result();
        m_edits = result.edits;
        if (m_summary == result.summary) return;
        m_summary = result.summary;
        emit changed();
    });
}

void HomeStats::refresh() {
    if (m_busy) {
        m_pending = true;
        return;
    }
    m_busy = true;
    m_worker.setFuture(QtConcurrent::run([index = m_library->index()] {
        return collect(index, QDate::currentDate());
    }));
}

static QVariantMap paper(const QVariantMap &source, const QVariantMap &note) {
    const auto url = source["url"].toUrl();
    const auto hash = QCryptographicHash::hash(url.toString().toUtf8(), QCryptographicHash::Md5).toHex();
    const auto saved = QJsonDocument::fromJson(QSettings().value("ui/reference/" + hash).toByteArray()).object();
    int pages = saved["pages"].toInt();
#ifdef QT_PDF_LIB
    if (!pages) {
        QPdfDocument pdf;
        if (pdf.load(url.toLocalFile()) == QPdfDocument::Error::None)
            pages = pdf.pageCount();
    }
#endif
    auto row = note;
    row.insert("source", url);
    row.insert("paper", source["name"]);
    row.insert("page", saved["page"].toInt() + 1);
    row.insert("pages", pages);
    return row;
}

HomeStats::Result HomeStats::collect(const NoteIndex &index, QDate today) {
    Result result;
    const auto start = today.addDays(1 - today.dayOfWeek() - 52 * 7);
    QMap<QDate, int> written;
    QSettings settings;
    settings.beginGroup("stats/written");
    int yearWords = 0;
    for (const auto &key : settings.childKeys()) {
        const auto date = QDate::fromString(key, Qt::ISODate);
        const int words = settings.value(key).toInt();
        if (!date.isValid() || date > today || words <= 0) continue;
        written[date] = words;
        if (date.year() == today.year()) yearWords += words;
    }

    QList<const IndexedNote *> notes;
    for (const auto &note : index.notes) notes.append(&note);
    std::stable_sort(notes.begin(), notes.end(), [](auto a, auto b) { return a->modified > b->modified; });
    QSet<QString> connected;
    QMap<QString, int> counts;
    QVariantList recent, tasks, reading, memories, tags;
    int totalWords = 0, links = 0, unresolved = 0, taskCount = 0, attachments = 0;
    for (int n : index.attachmentsByFolder) attachments += n;
    for (const auto *n : std::as_const(notes)) {
        const auto url = QUrl::fromLocalFile(n->path);
        QVariantMap row{{"url", url}, {"title", n->title}, {"path", n->path}};
        totalWords += n->words;
        for (const auto &tag : n->metadata.tags) ++counts[tag];
        for (int i = 0; i < n->resolved.size(); ++i) {
            const auto &target = n->resolved.at(i);
            const auto &link = n->metadata.links.at(i);
            // Match the graph's missing-note rules. External URLs and
            // attachments do not count as unresolved note links.
            if (target.isEmpty()) {
                const auto suffix = QFileInfo(link.target).suffix().toLower();
                if (link.target.isEmpty() || link.target.startsWith("//") || !QUrl(link.target).scheme().isEmpty()
                    || (!suffix.isEmpty() && suffix != "md" && suffix != "markdown"))
                    continue;
            }
            ++links;
            if (target.isEmpty()) ++unresolved;
            connected.insert(n->path);
            if (!target.isEmpty()) connected.insert(target);
        }
        QSet<QDate> dates{n->modified.date()};
        for (const auto &id : Snapshots(index.root, n->path).ids())
            dates.insert(QDateTime::fromMSecsSinceEpoch(id.toLongLong()).date());
        QDate anniversary;
        for (auto date : std::as_const(dates)) {
            if (!date.isValid() || date > today) continue;
            if (!written.contains(date)) written.insert(date, 0);
            if (date >= start) result.edits[date.toString(Qt::ISODate)].append(row);
            if (date.day() == today.day() && date < today && date > anniversary) anniversary = date;
        }
        const auto created = n->created.date();
        if (created.day() == today.day() && created < today && created > anniversary) anniversary = created;
        if (anniversary.isValid()) {
            auto memory = row;
            memory["date"] = anniversary;
            memories.append(memory);
        }
        if (recent.size() < 5) {
            auto item = row;
            item["excerpt"] = plainExcerpt(n->metadata.snippet);
            item["modified"] = n->modified;
            recent.append(item);
        }
        for (const auto &task : n->metadata.tasks) {
            if (task.done) continue;
            ++taskCount;
            if (tasks.size() >= 8) continue;
            auto item = row;
            const auto line = n->text.mid(task.position, task.length);
            item["line"] = line;
            item["position"] = task.position;
            item["task"] = line.mid(line.indexOf(']') + 1).trimmed();
            tasks.append(item);
        }
        if (const auto *source = n->metadata.property("source")) {
            for (const auto &value : Workspace::resolveSources(source->value.toStringList(), url, index.root)) {
                const auto file = value.toMap();
                if (Workspace::referenceKind(file["url"].toUrl()) == "pdf")
                    reading.append(paper(file, row));
            }
        }
    }
    auto names = counts.keys();
    std::stable_sort(names.begin(), names.end(), [&](const auto &a, const auto &b) { return counts[a] > counts[b]; });
    for (const auto &name : names.mid(0, 12))
        tags.append(QVariantMap{{"tag", name}, {"count", counts[name]}});

    int streak = 0, longest = 0, weekdays[7] = {};
    QDate last;
    for (auto it = written.cbegin(); it != written.cend(); ++it) {
        streak = last.daysTo(it.key()) == 1 ? streak + 1 : 1;
        longest = qMax(longest, streak);
        last = it.key();
        ++weekdays[last.dayOfWeek() - 1];
    }
    if (last.daysTo(today) > 1) streak = 0;
    const int best = written.isEmpty() ? 0 : 1 + int(std::max_element(weekdays, weekdays + 7) - weekdays);
    QVariantList days, week;
    for (int i = 0; i < 371; ++i) {
        const auto date = start.addDays(i);
        const auto iso = date.toString(Qt::ISODate);
        const int words = written.value(date);
        const int edits = result.edits.value(iso).size();
        const int score = qMax(words, edits * 75);
        days.append(QVariantMap{{"iso", iso}, {"date", date}, {"words", words}, {"edits", edits},
                                {"future", date > today}, {"level", score == 0 ? 0 : score < 150 ? 1 :
                                 score < 400 ? 2 : score < 800 ? 3 : 4}});
        if (i >= 364) week.append(words);
    }
    result.summary = {{"days", days}, {"week", week}, {"today", written.value(today)}, {"streak", streak},
        {"longest", longest}, {"yearWords", yearWords}, {"weekday", best}, {"recent", recent},
        {"tasks", tasks}, {"taskCount", taskCount}, {"reading", reading}, {"memories", memories},
        {"tags", tags}, {"tagCount", counts.size()}, {"words", totalWords}, {"notes", notes.size()},
        {"links", links}, {"orphans", notes.size() - connected.size()}, {"unresolved", unresolved},
        {"attachments", attachments}};
    return result;
}
