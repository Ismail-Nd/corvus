#include "basequery.h"

#include "baseyaml.h"
#include "noteindex.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace {

// Helpers every expression can call, and the context each note runs in.
// Bare names read note properties through a proxy, so a property a note lacks
// is null rather than a ReferenceError.
const char *prelude = R"JS(
(function (g) {
  var params = { file: 1, note: 1, formula: 1, __s: 1 };
  var own = Object.prototype.hasOwnProperty;
  g.__if = function (c, a, b) { return c ? a : (b === undefined ? null : b); };
  g.today = function () { var d = new Date(); d.setHours(0, 0, 0, 0); return d; };
  g.now = function () { return new Date(); };
  g.date = function (v) {
    if (v instanceof Date) return v;
    if (v === null || v === undefined || v === "") return null;
    var m = /^(\d{4})-(\d{2})-(\d{2})(?:[T ](\d{2}):(\d{2})(?::(\d{2}))?)?$/.exec(String(v).trim());
    if (m) return new Date(+m[1], m[2] - 1, +m[3], +(m[4] || 0), +(m[5] || 0), +(m[6] || 0));
    var d = new Date(v);
    return isNaN(d.getTime()) ? null : d;
  };
  g.days = function (ms) { return ms === null || ms === undefined ? null : Math.floor(Number(ms) / 86400000); };
  g.number = function (v) {
    if (v instanceof Date) return v.getTime();
    if (v === null || v === undefined || v === "") return null;
    var n = Number(v);
    return isNaN(n) ? null : n;
  };
  g.list = function (v) { return v === null || v === undefined ? [] : Array.isArray(v) ? v : [v]; };
  g.link = function (v) { return v === null || v === undefined ? null : String(v).replace(/^\[\[|\]\]$/g, ""); };
  g.min = function () { return Math.min.apply(null, arguments); };
  g.max = function () { return Math.max.apply(null, arguments); };
  function def(proto, name, fn) { Object.defineProperty(proto, name, { value: fn, configurable: true, writable: true }); }
  def(String.prototype, "contains", function (s) { return this.indexOf(String(s)) >= 0; });
  def(String.prototype, "containsAny", function () { var t = this; return Array.prototype.some.call(arguments, function (s) { return t.indexOf(String(s)) >= 0; }); });
  def(String.prototype, "containsAll", function () { var t = this; return Array.prototype.every.call(arguments, function (s) { return t.indexOf(String(s)) >= 0; }); });
  def(String.prototype, "isEmpty", function () { return this.length === 0; });
  def(String.prototype, "lower", function () { return this.toLowerCase(); });
  def(String.prototype, "upper", function () { return this.toUpperCase(); });
  def(Array.prototype, "contains", function (v) { return this.some(function (x) { return x == v; }); });
  def(Array.prototype, "containsAny", function () { var a = this; return Array.prototype.some.call(arguments, function (v) { return a.contains(v); }); });
  def(Array.prototype, "containsAll", function () { var a = this; return Array.prototype.every.call(arguments, function (v) { return a.contains(v); }); });
  def(Array.prototype, "isEmpty", function () { return this.length === 0; });
  def(Date.prototype, "date", function () { var d = new Date(this.getTime()); d.setHours(0, 0, 0, 0); return d; });
  def(Date.prototype, "format", function (f) {
    var d = this, pad = function (n) { return (n < 10 ? "0" : "") + n; };
    return String(f || "YYYY-MM-DD").replace(/YYYY|MM|DD|HH|mm|ss/g, function (t) {
      return t === "YYYY" ? d.getFullYear() : t === "MM" ? pad(d.getMonth() + 1) : t === "DD" ? pad(d.getDate())
           : t === "HH" ? pad(d.getHours()) : t === "mm" ? pad(d.getMinutes()) : pad(d.getSeconds());
    });
  });
  var fileProto = {
    hasTag: function () {
      var tags = this.__tagPaths;
      return Array.prototype.some.call(arguments, function (t) {
        return tags.indexOf(String(t).replace(/^#/, "").toLowerCase()) >= 0;
      });
    },
    inFolder: function (f) {
      f = String(f).replace(/^\/+|\/+$/g, "");
      return f === "" || this.folder === f || this.folder.indexOf(f + "/") === 0;
    },
    toString: function () { return this.path; },
    hasLink: function (t) {
      if (t && typeof t === "object" && t.path !== undefined) t = t.path;
      t = String(t).replace(/^\[\[|\]\]$/g, "").replace(/\.md$/i, "").toLowerCase();
      return this.__linkKeys.indexOf(t) >= 0;
    },
    hasProperty: function (k) { return own.call(this.__props, k); }
  };
  // A note's objects, built once and kept while the note is unchanged.
  var scopeHandler = {
    has: function (t, k) { return typeof k === "string" && !own.call(params, k) && !(k in g); },
    get: function (t, k) { return typeof k !== "string" ? undefined : own.call(t, k) ? t[k] : null; }
  };
  g.__prepare = function (file, props, dates) {
    // Date properties arrive as text and become dates here; building them in
    // C++ looked up the time zone for every value.
    for (var i = 0; dates && i < dates.length; ++i) {
      var d = g.date(props[dates[i]]);
      if (d !== null) props[dates[i]] = d;
    }
    Object.setPrototypeOf(file, fileProto);
    Object.defineProperty(file, "__props", { value: props });
    return { file: file, note: props, scope: new Proxy(props, scopeHandler) };
  };
  // What one run evaluates a note in: its objects, and formulas computed at
  // most once each for this run.
  g.__context = function (prepared, formulas, self) {
    var file = prepared.file, props = prepared.note, scope = prepared.scope;
    var formula = {}, cache = {}, busy = {};
    var ctx = { file: file, note: props, formula: formula, scope: scope, self: self };
    Object.keys(formulas).forEach(function (name) {
      Object.defineProperty(formula, name, { enumerable: true, get: function () {
        if (own.call(cache, name)) return cache[name];
        if (busy[name]) return null;
        busy[name] = true;
        var v = null;
        try { v = formulas[name].call(ctx.self, file, props, formula, scope); } catch (e) { v = null; }
        busy[name] = false;
        cache[name] = v === undefined ? null : v;
        return cache[name];
      } });
    });
    return ctx;
  };
})(this)
)JS";

// `if` is a keyword in JavaScript, so if(c, a, b) becomes __if(c, a, b).
// Text inside quotes is left alone.
QString rewrite(const QString &expression) {
    QString out;
    QChar quote;
    static const QRegularExpression call(QStringLiteral("^if\\s*\\("));
    for (int i = 0; i < expression.size(); ++i) {
        const QChar c = expression.at(i);
        if (!quote.isNull()) {
            out += c;
            if (c == '\\' && i + 1 < expression.size()) out += expression.at(++i);
            else if (c == quote) quote = QChar();
            continue;
        }
        if (c == '"' || c == '\'' || c == '`') {
            quote = c;
            out += c;
            continue;
        }
        const bool boundary = i == 0 || !(expression.at(i - 1).isLetterOrNumber() || expression.at(i - 1) == '_'
                                          || expression.at(i - 1) == '.' || expression.at(i - 1) == '$');
        if (c == 'i' && boundary && call.match(expression.mid(i, 8)).hasMatch()) {
            out += "__if";
            i += 1;
            continue;
        }
        out += c;
    }
    return out;
}

QString quotedJs(const QString &text) {
    QString escaped = text;
    escaped.replace("\\", "\\\\").replace("\"", "\\\"").replace("\n", "\\n");
    return '"' + escaped + '"';
}

// The JavaScript that reads a column: file.name, note["status"], formula["age"].
QString accessor(const QString &column) {
    const int dot = column.indexOf('.');
    const QString prefix = column.left(dot), name = column.mid(dot + 1);
    if (prefix == "file") return "file[" + quotedJs(name) + "]";
    if (prefix == "formula") return "formula[" + quotedJs(name) + "]";
    return "note[" + quotedJs(name) + "]";
}

// A filter tree as one expression: strings are expressions, and/or join their
// items, not keeps notes matching none of them.
QString filterExpression(const QVariant &filters) {
    if (filters.typeId() == QMetaType::QVariantMap) {
        const QVariantMap map = filters.toMap();
        QStringList parts;
        for (auto it = map.cbegin(); it != map.cend(); ++it) {
            QStringList items;
            const QVariantList list = it.value().typeId() == QMetaType::QVariantList
                ? it.value().toList() : QVariantList{it.value()};
            for (const auto &item : list) {
                const QString e = filterExpression(item);
                if (!e.isEmpty()) items.append('(' + e + ')');
            }
            if (items.isEmpty()) continue;
            const QString key = it.key().toLower();
            if (key == "and") parts.append(items.join(" && "));
            else if (key == "or") parts.append('(' + items.join(" || ") + ')');
            else if (key == "not") parts.append("!(" + items.join(" || ") + ')');
        }
        return parts.join(" && ");
    }
    if (filters.typeId() == QMetaType::QVariantList) {
        QStringList items;
        for (const auto &item : filters.toList()) {
            const QString e = filterExpression(item);
            if (!e.isEmpty()) items.append('(' + e + ')');
        }
        return items.join(" && ");
    }
    if (filters.isNull()) return {};
    if (filters.typeId() == QMetaType::Bool) return filters.toBool() ? "true" : "false";
    return filters.toString().trimmed();
}

QVariant fromJs(const QJSValue &value) {
    if (value.isNull() || value.isUndefined()) return {};
    if (value.isDate()) return value.toDateTime();
    if (value.isBool()) return value.toBool();
    if (value.isNumber()) {
        const double n = value.toNumber();
        return qIsFinite(n) ? QVariant(n) : QVariant();
    }
    if (value.isString()) return value.toString();
    if (value.isArray()) {
        QVariantList list;
        const int length = value.property("length").toInt();
        for (int i = 0; i < length; ++i) list.append(fromJs(value.property(i)));
        return list;
    }
    if (value.isError()) return {};
    return value.toString();
}

bool isEmptyValue(const QVariant &v) {
    if (v.isNull() || !v.isValid()) return true;
    if (v.typeId() == QMetaType::QString) return v.toString().isEmpty();
    if (v.typeId() == QMetaType::QVariantList) return v.toList().isEmpty();
    return false;
}

QVariantMap viewMap(const QVariant &v) { return v.typeId() == QMetaType::QVariantMap ? v.toMap() : QVariantMap(); }

} // namespace

QString BaseDefinition::columnId(const QString &name) {
    const QString trimmed = name.trimmed();
    if (trimmed.startsWith("file.") || trimmed.startsWith("formula.") || trimmed.startsWith("note."))
        return trimmed;
    return "note." + trimmed;
}

QString BaseDefinition::displayName(const QString &column) const {
    const QString name = column.mid(column.indexOf('.') + 1);
    for (const QString &key : {column, name}) {
        const QVariantMap spec = viewMap(properties.value(key));
        const QString display = spec.value("displayName").toString();
        if (!display.isEmpty()) return display;
    }
    if (column.startsWith("file.")) {
        static const QHash<QString, QString> names{
            {"name", "Name"}, {"basename", "Name"}, {"title", "Title"}, {"path", "Path"},
            {"folder", "Folder"}, {"ext", "Extension"}, {"size", "Size"}, {"ctime", "Created"},
            {"mtime", "Modified"}, {"tags", "Tags"}, {"links", "Links"}};
        return names.value(name, name);
    }
    return name;
}

BaseDefinition BaseDefinition::parse(const QString &yaml) {
    BaseDefinition base;
    // Even a base that does not read has one view, so a view index is valid.
    const auto broken = [&base] {
        BaseViewSpec view;
        view.name = "Table";
        base.views.append(view);
        return base;
    };
    const QVariant root = BaseYaml::parse(yaml, &base.error);
    if (!base.error.isEmpty()) return broken();
    if (!root.isNull() && root.typeId() != QMetaType::QVariantMap) {
        base.error = QStringLiteral("A base is a map with filters, formulas and views");
        return broken();
    }
    const QVariantMap map = root.toMap();
    base.root = map;
    base.filters = map.value("filters");
    const QVariantMap formulas = viewMap(map.value("formulas"));
    for (auto it = formulas.cbegin(); it != formulas.cend(); ++it)
        base.formulas.append({it.key(), it.value().toString()});
    base.properties = viewMap(map.value("properties"));
    for (const auto &item : map.value("views").toList()) {
        const QVariantMap v = viewMap(item);
        BaseViewSpec view;
        view.type = v.value("type", "table").toString().toLower();
        if (view.type != "cards") view.type = "table";
        view.name = v.value("name").toString();
        view.filters = v.value("filters");
        for (const auto &column : v.value("order").toList())
            if (!column.toString().trimmed().isEmpty()) view.order.append(columnId(column.toString()));
        const QVariant sort = v.value("sort");
        for (const auto &entry : sort.typeId() == QMetaType::QVariantList ? sort.toList() : QVariantList{sort}) {
            const QVariantMap s = viewMap(entry);
            const QString property = s.isEmpty() ? entry.toString() : s.value("property").toString();
            if (property.trimmed().isEmpty()) continue;
            view.sort.append({columnId(property), s.value("direction", "ASC").toString().toUpper() != "DESC"});
        }
        const QVariant group = v.value("groupBy");
        const QVariantMap g = viewMap(group);
        const QString groupProperty = g.isEmpty() ? group.toString() : g.value("property").toString();
        if (!groupProperty.trimmed().isEmpty()) {
            view.groupBy = columnId(groupProperty);
            view.groupAscending = g.value("direction", "ASC").toString().toUpper() != "DESC";
        }
        view.limit = qMax(0, v.value("limit").toInt());
        const QString image = v.value("image").toString();
        if (!image.trimmed().isEmpty()) view.image = columnId(image);
        const QVariantMap summaries = viewMap(v.value("summaries"));
        for (auto it = summaries.cbegin(); it != summaries.cend(); ++it)
            if (!it.value().toString().isEmpty()) view.summaries.insert(columnId(it.key()), it.value().toString());
        if (view.name.isEmpty()) view.name = view.type == "cards" ? "Cards" : "Table";
        base.views.append(view);
    }
    if (base.views.isEmpty()) {
        BaseViewSpec view;
        view.name = "Table";
        base.views.append(view);
    }
    return base;
}

BaseEngine::BaseEngine() {
    const QJSValue result = m_engine.evaluate(QString::fromUtf8(prelude));
    if (result.isError()) qWarning("Bases prelude: %s", qPrintable(result.toString()));
    m_makeContext = m_engine.globalObject().property("__context");
    m_prepare = m_engine.globalObject().property("__prepare");
}

QJSValue BaseEngine::compile(const QString &expression, QString *error) {
    const QString source = expression.trimmed();
    if (source.isEmpty()) return {};
    if (auto it = m_compiled.constFind(source); it != m_compiled.constEnd()) return *it;
    if (m_compiled.size() > 512) m_compiled.clear();
    const QJSValue fn = m_engine.evaluate(
        "(function (file, note, formula, __s) { with (__s) { return (" + rewrite(source) + "\n); } })");
    if (fn.isError() || !fn.isCallable()) {
        if (error && error->isEmpty())
            *error = QStringLiteral("%1 in “%2”").arg(fn.toString(), source);
        return {};
    }
    m_compiled.insert(source, fn);
    return fn;
}

// Builds JavaScript values directly: much quicker than toScriptValue for
// the plain maps, lists, strings and dates a note gives.
QJSValue BaseEngine::toJs(const QVariant &value) {
    switch (value.typeId()) {
    case QMetaType::UnknownType: return QJSValue(QJSValue::NullValue);
    case QMetaType::QString: return QJSValue(value.toString());
    case QMetaType::Double:
    case QMetaType::Int:
    case QMetaType::LongLong: return QJSValue(value.toDouble());
    case QMetaType::Bool: return QJSValue(value.toBool());
    case QMetaType::QStringList: {
        const QStringList list = value.toStringList();
        QJSValue array = m_engine.newArray(uint(list.size()));
        for (int i = 0; i < list.size(); ++i) array.setProperty(quint32(i), list.at(i));
        return array;
    }
    case QMetaType::QVariantList: {
        const QVariantList list = value.toList();
        QJSValue array = m_engine.newArray(uint(list.size()));
        for (int i = 0; i < list.size(); ++i) array.setProperty(quint32(i), toJs(list.at(i)));
        return array;
    }
    case QMetaType::QVariantMap: {
        const QVariantMap map = value.toMap();
        QJSValue object = m_engine.newObject();
        for (auto it = map.cbegin(); it != map.cend(); ++it) object.setProperty(it.key(), toJs(it.value()));
        return object;
    }
    default: return m_engine.toScriptValue(value);
    }
}

BaseResult BaseEngine::run(const NoteIndex &index, const BaseDefinition &base, int viewNumber,
                           const QString &thisPath) {
    BaseResult result;
    if (!base.error.isEmpty()) {
        result.error = base.error;
        return result;
    }
    const BaseViewSpec view = base.views.value(qBound(0, viewNumber, int(base.views.size()) - 1));
    QString error;

    QJSValue formulas = m_engine.newObject();
    for (const auto &[name, expression] : base.formulas) {
        const QJSValue fn = compile(expression, &error);
        if (fn.isCallable()) formulas.setProperty(name, fn);
    }

    QStringList filterParts;
    for (const QVariant &f : {base.filters, view.filters}) {
        const QString e = filterExpression(f);
        if (!e.isEmpty()) filterParts.append('(' + e + ')');
    }
    const QJSValue filter = compile(filterParts.join(" && "), &error);
    if (!filterParts.isEmpty() && !filter.isCallable()) {
        result.error = error;
        return result;
    }

    // Columns: the view's order, or the name and the properties these notes use.
    QStringList columns = view.order;
    const bool automatic = columns.isEmpty();
    if (automatic) columns.append("file.name");

    QJSValue self = m_engine.newObject();
    // Notes keep their objects between runs while nothing they show changed:
    // the file, what its links reach, and the property types.
    QString types;
    for (const auto &row : index.propertyKeys())
        types += row.value("key").toString() + '\x1f' + row.value("type").toString() + '\x1e';
    // Deleted and renamed notes leave entries behind; start over now and then.
    if (index.root != m_cacheRoot || types != m_cacheTypes || m_notes.size() > 2 * index.notes.size() + 64) {
        m_notes.clear();
        m_cacheRoot = index.root;
        m_cacheTypes = types;
    }
    const auto makeContext = [&](const QString &path) {
        const IndexedNote &note = index.notes[path];
        const size_t stamp = qHashMulti(0, note.modified.toMSecsSinceEpoch(), note.size, note.title,
                                        note.resolved, note.relativePath);
        if (auto it = m_notes.constFind(path); it != m_notes.constEnd() && it->stamp == stamp)
            return m_makeContext.call({it->prepared, formulas, self});
        const QFileInfo info(note.path);
        QStringList linkKeys, links;
        for (int i = 0; i < note.metadata.links.size(); ++i) {
            const auto &link = note.metadata.links.at(i);
            if (link.target.isEmpty()) continue;
            links.append(link.target);
            QString key = link.target.toLower();
            if (key.endsWith(".md")) key.chop(3);
            linkKeys.append(key);
            const QString resolved = note.resolved.value(i);
            if (!resolved.isEmpty()) {
                QString relative = QDir(index.root).relativeFilePath(resolved).toLower();
                if (relative.endsWith(".md")) relative.chop(3);
                linkKeys.append(relative);
                linkKeys.append(QFileInfo(resolved).completeBaseName().toLower());
            }
        }
        const QVariantMap file{{"name", info.fileName()}, {"basename", info.completeBaseName()},
                               {"title", note.title}, {"path", note.relativePath}, {"folder", note.folder},
                               {"ext", info.suffix()}, {"size", double(note.size)},
                               {"ctime", note.created.isValid() ? QVariant(note.created) : QVariant()},
                               {"mtime", note.modified.isValid() ? QVariant(note.modified) : QVariant()},
                               {"tags", note.metadata.tags}, {"links", links},
                               {"__tagPaths", note.tagPaths}, {"__linkKeys", linkKeys}};
        QVariantMap props;
        QStringList dates;
        for (const auto &prop : note.metadata.properties) {
            const QString type = index.propertyType(prop.key);
            if ((type == "date" || type == "datetime") && prop.value.typeId() == QMetaType::QString)
                dates.append(prop.key);
            props.insert(prop.key, prop.value);
        }
        const QJSValue prepared = m_prepare.call({toJs(file), toJs(props), toJs(dates)});
        m_notes.insert(path, {stamp, prepared});
        return m_makeContext.call({prepared, formulas, self});
    };
    if (!thisPath.isEmpty() && index.notes.contains(thisPath)) {
        const QJSValue own = makeContext(thisPath);
        self.setProperty("file", own.property("file"));
        self.setProperty("note", own.property("note"));
        self.setProperty("formula", own.property("formula"));
    } else if (!thisPath.isEmpty()) {
        // A base on its own: `this` is the .base file, which has no
        // properties, tags or links.
        const QFileInfo info(thisPath);
        const QString relative = index.root.isEmpty() ? info.fileName() : QDir(index.root).relativeFilePath(thisPath);
        const QVariantMap file{{"name", info.fileName()}, {"basename", info.completeBaseName()},
                               {"title", info.completeBaseName()}, {"path", relative},
                               {"folder", relative.section('/', 0, -2)}, {"ext", info.suffix()},
                               {"size", double(info.size())}, {"tags", QStringList()}, {"links", QStringList()},
                               {"__tagPaths", QStringList()}, {"__linkKeys", QStringList()}};
        const QJSValue prepared = m_prepare.call({m_engine.toScriptValue(file), m_engine.newObject()});
        const QJSValue own = m_makeContext.call({prepared, formulas, self});
        self.setProperty("file", own.property("file"));
        self.setProperty("note", own.property("note"));
        self.setProperty("formula", own.property("formula"));
    }
    const auto call = [&](const QJSValue &fn, const QJSValue &ctx) {
        QJSValue value = fn.callWithInstance(self, {ctx.property("file"), ctx.property("note"),
                                                    ctx.property("formula"), ctx.property("scope")});
        if (value.isError()) {
            if (error.isEmpty()) error = value.toString();
            return QJSValue(QJSValue::NullValue);
        }
        return value;
    };

    struct Pending {
        QString path;
        QJSValue ctx;
    };
    QList<Pending> matched;
    QHash<QString, int> keyCounts;
    for (auto it = index.notes.cbegin(); it != index.notes.cend(); ++it) {
        const QJSValue ctx = makeContext(it.key());
        if (filter.isCallable() && !call(filter, ctx).toBool()) continue;
        matched.append({it.key(), ctx});
        if (automatic)
            for (const auto &prop : it.value().metadata.properties) ++keyCounts[prop.key];
    }
    if (automatic) {
        QStringList keys = keyCounts.keys();
        std::stable_sort(keys.begin(), keys.end(), [&](const QString &a, const QString &b) {
            return keyCounts.value(a) != keyCounts.value(b) ? keyCounts.value(a) > keyCounts.value(b)
                                                            : a.compare(b, Qt::CaseInsensitive) < 0;
        });
        for (const auto &key : keys.mid(0, 8)) columns.append("note." + key);
    }
    // Cards need their picture's value even when no column lists it.
    if (!view.image.isEmpty() && !columns.contains(view.image)) columns.append(view.image);

    QHash<QString, QJSValue> accessors;
    QStringList needed = columns;
    for (const auto &[column, ascending] : view.sort) { Q_UNUSED(ascending) needed.append(column); }
    if (!view.groupBy.isEmpty()) needed.append(view.groupBy);
    for (const auto &column : std::as_const(needed))
        if (!accessors.contains(column)) accessors.insert(column, compile(accessor(column), &error));

    for (const auto &column : std::as_const(columns)) {
        BaseResult::Column c;
        c.id = column;
        c.name = base.displayName(column);
        if (column.startsWith("note.")) {
            c.type = index.propertyType(column.mid(5));
            c.editable = true;
        }
        result.columns.append(c);
    }

    struct Sortable {
        BaseResult::Row row;
        QVariantList keys;
    };
    QList<Sortable> rows;
    rows.reserve(matched.size());
    for (const auto &m : std::as_const(matched)) {
        Sortable s;
        s.row.path = index.notes[m.path].path;
        for (const auto &column : std::as_const(columns)) {
            const QVariant value = fromJs(call(accessors.value(column), m.ctx));
            s.row.values.append(value);
            // A note's name reads without its .md, as everywhere else in Corvus.
            QString text = display(value);
            if (column == "file.name" && text.endsWith(".md", Qt::CaseInsensitive)) text.chop(3);
            s.row.text.append(text);
        }
        if (!view.groupBy.isEmpty()) {
            s.row.group = fromJs(call(accessors.value(view.groupBy), m.ctx));
            s.row.groupText = display(s.row.group);
        }
        for (const auto &[column, ascending] : view.sort) {
            Q_UNUSED(ascending)
            const int at = columns.indexOf(column);
            s.keys.append(at >= 0 ? s.row.values.at(at) : fromJs(call(accessors.value(column), m.ctx)));
        }
        rows.append(s);
    }
    const bool grouped = !view.groupBy.isEmpty();
    std::stable_sort(rows.begin(), rows.end(), [&](const Sortable &a, const Sortable &b) {
        if (grouped) {
            const int c = compare(a.row.group, b.row.group);
            if (c) {
                // Rows without a group value come last either way.
                if (isEmptyValue(a.row.group) || isEmptyValue(b.row.group)) return c < 0;
                return view.groupAscending ? c < 0 : c > 0;
            }
        }
        for (int i = 0; i < view.sort.size(); ++i) {
            const int c = compare(a.keys.at(i), b.keys.at(i));
            if (!c) continue;
            if (isEmptyValue(a.keys.at(i)) || isEmptyValue(b.keys.at(i))) return c < 0;
            return view.sort.at(i).second ? c < 0 : c > 0;
        }
        return false;
    });
    result.total = rows.size();
    // Summaries cover every row the filters keep, not only those within the limit.
    for (int i = 0; i < columns.size(); ++i) {
        const QString name = view.summaries.value(columns.at(i)).toString();
        if (name.isEmpty()) {
            result.summaries.append(QString());
            continue;
        }
        QVariantList values;
        values.reserve(rows.size());
        for (const auto &row : std::as_const(rows)) values.append(row.row.values.at(i));
        result.summaries.append(summarize(name, values));
    }
    const int keep = view.limit > 0 ? qMin(view.limit, int(rows.size())) : int(rows.size());
    for (int i = 0; i < keep; ++i) result.rows.append(rows.at(i).row);
    result.error = error;
    return result;
}

QString BaseEngine::display(const QVariant &value) {
    switch (value.typeId()) {
    case QMetaType::UnknownType: return {};
    case QMetaType::Bool: return value.toBool() ? "true" : "false";
    case QMetaType::Double: {
        const double n = value.toDouble();
        if (n == double(qint64(n)) && qAbs(n) < 1e15) return QString::number(qint64(n));
        QString text = QString::number(n, 'f', 2);
        while (text.endsWith('0')) text.chop(1);
        if (text.endsWith('.')) text.chop(1);
        return text;
    }
    case QMetaType::QDateTime: {
        const QDateTime when = value.toDateTime();
        return when.time() == QTime(0, 0) ? when.toString("yyyy-MM-dd") : when.toString("yyyy-MM-dd HH:mm");
    }
    case QMetaType::QVariantList:
    case QMetaType::QStringList: {
        QStringList parts;
        for (const auto &item : value.toList()) parts.append(display(item));
        return parts.join(", ");
    }
    default: return value.toString();
    }
}

// Empty values sort after everything, numbers and dates by value, text
// naturally and without case.
int BaseEngine::compare(const QVariant &a, const QVariant &b) {
    const bool ea = isEmptyValue(a), eb = isEmptyValue(b);
    if (ea || eb) return ea == eb ? 0 : ea ? 1 : -1;
    const auto numeric = [](const QVariant &v, double *out) {
        switch (v.typeId()) {
        case QMetaType::Double:
        case QMetaType::Int:
        case QMetaType::LongLong: *out = v.toDouble(); return true;
        case QMetaType::Bool: *out = v.toBool() ? 1 : 0; return true;
        case QMetaType::QDateTime: *out = double(v.toDateTime().toMSecsSinceEpoch()); return true;
        default: return false;
        }
    };
    double x = 0, y = 0;
    if (numeric(a, &x) && numeric(b, &y)) return x < y ? -1 : x > y ? 1 : 0;
    static QCollator collator = [] {
        QCollator c;
        c.setNumericMode(true);
        c.setCaseSensitivity(Qt::CaseInsensitive);
        return c;
    }();
    return collator.compare(display(a), display(b));
}

QStringList BaseEngine::summaryNames() {
    return {"Count", "Empty", "Filled", "Unique", "Sum", "Average", "Median", "Min", "Max",
            "Range", "Earliest", "Latest", "Checked", "Unchecked"};
}

QString BaseEngine::summarize(const QString &name, const QVariantList &values) {
    const QString kind = name.trimmed().toLower();
    int filled = 0;
    QSet<QString> unique;
    QList<double> numbers;
    QList<QDateTime> dates;
    int checked = 0, unchecked = 0;
    for (const auto &value : values) {
        if (isEmptyValue(value)) continue;
        ++filled;
        unique.insert(display(value));
        switch (value.typeId()) {
        case QMetaType::Double:
        case QMetaType::Int:
        case QMetaType::LongLong: numbers.append(value.toDouble()); break;
        case QMetaType::QDateTime: dates.append(value.toDateTime()); break;
        case QMetaType::Bool: (value.toBool() ? checked : unchecked)++; break;
        case QMetaType::QString: {
            bool ok = false;
            const double n = value.toString().toDouble(&ok);
            if (ok) numbers.append(n);
            break;
        }
        default: break;
        }
    }
    if (kind == "count" || kind == "filled") return QString::number(filled);
    if (kind == "empty") return QString::number(values.size() - filled);
    if (kind == "unique") return QString::number(unique.size());
    if (kind == "checked") return QString::number(checked);
    if (kind == "unchecked") return QString::number(unchecked + int(values.size()) - filled);
    if (kind == "earliest" || kind == "latest") {
        if (dates.isEmpty()) return {};
        const auto [low, high] = std::minmax_element(dates.cbegin(), dates.cend());
        return display(kind == "earliest" ? *low : *high);
    }
    if (numbers.isEmpty()) return kind == "sum" ? QStringLiteral("0") : QString();
    std::sort(numbers.begin(), numbers.end());
    double sum = 0;
    for (double n : std::as_const(numbers)) sum += n;
    if (kind == "sum") return display(sum);
    if (kind == "average") return display(sum / numbers.size());
    if (kind == "min") return display(numbers.first());
    if (kind == "max") return display(numbers.last());
    if (kind == "range") return display(numbers.last() - numbers.first());
    if (kind == "median") {
        const int n = numbers.size();
        return display(n % 2 ? numbers.at(n / 2) : (numbers.at(n / 2 - 1) + numbers.at(n / 2)) / 2);
    }
    return {};
}
