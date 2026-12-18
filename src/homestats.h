#pragma once

#include "noteindex.h"
#include <QFutureWatcher>

class NotesLibrary;

class HomeStats : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
public:
    explicit HomeStats(NotesLibrary *library);
    QVariantMap summary() const { return m_summary; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantList edits(const QString &date) const { return m_edits.value(date); }
    struct Result {
        QVariantMap summary;
        QHash<QString, QVariantList> edits;
    };
    static Result collect(const NoteIndex &index, QDate today);
signals:
    void changed();
private:
    NotesLibrary *m_library;
    QFutureWatcher<Result> m_worker;
    QVariantMap m_summary;
    QHash<QString, QVariantList> m_edits;
    bool m_busy = false, m_pending = false;
};
