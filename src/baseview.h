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
    Q_PROPERTY(QVariantList views READ views NOTIFY definitionChanged)
    Q_PROPERTY(QString definitionText READ definitionText NOTIFY definitionChanged)
    Q_PROPERTY(QString viewType READ viewType NOTIFY resultChanged)
    Q_PROPERTY(QVariantList columns READ columns NOTIFY resultChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY resultChanged)
    Q_PROPERTY(QString groupBy READ groupBy NOTIFY resultChanged)
    Q_PROPERTY(int imageColumn READ imageColumn NOTIFY resultChanged)
    Q_PROPERTY(int total READ total NOTIFY resultChanged)
    Q_PROPERTY(QString error READ error NOTIFY resultChanged)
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
    void setThisPath(const QString &path);
    QVariantList views() const;
    QString definitionText() const { return m_text; }
    QString viewType() const;
    QVariantList columns() const;
    QVariantList rows() const { return m_rows; }
    QString groupBy() const;
    int imageColumn() const;
    int total() const { return m_result.total; }
    QString error() const { return m_loadError.isEmpty() ? m_result.error : m_loadError; }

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
    void definitionChanged();
    void resultChanged();

private:
    void load();
    void schedule();
    void evaluate();
    void watch();
    QPointer<NotesLibrary> m_library;
    QUrl m_source;
    QString m_text, m_loadError, m_sortColumn, m_thisPath;
    bool m_sortAscending = true;
    int m_viewIndex = 0;
    BaseDefinition m_definition;
    BaseResult m_result;
    QVariantList m_rows;
    BaseEngine m_engine;
    QFileSystemWatcher m_watcher;
    QTimer m_timer;
};
