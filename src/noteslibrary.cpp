#include "noteslibrary.h"
#include "markdownrenderer.h"
#include "markdownmetadata.h"
#include "boarditem.h"
#include "homestats.h"
#include "templates.h"
#include "searchquery.h"
#include "atomicrename.h"
#include "markdownhighlighter.h"
#include "workspace.h"

#include <QDirIterator>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QDir>
#include <QEventLoopLocker>
#include <QSettings>
#include <QTemporaryDir>
#include <QSaveFile>
#include <QPdfWriter>
#include <QPointer>
#include <QTextDocument>
#include <QPageSize>
#include <QRegularExpression>
#include <QtConcurrent/QtConcurrentRun>

namespace {
// The worker owns only value snapshots. Destroying the window disconnects its
// callback, and the locker lets any pending writes finish before normal exit.
template<typename Work, typename Done>
void background(QObject *owner, Work work, Done done) {
    using Result = decltype(work());
    auto *watcher = new QFutureWatcher<Result>(owner);
    auto locker = std::make_shared<QEventLoopLocker>();
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, owner, [watcher, done, locker] {
        watcher->deleteLater();
        done(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([work = std::move(work), locker]() mutable { return work(); }));
}

}

NotesModel::NotesModel(const QList<QByteArray> &roles) {
    const QList<QByteArray> common{"path", "url", "relativePath", "folder", "fileName", "title",
        "snippet", "modified", "wordCount", "tags", "links", "pinned", "matchStart",
        "matchLength", "matchCount", "matchRanges", "score", "matches"};
    for (const auto &role : roles.isEmpty() ? common : roles)
        m_roles.insert(Qt::UserRole + 1 + m_roles.size(), role);
}

QVariant NotesModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= count() || index.row() < 0)
        return {};
    return m_rows.at(index.row()).value(QString::fromLatin1(m_roles.value(role)));
}

void NotesModel::replace(const Rows &rows) {
    if (m_rows == rows)
        return;
    const int oldCount = count();
    beginResetModel();
    m_rows = rows;
    endResetModel();
    if (oldCount != count())
        emit countChanged();
}

void NotesLibrary::Views::build(const NoteIndex &index, const Filters &filters) {
    QMap<QString, int> tagCounts, folderCounts;
    const SearchQuery query(filters.search);
    const QString fuzzy = MarkdownHighlighter::searchFolded(filters.quick.trimmed());
    const auto pinsSet = QSet<QString>(filters.pins.cbegin(), filters.pins.cend());
    for (const auto &note : index.notes) {
        const bool pinned = pinsSet.contains(note.path);
        const auto row = note.row(pinned);
        ++folderCounts[note.folder];
        for (const auto &tag : note.allTags())
            ++tagCounts[tag];
        if ((filters.folder == "*" || filters.folder == note.folder) &&
            (filters.tag.isEmpty() || note.hasTag(filters.tag)))
            notes.append(row);
        if (Templates::contains(filters.templateFolder, note.relativePath))
            templates.append(row);
        if (index.linksTo(note, filters.current))
            backlinks.append(row);
        if (!filters.search.isEmpty()) {
            const auto match = query.match(note, pinned);
            if (!match.isEmpty())
                search.append(match);
        }
        const int position = filters.recent.indexOf(note.path);
        const int score = fuzzy.isEmpty() ? (position < 0 ? 0 : 30 - position) : note.score(fuzzy);
        if (score >= 0) {
            auto hit = row;
            hit.insert("score", score);
            quick.append(hit);
        }
    }
    const auto byDate = [](const QVariantMap &a, const QVariantMap &b) {
        return a.value("modified").toDateTime() > b.value("modified").toDateTime();
    };
    std::stable_sort(notes.begin(), notes.end(), [&](const auto &a, const auto &b) {
        if (filters.sort == "title")
            return a.value("title").toString().compare(b.value("title").toString(), Qt::CaseInsensitive) < 0;
        return byDate(a, b);
    });
    std::stable_sort(quick.begin(), quick.end(), [&](const auto &a, const auto &b) {
        const int left = a.value("score").toInt(), right = b.value("score").toInt();
        return left == right ? byDate(a, b) : left > right;
    });
    for (const auto &path : filters.pins)
        if (index.notes.contains(path))
            pins.append(index.notes.constFind(path)->row(true));
    for (const auto &path : filters.recent)
        if (index.notes.contains(path))
            recent.append(index.notes.constFind(path)->row(pinsSet.contains(path)));
    for (auto it = tagCounts.cbegin(); it != tagCounts.cend(); ++it)
        tags.append({{"tag", it.key()}, {"noteCount", it.value()}});

    QStringList paths = index.folders.values();
    paths.sort(Qt::CaseInsensitive);
    for (const auto &path : std::as_const(paths)) {
        if (path == index.root)
            continue;
        const QString folder = QDir(index.root).relativeFilePath(path);
        folders.append({{"folder", folder}, {"path", path}, {"depth", int(folder.count('/'))},
                        {"name", QFileInfo(path).fileName()}, {"noteCount", folderCounts.value(folder)}});
    }
}

NotesLibrary::NotesLibrary(Workspace *workspace) : QObject(workspace), m_workspace(workspace) {
    m_debounce.setSingleShot(true);
    connect(&m_debounce, &QTimer::timeout, this, &NotesLibrary::rebuild);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
        m_dirs.insert(NoteIndex::inside(rootPath(), path) ? path : rootPath());
        schedule(75);
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
        m_files.insert(path);
        schedule(75);
    });
    connect(workspace, &Workspace::bookmarkError, this, &NotesLibrary::fail);
    connect(workspace, &Workspace::bookmarksChanged, this, [this] {
        m_filters.pins = m_workspace->bookmarkedFiles();
        emit currentPinnedChanged();
        schedule();
    });
    connect(workspace, &Workspace::fileMoved, this, &NotesLibrary::rememberMove);
    connect(workspace, &Workspace::templateSettingsChanged, this, [this] {
        m_filters.templateFolder = m_workspace->templateFolder();
        schedule();
    });
    connect(workspace, &Workspace::folderChanged, this, &NotesLibrary::switchRoot);
    connect(workspace, &Workspace::activeChanged, this, &NotesLibrary::followTab);
    connect(workspace, &QAbstractItemModel::rowsInserted, this, &NotesLibrary::shareWikiResolver);
    switchRoot();
    followTab();
    shareWikiResolver();
}

// Every open note asks the library whether its [[links]] name a note, from
// where that note lives, so links to missing notes can look different.
void NotesLibrary::shareWikiResolver() {
    const QPointer<NotesLibrary> library(this);
    for (int i = 0; i < m_workspace->rowCount(); ++i) {
        Backend *document = m_workspace->documentAt(i);
        const QPointer<Backend> source(document);
        document->setWikiResolver([library, source](const QString &target) {
            // Until the first scan lands nothing is known missing.
            if (!library || library->rootPath().isEmpty()
                    || (library->m_index.notes.isEmpty() && library->indexing()))
                return true;
            const QString from = source ? source->fileUrl().toLocalFile() : QString();
            const QString base = NoteIndex::inside(library->rootPath(), from) ? from : QString();
            if (NoteIndex::isPdf(target))
                return true;
            if (!library->m_index.resolve(target, base).isEmpty())
                return true;
            // Pictures and other attachments are files, not notes.
            static const QRegularExpression attachment(QStringLiteral("\\.(?!md$)[A-Za-z0-9]{1,5}$"),
                                                       QRegularExpression::CaseInsensitiveOption);
            if (!target.contains(attachment)) return false;
            return !MarkdownRenderer::findAttachment(library->rootPath(),
                base.isEmpty() ? QString() : QFileInfo(base).absolutePath(),
                QStringLiteral("attachments"), target.section('#', 0, 0)).isEmpty();
        });
    }
}

void NotesLibrary::switchRoot() {
    if (rootPath() == m_workspace->folderPath())
        return;
    m_index = {};
    m_index.root = m_workspace->folderPath();
    emit indexChanged();
    m_files.clear();
    m_dirs.clear();
    updateWatchers();
    m_settingsKey = "notes/" + QString::fromLatin1(
        QCryptographicHash::hash(rootPath().toUtf8(), QCryptographicHash::Sha256).toHex()) + "/";
    QSettings settings;
    m_filters.templateFolder = m_workspace->templateFolder();
    m_filters.pins = m_workspace->bookmarkedFiles();
    m_filters.recent = settings.value(m_settingsKey + "recent").toStringList();
    setCurrentTag({});
    setCurrentFolder("*");
    apply({});
    rememberVault();
    emit rootPathChanged();
    emit noteCountChanged();
    emit currentPinnedChanged();
    followPath();
    refresh();
}

void NotesLibrary::followTab() {
    disconnect(m_urlConnection);
    if (auto *active = m_workspace->activeBackend())
        m_urlConnection = connect(active, &Backend::fileUrlChanged, this, &NotesLibrary::followPath);
    followPath();
}

void NotesLibrary::followPath() {
    const auto *active = m_workspace->activeBackend();
    const QString path = active ? active->fileUrl().toLocalFile() : QString();
    if (NoteIndex::inside(rootPath(), path) && path.endsWith(".md", Qt::CaseInsensitive)) {
        m_filters.recent.removeAll(path);
        m_filters.recent.prepend(path);
        m_filters.recent = m_filters.recent.mid(0, 30);
        saveHistory();
    }
    if (currentPath() == path)
        return;
    m_filters.current = path;
    emit currentPathChanged();
    emit currentPinnedChanged();
    schedule();
}

void NotesLibrary::rememberVault() {
    QSettings settings;
    QStringList vaults = settings.value("notes/recentVaults").toStringList();
    if (!rootPath().isEmpty()) {
        vaults.removeAll(rootPath());
        vaults.prepend(rootPath());
        while (vaults.size() > 6)
            vaults.removeLast();
        if (qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT"))
            settings.setValue("notes/recentVaults", vaults);
    }
    // A folder that has gone since stays remembered but isn't offered.
    QStringList present;
    for (const QString &vault : std::as_const(vaults))
        if (QFileInfo(vault).isDir())
            present.append(vault);
    if (present != m_recentVaults) {
        m_recentVaults = present;
        emit recentVaultsChanged();
    }
}

void NotesLibrary::saveHistory() {
    if (!qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT"))
        return;
    QSettings settings;
    settings.setValue(m_settingsKey + "recent", m_filters.recent);
}

void NotesLibrary::setPinned(const QString &path, bool pinned) {
    if (!NoteIndex::inside(rootPath(), path) || m_filters.pins.contains(path) == pinned)
        return;
    if (pinned)
        m_workspace->addBookmark("file", path);
    else
        m_workspace->updateBookmarkPaths(path, {}, true);
}

void NotesLibrary::setCurrentFolder(QString folder) {
    if (QDir::isAbsolutePath(folder))
        folder = QDir(rootPath()).relativeFilePath(folder);
    if (folder == ".")
        folder.clear();
    if (folder == currentFolder())
        return;
    m_filters.folder = folder;
    emit currentFolderChanged();
    schedule();
}

void NotesLibrary::setCurrentTag(QString tag) {
    tag = tag.toCaseFolded();
    if (tag.startsWith('#'))
        tag.remove(0, 1);
    if (tag == currentTag())
        return;
    m_filters.tag = tag;
    emit currentTagChanged();
    schedule();
}

void NotesLibrary::setSortBy(const QString &sort) {
    if ((sort != "title" && sort != "modified") || sort == sortBy())
        return;
    m_filters.sort = sort;
    emit sortByChanged();
    schedule();
}

void NotesLibrary::setSearchQuery(const QString &query) {
    if (query == searchQuery())
        return;
    m_filters.search = query;
    emit searchQueryChanged();
    schedule(60);
}

void NotesLibrary::setQuickQuery(const QString &query) {
    if (query == quickQuery())
        return;
    m_filters.quick = query;
    emit quickQueryChanged();
    schedule();
}

QString NotesLibrary::resolveWikiLink(const QString &name) const {
    return m_index.resolve(name, currentPath());
}

void NotesLibrary::openNote(const QString &path) {
    if (m_index.notes.contains(path))
        m_workspace->openFile(QUrl::fromLocalFile(path));
    else
        fail(tr("Note not found: %1").arg(path));
}

void NotesLibrary::fail(const QString &message) {
    m_error = message;
    emit errorChanged();
    emit failed(message);
}

void NotesLibrary::refresh() {
    m_rescan = true;
    schedule();
}

void NotesLibrary::schedule(int delay) {
    if (rootPath().isEmpty())
        return;
    ++m_revision;
    m_debounce.start(delay);
}

void NotesLibrary::rebuild() {
    if (m_running || rootPath().isEmpty())
        return;
    m_running = true;
    const bool scan = m_rescan || !m_files.isEmpty() || !m_dirs.isEmpty();
    const auto files = m_rescan ? QSet<QString>() : m_files;
    const auto dirs = m_rescan ? QSet<QString>() : m_dirs;
    m_files.clear();
    m_dirs.clear();
    m_rescan = false;
    if (scan && !m_indexing) {
        m_indexing = true;
        emit indexingChanged();
    }
    struct Result {
        NoteIndex index;
        Views views;
    };
    background(this, [index = m_index, filters = m_filters, scan, files, dirs]() mutable {
        if (scan)
            index.update(files, dirs);
        Result result{std::move(index), {}};
        result.views.build(result.index, filters);
        return result;
    }, [this, revision = m_revision, scan](const Result &result) {
        m_running = false;
        if (result.index.root == rootPath()) {
            if (scan) {
                const int oldCount = noteCount();
                m_index = result.index;
                emit indexChanged();
                updateWatchers();
                if (noteCount() != oldCount)
                    emit noteCountChanged();
                if (!m_index.error.isEmpty())
                    fail(m_index.error);
                shareWikiResolver();
            }
            if (revision == m_revision)
                apply(result.views);
        }
        if (revision != m_revision) {
            if (!m_debounce.isActive())
                m_debounce.start(0);
        } else if (m_indexing) {
            m_indexing = false;
            emit indexingChanged();
            shareWikiResolver();
        }
    });
}

void NotesLibrary::apply(const Views &views) {
    m_folders.replace(views.folders);
    m_tags.replace(views.tags);
    m_noteList.replace(views.notes);
    m_searchResults.replace(views.search);
    m_quickResults.replace(views.quick);
    emit quickResultsReady();
    m_backlinks.replace(views.backlinks);
    m_pinned.replace(views.pins);
    m_recent.replace(views.recent);
    m_templates.replace(views.templates);
}

void NotesLibrary::updateWatchers() {
    QSet<QString> wanted = m_index.folders;
    for (auto it = m_index.notes.cbegin(); it != m_index.notes.cend(); ++it)
        wanted.insert(it.key());
    QString ancestor = rootPath();
    while (!ancestor.isEmpty() && !QFileInfo(ancestor).isDir())
        ancestor = QFileInfo(ancestor).absolutePath();
    if (!ancestor.isEmpty())
        wanted.insert(ancestor);
    const auto paths = m_watcher.files() + m_watcher.directories();
    QStringList remove;
    for (const auto &path : paths)
        if (!wanted.remove(path))
            remove.append(path);
    if (!remove.isEmpty())
        m_watcher.removePaths(remove);
    if (!wanted.isEmpty()) {
        const auto missing = m_watcher.addPaths(wanted.values());
        if (!missing.isEmpty())
            fail(tr("Could not watch %1 for changes.").arg(missing.first()));
    }
}

namespace {
QString directoryPath(const QString &root, const QString &folder) {
    const QString path = QDir::cleanPath(QDir(root).absoluteFilePath(folder == "*" ? "" : folder));
    const QFileInfo info(path);
    return NoteIndex::inside(root, path) && info.isDir() && path == info.canonicalFilePath()
        ? path : QString();
}

bool validName(const QString &name) {
    static const QRegularExpression invalid(QStringLiteral("[/\\\\\\x00-\\x1f]"));
    return !name.isEmpty() && !name.startsWith('.') && !invalid.match(name).hasMatch();
}

// Validate each component before creating anything. A symlink in the middle
// must not turn a relative UI path into a write outside the library.
QString ensureFolder(const QString &root, const QString &folder, bool requireNew = false) {
    if (directoryPath(root, "").isEmpty())
        return {};
    if (folder.isEmpty() || folder == "*" || folder == root)
        return requireNew ? QString() : root;
    if (QDir::isAbsolutePath(folder) && !NoteIndex::inside(root, folder))
        return {};
    const QString relative = QDir::isAbsolutePath(folder)
        ? QDir(root).relativeFilePath(folder) : folder;
    const auto parts = relative.split('/');
    for (const QString &part : parts)
        if (!validName(part))
            return {};
    QString current = root;
    for (int i = 0; i < parts.size(); ++i) {
        const QString next = QDir(current).filePath(parts.at(i));
        if (!QDir(current).mkdir(parts.at(i)) && requireNew && i == parts.size() - 1)
            return {};
        if (directoryPath(root, next).isEmpty())
            return {};
        current = next;
    }
    return current;
}

QString noteTitle(QString title) {
    title = title.trimmed();
    if (title.endsWith(".md", Qt::CaseInsensitive))
        title.chop(3);
    return title.trimmed();
}

bool validNote(const QString &root, const QString &path) {
    const QFileInfo info(path);
    return NoteIndex::inside(root, path) && path.endsWith(".md", Qt::CaseInsensitive) &&
           info.isFile() && path == info.canonicalFilePath();
}

bool saveBytes(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

struct ActionResult {
    QString path;
    QString error;
    int cursor = -1;
};

ActionResult makeNote(const QString &root, const QString &folder, const QString &title,
                      QString source, const QString &templates, QDate date) {
    const bool daily = date.isValid();
    int cursor = -1;
    const QString directory = validName(title) ? ensureFolder(root, folder) : QString();
    if (directory.isEmpty())
        return {{}, QObject::tr("Choose a notes folder and a valid name.")};
    if (daily) {
        const QString path = QDir(directory).filePath(title + ".md");
        if (validNote(root, path))
            return {path, {}};
        source = Templates::dailySource(root, templates, source);
    }
    QString text = "# " + title + "\n\n";
    if (!source.isEmpty()) {
        QFile file(source);
        if (!validNote(root, source) || !Templates::contains(templates, QDir(root).relativeFilePath(source)) ||
            !file.open(QIODevice::ReadOnly))
            return {{}, QObject::tr("Could not read the note template.")};
        text = QString::fromUtf8(file.readAll());
        if (file.error() != QFileDevice::NoError)
            return {{}, file.errorString()};
        auto when = QDateTime::currentDateTime();
        if (daily)
            when.setDate(date);
        const auto result = Templates::expand(text, title, when);
        text = result.text;
        cursor = result.cursor;
        if (cursor >= 0)
            cursor -= text.left(cursor).count("\r\n");
    }

    // QSaveFile replaces an existing destination. Stage in a private directory
    // on this filesystem and publish with a no-overwrite rename instead.
    QTemporaryDir staging(directory + "/.corvus-XXXXXX");
    const QString staged = staging.filePath("note");
    if (!staging.isValid() || !saveBytes(staged, text.toUtf8()))
        return {{}, QObject::tr("Could not write the new note.")};
    for (int i = 1; ; ++i) {
        const QString name = title + (i == 1 ? QString() : QString(" %1").arg(i)) + ".md";
        const QString target = QDir(directory).filePath(name);
        if (renameWithoutReplacing(staged, target))
            return {target, {}, cursor};
        if (daily && validNote(root, target))
            return {target, {}};
        if (daily || (!QFileInfo::exists(target) && !QFileInfo(target).isSymLink()))
            return {{}, QObject::tr("Could not create %1.").arg(target)};
    }
}
}

void NotesLibrary::create(const QString &action, const QString &folder, const QString &title,
                          const QString &source, QDate date, bool open) {
    const QString templates = m_filters.templateFolder;
    const QString root = rootPath();
    if (root.isEmpty())
        return fail(tr("Choose a notes folder first."));
    background(this, [=] {
        return makeNote(root, folder, date.isValid() ? title : noteTitle(title), source, templates, date);
    }, [this, root, action, open](const ActionResult &result) {
        if (!result.error.isEmpty())
            return fail(result.error);
        if (rootPath() == root) {
            m_dirs.insert(QFileInfo(result.path).absolutePath());
            if (open)
                m_workspace->openFile(QUrl::fromLocalFile(result.path));
            if (result.cursor >= 0)
                emit templateCursor(QUrl::fromLocalFile(result.path), result.cursor);
            schedule();
        }
        emit completed(action, result.path);
    });
}

void NotesLibrary::createNote(const QString &folder, const QString &title) {
    create("createNote", folder, title);
}

void NotesLibrary::createLinkedNote(const QString &folder, const QString &title) {
    create("createLinkedNote", folder, title, {}, {}, false);
}

void NotesLibrary::createFromTemplate(const QString &source, const QString &folder, const QString &title) {
    if (source.isEmpty())
        return fail(tr("Choose a note template."));
    create("createFromTemplate", folder, title, source);
}

void NotesLibrary::createFolder(const QString &folder, const QString &name) {
    const QString directory = directoryPath(rootPath(), folder);
    const QString trimmed = name.trimmed();
    if (directory.isEmpty() || trimmed.isEmpty() || QDir::isAbsolutePath(trimmed))
        return fail(tr("Could not create the folder."));
    const QString created = ensureFolder(directory, trimmed, true);
    if (created.isEmpty())
        return fail(tr("Could not create the folder."));
    m_dirs.insert(directory);
    schedule();
    emit completed("createFolder", created);
}

void NotesLibrary::rememberMove(const QString &from, const QString &to) {
    m_workspace->updateBookmarkPaths(from, to);
    const int at = m_filters.recent.indexOf(from);
    if (at >= 0) {
        m_filters.recent.removeAt(at);
        if (!to.isEmpty() && !m_filters.recent.contains(to))
            m_filters.recent.insert(at, to);
    }
    saveHistory();
    emit currentPinnedChanged();
    m_dirs.insert(QFileInfo(from).absolutePath());
    if (!to.isEmpty())
        m_dirs.insert(QFileInfo(to).absolutePath());
    schedule();
}

void NotesLibrary::moveNote(const QString &path, const QString &folder) {
    const QString destination = directoryPath(rootPath(), folder);
    if (!validNote(rootPath(), path) || destination.isEmpty())
        return fail(tr("Choose a note and folder inside your notes folder."));
    if (!m_workspace->moveFile(path, destination))
        return fail(m_workspace->status());
    emit completed("moveNote", QDir(destination).filePath(QFileInfo(path).fileName()));
}

void NotesLibrary::trashNote(const QString &path) {
    const int tab = m_workspace->tabForPath(path);
    if (!validNote(rootPath(), path))
        return fail(tr("Choose a note inside your notes folder."));
    if (tab >= 0 && m_workspace->documentAt(tab)->modified())
        return fail(tr("Save or discard your changes before moving this note to the trash."));
    background(this, [path] { return QFile::moveToTrash(path); }, [this, path, root = rootPath()](bool ok) {
        if (!ok)
            return fail(tr("Could not move %1 to the trash.").arg(path));
        const int row = m_workspace->tabForPath(path);
        if (row >= 0 && !m_workspace->documentAt(row)->modified()) {
            m_workspace->removeTab(row);
            if (!m_workspace->rowCount())
                m_workspace->newTab();
        }
        if (root == rootPath())
            rememberMove(path, {});
        emit completed("trashNote", path);
    });
}

namespace {
// Preserve byte encoding and line endings, and refuse a stale snapshot.
bool saveIndexedEdit(const NoteIndex &index, const IndexedNote &note, const QString &text) {
    if (!validNote(index.root, note.path))
        return false;
    QFile original(note.path);
    if (!original.open(QIODevice::ReadOnly))
        return false;
    const QByteArray raw = original.readAll();
    const QByteArray bom = raw.startsWith("\xef\xbb\xbf") ? QByteArray("\xef\xbb\xbf") : QByteArray();
    const auto encode = [&](QString data) {
        if (raw.contains("\r\n"))
            data.replace("\n", "\r\n");
        return bom + data.toUtf8();
    };
    // Decline mixed encodings, mixed line endings and concurrent modifications.
    if (raw != encode(note.text))
        return false;
    QSaveFile output(note.path);
    output.setDirectWriteFallback(false);
    const QByteArray updated = encode(text);
    if (!output.open(QIODevice::WriteOnly) || output.write(updated) != updated.size())
        return false;
    original.close();
    return validNote(index.root, note.path) && original.open(QIODevice::ReadOnly) &&
           original.readAll() == raw && output.commit();
}

// A link's target after its note was renamed, written the way it was before.
QString renamedLink(const QString &link, const QString &to) {
    QString name = QFileInfo(to).completeBaseName();
    name.prepend(link.left(link.lastIndexOf('/') + 1));
    if (link.endsWith(".md", Qt::CaseInsensitive))
        name += ".md";
    return name;
}

bool rewriteLinks(const NoteIndex &index, const IndexedNote &note, const QString &from,
                  const QString &to, const QSet<QString> &dirty) {
    QString text = note.text;
    // Work backwards so the original offsets stay valid for subsequent edits.
    for (auto it = note.metadata.links.crbegin(); it != note.metadata.links.crend(); ++it) {
        if (!it->wiki || index.resolve(it->target, note.path) != from)
            continue;
        text.replace(it->position, it->target.size(), renamedLink(it->target, to));
    }
    if (text == note.text)
        return true;
    if (dirty.contains(note.path))
        return false;
    return saveIndexedEdit(index, note, text);
}

QString render(const QString &target, const QString &markdown, bool pdf) {
    QSaveFile file(target);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return file.errorString();
    QTextDocument doc;
    doc.setDefaultFont(QFont("Sans Serif", 11));
    doc.setMarkdown(withLineBreaks(markdown));
    if (pdf) {
        QPdfWriter writer(&file);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(20, 20, 20, 20));
        doc.print(&writer);
    } else {
        QString html = doc.toHtml();
        html.replace("</head>", "<style>body{max-width:46rem;margin:3rem auto;padding:0 2rem;"
            "color:#222;line-height:1.6}pre,code{background:#f4f5f6}pre{padding:1rem;"
            "white-space:pre-wrap}blockquote{border-left:3px solid #ccc;padding-left:1rem}"
            "img{max-width:100%}a{color:#155c9a}</style></head>");
        const QByteArray bytes = html.toUtf8();
        if (file.write(bytes) != bytes.size())
            return file.errorString();
    }
    return file.commit() ? QString() : file.errorString();
}
}

void NotesLibrary::renameNote(const QString &path, const QString &name, bool updateLinks) {
    const QString title = noteTitle(name);
    if (!validNote(rootPath(), path) || !validName(title))
        return fail(tr("Choose a note and a valid name."));
    const QString fileName = title + ".md";
    const QDir directory = QFileInfo(path).absoluteDir();
    const QString target = directory.filePath(fileName);
    // Nothing links to a note made so lately that no finished index has it.
    if (updateLinks && !m_index.notes.contains(path) && QFileInfo(path).birthTime().secsTo(QDateTime::currentDateTime()) < 60)
        updateLinks = false;
    if (updateLinks && !m_index.notes.contains(path))
        return fail(tr("Wait for this note to finish indexing before updating links."));
    if (!m_workspace->relocateFile(path, directory.path(), fileName))
        return fail(m_workspace->status());
    if (!updateLinks || target == path) {
        emit completed("renameNote", target);
        return;
    }
    QSet<QString> dirty;
    for (int i = 0; i < m_workspace->rowCount(); ++i) {
        const Backend *document = m_workspace->documentAt(i);
        if (document->modified())
            dirty.insert(document->fileUrl().toLocalFile());
    }
    // A card still being saved counts too.
    BoardItem::saveAll();
    struct Renames { QStringList skipped; QHash<QString, QHash<QString, QString>> boards; };
    background(this, [index = m_index, path, target, dirty] {
        Renames out;
        auto &skipped = out.skipped;
        for (const auto &note : index.notes)
            if (note.path != path && !rewriteLinks(index, note, path, target, dirty))
                skipped.append(note.relativePath);
        // Cards on drawing boards name notes the way links do.
        QDirIterator files(index.root, {"*.board.svg"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QString board = files.next();
            QHash<QString, QString> names;
            for (const auto &name : BoardItem::cardsIn(board))
                if (index.resolve(name) == path) names[name] = renamedLink(name, target);
            if (!names.isEmpty()) out.boards[QFileInfo(board).canonicalFilePath()] = names;
        }
        return out;
    }, [this, target](Renames out) {
        auto &skipped = out.skipped;
        for (auto it = out.boards.cbegin(); it != out.boards.cend(); ++it)
            if (!BoardItem::renameCards(it.key(), it.value())) skipped.append(QFileInfo(it.key()).fileName());
        if (!skipped.isEmpty())
            fail(tr("The note was renamed. Links could not be updated in %1.").arg(skipped.join(", ")));
        emit completed("renameNote", target);
    });
}

void NotesLibrary::exportDocument(const QString &path, bool pdf) {
    auto *active = m_workspace->activeBackend();
    QString target = path.startsWith("file:") ? QUrl(path).toLocalFile() : path;
    if (!active || !QDir::isAbsolutePath(target) || target.endsWith('/'))
        return fail(tr("Choose a local export file."));
    const QString suffix = pdf ? ".pdf" : ".html";
    if (!target.endsWith(suffix, Qt::CaseInsensitive))
        target += suffix;
    if (QFileInfo(target).isSymLink() || m_workspace->tabForPath(QDir::cleanPath(target)) >= 0)
        return fail(tr("Choose a different export file."));
    background(this, [target, markdown = active->currentDocumentText(), pdf] {
        return render(target, markdown, pdf);
    }, [this, target, pdf](const QString &error) {
        if (!error.isEmpty())
            return fail(tr("Could not export %1. %2").arg(target, error));
        emit completed(pdf ? "exportPdf" : "exportHtml", target);
    });
}

void NotesLibrary::exportHtml(const QString &path) {
    exportDocument(path, false);
}

void NotesLibrary::exportPdf(const QString &path) {
    exportDocument(path, true);
}

void NotesLibrary::rememberFolderMove(const QString &from, const QString &to) {
    const QString prefix = from + '/';
    m_workspace->updateBookmarkPaths(from, to);
    for (int i = m_filters.recent.size() - 1; i >= 0; --i) {
        if (!m_filters.recent.at(i).startsWith(prefix))
            continue;
        if (to.isEmpty())
            m_filters.recent.removeAt(i);
        else
            m_filters.recent[i] = to + '/' + m_filters.recent.at(i).mid(prefix.size());
    }
    saveHistory();
    emit currentPinnedChanged();
    m_dirs.insert(QFileInfo(from).absolutePath());
    m_rescan = true;
    m_workspace->refresh();
    schedule();
}

bool NotesLibrary::openInside(const QString &folder) const {
    const QString prefix = folder + '/';
    for (int i = 0; i < m_workspace->rowCount(); ++i) {
        const QUrl url = m_workspace->documentAt(i)->fileUrl();
        if (url.isLocalFile() && QFileInfo(url.toLocalFile()).absoluteFilePath().startsWith(prefix))
            return true;
    }
    return false;
}

void NotesLibrary::renameFolder(const QString &path, const QString &name) {
    const QString root = rootPath();
    const QString source = directoryPath(root, path);
    const QString trimmed = name.trimmed();
    if (source.isEmpty() || source == root || !validName(trimmed))
        return fail(tr("Choose a folder and a valid name."));
    const QString target = QFileInfo(source).absoluteDir().filePath(trimmed);
    if (target == source) {
        emit completed("renameFolder", target);
        return;
    }
    if (openInside(source))
        return fail(tr("Close the notes open from this folder first."));
    if (!renameWithoutReplacing(source, target))
        return fail(tr("Could not rename the folder. Something with that name may already be there."));
    rememberFolderMove(source, target);
    emit completed("renameFolder", target);
}

void NotesLibrary::trashFolder(const QString &path) {
    const QString root = rootPath();
    const QString folder = directoryPath(root, path);
    if (folder.isEmpty() || folder == root)
        return fail(tr("Choose a folder inside your notes folder."));
    if (openInside(folder))
        return fail(tr("Close the notes open from this folder first."));
    background(this, [folder] { return QFile::moveToTrash(folder); }, [this, folder, root](bool ok) {
        if (!ok)
            return fail(tr("Could not move %1 to the trash.").arg(folder));
        if (root == rootPath())
            rememberFolderMove(folder, {});
        emit completed("trashFolder", folder);
    });
}

void NotesLibrary::revealInFiles(const QString &path) {
    const QFileInfo info(path);
    if (!NoteIndex::inside(rootPath(), path) || !info.exists())
        return fail(tr("Choose a note or folder inside your notes folder."));
    // The file manager's own interface selects the item; without one, open
    // the folder it is in.
    const QString uri = QUrl::fromLocalFile(info.absoluteFilePath()).toString();
    QDBusMessage call = QDBusMessage::createMethodCall(
        "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
        "org.freedesktop.FileManager1", info.isDir() && path == rootPath() ? "ShowFolders" : "ShowItems");
    call << QStringList{uri} << QString();
    const QUrl fallback = QUrl::fromLocalFile(info.isDir() && path == rootPath() ? path : info.absolutePath());
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, fallback] {
        if (watcher->isError())
            QDesktopServices::openUrl(fallback);
        watcher->deleteLater();
    });
}

QString NotesLibrary::copyLink(const QString &path) {
    if (!validNote(rootPath(), path)) {
        fail(tr("Choose a note inside your notes folder."));
        return {};
    }
    QString target = m_index.linkTextFor(path);
    if (target.isEmpty()) {
        target = QDir(rootPath()).relativeFilePath(path);
        target.chop(QFileInfo(path).suffix().size() + 1);
    }
    const QString link = "[[" + target + "]]";
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(link);
    emit completed("copyLink", path);
    return link;
}

QVariantMap NotesLibrary::linkMention(const QString &path, int position, int length, const QString &linkText) {
    const auto note = m_index.notes.constFind(path);
    if (note == m_index.notes.cend() || position < 0 || length <= 0 || position + length > note->text.size() ||
        linkText.isEmpty())
        return {{"ok", false}, {"error", tr("This mention is no longer in the note.")}};
    const QString mention = note->text.mid(position, length);
    const QString replacement = mention == linkText ? "[[" + linkText + "]]"
                                                    : "[[" + linkText + "|" + mention + "]]";
    return replaceInNote(path, position, mention, replacement);
}

QVariantMap NotesLibrary::replaceInNote(const QString &path, int position, const QString &expected,
                                        const QString &replacement) {
    QVariantMap edit{{"ok", false}, {"path", path}, {"position", position}, {"before", expected},
                     {"after", replacement}};
    const QString stale = tr("%1 changed since it was indexed. Try again in a moment.")
                              .arg(QFileInfo(path).completeBaseName());
    if (!validNote(rootPath(), path) || position < 0) {
        edit["error"] = tr("Choose a note inside your notes folder.");
        return edit;
    }
    // Open in a tab: edit the editor's text, so the change joins its undo
    // history and the tab never sees an outside edit.
    const int tab = m_workspace->tabForPath(path);
    if (tab >= 0) {
        Backend *document = m_workspace->documentAt(tab);
        if (document->currentDocumentText().mid(position, expected.size()) != expected) {
            edit["error"] = stale;
            return edit;
        }
        document->replaceRange(position, position + expected.size(), replacement);
        edit["ok"] = true;
        edit["inTab"] = true;
        return edit;
    }
    QFile original(path);
    if (!original.open(QIODevice::ReadOnly)) {
        edit["error"] = tr("Could not read %1.").arg(path);
        return edit;
    }
    const QByteArray raw = original.readAll();
    original.close();
    const QByteArray bom = raw.startsWith("\xef\xbb\xbf") ? QByteArray("\xef\xbb\xbf") : QByteArray();
    const bool crlf = raw.contains("\r\n");
    QString text = QString::fromUtf8(raw.mid(bom.size()));
    if (crlf)
        text.replace("\r\n", "\n");
    if (text.mid(position, expected.size()) != expected) {
        edit["error"] = stale;
        return edit;
    }
    text.replace(position, expected.size(), replacement);
    if (crlf)
        text.replace("\n", "\r\n");
    if (!saveBytes(path, bom + text.toUtf8())) {
        edit["error"] = tr("Could not save %1.").arg(path);
        return edit;
    }
    edit["ok"] = true;
    edit["inTab"] = false;
    refresh();
    return edit;
}

QObject *NotesLibrary::homeStats() {
    if (!m_homeStats)
        m_homeStats = new HomeStats(this);
    return m_homeStats;
}

QString NotesLibrary::existingDaily(const QString &isoDate) const {
    const auto path = dailyPath(QDate::fromString(isoDate, Qt::ISODate));
    return m_index.notes.contains(path) ? path : QString();
}

bool NotesLibrary::completeTask(const QString &path, int position, const QString &line) {
    const auto note = m_index.notes.constFind(path);
    if (note == m_index.notes.cend() || !line.contains("[ ]"))
        return false;
    for (const auto &task : note->metadata.tasks) {
        if (task.done || task.position != position || note->text.mid(position, task.length) != line)
            continue;
        const int tab = m_workspace->tabForPath(path);
        if (tab >= 0) {
            auto *editor = m_workspace->documentAt(tab);
            if (editor->currentDocumentText() != note->text || !editor->toggleTask(position))
                return false;
            // Keep normal autosave and undo behaviour for open editors.
            return true;
        }
        QString checked = note->text;
        checked[position + line.indexOf("[ ]") + 1] = 'x';
        if (!saveIndexedEdit(m_index, *note, checked))
            return false;
        m_files.insert(path);
        schedule();
        return true;
    }
    return false;
}
