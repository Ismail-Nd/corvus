#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QVariantMap>

class QNetworkAccessManager;

// The card shown while the pointer rests on a web link: the page's title,
// description, site name and picture, read from its <head>. Only the first
// half megabyte of an HTML page is read; nothing is written to disk.
class LinkPreview : public QObject {
    Q_OBJECT
public:
    explicit LinkPreview(QObject *parent = nullptr);
    // What is known of `url`: {state: "loading"|"ready"|"failed", title,
    // description, site, image, icon, url}. Starts a fetch the first time.
    Q_INVOKABLE QVariantMap lookup(const QString &url);
    // Exposed for tests: reads the card out of an HTML page at `base`.
    static QVariantMap parse(const QByteArray &html, const QString &base);

signals:
    void updated(const QString &url);

private:
    void fetch(const QString &url);
    QNetworkAccessManager *m_network = nullptr;
    QHash<QString, QVariantMap> m_cache;
};
