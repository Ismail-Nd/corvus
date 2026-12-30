#include "baseview.h"

#include "backend.h"
#include "baseyaml.h"
#include "frontmatterwriter.h"
#include "noteslibrary.h"
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

BaseView::BaseView(QObject *parent) : QObject(parent), m_definition(BaseDefinition::parse({})) {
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
    emit definitionChanged(); // viewSpec follows the chosen view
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

void BaseView::setDefinition(const QString &text) {
    if (!m_source.isEmpty() || text == m_text) return;
    m_text = text;
    m_loadError.clear();
    m_definition = BaseDefinition::parse(m_text);
    emit definitionChanged();
    applyViewName();
    schedule();
}

void BaseView::setViewName(const QString &name) {
    if (name == m_viewName) return;
    m_viewName = name;
    emit viewNameChanged();
    applyViewName();
}

void BaseView::applyViewName() {
    if (m_viewName.isEmpty()) return;
    for (int i = 0; i < m_definition.views.size(); ++i)
        if (!m_definition.views.at(i).name.compare(m_viewName, Qt::CaseInsensitive)) {
            setViewIndex(i);
            return;
        }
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
    if (changed) applyViewName();
    evaluate();
}

void BaseView::reload() { load(); }

void BaseView::watch() {
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (m_source.isLocalFile() && QFileInfo::exists(m_source.toLocalFile()))
        m_watcher.addPath(m_source.toLocalFile());
}

void BaseView::schedule() {
    if (!m_active) {
        m_stale = true;
        return;
    }
    m_timer.start();
}

void BaseView::setActive(bool active) {
    if (active == m_active) return;
    m_active = active;
    emit activeChanged();
    // Shown again: bring the results up to date before they are seen.
    if (m_active && m_stale) evaluate();
}

void BaseView::evaluate() {
    m_timer.stop();
    if (!m_active) {
        m_stale = true;
        return;
    }
    m_stale = false;
    m_result = {};
    m_rows.clear();
    if (m_library && !m_library->rootPath().isEmpty() && m_loadError.isEmpty()) {
        BaseDefinition definition = m_definition;
        const int view = qBound(0, m_viewIndex, int(definition.views.size()) - 1);
        if (!m_sortColumn.isEmpty() && view >= 0)
            definition.views[view].sort = {{BaseDefinition::columnId(m_sortColumn), m_sortAscending}};
        // `this` is the note showing the base, or else the .base file itself.
        const QString self = !m_thisPath.isEmpty() ? m_thisPath
            : m_source.isLocalFile() ? m_source.toLocalFile() : QString();
        m_result = m_engine.run(m_library->index(), definition, view, self);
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

namespace {
// How a column id is written in a .base file: note properties bare.
QString fileKey(const QString &id) { return id.startsWith("note.") ? id.mid(5) : id; }

bool blank(const QVariant &value) {
    if (!value.isValid() || value.isNull()) return true;
    switch (value.typeId()) {
    case QMetaType::QString: return value.toString().trimmed().isEmpty();
    case QMetaType::QVariantList:
    case QMetaType::QStringList: return value.toList().isEmpty();
    case QMetaType::QVariantMap: return value.toMap().isEmpty();
    case QMetaType::Double:
    case QMetaType::Int:
    case QMetaType::LongLong: return value.toDouble() == 0;
    default: return false;
    }
}
} // namespace

int BaseView::currentView() const {
    return qBound(0, m_viewIndex, int(m_definition.views.size()) - 1);
}

QVariantMap BaseView::viewSpec() const {
    if (m_definition.views.isEmpty()) return {};
    const BaseViewSpec &view = m_definition.views.at(currentView());
    QVariantList sort;
    for (const auto &[column, ascending] : view.sort)
        sort.append(QVariantMap{{"property", column}, {"direction", ascending ? "ASC" : "DESC"}});
    QVariantMap spec{{"name", view.name}, {"type", view.type}, {"order", view.order}, {"sort", sort},
                     {"groupBy", view.groupBy.isEmpty() ? QVariant()
                                 : QVariant(QVariantMap{{"property", view.groupBy},
                                                        {"direction", view.groupAscending ? "ASC" : "DESC"}})},
                     {"limit", view.limit}, {"image", view.image}, {"summaries", view.summaries}};
    // The filter list the UI can show: one level of and/or over expressions.
    QString mode = "and";
    QStringList items;
    bool editable = true;
    const QVariant filters = view.filters;
    if (filters.typeId() == QMetaType::QVariantMap) {
        const QVariantMap map = filters.toMap();
        if (map.size() == 1 && (map.contains("and") || map.contains("or"))) {
            mode = map.firstKey();
            for (const auto &item : map.first().toList()) {
                if (item.typeId() == QMetaType::QVariantMap || item.typeId() == QMetaType::QVariantList) editable = false;
                else items.append(item.toString());
            }
        } else if (!map.isEmpty()) editable = false;
    } else if (filters.typeId() == QMetaType::QVariantList) {
        editable = false;
    } else if (!filters.isNull() && !filters.toString().trimmed().isEmpty()) {
        items.append(filters.toString());
    }
    spec.insert("filterMode", mode);
    spec.insert("filterItems", editable ? items : QStringList());
    spec.insert("filtersEditable", editable);
    return spec;
}

QVariantList BaseView::formulas() const {
    QVariantList list;
    for (const auto &[name, expression] : m_definition.formulas)
        list.append(QVariantMap{{"name", name}, {"expression", expression}});
    return list;
}

QVariantList BaseView::availableColumns() const {
    QVariantList list;
    for (const char *field : {"name", "basename", "title", "path", "folder", "ext", "size", "ctime", "mtime", "tags", "links"}) {
        const QString id = QStringLiteral("file.") + QLatin1String(field);
        list.append(QVariantMap{{"id", id}, {"name", m_definition.displayName(id)}, {"group", "file"}});
    }
    if (m_library)
        for (const auto &row : m_library->index().propertyKeys()) {
            const QString id = "note." + row.value("key").toString();
            list.append(QVariantMap{{"id", id}, {"name", m_definition.displayName(id)}, {"group", "note"}});
        }
    for (const auto &[name, expression] : m_definition.formulas) {
        Q_UNUSED(expression)
        const QString id = "formula." + name;
        list.append(QVariantMap{{"id", id}, {"name", m_definition.displayName(id)}, {"group", "formula"}});
    }
    return list;
}

QVariantMap BaseView::writeRoot(const QVariantMap &root) {
    if (!m_source.isLocalFile())
        return {{"ok", false}, {"error", tr("Edit this base in its note.")}};
    if (!m_definition.error.isEmpty() || !m_loadError.isEmpty())
        return {{"ok", false}, {"error", tr("Fix the base in Source first.")}};
    return saveSource(BaseYaml::write(root));
}

QVariantMap BaseView::updateView(const QVariantMap &changes) {
    QVariantMap root = m_definition.root;
    QVariantList views = root.value("views").toList();
    const int index = currentView();
    while (views.size() <= index) views.append(QVariantMap{{"type", "table"}, {"name", m_definition.views.value(views.size()).name}});
    QVariantMap view = views.at(index).toMap();
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        const QString key = it.key();
        QVariant value = it.value();
        if (key == "order") {
            QVariantList order;
            for (const auto &column : value.toList()) order.append(fileKey(BaseDefinition::columnId(column.toString())));
            value = order;
        } else if (key == "sort") {
            QVariantList sort;
            for (const auto &entry : value.toList()) {
                const QVariantMap s = entry.toMap();
                if (s.value("property").toString().isEmpty()) continue;
                sort.append(QVariantMap{{"property", fileKey(BaseDefinition::columnId(s.value("property").toString()))},
                                        {"direction", s.value("direction").toString().toUpper() == "DESC" ? "DESC" : "ASC"}});
            }
            value = sort;
        } else if (key == "groupBy") {
            const QVariantMap g = value.toMap();
            value = g.value("property").toString().isEmpty() ? QVariant()
                : QVariant(QVariantMap{{"property", fileKey(BaseDefinition::columnId(g.value("property").toString()))},
                                       {"direction", g.value("direction").toString().toUpper() == "DESC" ? "DESC" : "ASC"}});
        } else if (key == "image") {
            value = value.toString().isEmpty() ? QVariant() : QVariant(fileKey(BaseDefinition::columnId(value.toString())));
        } else if (key == "summaries") {
            QVariantMap summaries;
            const QVariantMap given = value.toMap();
            for (auto s = given.cbegin(); s != given.cend(); ++s)
                if (!s.value().toString().isEmpty())
                    summaries.insert(fileKey(BaseDefinition::columnId(s.key())), s.value().toString());
            value = summaries;
        } else if (key == "type") {
            value = value.toString() == "cards" ? "cards" : "table";
        } else if (key == "limit") {
            value = qMax(0, value.toInt());
        } else if (key != "name") {
            return {{"ok", false}, {"error", tr("Unknown view setting %1").arg(key)}};
        }
        if (blank(value)) view.remove(key);
        else view.insert(key, value);
    }
    if (!view.contains("type")) view.insert("type", m_definition.views.value(index).type);
    views[index] = view;
    root.insert("views", views);
    // The saved sort replaces one picked from a header for the session.
    if (changes.contains("sort") && !m_sortColumn.isEmpty()) {
        m_sortColumn.clear();
        emit sortChanged();
    }
    return writeRoot(root);
}

QVariantMap BaseView::setViewFilters(const QString &mode, const QStringList &items) {
    QVariantMap root = m_definition.root;
    QVariantList views = root.value("views").toList();
    const int index = currentView();
    while (views.size() <= index) views.append(QVariantMap{{"type", "table"}, {"name", m_definition.views.value(views.size()).name}});
    QVariantMap view = views.at(index).toMap();
    QVariantList list;
    for (const auto &item : items)
        if (!item.trimmed().isEmpty()) list.append(item.trimmed());
    if (list.isEmpty()) view.remove("filters");
    else view.insert("filters", QVariantMap{{mode == "or" ? "or" : "and", list}});
    views[index] = view;
    root.insert("views", views);
    return writeRoot(root);
}

QVariantMap BaseView::addView(const QString &type, const QString &name) {
    QVariantMap root = m_definition.root;
    QVariantList views = root.value("views").toList();
    if (views.isEmpty())
        for (const auto &existing : m_definition.views)
            views.append(QVariantMap{{"type", existing.type}, {"name", existing.name}});
    const QString kind = type == "cards" ? "cards" : "table";
    QString title = name.trimmed().isEmpty() ? (kind == "cards" ? tr("Cards") : tr("Table")) : name.trimmed();
    views.append(QVariantMap{{"type", kind}, {"name", title}});
    root.insert("views", views);
    QVariantMap result = writeRoot(root);
    if (result.value("ok").toBool()) {
        result.insert("index", views.size() - 1);
        setViewIndex(int(views.size()) - 1);
    }
    return result;
}

QVariantMap BaseView::removeView(int index) {
    QVariantMap root = m_definition.root;
    QVariantList views = root.value("views").toList();
    if (index < 0 || index >= views.size()) return {{"ok", false}, {"error", tr("There is no such view.")}};
    if (views.size() == 1) return {{"ok", false}, {"error", tr("A base keeps at least one view.")}};
    views.removeAt(index);
    root.insert("views", views);
    const QVariantMap result = writeRoot(root);
    if (result.value("ok").toBool() && m_viewIndex >= views.size()) setViewIndex(int(views.size()) - 1);
    return result;
}

QVariantMap BaseView::renameView(int index, const QString &name) {
    QVariantMap root = m_definition.root;
    QVariantList views = root.value("views").toList();
    if (index < 0 || index >= views.size()) return {{"ok", false}, {"error", tr("There is no such view.")}};
    if (name.trimmed().isEmpty()) return {{"ok", false}, {"error", tr("Enter a name")}};
    QVariantMap view = views.at(index).toMap();
    view.insert("name", name.trimmed());
    views[index] = view;
    root.insert("views", views);
    return writeRoot(root);
}

QVariantMap BaseView::setFormula(const QString &oldName, const QString &name, const QString &expression) {
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z_$][A-Za-z0-9_$]*$"));
    const QString key = name.trimmed();
    if (!key.isEmpty() && !valid.match(key).hasMatch())
        return {{"ok", false}, {"error", tr("A formula name is letters, digits and _, starting with a letter.")}};
    QVariantMap root = m_definition.root;
    QVariantMap formulas = root.value("formulas").toMap();
    if (!key.isEmpty() && key != oldName && formulas.contains(key))
        return {{"ok", false}, {"error", tr("A formula with this name already exists.")}};
    if (!oldName.isEmpty()) formulas.remove(oldName);
    if (!key.isEmpty()) {
        if (expression.trimmed().isEmpty()) return {{"ok", false}, {"error", tr("Enter a formula")}};
        formulas.insert(key, expression.trimmed());
    }
    if (formulas.isEmpty()) root.remove("formulas");
    else root.insert("formulas", formulas);
    // A renamed formula keeps its place in every view.
    if (!oldName.isEmpty() && oldName != key) {
        const QString from = "formula." + oldName, to = key.isEmpty() ? QString() : "formula." + key;
        QVariantList views = root.value("views").toList();
        for (auto &item : views) {
            QVariantMap view = item.toMap();
            QVariantList order;
            for (const auto &column : view.value("order").toList()) {
                if (column.toString() != from) order.append(column);
                else if (!to.isEmpty()) order.append(to);
            }
            if (view.contains("order")) view.insert("order", order);
            item = view;
        }
        root.insert("views", views);
    }
    return writeRoot(root);
}

QVariantMap BaseView::setDisplayName(const QString &column, const QString &name) {
    QVariantMap root = m_definition.root;
    QVariantMap properties = root.value("properties").toMap();
    const QString id = BaseDefinition::columnId(column);
    // Either spelling may already be there; keep one.
    properties.remove(id);
    QVariantMap spec = properties.value(fileKey(id)).toMap();
    if (name.trimmed().isEmpty()) spec.remove("displayName");
    else spec.insert("displayName", name.trimmed());
    if (spec.isEmpty()) properties.remove(fileKey(id));
    else properties.insert(fileKey(id), spec);
    if (properties.isEmpty()) root.remove("properties");
    else root.insert("properties", properties);
    return writeRoot(root);
}
