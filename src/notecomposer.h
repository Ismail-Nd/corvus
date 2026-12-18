#pragma once
#include <QObject>
#include <QMap>

class NoteComposer : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE bool extract(QObject *library, QObject *workspace, QString name,
                             int start, int end, const QString &selection, bool embed);
    Q_INVOKABLE QStringList destinations(QObject *library) const;
    Q_INVOKABLE bool merge(QObject *library, QObject *workspace, const QString &relative);
    Q_INVOKABLE bool undoMerge(QObject *library, QObject *workspace);

private:
    struct Change { QByteArray before, after; };
    struct Merge {
        QString source, destination;
        QByteArray original;
        QMap<QString, Change> edits;
    } last;
    static bool apply(const Merge &plan, bool undo);
};
