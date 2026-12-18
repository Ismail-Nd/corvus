#pragma once

#include <QObject>
#include <QVariantMap>
#include <QQuickTextDocument>
#include <QPointer>

// Observes the editor's YAML prefix. All edits are proposals in UTF-16
// coordinates. Only the editor changes the document and only Backend saves it.
class FrontmatterWriter : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString header READ header NOTIFY headerChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY headerChanged)
    Q_PROPERTY(qreal bodyTop READ bodyTop NOTIFY geometryChanged)
public:
    using QObject::QObject;
    Q_INVOKABLE void attach(QQuickTextDocument *quick);
    QString header() const { return m_header; }
    QVariantList rows() const;
    qreal bodyTop() const { return m_bodyTop; }

    // Empty oldKey adds a key, empty newKey deletes one. An empty type
    // renames a key without interpreting its value.
    Q_INVOKABLE QVariantMap change(const QString &text, const QString &oldKey, const QString &newKey,
                                   const QString &type, const QVariant &value) const;
signals:
    void headerChanged();
    void geometryChanged();
private:
    void updateHeader();
    void updateGeometry();
    QPointer<QTextDocument> m_doc;
    QString m_header;
    qreal m_bodyTop = 0;
};
