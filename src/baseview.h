#pragma once

#include "basequery.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

class NotesLibrary;

// One open .base file for QML: reads it, runs the chosen view over the
// library's index whenever either changes, and writes edited cells into the
// notes' front matter.
class BaseView : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *library READ library WRITE setLibrary NOTIFY libraryChanged)
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(int viewIndex READ viewIndex WRITE setViewIndex NOTIFY viewIndexChanged)
    Q_PROPERTY(QString sortColumn READ sortColumn WRITE setSortColumn NOTIFY sortChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending WRITE setSortAscending NOTIFY sortChanged)
    Q_PROPERTY(QString thisPath READ thisPath WRITE setThisPath NOTIFY thisPathChanged)
    // A hidden view (a tab in the background, a card scrolled off or folded)
    // skips the work an index change asks for, and catches up when shown.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // YAML written in a note's ```base block, used when there is no source
    // file. Such a base is read-only: its changes go through the note.
    Q_PROPERTY(QString definition READ definition WRITE setDefinition NOTIFY definitionChanged)
    // The view to show first, by name (![[Books.base#Shelf]]); "" keeps viewIndex.
    Q_PROPERTY(QString viewName READ viewName WRITE setViewName NOTIFY viewNameChanged)
    Q_PROPERTY(QVariantList views READ views NOTIFY definitionChanged)
    Q_PROPERTY(QString definitionText READ definitionText NOTIFY definitionChanged)
    Q_PROPERTY(QString viewType READ viewType NOTIFY resultChanged)
    Q_PROPERTY(QVariantList columns READ columns NOTIFY resultChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY resultChanged)
    Q_PROPERTY(QString groupBy READ groupBy NOTIFY resultChanged)
    Q_PROPERTY(int imageColumn READ imageColumn NOTIFY resultChanged)
    Q_PROPERTY(int total READ total NOTIFY resultChanged)
    Q_PROPERTY(QString error READ error NOTIFY resultChanged)
    // The current view as the UI edits it: {name, type, order, sort: [{property,
    // direction}], groupBy: {property, direction} or null, limit, image,
    // summaries: {column: name}, filterMode: "and"|"or", filterItems: [text],
    // filtersEditable}. Column ids are file.x, note.x or formula.x.
    Q_PROPERTY(QVariantMap viewSpec READ viewSpec NOTIFY definitionChanged)
    Q_PROPERTY(QVariantList formulas READ formulas NOTIFY definitionChanged)
    // Every column a view can show: {id, name, group: file|note|formula}.
    Q_PROPERTY(QVariantList availableColumns READ availableColumns NOTIFY resultChanged)
    // Per column of `columns`: the summary's value, "" when it has none.
    Q_PROPERTY(QStringList summaries READ summaries NOTIFY resultChanged)
    Q_PROPERTY(QStringList summaryNames READ summaryNames CONSTANT)
public:
    explicit BaseView(QObject *parent = nullptr);
    QObject *library() const;
    void setLibrary(QObject *library);
    QUrl source() const { return m_source; }
    void setSource(const QUrl &source);
    int viewIndex() const { return m_viewIndex; }
    void setViewIndex(int index);
    QString sortColumn() const { return m_sortColumn; }
    void setSortColumn(const QString &column);
    bool sortAscending() const { return m_sortAscending; }
    void setSortAscending(bool ascending);
    // The note an embedded base sits in, for `this` in its expressions.
    QString thisPath() const { return m_thisPath; }
    bool active() const { return m_active; }
    void setActive(bool active);
    void setThisPath(const QString &path);
    QString definition() const { return m_source.isEmpty() ? m_text : QString(); }
    void setDefinition(const QString &text);
    QString viewName() const { return m_viewName; }
    void setViewName(const QString &name);
    QVariantList views() const;
    QString definitionText() const { return m_text; }
    QString viewType() const;
    QVariantList columns() const;
    QVariantList rows() const { return m_rows; }
    QString groupBy() const;
    int imageColumn() const;
    int total() const { return m_result.total; }
    QString error() const { return m_loadError.isEmpty() ? m_result.error : m_loadError; }
    QVariantMap viewSpec() const;
    QVariantList formulas() const;
    QVariantList availableColumns() const;
    QStringList summaries() const { return m_result.summaries; }
    static QStringList summaryNames() { return BaseEngine::summaryNames(); }

    // Changes to the .base file, each written at once. They return {ok, error};
    // a base whose YAML does not read must be fixed in Source first.
    // updateView takes any of viewSpec's keys except the filter ones; null,
    // "" or 0 removes a key. Sorting from here is saved, unlike sortColumn.
    Q_INVOKABLE QVariantMap updateView(const QVariantMap &changes);
    // mode "and" keeps notes matching every item, "or" any of them.
    Q_INVOKABLE QVariantMap setViewFilters(const QString &mode, const QStringList &items);
    // Returns {ok, error, index}; the new view becomes the current one.
    Q_INVOKABLE QVariantMap addView(const QString &type, const QString &name);
    Q_INVOKABLE QVariantMap removeView(int index);
    Q_INVOKABLE QVariantMap renameView(int index, const QString &name);
    // An empty name removes the formula; a changed name renames it.
    Q_INVOKABLE QVariantMap setFormula(const QString &oldName, const QString &name, const QString &expression);
    Q_INVOKABLE QVariantMap setDisplayName(const QString &column, const QString &name);

    // value: a string, a bool for checkboxes, a list of strings for lists.
    // An empty value removes the property. Returns {ok, error}.
    Q_INVOKABLE QVariantMap setCell(const QString &path, const QString &column, const QVariant &value);
    Q_INVOKABLE QVariantMap saveSource(const QString &text);
    // A new .base in `folder` (absolute, or relative to the notes folder),
    // named `name` or the first free name after it. "" when it fails.
    Q_INVOKABLE QString createBase(const QString &folder, const QString &name = {});
    Q_INVOKABLE void reload();
    static QString starterDefinition();

    // The library's index evaluated against `definition`, for the CLI and tests.
    BaseResult result() const { return m_result; }

signals:
    void libraryChanged();
    void sourceChanged();
    void viewIndexChanged();
    void sortChanged();
    void thisPathChanged();
    void activeChanged();
    void viewNameChanged();
    void definitionChanged();
    void resultChanged();

private:
    void load();
    void schedule();
    void evaluate();
    void watch();
    QVariantMap writeRoot(const QVariantMap &root);
    int currentView() const;
    QPointer<NotesLibrary> m_library;
    QUrl m_source;
    QString m_text, m_loadError, m_sortColumn, m_thisPath, m_viewName;
    void applyViewName();
    bool m_sortAscending = true, m_active = true, m_stale = false;
    int m_viewIndex = 0;
    BaseDefinition m_definition;
    BaseResult m_result;
    QVariantList m_rows;
    BaseEngine m_engine;
    QFileSystemWatcher m_watcher;
    QTimer m_timer;
};
