#pragma once
#include "backend.h"
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QSet>
#include <QJsonObject>
#include <QUrl>
#include <QVariantList>
class Backend;
class Workspace : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int activeIndex READ activeIndex WRITE setActiveIndex NOTIFY activeChanged)
    Q_PROPERTY(Backend *activeBackend READ activeBackend NOTIFY activeChanged)
    Q_PROPERTY(QVariantList panes READ panes NOTIFY panesChanged)
    Q_PROPERTY(int activePane READ activePane NOTIFY activeChanged)
    Q_PROPERTY(QVariant paneTree READ paneTree NOTIFY panesChanged)
    Q_PROPERTY(QStringList workspaceNames READ workspaceNames NOTIFY layoutsChanged)
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(QString folderName READ folderName NOTIFY folderChanged)
    Q_PROPERTY(QString folderPath READ folderPath NOTIFY folderChanged)
    Q_PROPERTY(QVariantList files READ files NOTIFY filesChanged)
    Q_PROPERTY(QVariantList bookmarks READ bookmarks NOTIFY bookmarksChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // Where a new tab's note is saved, relative to the notes folder.
    Q_PROPERTY(QString newNoteFolder MEMBER m_newNoteFolder)
    Q_PROPERTY(QString templateFolder READ templateFolder WRITE setTemplateFolder NOTIFY templateSettingsChanged)
    Q_PROPERTY(QString dailyFolder READ dailyFolder WRITE setDailyFolder NOTIFY templateSettingsChanged)
    Q_PROPERTY(QString dailyFormat READ dailyFormat WRITE setDailyFormat NOTIFY templateSettingsChanged)
    Q_PROPERTY(QString dailyTemplate READ dailyTemplate WRITE setDailyTemplate NOTIFY templateSettingsChanged)
  public:
    explicit Workspace(Backend *initial);
    enum { DocumentRole = Qt::UserRole + 1, TitleRole, DirtyRole, PaneRole, PinnedRole, ReferenceRole };
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int activeIndex() const { return m_active; }
    Backend *activeBackend() const;
    void setActiveIndex(int index);
    QVariantList panes() const;
    int activePane() const;
    QVariant paneTree() const { return m_tree.toVariant(); }
    Q_INVOKABLE void splitPane(bool down);
    Q_INVOKABLE void dropNotes(const QList<int> &rows, const QStringList &paths, int pane,
                               int groupId, const QString &edge, bool header);
    Q_INVOKABLE void resizeSplit(const QString &branch, double ratio);
    Q_INVOKABLE void focusPane(int pane);
    Q_INVOKABLE void moveTab(int row, int pane);
    Q_INVOKABLE void closePane(int pane);
    Q_INVOKABLE void togglePin(int row);
    Q_INVOKABLE void toggleStacked();
    // Named, coloured groups of tabs within a pane. Group 0 makes a new one.
    Q_INVOKABLE int groupTab(int row, int group = 0);
    Q_INVOKABLE void ungroupTab(int row);
    Q_INVOKABLE void dissolveGroup(int group);
    Q_INVOKABLE void editGroup(int group, const QString &name, int color);
    Q_INVOKABLE void toggleGroup(int group);
    // Gives an unnamed draft its file: `title`.md in the folder it was opened
    // for, or the first free name after it.
    Q_INVOKABLE bool nameFree(const QString &path, const QString &name) const;
    Q_INVOKABLE bool saveDraft(int row, const QString &title);
    QStringList workspaceNames() const;
    Q_INVOKABLE bool saveWorkspace(QString name, const QVariantMap &sidebar);
    Q_INVOKABLE QVariantMap loadWorkspace(const QString &name);
    static QUrl configuredFolder();
    QUrl folder() const { return m_folder; }
    QString folderName() const;
    QString folderPath() const { return m_folder.toLocalFile(); }
    void setFolder(const QUrl &folder);
    QVariantList files() const { return m_files; }
    QString status() const { return m_status; }
    void openStartupHome();
    Q_INVOKABLE void openHome();
    Q_INVOKABLE void newTab(const QUrl &url = {});
    Q_INVOKABLE static QString referenceKind(const QUrl &url);
    Q_INVOKABLE QVariantMap pdfLink(const QString &target, const QUrl &source, bool wiki) const;
    Q_INVOKABLE QVariantMap referenceSource(const QUrl &file) const;
    Q_INVOKABLE void openReference(const QUrl &url, bool activate = true, bool beside = false);
    static QVariantList resolveSources(const QStringList &values, const QUrl &note, const QString &root);
    Q_INVOKABLE QVariantList noteSources(const QStringList &values, const QUrl &note) const;
    Q_INVOKABLE void saveSession() const;
    Q_INVOKABLE void initializeWindow(QWindow *window);
    Q_INVOKABLE void openFile(const QUrl &url);
    Q_INVOKABLE void documentReady(int index);
    Q_INVOKABLE void removeTab(int index);
    Q_INVOKABLE void toggleFolder(const QString &path);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool createEntry(QString name, bool directory);
    Q_INVOKABLE bool moveFile(const QString &sourcePath, const QString &destinationFolder);
    bool relocateFile(const QString &source, const QString &folder, const QString &name);
    void snapshotBeforeChange(const QString &path);
    Q_INVOKABLE QVariantList noteHistory() const;
    Q_INVOKABLE QVariantList snapshotDiff(const QString &id) const;
    Q_INVOKABLE bool restoreSnapshot(const QString &id);
    Q_INVOKABLE void copySnapshot(const QString &id) const;
    int tabForPath(const QString &path) const;
    Backend *documentAt(int index) const { return m_tabs.at(index).document; }
    QString templateFolder() const { return m_templateFolder; }
    void setTemplateFolder(const QString &value);
    QString dailyFolder() const { return m_dailyFolder; }
    void setDailyFolder(const QString &value);
    QString dailyFormat() const { return m_dailyFormat; }
    void setDailyFormat(const QString &value);
    QString dailyTemplate() const { return m_dailyTemplate; }
    void setDailyTemplate(const QString &value);
    QVariantList bookmarks() const;
    QStringList bookmarkedFiles() const;
    Q_INVOKABLE bool addBookmark(const QString &type, QString value, const QString &heading = {},
                                 bool matchCase = false, bool regex = false);
    Q_INVOKABLE bool renameBookmark(int index, const QString &title);
    Q_INVOKABLE bool removeBookmark(int index);
    Q_INVOKABLE bool moveBookmark(int index, int target, const QString &placement);
    void updateBookmarkPaths(const QString &from, const QString &to, bool unpinOnly = false);
  signals:
    void panesChanged();
    void layoutsChanged();
    void bookmarksChanged();
    void bookmarkError(const QString &message);
    void templateSettingsChanged();
    void fileMoved(const QString &oldPath, const QString &newPath);
    void activeChanged();
    void folderChanged();
    void filesChanged();
    void statusChanged();

  private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    QJsonObject layoutState() const;
    QVariantMap applyLayout(const QJsonObject &layout);
    void append(Backend *document, const QUrl &url = {}, int pane = 0, bool activate = true);
    void createTab(const QUrl &url, int pane, bool activate = true);
    void syncEditors(Backend *source, bool saved);
    void repairPanes();
    struct Pane {
        int active = -1;
        bool stacked = false;
    };
    QList<Pane> m_panes{Pane{}};
    QJsonValue m_tree = 0;
    bool m_syncing = false;
    QJsonObject m_layouts;
    void scan(const QString &path, int depth);
    void error(const QString &message);
    struct Tab {
        Backend *document;
        QUrl pending;
        int pane = 0;
        bool pinned = false;
        QString reference;
        int group = 0;
        QString draftFolder;
    };
    QList<Tab> m_tabs;
    struct Group {
        int id;
        QString name;
        int color = 0;
        bool folded = false;
    };
    QList<Group> m_groups;
    int m_lastGroup = 0;
    Group *group(int id);
    void pruneGroups();
    QString m_newNoteFolder;
    int m_active = -1;
    QUrl m_folder;
    QVariantList m_files;
    QSet<QString> m_expanded;
    QFileSystemWatcher m_watcher;
    QString m_status;
    struct Bookmark {
        QJsonObject item;
        int depth;
    };
    QList<Bookmark> m_marks;
    QByteArray m_bookmarkBytes;
    void loadBookmarks();
    bool saveBookmarks(const QList<Bookmark> &marks);
    int subtreeEnd(int index) const;
    QString m_settingsKey;
    void setTemplateSetting(QString &setting, const QString &key, QString value);
    QString m_templateFolder = "Templates";
    QString m_dailyFolder = "Daily";
    QString m_dailyFormat = "YYYY-MM-DD";
    QString m_dailyTemplate = "Daily.md";
};
