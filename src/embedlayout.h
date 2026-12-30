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
    // A line a card draws over in full, such as the YAML of a ```base block:
    // it is hidden from the layout, and folding leaves it hidden.
    static bool covered(const QTextBlock &block);
    Q_INVOKABLE QVariantMap scan(const QString &source, bool reading) const;
    Q_INVOKABLE QVariantMap content(QObject *library, const QUrl &origin, const QString &target,
                                    const QString &anchor, const QVariant &buffer) const;
    // The .base file ![[target]] names: beside the note, at the vault's top,
    // or anywhere in the vault by name. "" when there is none.
    Q_INVOKABLE QString basePath(QObject *library, const QUrl &origin, const QString &target) const;
    Q_INVOKABLE bool space(QObject *document, const QVariantList &cards);
    Q_INVOKABLE qreal top(QObject *document, int position) const;
    // Whether the line at `position` sits inside a folded heading.
    Q_INVOKABLE bool hidden(QObject *document, int position) const;

signals:
    void reflow();

private:
    QPointer<QTextDocument> observed;
    QList<QTextBlock> spaced, hiddenBlocks;
};
