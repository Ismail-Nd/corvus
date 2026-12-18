#include "templates.h"

#include "noteslibrary.h"
#include "workspace.h"
#include <QDir>
#include <QLocale>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <algorithm>

namespace {
// Keep literal runs quoted so Qt never interprets letters in [Journal] as
// time fields. Use the same pattern for formatting and reverse navigation.
QString qtPattern(const QString &pattern) {
    static const QRegularExpression tokens(
        R"(\[([^\]]*)\]|YYYY|YY|MMMM|MMM|MM|M|DD|D|dddd|ddd|HH|H|hh|h|mm|m|ss|s|A|a)");
    QString result;
    QString pending;
    auto flush = [&] {
        if (!pending.isEmpty())
            result += "'" + pending.replace("'", "''") + "'";
        pending.clear();
    };
    qsizetype end = 0;
    auto matches = tokens.globalMatch(pattern);
    while (matches.hasNext()) {
        const auto match = matches.next();
        pending += pattern.mid(end, match.capturedStart() - end);
        const QString token = match.captured();
        if (token.startsWith('['))
            pending += match.captured(1);
        else {
            flush();
            if (token == "A" || token == "a")
                result += token == "A" ? "AP" : "ap";
            else
                result += token.startsWith('Y') || token.startsWith('D') ? token.toLower() : token;
        }
        end = match.capturedEnd();
    }
    pending += pattern.mid(end);
    flush();
    return result;
}
}

QString Templates::format(const QDateTime &when, const QString &pattern) {
    return QLocale().toString(when, qtPattern(pattern));
}

QDate Templates::parseDate(const QString &text, const QString &pattern) {
    return QLocale().toDate(text, qtPattern(pattern), 2000);
}

Templates::Expansion Templates::expand(const QString &source, const QString &title, const QDateTime &when) {
    static const QRegularExpression variables(
        R"(\{\{(title|cursor|date|time|yesterday|tomorrow)(?::([^{}]+))?\}\})");
    Expansion result;
    qsizetype end = 0;
    auto matches = variables.globalMatch(source);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result.text += source.mid(end, match.capturedStart() - end);
        const QString key = match.captured(1);
        if (key == "title") {
            result.text += title;
        } else if (key == "cursor") {
            if (result.cursor < 0)
                result.cursor = result.text.size();
        } else {
            const int offset = key == "yesterday" ? -1 : key == "tomorrow" ? 1 : 0;
            const auto date = when.addDays(offset);
            if (match.hasCaptured(2))
                result.text += format(date, match.captured(2));
            else
                result.text += key == "time" ? date.time().toString("HH:mm") : date.date().toString(Qt::ISODate);
        }
        end = match.capturedEnd();
    }
    result.text += source.mid(end);
    return result;
}

bool Templates::contains(const QString &folder, const QString &relativePath) {
    return folder.isEmpty() || relativePath.startsWith(folder + '/', Qt::CaseInsensitive);
}

QString Templates::dailySource(const QString &root, const QString &folder, QString name) {
    if (name.isEmpty())
        return {};
    if (!name.endsWith(".md", Qt::CaseInsensitive))
        name += ".md";
    if (!contains(folder, name))
        name.prepend(folder + '/');
    // Keep supporting vaults that already have templates/daily.md before
    // the first background index has arrived.
    QString path = root;
    for (const QString &part : name.split('/')) {
        if (part.isEmpty() || part.startsWith('.'))
            return QDir(root).filePath(name);
        const auto entries = QDir(path).entryList(QDir::Files | QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot);
        const auto it = std::find_if(entries.begin(), entries.end(), [&](const QString &entry) {
            return entry.compare(part, Qt::CaseInsensitive) == 0;
        });
        if (it == entries.end())
            return name == folder + "/Daily.md" || (folder.isEmpty() && name == "Daily.md")
                ? QString() : QDir(root).filePath(name);
        path = QDir(path).filePath(entries.contains(part) ? part : *it);
    }
    return path;
}

QVariantMap NotesLibrary::expandedTemplate(const QString &path, const QString &title) const {
    auto note = m_index.notes.constFind(path);
    if (note == m_index.notes.cend() || !Templates::contains(m_filters.templateFolder, note->relativePath))
        return {};
    const auto result = Templates::expand(note->text, title, QDateTime::currentDateTime());
    return {{"text", result.text}, {"cursor", result.cursor < 0 ? int(result.text.size()) : result.cursor}};
}

QString NotesLibrary::dailyPath(QDate date) const {
    if (!date.isValid() || rootPath().isEmpty())
        return {};
    const QString pattern = m_workspace->dailyFormat();
    const QString name = Templates::format(date.startOfDay(), pattern);
    const QString folder = m_workspace->dailyFolder();
    const QString path = (folder.isEmpty() ? QString() : folder + '/') + name;
    if (QDir::isAbsolutePath(path) || path.startsWith('.') || path.contains("/.")
        || path.contains("//") || Templates::parseDate(name, pattern) != date)
        return {};
    return QDir(rootPath()).filePath(path + ".md");
}

void NotesLibrary::openDailyNote() {
    openDailyDate(QDate::currentDate());
}

void NotesLibrary::openDailyDate(QDate date) {
    const QString path = dailyPath(date);
    if (path.isEmpty())
        return fail(tr("Choose a notes folder and a valid name."));
    const QFileInfo target(path);
    create("openDailyNote", target.absolutePath(), target.completeBaseName(), m_workspace->dailyTemplate(), date);
}

void NotesLibrary::stepDaily(int offset, bool fromToday) {
    QDate base = QDate::currentDate();
    if (!fromToday && !currentPath().isEmpty()) {
        const QDir dir(QDir(rootPath()).filePath(m_workspace->dailyFolder()));
        const QString name = dir.relativeFilePath(currentPath()).chopped(3);
        const auto date = Templates::parseDate(name, m_workspace->dailyFormat());
        if (date.isValid() && dailyPath(date) == currentPath())
            base = date;
    }
    openDailyDate(base.addDays(offset));
}

QVariantList NotesLibrary::dailyDays(int year, int month) const {
    QVariantList days;
    const QDate first(year, month, 1);
    for (int day = 1; day <= first.daysInMonth(); ++day)
        if (m_index.notes.contains(dailyPath(QDate(year, month, day))))
            days.append(day);
    return days;
}

void NotesLibrary::createUniqueNote() {
    create("createUniqueNote", "", QDateTime::currentDateTime().toString("yyyyMMddHHmm"));
}

void NotesLibrary::openRandomNote() {
    if (m_index.notes.isEmpty())
        return;
    // Substitute the last note for the active one so all other notes
    // have an equal chance without building another list of paths.
    const bool excludeCurrent = noteCount() > 1 && m_index.notes.contains(currentPath());
    const int choice = QRandomGenerator::global()->bounded(noteCount() - int(excludeCurrent));
    auto it = std::next(m_index.notes.cbegin(), choice);
    if (excludeCurrent && it.key() == currentPath())
        it = std::prev(m_index.notes.cend());
    openNote(it.key());
}
