#pragma once

#include <QColor>
#include <QImage>
#include <QObject>
#include <QUrl>
#include <QVariantMap>

struct NoteIndex;

class CoverRenderer : public QObject {
    Q_OBJECT
public:
    static void registerTypes();
    static QImage render(const QVariantMap &cover, QSize size, quint32 seed = 47);
    static QString swatchUrl(const NoteIndex &index, const QString &path, QColor accent, int hueDegrees);
    Q_INVOKABLE QString swatch(QObject *library, const QString &path, QColor accent, int hueDegrees) const;
    Q_INVOKABLE QVariantMap indexed(QObject *library, const QUrl &url) const;
    Q_INVOKABLE QVariantMap parse(const QString &header) const;
    Q_INVOKABLE QVariantMap change(const QString &header, const QVariantMap &cover) const;
    Q_INVOKABLE QString source(QVariantMap cover, const QString &root, QColor accent, int hueDegrees,
                               int radius = 0) const;
    Q_INVOKABLE QUrl folderUrl(const QString &root) const;
    Q_INVOKABLE QString importImage(const QString &root, const QString &folder, const QUrl &file) const;
};

// Separate from the inspector's current-note models so multiple panes can
// query different notes from the same implicitly shared index snapshot.
class NoteConnections : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
public:
    using QObject::QObject;
    QVariantList rows() const { return m_rows; }
    Q_INVOKABLE void refresh(QObject *library, const QUrl &url);
signals:
    void rowsChanged();
private:
    QVariantList m_rows;
    QString m_path;
    int m_revision = 0;
};
