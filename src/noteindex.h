#pragma once

#include "markdownmetadata.h"
#include <QDateTime>
#include <QMap>
#include <QSet>
#include <QVariantMap>

struct LoadedNote;

struct IndexedNote {
    QString path, relativePath, folder, title, text;
    QString foldedText;
    QString fileName, foldedFileName;
    MarkdownMetadata metadata;
    QStringList resolved; // per metadata.links entry: the note it reaches, or ""
    QStringList tagPaths;  // every tag with its parents: a/b gives a/b and a
    size_t names = 0;      // hash of the path, title and aliases links can reach it by
    int words = 0;
    QDateTime modified, created;
    qint64 size = 0;
    bool linked = false;   // another note links here; set when the index links notes

    QVariantMap row(bool pinned = false) const;
    // Whether metadata.links[i] points at a note, as the graph counts them:
    // web addresses and attachments are not note links.
    bool noteLink(int i) const;
    bool unresolvedLink(int i) const { return noteLink(i) && resolved.value(i).isEmpty(); }
    // No links in or out: a note the rest of the vault cannot reach.
    bool orphan() const;
    bool hasTag(const QString &tag) const;
    QSet<QString> allTags() const;
    QVariantMap context(int position, int length, int line = -1) const;
    QVariantMap grouped(const QVariantList &matches, int count, bool pinned = false) const;
    int score(const QString &foldedQuery) const;
};

// An implicitly shared snapshot. Only the indexing worker mutates its copy.
// The CLI uses the same parser, matching and link resolution without a window.
struct NoteIndex {
    QString root;
    QMap<QString, IndexedNote> notes;
    QSet<QString> folders;
    QMap<QString, int> attachmentsByFolder;
    QString error;

    void update(const QSet<QString> &files = {}, const QSet<QString> &directories = {});
    QString resolve(QString target, const QString &source = {}, bool wiki = true) const;
    using Rows = QList<QVariantMap>;
    QString linkTextFor(const QString &path) const;
    QVariantMap resolveAnchor(QString target, const QString &from) const;
    Rows outgoing(const QString &path) const;
    Rows inbound(const QString &path) const;
    Rows mentions(const QString &path) const;
    Rows headings(const QString &path) const;
    Rows blocks(const QString &path) const;
    Rows properties(const QString &path) const;
    Rows tagTree() const { return tags; }
    Rows propertyKeys() const { return keys; }
    static QString inferType(const MarkdownMetadata::Property &prop);
    QString propertyType(const QString &key) const;
    bool setPropertyType(const QString &key, const QString &type);
    QVariantMap graph() const;
    bool linksTo(const IndexedNote &source, const QString &target) const;
    static bool isPdf(const QString &target);
    // The heading a #anchor names: its exact title first (case aside), then
    // one whose title only adds numbering, as "4. Linux kernel" for
    // #Linux kernel. -1 when none does.
    static int findHeading(const QList<MarkdownMetadata::Heading> &headings, const QString &anchor);
    static QVariantMap pdfLink(const QString &target, const QString &source, const QString &root, bool wiki);
    // page, start, end and color from a "page=3&chars=120-184&color=yellow" fragment.
    static QVariantMap pdfFragment(const QString &fragment);
    static bool inside(const QString &root, const QString &path);

private:
    QHash<QString, QString> aliases, titles, paths;
    QHash<QString, QStringList> suffixes;
    QHash<QString, QMap<QString, QList<int>>> incoming;
    QMap<QString, QString> registeredTypes, inferredTypes;
    QList<QVariantMap> tags, keys;
    // Notes re-read since the last link pass, with what their links reached
    // before, so an edit that renames nothing re-resolves only those notes.
    QSet<QString> touched;
    QHash<QString, QStringList> previous;
    size_t names = 0;
    bool linked = false;
    void buildMetadata();
    void store(const QString &path, const LoadedNote &loaded);
    void readNote(const QString &path);
    QStringList resolveLinks(const IndexedNote &note) const;
};
