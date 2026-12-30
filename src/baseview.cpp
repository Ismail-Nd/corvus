#include "baseview.h"

#include "backend.h"
#include "frontmatterwriter.h"
#include "noteslibrary.h"
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

BaseView::BaseView(QObject *parent) : QObject(parent) {
    m_timer.setSingleShot(true);
    m_timer.setInterval(30);
    connect(&m_timer, &QTimer::timeout, this, &BaseView::evaluate);
    // Saving through a rename replaces the file, so the watch is renewed.
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
        load();
        watch();
    });
}

QObject *BaseView::library() const { return m_library; }

void BaseView::setLibrary(QObject *library) {
    auto *notes = qobject_cast<NotesLibrary *>(library);
    if (notes == m_library) return;
    if (m_library) disconnect(m_library, nullptr, this, nullptr);
    m_library = notes;
    if (m_library) connect(m_library, &NotesLibrary::indexChanged, this, &BaseView::schedule);
    emit libraryChanged();
    schedule();
}

void BaseView::setSource(const QUrl &source) {
    if (source == m_source) return;
    m_source = source;
    emit sourceChanged();
    load();
    watch();
}

void BaseView::setViewIndex(int index) {
    if (index == m_viewIndex) return;
    m_viewIndex = index;
    // A header's sort belongs to the view it was clicked in.
    m_sortColumn.clear();
    emit viewIndexChanged();
    emit sortChanged();
    schedule();
}

void BaseView::setSortColumn(const QString &column) {
    if (column == m_sortColumn) return;
    m_sortColumn = column;
    emit sortChanged();
    schedule();
}

void BaseView::setSortAscending(bool ascending) {
    if (ascending == m_sortAscending) return;
    m_sortAscending = ascending;
    emit sortChanged();
    schedule();
}

void BaseView::setThisPath(const QString &path) {
    if (path == m_thisPath) return;
    m_thisPath = path;
    emit thisPathChanged();
    schedule();
}

QVariantList BaseView::views() const {
    QVariantList list;
    for (const auto &view : m_definition.views)
        list.append(QVariantMap{{"name", view.name}, {"type", view.type}});
    return list;
}

QString BaseView::viewType() const {
    return m_definition.views.value(qBound(0, m_viewIndex, int(m_definition.views.size()) - 1)).type;
}

QVariantList BaseView::columns() const {
    QVariantList list;
    for (const auto &column : m_result.columns)
        list.append(QVariantMap{{"id", column.id}, {"name", column.name}, {"type", column.type},
                                {"editable", column.editable}});
    return list;
}

QString BaseView::groupBy() const {
    return m_definition.views.value(qBound(0, m_viewIndex, int(m_definition.views.size()) - 1)).groupBy;
}

int BaseView::imageColumn() const {
    const QString image =
        m_definition.views.value(qBound(0, m_viewIndex, int(m_definition.views.size()) - 1)).image;
    if (image.isEmpty()) return -1;
    for (int i = 0; i < m_result.columns.size(); ++i)
        if (m_result.columns.at(i).id == image) return i;
    return -1;
}

void BaseView::load() {
    m_loadError.clear();
    QString text;
    if (m_source.isLocalFile()) {
        QFile file(m_source.toLocalFile());
        if (file.open(QIODevice::ReadOnly)) text = QString::fromUtf8(file.readAll());
        else if (file.exists()) m_loadError = tr("Could not read %1.").arg(m_source.fileName());
    }
    const bool changed = text != m_text;
    m_text = text;
    m_definition = BaseDefinition::parse(m_text);
    if (changed || !m_loadError.isEmpty()) emit definitionChanged();
    evaluate();
}

void BaseView::reload() { load(); }

void BaseView::watch() {
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (m_source.isLocalFile() && QFileInfo::exists(m_source.toLocalFile()))
        m_watcher.addPath(m_source.toLocalFile());
}

void BaseView::schedule() { m_timer.start(); }

void BaseView::evaluate() {
    m_timer.stop();
    m_result = {};
    m_rows.clear();
    if (m_library && !m_library->rootPath().isEmpty() && m_loadError.isEmpty()) {
        BaseDefinition definition = m_definition;
        const int view = qBound(0, m_viewIndex, int(definition.views.size()) - 1);
        if (!m_sortColumn.isEmpty() && view >= 0)
            definition.views[view].sort = {{BaseDefinition::columnId(m_sortColumn), m_sortAscending}};
        m_result = m_engine.run(m_library->index(), definition, view, m_thisPath);
        for (const auto &row : std::as_const(m_result.rows))
            m_rows.append(QVariantMap{{"path", row.path}, {"url", QUrl::fromLocalFile(row.path)},
                                      {"values", row.values}, {"text", row.text},
                                      {"group", row.group}, {"groupText", row.groupText}});
    }
    emit resultChanged();
}

QVariantMap BaseView::setCell(const QString &path, const QString &column, const QVariant &value) {
    const auto failure = [](const QString &message) { return QVariantMap{{"ok", false}, {"error", message}}; };
    const QString id = BaseDefinition::columnId(column);
    if (!m_library) return failure(tr("Open a notes folder first."));
    if (!id.startsWith("note.")) return failure(tr("Only note properties can be edited here."));
    const QString key = id.mid(5);
    if (!m_library->index().notes.contains(path)) return failure(tr("This note is not in the notes folder."));

    // The text replaceInNote will check against: the editor's when the note is
    // open in a tab, otherwise the file's with BOM and CRLF set aside.
    QString text;
    Workspace *workspace = m_library->workspace();
    const int tab = workspace ? workspace->tabForPath(path) : -1;
    if (tab >= 0) {
        text = workspace->documentAt(tab)->currentDocumentText();
    } else {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return failure(tr("Could not read %1.").arg(path));
        QByteArray raw = file.readAll();
        if (raw.startsWith("\xef\xbb\xbf")) raw.remove(0, 3);
        text = QString::fromUtf8(raw).replace("\r\n", "\n");
    }

    const bool exists = MarkdownMetadata::parse(text).property(key) != nullptr;
    QString type = m_library->index().propertyType(key);
    // A key no note has yet takes its type from what was typed, as the
    // property editor would infer it, so 5 is a number rather than '5'.
    bool known = false;
    for (const auto &row : m_library->index().propertyKeys())
        known = known || !row.value("key").toString().compare(key, Qt::CaseInsensitive);
    if (!known && value.typeId() == QMetaType::QString) {
        MarkdownMetadata::Property probe{key, value.toString().trimmed(), 0};
        const QString text = value.toString().trimmed();
        bool number = false;
        text.toDouble(&number);
        if (text == "true" || text == "false") type = "checkbox";
        else if (number) type = "number";
        else type = NoteIndex::inferType(probe);
    } else if (!known && value.typeId() == QMetaType::Bool) {
        type = "checkbox";
    } else if (!known && (value.typeId() == QMetaType::QVariantList || value.typeId() == QMetaType::QStringList)) {
        type = "list";
    }
    QVariant converted = value;
    const bool list = type == "list" || type == "tags" || type == "aliases";
    bool empty = false;
    if (list) {
        QStringList items;
        const QStringList raw = value.typeId() == QMetaType::QString ? value.toString().split(',') : value.toStringList();
        for (const auto &item : raw)
            if (!item.trimmed().isEmpty()) items.append(item.trimmed());
        converted = items;
        empty = items.isEmpty();
    } else if (type == "checkbox") {
        converted = value.typeId() == QMetaType::QString ? value.toString().trimmed().toLower() == "true" : value.toBool();
    } else {
        converted = value.toString().trimmed();
        empty = converted.toString().isEmpty();
    }
    if (empty && !exists) return {{"ok", true}};

    FrontmatterWriter writer;
    const QVariantMap change = empty ? writer.change(text, key, QString(), type, converted)
                                     : writer.change(text, exists ? key : QString(), key, type, converted);
    if (change.contains("error")) return failure(change.value("error").toString());
    const int start = change.value("start").toInt(), end = change.value("end").toInt();
    const QVariantMap edit = m_library->replaceInNote(path, start, text.mid(start, end - start),
                                                      change.value("replacement").toString());
    if (!edit.value("ok").toBool()) return failure(edit.value("error").toString());
    return {{"ok", true}};
}

QVariantMap BaseView::saveSource(const QString &text) {
    if (!m_source.isLocalFile()) return {{"ok", false}, {"error", tr("This base has no file.")}};
    QSaveFile file(m_source.toLocalFile());
    if (!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0 || !file.commit())
        return {{"ok", false}, {"error", tr("Could not save %1.").arg(m_source.fileName())}};
    load();
    watch();
    return {{"ok", true}, {"error", error()}};
}

QString BaseView::starterDefinition() {
    return QStringLiteral(
        "# Which notes to show. A few examples:\n"
        "#   file.hasTag(\"book\")\n"
        "#   file.inFolder(\"Projects\")\n"
        "#   status != \"done\"\n"
        "filters:\n"
        "  and: []\n"
        "views:\n"
        "  - type: table\n"
        "    name: Table\n"
        "    sort:\n"
        "      - property: file.mtime\n"
        "        direction: DESC\n"
        "  - type: cards\n"
        "    name: Cards\n");
}

QString BaseView::createBase(const QString &folder, const QString &name) {
    const QString root = m_library ? m_library->rootPath() : QString();
    QString directory = folder;
    if (QDir::isRelativePath(directory)) {
        if (root.isEmpty()) return {};
        directory = QDir(root).absoluteFilePath(directory);
    }
    if (!root.isEmpty() && !NoteIndex::inside(root, QDir::cleanPath(directory))) return {};
    if (!QDir().mkpath(directory)) return {};
    QString stem = name.trimmed().isEmpty() ? tr("Untitled") : name.trimmed();
    if (stem.endsWith(".base", Qt::CaseInsensitive)) stem.chop(5);
    stem.remove(QRegularExpression(QStringLiteral("[/\\\\]")));
    if (stem.isEmpty()) stem = tr("Untitled");
    QString path = QDir(directory).absoluteFilePath(stem + ".base");
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = QDir(directory).absoluteFilePath(QStringLiteral("%1 %2.base").arg(stem).arg(n));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(starterDefinition().toUtf8()) < 0 || !file.commit())
        return {};
    return path;
}
