#include "legacy.h"
#include "noteindex.h"
#include "workspace.h"
#include "atomicrename.h"
#include "backend.h"
#include "snapshots.h"
#include <climits>
#include <QGuiApplication>
#include <QClipboard>
#include <QTextDocument>
#include <QScopedValueRollback>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QTimer>
#include <QWindow>
#include <QDropEvent>
#include <QMimeData>

Workspace::Workspace(Backend *initial) : QAbstractListModel(initial) {
    append(initial);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this,
            [this] { QTimer::singleShot(100, this, &Workspace::refresh); });
    const QUrl saved = configuredFolder();
    if (saved.isLocalFile() && QFileInfo(saved.toLocalFile()).isDir())
        setFolder(saved);
}
int Workspace::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_tabs.size();
}
QVariant Workspace::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tabs.size())
        return {};
    auto *b = m_tabs.at(index.row()).document;
    if (role == ReferenceRole)
        return m_tabs.at(index.row()).reference;
    if (role == PaneRole)
        return m_tabs.at(index.row()).pane;
    if (role == PinnedRole)
        return m_tabs.at(index.row()).pinned;
    if (role == DocumentRole)
        return QVariant::fromValue(b);
    if (role == TitleRole)
        return m_tabs.at(index.row()).reference == "home" ? tr("Home") : b->fileName();
    if (role == DirtyRole)
        return b->modified();
    return {};
}
QHash<int, QByteArray> Workspace::roleNames() const {
    return {{DocumentRole, "document"}, {TitleRole, "tabTitle"}, {DirtyRole, "dirty"},
            {PaneRole, "paneId"}, {PinnedRole, "pinned"}, {ReferenceRole, "referenceKind"}};
}
Backend *Workspace::activeBackend() const {
    return m_active >= 0 && m_active < m_tabs.size() ? m_tabs.at(m_active).document : nullptr;
}
void Workspace::setActiveIndex(int index) {
    if (index < 0 || index >= m_tabs.size() || m_active == index)
        return;
    m_active = index;
    m_panes[activePane()].active = index;
    emit panesChanged();
    emit activeChanged();
}
void Workspace::append(Backend *document, const QUrl &url, int pane, bool activate) {
    const int row = m_tabs.size();
    beginInsertRows({}, row, row);
    const auto kind = url == QUrl("corvus:home") ? QStringLiteral("home") : referenceKind(url);
    if (!kind.isEmpty() && kind != "home")
        document->setFileUrl(url); // A reference never attaches a text document or loads bytes as text.
    m_tabs.append({document, kind.isEmpty() ? url : QUrl(), pane, false, kind, 0, m_newNoteFolder});
    m_panes[pane].active = row;
    endInsertRows();
    const auto changed = [this, document] {
        for (int i = 0; i < m_tabs.size(); ++i)
            if (m_tabs[i].document == document) {
                emit dataChanged(index(i), index(i));
                break;
            }
    };
    connect(document, &Backend::fileUrlChanged, this, changed);
    connect(document, &Backend::modifiedChanged, this, changed);
    connect(document, &Backend::saveSucceeded, this, [this, document] {
        syncEditors(document, true);
        Snapshots(folderPath(), document->fileUrl().toLocalFile()).capture(document->currentDocumentText());
    });
    if (activate) setActiveIndex(row);
    else emit panesChanged();
}
void Workspace::openHome() {
    for (int i = 0; i < rowCount(); ++i)
        if (m_tabs.at(i).reference == "home")
            return setActiveIndex(i);
    createTab(QUrl("corvus:home"), activePane());
}

void Workspace::openStartupHome() {
    const bool blank = rowCount() == 1 && m_tabs.first().reference.isEmpty()
        && m_tabs.first().pending.isEmpty() && activeBackend()->fileUrl().isEmpty()
        && !activeBackend()->modified() && activeBackend()->currentDocumentText().isEmpty();
    if (!blank && !QSettings().value("ui/prefs/openHome", true).toBool())
        return;
    openHome();
    if (blank)
        removeTab(0);
    if (m_active > 0) {
        beginMoveRows({}, m_active, m_active, {}, 0);
        m_tabs.move(m_active, 0);
        for (auto &pane : m_panes) {
            if (pane.active == m_active) pane.active = 0;
            else if (pane.active >= 0 && pane.active < m_active) ++pane.active;
        }
        m_active = 0;
        endMoveRows();
        emit panesChanged();
        emit activeChanged();
    }
}

void Workspace::newTab(const QUrl &url) {
    if (!referenceKind(url).isEmpty())
        openReference(url);
    else
        createTab(url, activePane());
}
void Workspace::createTab(const QUrl &url, int pane, bool activate) {
    auto *b = new Backend(this);
    if (auto *initial = qobject_cast<Backend *>(parent())) {
        b->setDarkMode(initial->darkMode());
        b->setDesktopTextScale(initial->m_desktopTextScale);
        connect(initial, &Backend::darkModeChanged, b,
                [initial, b] { b->setDarkMode(initial->darkMode()); });
        connect(initial, &Backend::textScaleChanged, b, [initial, b] {
            b->setDesktopTextScale(initial->m_desktopTextScale);
            b->setTextZoom(initial->m_textZoom);
        });
        connect(b, &Backend::textScaleChanged, initial,
                [initial, b] { initial->setTextZoom(b->m_textZoom); });
        connect(initial, &Backend::editorFontChanged, b,
                [initial, b] { b->setEditorFont(initial->editorFont()); });
        connect(b, &Backend::editorFontChanged, initial,
                [initial, b] { initial->setEditorFont(b->editorFont()); });
        b->setParentWindow(initial->parentWindow());
    }
    append(b, url, pane, activate);
}
QString Workspace::referenceKind(const QUrl &url) {
    if (!url.isLocalFile())
        return {};
    const auto suffix = QFileInfo(url.toLocalFile()).suffix().toLower();
    if (suffix == "pdf")
        return "pdf";
    if (suffix == "base")
        return "base";
    static const QSet<QString> images{"png", "jpg", "jpeg", "webp", "gif", "svg"};
    return images.contains(suffix) ? QStringLiteral("image") : QString();
}

QVariantMap Workspace::pdfLink(const QString &target, const QUrl &source, bool wiki) const {
    return NoteIndex::pdfLink(target, source.toLocalFile(), folderPath(), wiki);
}

QVariantMap Workspace::referenceSource(const QUrl &file) const {
    const QString path = file.toLocalFile();
    const QString relative = QDir(folderPath()).relativeFilePath(path);
    const bool wiki = !folderPath().isEmpty() && !relative.startsWith("../")
        && !relative.contains(QRegularExpression(R"([\[\]#^|])"));
    return {{"name", file.fileName()}, {"wiki", wiki ? relative : QString()},
            {"url", QString::fromUtf8(file.toEncoded()).replace("(", "%28").replace(")", "%29")}};
}

QVariantList Workspace::noteSources(const QStringList &values, const QUrl &note) const {
    return resolveSources(values, note, folderPath());
}

QVariantList Workspace::resolveSources(const QStringList &values, const QUrl &note, const QString &root) {
    QVariantList result;
    const QDir base(note.isEmpty() ? root : QFileInfo(note.toLocalFile()).absolutePath());
    for (auto value : values) {
        value = value.trimmed();
        // Quotes typed into the property field along with the link are not
        // part of the name: "[[Paper.pdf]]" means [[Paper.pdf]].
        while (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
            value = value.mid(1, value.size() - 2).trimmed();
        const bool wiki = value.startsWith("[[") && value.endsWith("]]");
        if (wiki)
            value = value.mid(2, value.size() - 4).section('|', 0, 0).section('#', 0, 0).trimmed();
        const QUrl url(value);
        if (!url.isRelative() && !url.isLocalFile())
            continue;
        const QString name = url.isLocalFile() ? url.toLocalFile() : value;
        QString path = base.absoluteFilePath(name);
        const QString vaultPath = QDir(root).absoluteFilePath(name);
        if (!root.isEmpty() && (wiki || !QFileInfo(path).isFile()) && QFileInfo(vaultPath).isFile())
            path = vaultPath;
        const auto file = QUrl::fromLocalFile(QDir::cleanPath(path));
        if (!referenceKind(file).isEmpty() && QFileInfo(path).isFile())
            result.append(QVariantMap{{"name", file.fileName()}, {"url", file}});
    }
    return result;
}

void Workspace::openReference(const QUrl &url, bool activate, bool beside) {
    if (referenceKind(url).isEmpty() || !activeBackend())
        return;
    const auto file = QUrl::fromLocalFile(QFileInfo(url.toLocalFile()).absoluteFilePath());
    const auto show = [&](int i) {
        if (activate) setActiveIndex(i);
        else if (m_panes[m_tabs[i].pane].active != i) {
            m_panes[m_tabs[i].pane].active = i;
            emit panesChanged();
        }
    };
    // Already open somewhere: go to it, wherever the reader put it.
    for (int i = 0; i < rowCount(); ++i)
        if (!m_tabs[i].reference.isEmpty() && m_tabs[i].document->fileUrl() == file)
            return show(i);
    // A click opens the file as a tab in this pane. Only the opt-in
    // "open the source beside the note" setting makes a split by itself;
    // otherwise the reader drags the tab to an edge when they want one.
    int target = activePane();
    if (beside) {
        target = -1;
        for (const auto &tab : std::as_const(m_tabs))
            if (!tab.reference.isEmpty() && tab.reference != "home" && tab.pane != activePane())
                target = tab.pane;
        if (target < 0 && m_panes.size() > 1)
            target = (activePane() + 1) % m_panes.size();
        if (target < 0) {
            target = 1;
            m_tree = QJsonObject{{"a", 0}, {"b", 1}, {"down", false}, {"ratio", 0.5}};
            m_panes.append(Pane{});
        }
    }
    createTab(file, target, activate);
}

void Workspace::openFile(const QUrl &url) {
    if (!referenceKind(url).isEmpty())
        return openReference(url);
    if (!url.isLocalFile())
        return;
    const QString path = QFileInfo(url.toLocalFile()).absoluteFilePath();
    for (int i = 0; i < m_tabs.size(); ++i) {
        const auto candidate =
            m_tabs[i].pending.isEmpty() ? m_tabs[i].document->fileUrl() : m_tabs[i].pending;
        if (m_tabs[i].pane == activePane() && candidate.isLocalFile() &&
            QFileInfo(candidate.toLocalFile()).absoluteFilePath() == path) {
            setActiveIndex(i);
            return;
        }
    }
    newTab(QUrl::fromLocalFile(path));
}
void Workspace::documentReady(int index) {
    if (index < 0 || index >= m_tabs.size())
        return;
    auto *editor = documentAt(index);
    if (editor->m_document) {
        connect(editor->m_document, &QTextDocument::contentsChanged, this, [this, editor] {
            if (!editor->m_loading && !editor->m_formattingTypography)
                syncEditors(editor, false);
        });
    }
    const QUrl pending = m_tabs[index].pending;
    m_tabs[index].pending = QUrl();
    if (!pending.isEmpty()) {
        auto *b = m_tabs[index].document;
        if (b->modified()) {
            openFile(pending);
            return;
        }
        b->openOrStartFile(pending);
        for (const auto &tab : std::as_const(m_tabs)) {
            if (tab.document != b && tab.document->fileUrl() == pending && tab.document->modified()) {
                syncEditors(tab.document, false);
                break;
            }
        }
    }
}
void Workspace::removeTab(int row) {
    if (row < 0 || row >= m_tabs.size())
        return;
    auto *b = m_tabs[row].document;
    b->discardRecovery();
    b->m_autoSaveTimer.stop();
    b->unwatchFiles();
    disconnect(b, nullptr, this, nullptr);
    if (b->m_document)
        disconnect(b->m_document, nullptr, this, nullptr);
    beginRemoveRows({}, row, row);
    m_tabs.removeAt(row);
    for (auto &pane : m_panes) {
        if (pane.active == row)
            pane.active = -1;
        else if (pane.active > row)
            --pane.active;
    }
    if (m_active > row)
        --m_active;
    else if (m_active == row)
        m_active = -1;
    pruneGroups();
    endRemoveRows();
    // The first backend owns the workspace and must live as long as the window.
    if (b != parent())
        b->deleteLater();
    repairPanes();
}
QString Workspace::folderName() const { return QFileInfo(m_folder.toLocalFile()).fileName(); }
QUrl Workspace::configuredFolder() {
    const auto folder = qEnvironmentVariable("CORVUS_NOTES_FOLDER");
    if (folder.isEmpty())
        return QSettings().value("workspace/folder").toUrl();
    const QFileInfo info(folder);
    return info.isDir() ? QUrl::fromLocalFile(info.canonicalFilePath()) : QUrl();
}

void Workspace::setFolder(const QUrl &url) {
    if (!url.isLocalFile() || !QFileInfo(url.toLocalFile()).isDir()) {
        error(tr("Choose an existing local folder."));
        return;
    }
    m_folder = QUrl::fromLocalFile(QFileInfo(url.toLocalFile()).canonicalFilePath());
    m_expanded.clear();
    if (qEnvironmentVariableIsEmpty("CORVUS_NOTES_FOLDER"))
        QSettings().setValue("workspace/folder", m_folder);
    m_settingsKey = "notes/" + QString::fromLatin1(
        QCryptographicHash::hash(folderPath().toUtf8(), QCryptographicHash::Sha256).toHex()) + "/";
    QSettings settings;
    m_layouts = QJsonDocument::fromJson(settings.value(m_settingsKey + "layouts").toByteArray()).object();
    emit layoutsChanged();
    m_templateFolder = settings.value(m_settingsKey + "templateFolder", "Templates").toString();
    m_dailyFolder = settings.value(m_settingsKey + "dailyFolder", "Daily").toString();
    m_dailyFormat = settings.value(m_settingsKey + "dailyFormat", "YYYY-MM-DD").toString();
    m_dailyTemplate = settings.value(m_settingsKey + "dailyTemplate", "Daily.md").toString();
    loadBookmarks();
    emit folderChanged();
    emit templateSettingsChanged();
    refresh();
}
void Workspace::scan(const QString &path, int depth) {
    if (depth > 32 || m_files.size() > 10000)
        return;
    m_watcher.addPath(path);
    const auto entries = QDir(path).entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                                                  QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    for (const auto &f : entries) {
        if (f.isSymLink())
            continue;
        const auto kind = f.isDir() ? QString() : referenceKind(QUrl::fromLocalFile(f.absoluteFilePath()));
        if (kind.isEmpty() && !f.isDir() && !QStringList{"md", "markdown", "txt"}.contains(f.suffix().toLower()))
            continue;
        const bool expanded = m_expanded.contains(f.absoluteFilePath());
        m_files.append(QVariantMap{{"name", f.fileName()},
                                   {"path", f.absoluteFilePath()},
                                   {"url", QUrl::fromLocalFile(f.absoluteFilePath())},
                                   {"directory", f.isDir()},
                                   {"depth", depth},
                                   {"reference", kind},
                                   {"expanded", expanded}});
        if (f.isDir() && expanded)
            scan(f.absoluteFilePath(), depth + 1);
    }
}
void Workspace::refresh() {
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    m_files.clear();
    if (!m_folder.isEmpty())
        scan(m_folder.toLocalFile(), 0);
    emit filesChanged();
}
void Workspace::toggleFolder(const QString &path) {
    if (m_expanded.contains(path))
        m_expanded.remove(path);
    else
        m_expanded.insert(path);
    refresh();
}
void Workspace::error(const QString &message) {
    m_status = message;
    emit statusChanged();
}
bool Workspace::createEntry(QString name, bool directory) {
    name = name.trimmed();
    if (m_folder.isEmpty() || name.isEmpty() || QDir::isAbsolutePath(name)) {
        error(tr("Choose a folder and enter a relative name."));
        return false;
    }
    if (!directory && QFileInfo(name).suffix().isEmpty())
        name += ".md";
    const QString root = m_folder.toLocalFile();
    const QString target = QDir::cleanPath(QDir(root).filePath(name));
    if (!target.startsWith(root + "/") || QFileInfo::exists(target)) {
        error(tr("That name already exists or is outside the notes folder."));
        return false;
    }
    // Refuse symlink ancestors, including paths reached through '..'.
    QString ancestor = QFileInfo(target).absolutePath();
    while (ancestor != root && ancestor != "/") {
        if (QFileInfo(ancestor).isSymLink()) {
            error(tr("Choose a location inside the notes folder."));
            return false;
        }
        ancestor = QFileInfo(ancestor).absolutePath();
    }
    if (!QDir().mkpath(directory ? target : QFileInfo(target).absolutePath())) {
        error(tr("Could not create the folder."));
        return false;
    }
    if (!directory) {
        QFile file(target);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            error(tr("Could not create the note."));
            return false;
        }
        file.close();
        openFile(QUrl::fromLocalFile(target));
    }
    // Reveal newly created nested entries.
    ancestor = QFileInfo(target).absolutePath();
    while (ancestor != root && ancestor != "/") {
        m_expanded.insert(ancestor);
        ancestor = QFileInfo(ancestor).absolutePath();
    }
    error("");
    refresh();
    return true;
}

int Workspace::tabForPath(const QString &path) const {
    for (int i = 0; i < m_tabs.size(); ++i) {
        const auto &tab = m_tabs.at(i);
        const QUrl target = tab.pending.isEmpty() ? tab.document->fileUrl() : tab.pending;
        if (target.isLocalFile() && QFileInfo(target.toLocalFile()).absoluteFilePath() == path)
            return i;
    }
    return -1;
}

bool Workspace::moveFile(const QString &sourcePath, const QString &destinationFolder) {
    return relocateFile(sourcePath, destinationFolder, QFileInfo(sourcePath).fileName());
}

bool Workspace::relocateFile(const QString &sourcePath, const QString &destinationFolder,
                             const QString &name) {
    const QString root = m_folder.toLocalFile();
    const QFileInfo source(sourcePath);
    const QFileInfo destination(destinationFolder);
    const auto inside = [&root](const QString &path) {
        return path == root || path.startsWith(root + "/");
    };
    if (name.isEmpty() || name == "." || name == ".." || name.contains('/') ||
        root.isEmpty() || !source.isFile() || source.isSymLink() ||
        !inside(source.canonicalFilePath()) || !destination.isDir() ||
        !inside(destination.canonicalFilePath())) {
        error(tr("Move notes only into folders inside your notes folder."));
        return false;
    }
    const QString oldPath = source.canonicalFilePath();
    const QString folder = destination.canonicalFilePath();
    const QString newPath = QDir(folder).filePath(name);
    if (oldPath == newPath) {
        error("");
        return true;
    }
    if (QFileInfo::exists(newPath) || QFileInfo(newPath).isSymLink()) {
        error(tr("A file with that name already exists in the destination folder. Nothing was moved."));
        return false;
    }
    if (tabForPath(newPath) >= 0) {
        error(tr("The destination is already open in another tab. Close that tab first."));
        return false;
    }
    // Preserve the document and its undo stack while moving its file.
    snapshotBeforeChange(oldPath);
    if (!renameWithoutReplacing(oldPath, newPath)) {
        error(tr("Could not move the note. Check that both folders are writable."));
        return false;
    }
    for (auto &tab : m_tabs) {
        auto *b = tab.document;
        if (tab.pending.isLocalFile() && tab.pending.toLocalFile() == oldPath)
            tab.pending = QUrl::fromLocalFile(newPath);
        if (b->fileUrl().isLocalFile() &&
            QFileInfo(b->fileUrl().toLocalFile()).absoluteFilePath() == oldPath) {
            b->unwatchFiles();
            b->setFileUrl(QUrl::fromLocalFile(newPath));
            b->m_fileMissing = false;
            b->watchCurrentFile();
            if (b->modified())
                b->writeRecovery();
        }
    }
    Snapshots(folderPath(), oldPath).moveTo(Snapshots(folderPath(), newPath));
    emit fileMoved(oldPath, newPath);
    QString ancestor = folder;
    while (ancestor != root && ancestor != "/") {
        m_expanded.insert(ancestor);
        ancestor = QFileInfo(ancestor).absolutePath();
    }
    error("");
    refresh();
    return true;
}

void Workspace::setTemplateSetting(QString &setting, const QString &key, QString value) {
    value = value.trimmed();
    while (value.endsWith('/'))
        value.chop(1);
    if (value == setting || folderPath().isEmpty())
        return;
    setting = value;
    if (qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT"))
        QSettings().setValue(m_settingsKey + key, value);
    emit templateSettingsChanged();
}

void Workspace::setTemplateFolder(const QString &value) {
    setTemplateSetting(m_templateFolder, "templateFolder", value);
}

void Workspace::setDailyFolder(const QString &value) {
    setTemplateSetting(m_dailyFolder, "dailyFolder", value);
}

void Workspace::setDailyFormat(const QString &value) {
    setTemplateSetting(m_dailyFormat, "dailyFormat", value);
}

void Workspace::setDailyTemplate(const QString &value) {
    setTemplateSetting(m_dailyTemplate, "dailyTemplate", value);
}

namespace {
bool relativeBookmarkPath(const QString &path) {
    return !path.isEmpty() && QDir::isRelativePath(path) && QDir::cleanPath(path) == path
        && !path.startsWith('.') && !path.contains("/.");
}

bool pinnedFile(const QJsonObject &item) {
    return item.value("type") == "file" && item.value("subpath").toString().isEmpty();
}
}

// Keep the tree in display order. Moving a group then moves a contiguous
// range, and an Obsidian-style nested items array only needs building on save.
void Workspace::loadBookmarks() {
    m_marks.clear();
    m_bookmarkBytes.clear();
    const QString directory = Legacy::vaultDir(folderPath());
    QFile file(directory + "/bookmarks.json");
    if (QFileInfo(directory).isSymLink() || QFileInfo(file).isSymLink()
        || (file.exists() && (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)))) {
        emit bookmarkError(tr("Could not read the bookmarks in this folder."));
    } else if (file.isOpen()) {
        m_bookmarkBytes = file.readAll();
        const auto root = QJsonDocument::fromJson(m_bookmarkBytes).object();
        const auto load = [&](auto &self, QJsonArray items, int depth) -> bool {
            for (const auto &value : items) {
                auto item = value.toObject();
                if (item.isEmpty())
                    return false;
                const auto children = item.take("items");
                m_marks.append({item, depth});
                if (!children.isUndefined() && (!children.isArray() || !self(self, children.toArray(), depth + 1)))
                    return false;
            }
            return true;
        };
        if (file.error() != QFile::NoError || !root.value("items").isArray()
            || !load(load, root.value("items").toArray(), 0)) {
            m_marks.clear();
            m_bookmarkBytes.clear();
            emit bookmarkError(tr("Could not read the bookmarks in this folder."));
        }
    } else {
        const auto pins = QSettings().value(m_settingsKey + "pins").toStringList();
        for (const QString &pin : pins) {
            const QString path = QDir(folderPath()).relativeFilePath(pin);
            if (relativeBookmarkPath(path))
                m_marks.append({{{"type", "file"}, {"path", path}}, 0});
        }
        if (!m_marks.isEmpty() && qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT"))
            saveBookmarks(m_marks);
    }
    emit bookmarksChanged();
}

bool Workspace::saveBookmarks(const QList<Bookmark> &marks) {
    const auto failed = [this] {
        emit bookmarkError(tr("Could not save bookmarks. Check permissions or reopen the folder if bookmarks changed."));
        return false;
    };
    const QString dir = Legacy::vaultDir(folderPath());
    if (folderPath().isEmpty() || QFileInfo(dir).isSymLink() || !QDir().mkpath(dir)
        || QFileInfo(dir).canonicalFilePath() != dir)
        return failed();
    const QString path = dir + "/bookmarks.json";
    QLockFile lock(path + ".lock");
    QFile existing(path);
    // Refuse to replace malformed data or edits from another window.
    if (!lock.tryLock() || QFileInfo(path).isSymLink() || existing.exists() != !m_bookmarkBytes.isEmpty()
        || (existing.exists() && (!QFileInfo(path).isFile() || !existing.open(QIODevice::ReadOnly)
                                  || existing.readAll() != m_bookmarkBytes || existing.error() != QFile::NoError)))
        return failed();
    int i = 0;
    const auto pack = [&](auto &self, int depth) -> QJsonArray {
        QJsonArray items;
        while (i < marks.size() && marks.at(i).depth == depth) {
            auto item = marks.at(i++).item;
            if (item.value("type") == "group" || (i < marks.size() && marks.at(i).depth > depth))
                item.insert("items", self(self, depth + 1));
            items.append(item);
        }
        return items;
    };
    auto root = QJsonDocument::fromJson(m_bookmarkBytes).object();
    root.insert("items", pack(pack, 0));
    const auto bytes = QJsonDocument(root).toJson();
    QSaveFile output(path);
    output.setDirectWriteFallback(false);
    if (i != marks.size() || !output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size()
        || !output.commit())
        return failed();
    m_bookmarkBytes = bytes;
    m_marks = marks;
    lock.unlock();
    emit bookmarksChanged();
    return true;
}

QVariantList Workspace::bookmarks() const {
    QVariantList rows;
    for (const auto &mark : m_marks) {
        auto row = mark.item.toVariantMap();
        const auto path = mark.item.value("path").toString();
        row["depth"] = mark.depth;
        row["absolutePath"] = relativeBookmarkPath(path) ? QDir(folderPath()).filePath(path) : QString();
        row["url"] = QUrl::fromLocalFile(row["absolutePath"].toString());
        rows.append(row);
    }
    return rows;
}

QStringList Workspace::bookmarkedFiles() const {
    QStringList paths;
    for (const auto &mark : m_marks) {
        const QString path = mark.item.value("path").toString();
        if (pinnedFile(mark.item) && relativeBookmarkPath(path))
            paths.append(QDir(folderPath()).filePath(path));
    }
    paths.removeDuplicates();
    return paths;
}

bool Workspace::addBookmark(const QString &type, QString value, const QString &heading, bool matchCase, bool regex) {
    if (value.trimmed().isEmpty())
        return false;
    QJsonObject item{{"type", type}};
    if (type == "file" || type == "folder") {
        value = QDir(folderPath()).relativeFilePath(value);
        if (!relativeBookmarkPath(value))
            return false;
        item.insert("path", value);
        if (!heading.isEmpty())
            item.insert("subpath", "#" + heading);
    } else if (type == "search") {
        item.insert("query", value);
        item.insert("matchCase", matchCase);
        item.insert("regex", regex);
    } else if (type == "group") {
        item.insert("title", value.trimmed());
    } else {
        return false;
    }
    for (const auto &mark : std::as_const(m_marks)) {
        if (mark.item.value("type") == type && type != "group"
            && mark.item.value("path") == item.value("path") && mark.item.value("subpath") == item.value("subpath")
            && mark.item.value("query") == item.value("query") && mark.item.value("regex").toBool() == regex
            && mark.item.value("matchCase").toBool() == matchCase)
            return true;
    }
    item.insert("ctime", QDateTime::currentMSecsSinceEpoch());
    auto marks = m_marks;
    marks.prepend({item, 0});
    return saveBookmarks(marks);
}

int Workspace::subtreeEnd(int index) const {
    int end = index + 1;
    while (end < m_marks.size() && m_marks.at(end).depth > m_marks.at(index).depth)
        ++end;
    return end;
}

bool Workspace::renameBookmark(int index, const QString &title) {
    if (index < 0 || index >= m_marks.size() || title.trimmed().isEmpty())
        return false;
    auto marks = m_marks;
    marks[index].item.insert("title", title.trimmed());
    return saveBookmarks(marks);
}

bool Workspace::removeBookmark(int index) {
    if (index < 0 || index >= m_marks.size())
        return false;
    auto marks = m_marks;
    // Removing a group promotes its contents, preserving the bookmarks.
    for (int i = index + 1, end = subtreeEnd(index); i < end; ++i)
        --marks[i].depth;
    marks.removeAt(index);
    return saveBookmarks(marks);
}

bool Workspace::moveBookmark(int index, int target, const QString &placement) {
    if (index < 0 || index >= m_marks.size() || target < 0 || target > m_marks.size())
        return false;
    const int end = subtreeEnd(index);
    if (target >= index && target < end)
        return false;
    const bool atEnd = target == m_marks.size();
    const bool inside = placement == "inside";
    if (inside && (atEnd || m_marks.at(target).item.value("type") != "group"))
        return false;
    const int depth = atEnd ? 0 : m_marks.at(target).depth + int(inside);
    const int delta = depth - m_marks.at(index).depth;
    int at = atEnd || placement == "before" ? target : subtreeEnd(target);
    auto marks = m_marks;
    marks.remove(index, end - index);
    if (at >= end)
        at -= end - index;
    for (int i = index; i < end; ++i)
        marks.insert(at++, {m_marks.at(i).item, m_marks.at(i).depth + delta});
    return saveBookmarks(marks);
}

void Workspace::updateBookmarkPaths(const QString &from, const QString &to, bool unpinOnly) {
    const QDir root(folderPath());
    const QString oldPath = root.relativeFilePath(from);
    auto marks = m_marks;
    bool changed = false;
    for (int i = marks.size() - 1; i >= 0; --i) {
        auto &item = marks[i].item;
        const QString path = item.value("path").toString();
        if ((unpinOnly && !pinnedFile(item)) || (path != oldPath && !path.startsWith(oldPath + '/')))
            continue;
        if (to.isEmpty())
            marks.removeAt(i);
        else
            item.insert("path", root.relativeFilePath(to) + path.mid(oldPath.size()));
        changed = true;
    }
    if (changed)
        saveBookmarks(marks);
}

void Workspace::snapshotBeforeChange(const QString &path) {
    Snapshots revisions(folderPath(), path);
    const int row = tabForPath(path);
    if (row >= 0 && documentAt(row)->m_document && m_tabs.at(row).pending.isEmpty()) {
        revisions.capture(documentAt(row)->currentDocumentText(), true);
    } else {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text))
            revisions.capture(QString::fromUtf8(file.readAll()), true);
    }
}

QVariantList Workspace::noteHistory() const {
    if (!activeBackend())
        return {};
    return Snapshots(folderPath(), activeBackend()->fileUrl().toLocalFile()).history();
}

QVariantList Workspace::snapshotDiff(const QString &id) const {
    auto *b = activeBackend();
    if (!b)
        return {};
    const auto text = Snapshots(folderPath(), b->fileUrl().toLocalFile()).read(id);
    return text ? Snapshots::diff(b->currentDocumentText(), *text) : QVariantList{};
}

bool Workspace::restoreSnapshot(const QString &id) {
    auto *b = activeBackend();
    if (!b || !b->m_document)
        return false;
    Snapshots revisions(folderPath(), b->fileUrl().toLocalFile());
    const auto text = revisions.read(id);
    if (!text)
        return false;
    if (*text != b->currentDocumentText()) {
        revisions.capture(b->currentDocumentText(), true);
        b->replaceRange(0, b->m_document->characterCount() - 1, *text);
    }
    return true;
}

void Workspace::copySnapshot(const QString &id) const {
    if (!activeBackend())
        return;
    const auto text = Snapshots(folderPath(), activeBackend()->fileUrl().toLocalFile()).read(id);
    if (text)
        QGuiApplication::clipboard()->setText(*text);
}

// The list model keeps one stable editor per tab. A leaf in the binary split
// tree indexes m_panes, whose selection is a row in the global model.
namespace {
QJsonValue changeLeaf(QJsonValue node, int pane, QJsonValue replacement) {
    if (node.isDouble()) {
        const int id = node.toInt();
        if (id == pane)
            return replacement;
        return replacement.isNull() && id > pane ? id - 1 : id;
    }
    auto branch = node.toObject();
    auto a = changeLeaf(branch["a"], pane, replacement);
    auto b = changeLeaf(branch["b"], pane, replacement);
    if (a.isNull() || b.isNull())
        return a.isNull() ? b : a;
    branch["a"] = a;
    branch["b"] = b;
    return branch;
}

QJsonValue resized(QJsonValue node, QStringView path, double ratio) {
    if (!node.isObject())
        return node;
    auto split = node.toObject();
    if (path.isEmpty())
        split["ratio"] = ratio;
    else if (path.front() == 'a' || path.front() == 'b') {
        const QString key(path.front());
        split[key] = resized(split[key], path.mid(1), ratio);
    }
    return split;
}
}

int Workspace::activePane() const {
    return activeBackend() ? m_tabs.at(m_active).pane : 0;
}

QVariantList Workspace::panes() const {
    QVariantList result;
    for (int i = 0; i < m_panes.size(); ++i) {
        QVariantList rows;
        QVariantList groups;
        QSet<int> seen;
        for (bool pinned : {true, false})
            for (int j = 0; j < m_tabs.size(); ++j) {
                if (m_tabs[j].pane != i || m_tabs[j].pinned != pinned || seen.contains(m_tabs[j].group))
                    continue;
                const int id = m_tabs[j].group;
                if (!id) {
                    rows.append(j);
                    continue;
                }
                // A group keeps together, where its first tab is.
                seen.insert(id);
                QVariantList members;
                for (int k = j; k < m_tabs.size(); ++k)
                    if (m_tabs[k].pane == i && m_tabs[k].group == id)
                        members.append(k);
                rows += members;
                for (const auto &group : m_groups)
                    if (group.id == id)
                        groups.append(QVariantMap{{"id", id}, {"name", group.name}, {"color", group.color},
                                                  {"folded", group.folded}, {"tabs", members}});
            }
        result.append(QVariantMap{{"tabs", rows}, {"groups", groups}, {"active", m_panes[i].active},
                                  {"home", m_panes[i].active >= 0 && m_tabs.at(m_panes[i].active).reference == "home"},
                                  {"activePinned", m_panes[i].active >= 0 && m_tabs.at(m_panes[i].active).pinned},
                                  {"stacked", m_panes[i].stacked}});
    }
    return result;
}

void Workspace::splitPane(bool down) {
    if (!activeBackend() || m_panes.size() >= 16)
        return;
    const int pane = activePane(), next = m_panes.size();
    const auto tab = m_tabs.at(m_active);
    m_tree = changeLeaf(m_tree, pane, QJsonObject{{"a", pane}, {"b", next}, {"down", down}, {"ratio", 0.5}});
    m_panes.append(Pane{});
    createTab(tab.pending.isEmpty() ? tab.document->fileUrl() : tab.pending, next);
}

// Keep tab identities stable throughout a drop. Repairing an empty source
// pane between moves would renumber the destination for the remaining tabs.
void Workspace::dropNotes(const QList<int> &rows, const QStringList &paths, int pane,
                          int groupId, const QString &edge, bool header) {
    if (pane < 0 || pane >= m_panes.size() || (rows.isEmpty() == paths.isEmpty()))
        return;
    QList<int> moving;
    QList<QUrl> opening;
    for (int row : rows) {
        if (row < 0 || row >= rowCount())
            return;
        if (!moving.contains(row))
            moving.append(row);
    }
    if (groupId && std::none_of(m_tabs.cbegin(), m_tabs.cend(), [&](const Tab &t) {
            return t.group == groupId && t.pane == pane;
        }))
        return;
    for (const auto &path : paths) {
        const QFileInfo file(path);
        if (!file.isFile() || file.isSymLink() || !file.isReadable())
            return;
        const auto url = QUrl::fromLocalFile(file.absoluteFilePath());
        // A file dropped on an edge opens another view. Inside a pane
        // reuse the existing tab, including any unsaved changes.
        int found = -1;
        if (edge.isEmpty()) {
            for (int i = 0; i < rowCount(); ++i) {
                const auto &t = m_tabs.at(i);
                if (t.pane == pane && (t.pending == url || t.document->fileUrl() == url)) {
                    found = i;
                    break;
                }
            }
        }
        if (found >= 0) {
            if (!moving.contains(found)) moving.append(found);
        } else if (!opening.contains(url)) {
            opening.append(url);
        }
    }
    if (!edge.isEmpty()) {
        const bool down = edge == "top" || edge == "bottom";
        const bool before = edge == "left" || edge == "top";
        if (groupId || header || m_panes.size() >= 16 || (!down && !before && edge != "right"))
            return;
        // A single tab dropped against its own edge needs a second view,
        // otherwise moving it would immediately collapse the original pane.
        if (!moving.isEmpty()) {
            int left = 0;
            for (int i = 0; i < rowCount(); ++i)
                if (m_tabs.at(i).pane == pane && !moving.contains(i)) ++left;
            if (!left) {
                const int keep = m_panes.at(pane).active;
                moving.removeOne(keep);
                if (moving.isEmpty()) {
                    const auto &tab = m_tabs.at(keep);
                    const auto url = tab.pending.isEmpty() ? tab.document->fileUrl() : tab.pending;
                    if (!url.isLocalFile()) return;
                    opening.append(url);
                }
            }
        }
        const int next = m_panes.size();
        m_tree = changeLeaf(m_tree, pane, QJsonObject{{"a", before ? next : pane},
                            {"b", before ? pane : next}, {"down", down}, {"ratio", 0.5}});
        m_panes.append(Pane{});
        pane = next;
    }
    for (const auto &url : opening) {
        createTab(url, pane);
        moving.append(rowCount() - 1);
    }
    for (int row : std::as_const(moving)) {
        auto &tab = m_tabs[row];
        if (tab.pane != pane || header) tab.group = groupId;
        tab.pane = pane;
        if (groupId && tab.pinned) {
            tab.pinned = false;
            emit dataChanged(index(row), index(row), {PinnedRole});
        }
    }
    pruneGroups();
    m_active = moving.last();
    repairPanes();
}

void Workspace::resizeSplit(const QString &branch, double ratio) {
    if (!qIsFinite(ratio))
        return;
    m_tree = resized(m_tree, branch, qBound(0.1, ratio, 0.9));
    emit panesChanged();
}

void Workspace::focusPane(int pane) {
    if (pane >= 0 && pane < m_panes.size())
        setActiveIndex(m_panes.at(pane).active);
}

void Workspace::repairPanes() {
    for (int i = m_panes.size() - 1; i >= 0; --i) {
        int &selected = m_panes[i].active;
        if (selected >= 0 && selected < m_tabs.size() && m_tabs[selected].pane == i)
            continue;
        selected = -1;
        for (int j = 0; j < m_tabs.size(); ++j)
            if (m_tabs[j].pane == i)
                selected = j;
        if (selected < 0 && m_panes.size() > 1) {
            m_tree = changeLeaf(m_tree, i, QJsonValue::Null);
            m_panes.removeAt(i);
            for (auto &tab : m_tabs)
                if (tab.pane > i)
                    --tab.pane;
        }
    }
    if (m_active < 0)
        m_active = m_panes.first().active;
    if (m_active >= 0)
        m_panes[activePane()].active = m_active;
    if (!m_tabs.isEmpty())
        emit dataChanged(index(0), index(rowCount() - 1), {PaneRole});
    emit panesChanged();
    emit activeChanged();
}

void Workspace::moveTab(int row, int pane) {
    if (row < 0 || row >= rowCount() || pane < 0 || pane >= m_panes.size())
        return;
    if (m_tabs[row].pane != pane)
        m_tabs[row].group = 0;
    pruneGroups();
    m_tabs[row].pane = pane;
    m_active = row;
    repairPanes();
}

void Workspace::closePane(int pane) {
    if (pane < 0 || pane >= m_panes.size() || m_panes.size() == 1)
        return;
    // Keep unique tabs (including unnamed drafts) in the adjacent pane.
    const int destination = pane == 0 ? 1 : pane - 1;
    m_active = m_panes[destination].active;
    // Splitting a saved note creates a second view. Closing that split
    // should leave one tab, without dropping drafts or pinned views.
    QSet<QUrl> open;
    for (const auto &tab : std::as_const(m_tabs))
        if (tab.pane == destination && !tab.document->modified())
            open.insert(tab.document->fileUrl());
    QList<int> redundant;
    for (int row = rowCount() - 1; row >= 0; --row) {
        auto &tab = m_tabs[row];
        if (tab.pane != pane)
            continue;
        const auto url = tab.document->fileUrl();
        if (!tab.pinned && !tab.document->modified() && url.isLocalFile() && open.contains(url))
            redundant.append(row);
        tab.pane = destination;
    }
    repairPanes();
    for (int row : redundant)
        removeTab(row);
}

void Workspace::togglePin(int row) {
    if (row < 0 || row >= rowCount())
        return;
    m_tabs[row].pinned = !m_tabs[row].pinned;
    m_tabs[row].group = 0;
    pruneGroups();
    emit dataChanged(index(row), index(row), {PinnedRole});
    emit panesChanged();
}

void Workspace::toggleStacked() {
    auto &pane = m_panes[activePane()];
    pane.stacked = !pane.stacked;
    emit panesChanged();
}

Workspace::Group *Workspace::group(int id) {
    for (auto &group : m_groups)
        if (group.id == id)
            return &group;
    return nullptr;
}

void Workspace::pruneGroups() {
    m_groups.removeIf([this](const Group &group) {
        return std::none_of(m_tabs.cbegin(), m_tabs.cend(), [&](const Tab &tab) { return tab.group == group.id; });
    });
}

int Workspace::groupTab(int row, int id) {
    if (row < 0 || row >= rowCount() || (id && !group(id)))
        return 0;
    auto &tab = m_tabs[row];
    if (!id) {
        // The colour the fewest groups wear yet.
        int color = 0, least = INT_MAX;
        for (int c = 0; c < 6; ++c) {
            const int uses = std::count_if(m_groups.cbegin(), m_groups.cend(), [c](const Group &g) { return g.color == c; });
            if (uses < least) { least = uses; color = c; }
        }
        id = ++m_lastGroup;
        m_groups.append({id, {}, color});
    } else {
        for (const auto &other : std::as_const(m_tabs))
            if (other.group == id && other.pane != tab.pane) {
                moveTab(row, other.pane);
                break;
            }
    }
    m_tabs[row].group = id;
    m_tabs[row].pinned = false;
    pruneGroups();
    emit dataChanged(index(row), index(row), {PinnedRole});
    emit panesChanged();
    return id;
}

void Workspace::ungroupTab(int row) {
    if (row < 0 || row >= rowCount() || !m_tabs[row].group)
        return;
    m_tabs[row].group = 0;
    pruneGroups();
    emit panesChanged();
}

void Workspace::dissolveGroup(int id) {
    for (auto &tab : m_tabs)
        if (tab.group == id)
            tab.group = 0;
    pruneGroups();
    emit panesChanged();
}

void Workspace::editGroup(int id, const QString &name, int color) {
    if (auto *g = group(id)) {
        g->name = name.simplified().left(60);
        g->color = qBound(0, color, 5);
        emit panesChanged();
    }
}

void Workspace::toggleGroup(int id) {
    if (auto *g = group(id)) {
        g->folded = !g->folded;
        emit panesChanged();
    }
}

bool Workspace::nameFree(const QString &path, const QString &name) const {
    const QFileInfo target(QFileInfo(path).absoluteDir().filePath(name + ".md"));
    return !target.exists() || target.canonicalFilePath() == QFileInfo(path).canonicalFilePath();
}

bool Workspace::saveDraft(int row, const QString &title) {
    if (row < 0 || row >= rowCount() || m_folder.isEmpty() || !m_tabs[row].reference.isEmpty()
            || !documentAt(row)->fileUrl().isEmpty() || !documentAt(row)->m_document)
        return false;
    const QDir root(folderPath());
    QString directory = QDir::cleanPath(root.filePath(m_tabs[row].draftFolder));
    // Links must not lead a note out of the folder.
    if ((directory != root.path() && !directory.startsWith(root.path() + '/')) || !QDir().mkpath(directory)
            || (QFileInfo(directory).canonicalFilePath() + '/').startsWith(root.canonicalPath() + '/') == false)
        directory = root.path();
    for (int i = 1; i < 10000; ++i) {
        const QString path = QDir(directory).filePath(title + (i == 1 ? QString() : QString(" %1").arg(i)) + ".md");
        QFile claim(path);
        if (!claim.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            if (claim.exists())
                continue;
            break;
        }
        claim.close();
        documentAt(row)->saveTo(QUrl::fromLocalFile(path));
        if (documentAt(row)->fileUrl().isEmpty()) {
            claim.remove();
            return false;
        }
        refresh();
        return true;
    }
    error(tr("Could not create the note."));
    return false;
}

void Workspace::syncEditors(Backend *source, bool saved) {
    if (m_syncing || !source->fileUrl().isLocalFile() || !source->m_document)
        return;
    QScopedValueRollback guard(m_syncing, true);
    for (const auto &tab : std::as_const(m_tabs)) {
        auto *peer = tab.document;
        if (peer == source || !peer->m_document || peer->fileUrl() != source->fileUrl())
            continue;
        // Replace only the changed range so the other caret stays put.
        const auto text = source->currentDocumentText(), old = peer->currentDocumentText();
        if (old != text) {
            int start = 0, a = old.size(), b = text.size();
            while (start < a && start < b && old[start] == text[start])
                ++start;
            while (a > start && b > start && old[a - 1] == text[b - 1]) {
                --a;
                --b;
            }
            peer->replaceRange(start, a, text.mid(start, b - start));
            peer->m_wordsFromEdit = false;
        }
        if (saved) {
            peer->setKnownFileContents(source->m_lastKnownFileContents, true);
            peer->m_autoSaveTimer.stop();
            peer->m_autoSaveSuspended = false;
            peer->setModified(false);
            peer->clearRecovery();
            peer->watchCurrentFile();
            peer->setStatus(source->status());
        }
    }
}

QStringList Workspace::workspaceNames() const {
    return m_layouts.keys();
}

bool Workspace::saveWorkspace(QString name, const QVariantMap &sidebar) {
    name = name.trimmed();
    if (name.isEmpty() || m_settingsKey.isEmpty())
        return false;
    auto layout = layoutState();
    layout["sidebar"] = QJsonObject::fromVariantMap(sidebar);
    m_layouts[name] = layout;
    QSettings settings;
    settings.setValue(m_settingsKey + "layouts", QJsonDocument(m_layouts).toJson(QJsonDocument::Compact));
    settings.sync();
    emit layoutsChanged();
    return settings.status() == QSettings::NoError;
}

QJsonObject Workspace::layoutState() const {
    QJsonArray tabs, stacked;
    for (const auto &pane : std::as_const(m_panes))
        stacked.append(pane.stacked);
    for (int i = 0; i < rowCount(); ++i) {
        const auto &tab = m_tabs.at(i);
        const auto url = tab.pending.isEmpty() ? tab.document->fileUrl() : tab.pending;
        if (url.isLocalFile() || tab.reference == "home")
            tabs.append(QJsonObject{{"home", tab.reference == "home"}, {"path", url.toLocalFile()}, {"pane", tab.pane}, {"pin", tab.pinned},
                                    {"selected", m_panes.at(tab.pane).active == i}, {"group", tab.group}});
    }
    QJsonArray groups;
    for (const auto &group : m_groups)
        groups.append(QJsonObject{{"id", group.id}, {"name", group.name}, {"color", group.color}, {"folded", group.folded}});
    return {{"tabs", tabs}, {"groups", groups}, {"tree", m_tree}, {"stacked", stacked}, {"focus", activePane()}};
}

void Workspace::saveSession() const {
    if (!qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT"))
        return;
    const auto key = "ui/" + m_settingsKey + "referenceSession";
    for (const auto &tab : m_tabs) {
        if (!tab.reference.isEmpty()) {
            QSettings().setValue(key, QJsonDocument(layoutState()).toJson(QJsonDocument::Compact));
            return;
        }
    }
    QSettings().remove(key);
}

// Qt Quick DropArea does not expose keyboard modifiers. A plain drop reaches
// the editor, which puts the file in the note; a Shift-drop opens a picture or
// PDF beside it as a reference. Internal drags are left alone.
bool Workspace::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() != QEvent::DragEnter && event->type() != QEvent::DragMove && event->type() != QEvent::Drop)
        return QAbstractListModel::eventFilter(watched, event);
    auto *drop = static_cast<QDropEvent *>(event);
    if (drop->source() || !drop->modifiers().testFlag(Qt::ShiftModifier) || !drop->mimeData())
        return false;
    bool handled = false;
    for (const auto &url : drop->mimeData()->urls()) {
        if (referenceKind(url).isEmpty())
            continue;
        handled = true;
        if (event->type() == QEvent::Drop)
            openReference(url);
    }
    if (handled) {
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
    }
    return handled;
}

void Workspace::initializeWindow(QWindow *window) {
    window->installEventFilter(this);
    const auto bytes = QSettings().value("ui/" + m_settingsKey + "referenceSession").toByteArray();
    if (!bytes.isEmpty())
        applyLayout(QJsonDocument::fromJson(bytes).object());
}

QVariantMap Workspace::loadWorkspace(const QString &name) {
    return applyLayout(m_layouts.value(name).toObject());
}

QVariantMap Workspace::applyLayout(const QJsonObject &layout) {
    const auto stacked = layout["stacked"].toArray();
    if (stacked.isEmpty() || stacked.size() > 16)
        return {};
    // Never discard unsaved work, including a recovery draft.
    for (const auto &tab : std::as_const(m_tabs))
        if (tab.document->modified())
            return {};
    while (rowCount())
        removeTab(rowCount() - 1);
    m_panes.clear();
    m_tree = layout["tree"];
    for (const auto flag : stacked)
        m_panes.append(Pane{-1, flag.toBool()});
    m_groups.clear();
    QHash<int, int> groups;
    for (const auto value : layout["groups"].toArray()) {
        const auto item = value.toObject();
        groups[item["id"].toInt()] = ++m_lastGroup;
        m_groups.append({m_lastGroup, item["name"].toString(), qBound(0, item["color"].toInt(), 5), item["folded"].toBool()});
    }
    bool hasHome = false;
    QMap<int, int> selected;
    for (const auto value : layout["tabs"].toArray()) {
        const auto item = value.toObject();
        const int pane = item["pane"].toInt();
        const auto path = item["path"].toString();
        const bool home = item["home"].toBool();
        if (pane < 0 || pane >= m_panes.size() || (home ? hasHome :
                (!QFileInfo(path).isFile() && referenceKind(QUrl::fromLocalFile(path)).isEmpty())))
            continue;
        hasHome |= home;
        createTab(home ? QUrl("corvus:home") : QUrl::fromLocalFile(path), pane);
        if (item["pin"].toBool())
            m_tabs[m_active].pinned = true;
        m_tabs[m_active].group = groups.value(item["group"].toInt());
        if (item["selected"].toBool())
            selected.insert(pane, m_active);
    }
    for (int i = 0; i < m_panes.size(); ++i) {
        if (m_panes[i].active < 0)
            createTab({}, i);
        if (selected.contains(i))
            m_panes[i].active = selected[i];
    }
    pruneGroups();
    focusPane(layout["focus"].toInt());
    if (rowCount())
        emit dataChanged(index(0), index(rowCount() - 1), {PinnedRole});
    emit panesChanged();
    auto state = layout["sidebar"].toObject().toVariantMap();
    state["loaded"] = true;
    return state;
}
