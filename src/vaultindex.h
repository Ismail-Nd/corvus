#pragma once

#include "noteslibrary.h"

// Models for the inspector, note switcher and search panel. They share the
// library's immutable snapshot and do not watch or rescan files independently.
class VaultIndex : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentPathChanged)
    Q_PROPERTY(NotesModel *outgoing READ outgoing CONSTANT)
    Q_PROPERTY(NotesModel *backlinks READ backlinks CONSTANT)
    Q_PROPERTY(NotesModel *headings READ headings CONSTANT)
    Q_PROPERTY(NotesModel *blocks READ blocks CONSTANT)
    Q_PROPERTY(NotesModel *properties READ properties CONSTANT)
    Q_PROPERTY(NotesModel *tagTree READ tagTree CONSTANT)
    Q_PROPERTY(NotesModel *propertyKeys READ propertyKeys CONSTANT)
    Q_PROPERTY(NotesModel *unlinked READ unlinked CONSTANT)
    Q_PROPERTY(bool unlinkedEnabled READ unlinkedEnabled WRITE setUnlinkedEnabled NOTIFY unlinkedEnabledChanged)
    Q_PROPERTY(bool unlinkedBusy READ unlinkedBusy NOTIFY unlinkedBusyChanged)
    Q_PROPERTY(NotesModel *searchResults READ searchResults CONSTANT)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(bool searchCaseSensitive READ searchCaseSensitive WRITE setSearchCaseSensitive NOTIFY searchCaseSensitiveChanged)
    Q_PROPERTY(bool searchRegex READ searchRegex WRITE setSearchRegex NOTIFY searchRegexChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    Q_PROPERTY(QString searchError READ searchError NOTIFY searchErrorChanged)
    Q_PROPERTY(int searchMatchCount READ searchMatchCount NOTIFY searchMatchCountChanged)
    Q_PROPERTY(int searchNoteCount READ searchNoteCount NOTIFY searchNoteCountChanged)
public:
    explicit VaultIndex(NotesLibrary *library);
    QString currentPath() const { return m_library->currentPath(); }
    NotesModel *outgoing() { return &m_outgoing; }
    NotesModel *backlinks() { return &m_backlinks; }
    NotesModel *headings() { return &m_headings; }
    NotesModel *blocks() { return &m_blocks; }
    NotesModel *properties() { return &m_properties; }
    NotesModel *tagTree() { return &m_tagTree; }
    NotesModel *propertyKeys() { return &m_propertyKeys; }
    NotesModel *unlinked() { return &m_unlinked; }
    NotesModel *searchResults() { return &m_searchResults; }
    bool unlinkedEnabled() const { return m_enabled; }
    bool unlinkedBusy() const { return m_busy; }
    bool searching() const { return m_searching; }
    QString searchQuery() const { return m_query; }
    QString searchError() const { return m_error; }
    bool searchCaseSensitive() const { return m_case; }
    bool searchRegex() const { return m_regex; }
    int searchMatchCount() const { return m_matchCount; }
    int searchNoteCount() const { return m_searchResults.count(); }
    void setSearchCaseSensitive(bool value);
    void setSearchRegex(bool value);
    void setSearchQuery(const QString &query);
    void setUnlinkedEnabled(bool enabled);
    Q_INVOKABLE QString resolve(const QString &target, const QString &from = {}) const;
    Q_INVOKABLE QVariantMap resolveAnchor(const QString &target, const QString &from = {}) const;
    Q_INVOKABLE QVariantList headingsOf(const QString &target, const QString &from = {}) const;
    Q_INVOKABLE QVariantList blocksOf(const QString &target, const QString &from = {}) const;
    Q_INVOKABLE QVariantList propertiesOf(const QString &path) const;
    Q_INVOKABLE QString linkTextFor(const QString &path, const QString &from = {}) const;
    Q_INVOKABLE QStringList notesWithTag(QString tag) const;
    Q_INVOKABLE QString propertyType(const QString &key) const;
    Q_INVOKABLE bool setPropertyType(const QString &key, const QString &type);
    Q_INVOKABLE QVariantMap graph() const;
    // {size, created, modified} of a file (dates invalid when unknown), for the right panel's Info tab.
    Q_INVOKABLE QVariantMap fileInfo(const QString &path) const;
signals:
    void currentPathChanged();
    void unlinkedEnabledChanged();
    void unlinkedBusyChanged();
    void searchQueryChanged();
    void searchCaseSensitiveChanged();
    void searchRegexChanged();
    void searchingChanged();
    void searchErrorChanged();
    void searchMatchCountChanged();
    void searchNoteCountChanged();

private:
    void refresh();
    void followNote();
    void updateMentions();
    void queueSearch();
    void finishSearch(const NotesModel::Rows &rows, const QString &error);
    NotesLibrary *m_library;
    NoteIndex m_index;
    QString m_query, m_error;
    bool m_enabled = false, m_busy = false, m_case = false, m_regex = false, m_searching = false;
    int m_matchCount = 0, m_searchRevision = 0, m_mentionRevision = 0;
    QTimer m_timer;
    NotesModel m_outgoing{{"path", "url", "title", "relativePath", "target", "anchor", "display", "embed",
                           "wiki", "resolved", "position", "length", "line", "count"}};
    NotesModel m_headings{{"title", "level", "position", "line"}};
    NotesModel m_blocks{{"id", "text", "position", "line"}};
    NotesModel m_properties{{"key", "type", "value", "text", "inferred"}};
    NotesModel m_propertyKeys{{"key", "type", "inferred", "noteCount"}};
    NotesModel m_tagTree{{"tag", "name", "parent", "depth", "noteCount", "ownCount", "hasChildren"}};
    NotesModel m_backlinks, m_unlinked, m_searchResults;
};
