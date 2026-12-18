#include "vaultindex.h"
#include "searchquery.h"
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace {
QVariantList toList(const NoteIndex::Rows &rows) {
    QVariantList values;
    for (const auto &row : rows)
        values.append(row);
    return values;
}
}

VaultIndex::VaultIndex(NotesLibrary *library) : QObject(library), m_library(library) {
    connect(library, &NotesLibrary::indexChanged, this, &VaultIndex::refresh);
    connect(library, &NotesLibrary::currentPathChanged, this, [this] {
        followNote();
        emit currentPathChanged();
    });
    connect(&m_searchResults, &NotesModel::countChanged, this, &VaultIndex::searchNoteCountChanged);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        const SearchQuery query(m_query, m_case, m_regex);
        if (!query.error().isEmpty())
            return finishSearch({}, query.error());
        auto *watcher = new QFutureWatcher<NotesModel::Rows>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, rev = m_searchRevision] {
            watcher->deleteLater();
            if (rev == m_searchRevision)
                finishSearch(watcher->result(), {});
        });
        watcher->setFuture(QtConcurrent::run([index = m_index, query] { return query.search(index); }));
    });
    refresh();
}

void VaultIndex::refresh() {
    m_index = m_library->index();
    m_tagTree.replace(m_index.tagTree());
    m_propertyKeys.replace(m_index.propertyKeys());
    followNote();
    queueSearch();
}

void VaultIndex::followNote() {
    const auto path = currentPath();
    m_headings.replace(m_index.headings(path));
    m_blocks.replace(m_index.blocks(path));
    m_properties.replace(m_index.properties(path));
    m_outgoing.replace(m_index.outgoing(path));
    m_backlinks.replace(m_index.inbound(path));
    updateMentions();
}

void VaultIndex::setUnlinkedEnabled(bool enabled) {
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    emit unlinkedEnabledChanged();
    updateMentions();
}

void VaultIndex::updateMentions() {
    ++m_mentionRevision;
    m_unlinked.replace({});
    const auto path = currentPath();
    const bool busy = m_enabled && m_index.notes.contains(path);
    if (busy != m_busy) {
        m_busy = busy;
        emit unlinkedBusyChanged();
    }
    if (!busy)
        return;
    auto *watcher = new QFutureWatcher<NotesModel::Rows>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, rev = m_mentionRevision] {
        watcher->deleteLater();
        if (rev == m_mentionRevision) {
            m_unlinked.replace(watcher->result());
            m_busy = false;
            emit unlinkedBusyChanged();
        }
    });
    watcher->setFuture(QtConcurrent::run([index = m_index, path] { return index.mentions(path); }));
}

void VaultIndex::setSearchQuery(const QString &query) {
    if (query == m_query)
        return;
    m_query = query;
    emit searchQueryChanged();
    queueSearch();
}

void VaultIndex::setSearchCaseSensitive(bool value) {
    if (value == m_case)
        return;
    m_case = value;
    emit searchCaseSensitiveChanged();
    queueSearch();
}

void VaultIndex::setSearchRegex(bool value) {
    if (value == m_regex)
        return;
    m_regex = value;
    emit searchRegexChanged();
    queueSearch();
}

void VaultIndex::queueSearch() {
    ++m_searchRevision;
    m_timer.stop();
    if (m_query.trimmed().isEmpty() || m_index.root.isEmpty())
        return finishSearch({}, {});
    if (!m_searching) {
        m_searching = true;
        emit searchingChanged();
    }
    m_timer.start(60);
}

void VaultIndex::finishSearch(const NotesModel::Rows &rows, const QString &error) {
    int count = 0;
    for (const auto &row : rows)
        count += row.value("matchCount").toInt();
    m_searchResults.replace(rows);
    if (m_error != error) {
        m_error = error;
        emit searchErrorChanged();
    }
    if (count != m_matchCount) {
        m_matchCount = count;
        emit searchMatchCountChanged();
    }
    if (m_searching) {
        m_searching = false;
        emit searchingChanged();
    }
}

QString VaultIndex::resolve(const QString &target, const QString &from) const {
    return m_index.resolve(target, from);
}
QVariantMap VaultIndex::resolveAnchor(const QString &target, const QString &from) const {
    return m_index.resolveAnchor(target, from);
}
QVariantList VaultIndex::headingsOf(const QString &target, const QString &from) const {
    return toList(m_index.headings(resolve(target, from)));
}
QVariantList VaultIndex::blocksOf(const QString &target, const QString &from) const {
    return toList(m_index.blocks(resolve(target, from)));
}
QVariantList VaultIndex::propertiesOf(const QString &path) const {
    return toList(m_index.properties(path));
}
QString VaultIndex::linkTextFor(const QString &path, const QString &) const {
    return m_index.linkTextFor(path);
}
QStringList VaultIndex::notesWithTag(QString tag) const {
    if (tag.startsWith('#'))
        tag.remove(0, 1);
    tag = tag.toCaseFolded();
    QStringList paths;
    for (const auto &note : m_index.notes)
        if (note.hasTag(tag))
            paths.append(note.path);
    return paths;
}
QString VaultIndex::propertyType(const QString &key) const {
    return m_index.propertyType(key);
}
bool VaultIndex::setPropertyType(const QString &key, const QString &type) {
    if (!m_index.setPropertyType(key, type))
        return false;
    m_properties.replace(m_index.properties(currentPath()));
    m_propertyKeys.replace(m_index.propertyKeys());
    m_library->refresh();
    return true;
}
QVariantMap VaultIndex::graph() const {
    return m_index.graph();
}
QVariantMap VaultIndex::fileInfo(const QString &path) const {
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isFile())
        return {};
    return {{"size", info.size()}, {"created", info.birthTime()}, {"modified", info.lastModified()}};
}
