#pragma once

#include "noteindex.h"
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QTimer>

class Workspace;
class Backend;

class NotesModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    using Rows = QList<QVariantMap>;
    explicit NotesModel(const QList<QByteArray> &roles = {});
    int count() const { return m_rows.size(); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QHash<int, QByteArray> roleNames() const override { return m_roles; }
    QVariant data(const QModelIndex &index, int role) const override;
    Q_INVOKABLE QVariantMap get(int index) const { return m_rows.value(index); }
    void replace(const Rows &rows);

signals:
    void countChanged();

private:
    Rows m_rows;
    QHash<int, QByteArray> m_roles;
};

class NotesLibrary : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString rootPath READ rootPath NOTIFY rootPathChanged)
    Q_PROPERTY(bool indexing READ indexing NOTIFY indexingChanged)
    Q_PROPERTY(int noteCount READ noteCount NOTIFY noteCountChanged)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentPathChanged)
    Q_PROPERTY(bool currentPinned READ currentPinned NOTIFY currentPinnedChanged)
    Q_PROPERTY(QString currentFolder READ currentFolder WRITE setCurrentFolder NOTIFY currentFolderChanged)
    Q_PROPERTY(QString currentTag READ currentTag WRITE setCurrentTag NOTIFY currentTagChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY sortByChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(QString quickQuery READ quickQuery WRITE setQuickQuery NOTIFY quickQueryChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(NotesModel *folders READ folders CONSTANT)
    Q_PROPERTY(NotesModel *tags READ tags CONSTANT)
    Q_PROPERTY(NotesModel *noteList READ noteList CONSTANT)
    Q_PROPERTY(NotesModel *searchResults READ searchResults CONSTANT)
    Q_PROPERTY(NotesModel *quickResults READ quickResults CONSTANT)
    Q_PROPERTY(NotesModel *backlinks READ backlinks CONSTANT)
    Q_PROPERTY(NotesModel *pinned READ pinned CONSTANT)
    Q_PROPERTY(NotesModel *recent READ recent CONSTANT)
    Q_PROPERTY(NotesModel *templates READ templates CONSTANT)
    // Folders opened as the notes folder before, most recent first, for the
    // sidebar's vault menu.
    Q_PROPERTY(QStringList recentVaults READ recentVaults NOTIFY recentVaultsChanged)

public:
    explicit NotesLibrary(Workspace *workspace);
    const NoteIndex &index() const { return m_index; }
    Workspace *workspace() const { return m_workspace; }
    QString rootPath() const { return m_index.root; }
    bool indexing() const { return m_indexing; }
    int noteCount() const { return m_index.notes.size(); }
    QString currentPath() const { return m_filters.current; }
    bool currentPinned() const { return m_filters.pins.contains(currentPath()); }
    QString currentFolder() const { return m_filters.folder; }
    QString currentTag() const { return m_filters.tag; }
    QString sortBy() const { return m_filters.sort; }
    QString searchQuery() const { return m_filters.search; }
    QString quickQuery() const { return m_filters.quick; }
    QString error() const { return m_error; }
    void setCurrentFolder(QString folder);
    void setCurrentTag(QString tag);
    void setSortBy(const QString &sort);
    void setSearchQuery(const QString &query);
    void setQuickQuery(const QString &query);
    NotesModel *folders() { return &m_folders; }
    NotesModel *tags() { return &m_tags; }
    NotesModel *noteList() { return &m_noteList; }
    NotesModel *searchResults() { return &m_searchResults; }
    NotesModel *quickResults() { return &m_quickResults; }
    NotesModel *backlinks() { return &m_backlinks; }
    NotesModel *pinned() { return &m_pinned; }
    NotesModel *recent() { return &m_recent; }
    NotesModel *templates() { return &m_templates; }
    QStringList recentVaults() const { return m_recentVaults; }

    Q_INVOKABLE QObject *homeStats();
    Q_INVOKABLE bool completeTask(const QString &path, int position, const QString &line);
    Q_INVOKABLE QString existingDaily(const QString &isoDate) const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setPinned(const QString &path, bool pinned);
    Q_INVOKABLE QString resolveWikiLink(const QString &name) const;
    Q_INVOKABLE void openNote(const QString &path);
    Q_INVOKABLE void createNote(const QString &folder, const QString &title);
    // Make the note a new [[link]] names, without leaving the note being written.
    Q_INVOKABLE void createLinkedNote(const QString &folder, const QString &title);
    Q_INVOKABLE void createFolder(const QString &folder, const QString &name);
    Q_INVOKABLE void renameNote(const QString &path, const QString &name, bool updateLinks = false);
    Q_INVOKABLE void moveNote(const QString &path, const QString &folder);
    Q_INVOKABLE void trashNote(const QString &path);
    Q_INVOKABLE void openDailyNote();
    Q_INVOKABLE void openDailyDate(QDate date);
    Q_INVOKABLE void stepDaily(int offset, bool fromToday = false);
    Q_INVOKABLE QVariantList dailyDays(int year, int month) const;
    QString dailyPath(QDate date) const;
    Q_INVOKABLE void createUniqueNote();
    Q_INVOKABLE void openRandomNote();
    Q_INVOKABLE QVariantMap expandedTemplate(const QString &path, const QString &title) const;
    Q_INVOKABLE void createFromTemplate(const QString &templatePath, const QString &folder, const QString &title);
    Q_INVOKABLE void exportHtml(const QString &path);
    Q_INVOKABLE void exportPdf(const QString &path);
    // The sidebar's file actions: folders rename and go to the trash like
    // notes do, refusing while a note inside is open in a tab.
    Q_INVOKABLE void renameFolder(const QString &path, const QString &name);
    Q_INVOKABLE void trashFolder(const QString &path);
    // Shows a note or folder in the file manager, selected when it can be.
    Q_INVOKABLE void revealInFiles(const QString &path);
    // Puts a [[link]] to the note on the clipboard: its name, or its path in
    // the notes folder when another note has the same name.
    Q_INVOKABLE QString copyLink(const QString &path);
    // The right panel's unlinked mentions: turns the mention at position
    // (zero-based, in the indexed text) into a [[link]]. A note open in a tab
    // is edited in its editor, so Ctrl+Z undoes it there; any other note is
    // rewritten atomically after checking the mention is still where the
    // index saw it. Returns {ok, path, position, before, after, error}; pass
    // `after` and `before` back to replaceInNote to undo.
    Q_INVOKABLE QVariantMap linkMention(const QString &path, int position, int length, const QString &linkText);
    Q_INVOKABLE QVariantMap replaceInNote(const QString &path, int position, const QString &expected,
                                          const QString &replacement);

signals:
    void indexChanged();
    void templateCursor(const QUrl &url, int position);
    void rootPathChanged();
    void indexingChanged();
    void noteCountChanged();
    void currentPathChanged();
    void currentPinnedChanged();
    void currentFolderChanged();
    void currentTagChanged();
    void sortByChanged();
    void searchQueryChanged();
    void quickQueryChanged();
    void quickResultsReady();
    void errorChanged();
    void recentVaultsChanged();
    void failed(const QString &message);
    void completed(const QString &action, const QString &path);

private:
    struct Filters {
        QString current, folder = "*", tag, sort = "modified", search, quick;
        QStringList pins, recent;
        QString templateFolder;
    };
    struct Views {
        NotesModel::Rows folders, tags, notes, search, quick, backlinks, pins, recent, templates;
        void build(const NoteIndex &index, const Filters &filters);
    };
    void switchRoot();
    void followTab();
    void followPath();
    void shareWikiResolver();
    void saveHistory();
    void schedule(int delay = 0);
    void rebuild();
    void apply(const Views &views);
    void updateWatchers();
    void fail(const QString &message);
    void rememberMove(const QString &from, const QString &to);
    void rememberFolderMove(const QString &from, const QString &to);
    bool openInside(const QString &folder) const;
    void rememberVault();
    void create(const QString &action, const QString &folder, const QString &title, const QString &source = {}, QDate date = {}, bool open = true);
    void exportDocument(const QString &path, bool pdf);
    Workspace *m_workspace;
    QMetaObject::Connection m_urlConnection;
    QObject *m_homeStats = nullptr;
    NoteIndex m_index;
    Filters m_filters;
    QString m_error, m_settingsKey;
    QStringList m_recentVaults;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QSet<QString> m_files, m_dirs;
    bool m_rescan = false;
    bool m_indexing = false;
    bool m_running = false;
    int m_revision = 0;
    NotesModel m_folders{{"path", "folder", "name", "depth", "noteCount"}};
    NotesModel m_tags{{"tag", "noteCount"}};
    NotesModel m_noteList, m_searchResults, m_quickResults, m_backlinks, m_pinned, m_recent, m_templates;
};
