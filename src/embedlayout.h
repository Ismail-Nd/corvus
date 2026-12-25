#pragma once
#include <QObject>
#include <QPointer>
#include <QTextDocument>
#include <QVariantMap>
#include <QUrl>
#include <QTextBlock>

class EmbedLayout : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QVariantMap scan(const QString &source, bool reading) const;
    Q_INVOKABLE QVariantMap content(QObject *library, const QUrl &origin, const QString &target,
                                    const QString &anchor, const QVariant &buffer) const;
    Q_INVOKABLE bool space(QObject *document, const QVariantList &cards);
    Q_INVOKABLE qreal top(QObject *document, int position) const;
    // Whether the line at `position` sits inside a folded heading.
    Q_INVOKABLE bool hidden(QObject *document, int position) const;

signals:
    void reflow();

private:
    QPointer<QTextDocument> observed;
    QList<QTextBlock> spaced;
};
