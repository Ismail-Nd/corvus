#include "notecomposer.h"
#include "noteslibrary.h"
#include "workspace.h"
#include <QDir>
#include <QRegularExpression>
#include <QSaveFile>

namespace {
bool create(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    if (file.write(bytes) == bytes.size() && file.flush()) return true;
    file.remove();
    return false;
}

bool matches(const QString &path, const QByteArray &expected) {
    QFile file(path);
    return QFileInfo(path).canonicalFilePath() == path && file.open(QIODevice::ReadOnly)
        && file.readAll() == expected && file.error() == QFile::NoError;
}

bool replace(const QString &path, const QByteArray &before, const QByteArray &after) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(after) == after.size()
        && matches(path, before) && file.commit();
}

bool dirty(Workspace *ws, const QString &path) {
    for (int i = 0; i < ws->rowCount(); ++i) {
        auto *doc = ws->documentAt(i);
        if (doc->fileUrl().toLocalFile() == path && doc->modified()) return true;
    }
    return false;
}

QString redirect(const NoteIndex &index, const IndexedNote &note, const QString &from, const QString &to) {
    QString text = note.text;
    const QString base = note.path == from ? to : note.path;
    const QDir folder = QFileInfo(base).dir();
    for (auto it = note.metadata.links.crbegin(); it != note.metadata.links.crend(); ++it) {
        const auto target = index.resolve(it->target, note.path, it->wiki);
        if (target.isEmpty() || it->target.isEmpty()) continue;
        if (target != from && (note.path != from || index.resolve(it->target, to, it->wiki) == target))
            continue;
        QString name = folder.relativeFilePath(target == from ? to : target);
        if (!it->wiki) name = QUrl::toPercentEncoding(name, "/");
        else if (!it->target.endsWith(".md", Qt::CaseInsensitive)) name.chop(3);
        text.replace(it->position, it->target.size(), name);
    }
    return text;
}
}

bool NoteComposer::extract(QObject *library, QObject *workspace, QString name, int start, int end,
                           const QString &selection, bool embed) {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    auto *ws = qobject_cast<Workspace *>(workspace);
    name = name.trimmed();
    if (name.endsWith(".md", Qt::CaseInsensitive)) name.chop(3);
    static const QRegularExpression invalid(R"([/\\#^|\[\]\x00-\x1f])");
    if (!notes || !ws || !ws->activeBackend() || name.isEmpty() || name.startsWith('.')
        || name.contains(invalid) || selection.trimmed().isEmpty() || start < 0
        || end - start != selection.size()) return false;
    const QString source = ws->activeBackend()->fileUrl().toLocalFile();
    if (!notes->index().notes.contains(source)) return false;
    const QString path = QFileInfo(source).dir().filePath(name + ".md");
    if (QFileInfo(source).canonicalFilePath() != source || !create(path, selection.toUtf8())) return false;
    QString link = (embed ? "![[": "[[") + name + "]]";
    if (selection.endsWith('\n')) link += '\n';
    ws->activeBackend()->replaceRange(start, end, link);
    notes->refresh();
    return true;
}

QStringList NoteComposer::destinations(QObject *library) const {
    QStringList result;
    if (auto *notes = qobject_cast<NotesLibrary *>(library))
        for (const auto &note : notes->index().notes)
            if (note.path != notes->currentPath()) result << note.relativePath;
    return result;
}

// Preflight all notes, then compare again immediately before each atomic
// replacement. Roll back completed writes if a later write or trash fails.
bool NoteComposer::apply(const Merge &plan, bool undo) {
    auto write = [&](const QString &path, bool reverse) {
        const auto change = plan.edits.value(path);
        return reverse ? replace(path, change.after, change.before)
                       : replace(path, change.before, change.after);
    };
    for (auto it = plan.edits.begin(); it != plan.edits.end(); ++it)
        if (!matches(it.key(), undo ? it->after : it->before)) return false;
    QStringList written;
    for (const auto &path : plan.edits.keys()) {
        if (!write(path, undo)) break;
        written << path;
    }
    if (written.size() == plan.edits.size()) {
        if (undo ? create(plan.source, plan.original)
                 : matches(plan.source, plan.original) && QFile::moveToTrash(plan.source)) return true;
    }
    for (const auto &path : written) write(path, !undo);
    return false;
}

bool NoteComposer::merge(QObject *library, QObject *workspace, const QString &relative) {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    auto *ws = qobject_cast<Workspace *>(workspace);
    if (!notes || !ws || !ws->activeBackend()) return false;
    const auto &index = notes->index();
    Merge plan;
    plan.source = ws->activeBackend()->fileUrl().toLocalFile();
    plan.destination = QDir(index.root).filePath(relative);
    const auto &from = plan.source, &to = plan.destination;
    if (!index.notes.contains(from) || !index.notes.contains(to) || from == to || dirty(ws, from))
        return false;
    const auto source = index.notes.value(from);
    const auto body = redirect(index, source, from, to).mid(source.metadata.body);
    for (const auto &note : index.notes) {
        if (note.path != from && note.path != to && !note.resolved.contains(from)) continue;
        if (dirty(ws, note.path) || QFileInfo(note.path).canonicalFilePath() != note.path) return false;
        QFile file(note.path);
        if (!file.open(QIODevice::ReadOnly)) return false;
        const auto bytes = file.readAll();
        auto encode = [&](QString text) {
            if (bytes.contains("\r\n")) text.replace("\n", "\r\n");
            return (bytes.startsWith("\xef\xbb\xbf") ? QByteArray("\xef\xbb\xbf") : QByteArray()) + text.toUtf8();
        };
        if (file.error() != QFile::NoError || encode(note.text) != bytes) return false;
        if (note.path == from) {
            plan.original = bytes;
            continue;
        }
        auto updated = redirect(index, note, from, to);
        if (note.path == to) {
            if (!updated.isEmpty()) updated += updated.endsWith('\n') ? "\n" : "\n\n";
            updated += "## " + QFileInfo(from).completeBaseName() + "\n\n" + body;
        }
        if (updated != note.text) plan.edits.insert(note.path, {bytes, encode(updated)});
    }
    ws->snapshotBeforeChange(from);
    ws->snapshotBeforeChange(to);
    if (!apply(plan, false)) return false;
    last = plan;
    for (int i = ws->rowCount() - 1; i >= 0; --i) {
        auto *doc = ws->documentAt(i);
        const auto path = doc->fileUrl().toLocalFile();
        if (path == from) ws->removeTab(i);
        else if (plan.edits.contains(path)) doc->reloadFromDisk();
    }
    ws->openFile(QUrl::fromLocalFile(to));
    notes->refresh();
    return true;
}

bool NoteComposer::undoMerge(QObject *library, QObject *workspace) {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    auto *ws = qobject_cast<Workspace *>(workspace);
    if (!notes || !ws || last.source.isEmpty() || !NoteIndex::inside(notes->rootPath(), last.source)
        || QFileInfo(last.source).dir().canonicalPath() != QFileInfo(last.source).absolutePath()) return false;
    for (const auto &path : last.edits.keys())
        if (dirty(ws, path)) return false;
    if (!apply(last, true)) return false;
    for (int i = 0; i < ws->rowCount(); ++i) {
        auto *doc = ws->documentAt(i);
        if (last.edits.contains(doc->fileUrl().toLocalFile())) doc->reloadFromDisk();
    }
    ws->openFile(QUrl::fromLocalFile(last.source));
    last = {};
    notes->refresh();
    return true;
}
