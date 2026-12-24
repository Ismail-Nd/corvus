#pragma once

#include <QStringList>
#include <QVariant>
#include <QVariantList>

// What the index needs from one note, read in a single pass. Positions are
// UTF-16 offsets into the note's text and lines are zero-based.
struct MarkdownMetadata {
    struct Link {
        QString target;  // as written, without the anchor or alias; "" for [[#Heading]]
        int position;    // where target starts, so a rename can rewrite it in place
        bool wiki;
        int start = 0;   // the whole link, "!" of an embed included
        int length = 0;
        QString anchor;  // "Heading", "Heading#Sub" or "^blockid"
        QString display; // [[target|display]] or [display](target)
        bool embed = false;
        int line = 0;
    };
    struct Heading {
        QString title;
        int level, position, line;
    };
    struct Block {
        QString id, text;
        int position, line;
    };
    struct Task {
        int position, length, line; // the whole line
        bool done;
    };
    struct Property {
        QString key;
        QVariant value; // QString, double, bool, QStringList, or null for an empty value
        int line;
    };
    struct Range {
        int start, length;
    };

    QVariantList outline;
    QString snippet;
    QStringList tags;       // case-folded, without '#', front matter first
    QList<Link> links;
    QList<Heading> headings;
    QList<Block> blocks;
    QList<Task> tasks;
    QList<Property> properties;
    QStringList aliases;
    QList<Range> code;      // fenced blocks, inline code and bare URLs: never mentions
    int body = 0;           // where the text after the front matter starts

    static MarkdownMetadata parse(const QString &text, bool outlineOnly = false);
    const Property *property(const QString &key) const;
};

// Markdown joins lines with a single break between them. A note shows them as
// lines, so what leaves the app has each such break marked as one to keep.
QString withLineBreaks(const QString &markdown);
