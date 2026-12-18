#pragma once
#include <QObject>
#include <QVariantMap>

class TableEditor : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // A single range edit, or just a caret destination for navigation.
    static QVariantMap transform(const QString &source, int caret, const QString &action);
    Q_INVOKABLE QVariantMap at(QObject *document, int caret, const QString &action) const;
};
