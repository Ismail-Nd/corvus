#pragma once

#include <QJSEngine>
#include <QJSValue>
#include <QList>
#include <QPair>
#include <QStringList>
#include <QVariantMap>

struct NoteIndex;

// One view of a base, as its YAML gives it.
struct BaseViewSpec {
    QString type = "table"; // table or cards
    QString name;
    QVariant filters;       // a string expression or {and|or|not: [...]}
    QStringList order;      // column ids: file.name, note.status, formula.age
    QList<QPair<QString, bool>> sort; // column id, ascending
    QString groupBy;
    bool groupAscending = true;
    int limit = 0;          // 0 keeps every row
    QString image;          // cards: the column whose value is a picture
    QVariantMap summaries;  // column id -> summary name (Sum, Average, ...)
};

struct BaseDefinition {
    QVariant filters;
    QList<QPair<QString, QString>> formulas; // name, expression, in file order
    QVariantMap properties; // column id -> {displayName}
    QList<BaseViewSpec> views;
    QVariantMap root;       // the whole file as read, for writing changes back
    QString error;

    static BaseDefinition parse(const QString &yaml);
    // "status" and "note.status" name the same column; formulas and file
    // fields keep their prefix.
    static QString columnId(const QString &name);
    QString displayName(const QString &column) const;
};

struct BaseResult {
    struct Column {
        QString id, name, type; // type: the note property's type, or "" for computed columns
        bool editable = false;
    };
    struct Row {
        QString path;
        QVariantList values;    // one per column, as JavaScript gave them back
        QStringList text;       // the same, formatted for a cell
        QVariant group;
        QString groupText;
    };
    QList<Column> columns;
    QList<Row> rows;
    QStringList summaries;      // per column: the summary's value, or ""
    int total = 0;              // rows before the view's limit
    QString error;              // the first expression that failed, if any
};

// Runs a base's expressions over the index. One engine is reused across runs,
// so each expression compiles once per definition.
class BaseEngine {
public:
    BaseEngine();
    BaseResult run(const NoteIndex &index, const BaseDefinition &base, int view,
                   const QString &thisPath = {});
    // Formats a value the way a cell shows it.
    static QString display(const QVariant &value);
    static int compare(const QVariant &a, const QVariant &b);
    // Sum, Average, Median, Min, Max, Range, Earliest, Latest, Count (filled
    // values), Empty, Filled, Unique, Checked, Unchecked. "" for an unknown name.
    static QString summarize(const QString &name, const QVariantList &values);
    static QStringList summaryNames();

private:
    QJSValue compile(const QString &expression, QString *error);
    QJSValue toJs(const QVariant &value);
    QJSEngine m_engine;
    QJSValue m_makeContext, m_prepare;
    struct CachedNote {
        size_t stamp;
        QJSValue prepared;
    };
    QHash<QString, CachedNote> m_notes;
    QString m_cacheRoot, m_cacheTypes;
    QHash<QString, QJSValue> m_compiled;
};
