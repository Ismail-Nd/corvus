#include "boarditem.h"
#include "noteindex.h"

#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLineF>
#include <QPainter>
#include <QSaveFile>
#include <QTextLayout>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace {
using Element = BoardItem::Element;

// The file is a picture on light paper, so it reads the same in any program
// and in print. On screen the board wears the theme's own colours instead.
const QStringList paperInks{"#1b1928", "#d6453d", "#b57a00", "#2e8b57", "#2f6fde", "#7a4fd6"};
constexpr double strokes[] = {2, 3.5, 6};
constexpr double letters[] = {16, 22, 32};
constexpr double margin = 24, gap = 6;

// Every board on screen, so one that is saved refreshes where it is shown.
QList<BoardItem *> &boards() {
    static QList<BoardItem *> list;
    return list;
}

QFont face(const QString &family, int weight) {
    QFont font(family);
    font.setPixelSize(int(letters[weight]));
    return font;
}

bool isLine(const Element &e) { return e.type == "line" || e.type == "arrow"; }
bool isShape(const Element &e) { return e.type == "rect" || e.type == "ellipse" || e.type == "diamond"; }

QStringList wrapped(const QString &text, const QFont &font, double width) {
    QStringList out;
    for (const auto &paragraph : text.split('\n')) {
        if (width <= 0 || paragraph.isEmpty()) {
            out << paragraph;
            continue;
        }
        QTextLayout layout(paragraph, font);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(width);
            out << paragraph.mid(line.textStart(), line.textLength()).trimmed();
        }
        layout.endLayout();
    }
    return out;
}

double labelWidth(const Element &e) {
    const double width = std::abs(e.b.x() - e.a.x());
    return std::max(24.0, width * (e.type == "diamond" ? .55 : e.type == "ellipse" ? .72 : 1) - 16);
}

QSizeF textSize(const Element &e, const QString &family) {
    const QFontMetricsF metrics(face(family, e.weight));
    double width = 8;
    const auto lines = e.text.split('\n');
    for (const auto &line : lines) width = std::max(width, metrics.horizontalAdvance(line));
    return {width, metrics.lineSpacing() * lines.size()};
}

QPainterPath outline(const Element &e) {
    QPainterPath path;
    const QRectF r = QRectF(e.a, e.b).normalized();
    if (e.type == "pen") {
        if (e.points.isEmpty()) return path;
        path.moveTo(e.points.first());
        if (e.points.size() == 1) path.lineTo(e.points.first() + QPointF(.01, 0));
        for (int i = 1; i + 1 < e.points.size(); ++i)
            path.quadTo(e.points[i], (e.points[i] + e.points[i + 1]) / 2);
        if (e.points.size() > 1) path.lineTo(e.points.last());
    } else if (isLine(e)) {
        path.moveTo(e.a);
        path.lineTo(e.b);
        const QLineF line(e.b, e.a);
        if (e.type == "arrow" && line.length() > 1) {
            const double size = std::min(line.length() * .5, 10 + strokes[e.weight] * 2);
            for (const double turn : {-28.0, 28.0}) {
                QLineF wing = line;
                wing.setLength(size);
                wing.setAngle(line.angle() + turn);
                path.moveTo(e.b);
                path.lineTo(wing.p2());
            }
        }
    } else if (e.type == "rect") {
        const double radius = std::min({12.0, r.width() / 4, r.height() / 4});
        path.addRoundedRect(r, radius, radius);
    } else if (e.type == "ellipse") {
        path.addEllipse(r);
    } else if (e.type == "diamond") {
        path.moveTo(r.center().x(), r.top());
        path.lineTo(r.right(), r.center().y());
        path.lineTo(r.center().x(), r.bottom());
        path.lineTo(r.left(), r.center().y());
        path.closeSubpath();
    }
    return path;
}

QString number(double n) { return QString::number(n, 'f', 2); }

QString pathData(const QPainterPath &path) {
    QString d;
    for (int i = 0; i < path.elementCount(); ++i) {
        const auto e = path.elementAt(i);
        if (e.type == QPainterPath::MoveToElement) d += 'M';
        else if (e.type == QPainterPath::LineToElement) d += 'L';
        else if (e.type == QPainterPath::CurveToElement) d += 'C';
        else d += ' ';
        d += number(e.x) + ' ' + number(e.y);
    }
    return d;
}

// Where a line leaving the shape's middle for `other` crosses its edge.
QPointF edge(const Element &shape, const QRectF &r, const QPointF &other) {
    const QPointF middle = r.center(), d = other - middle;
    const double w = std::max(1.0, r.width() / 2), h = std::max(1.0, r.height() / 2);
    const double x = std::abs(d.x()) / w, y = std::abs(d.y()) / h;
    const double reach = shape.type == "ellipse" ? std::hypot(x, y) : shape.type == "diamond" ? x + y : std::max(x, y);
    if (reach <= 1) return middle;
    return middle + d * std::min(1.0, 1 / reach + gap / std::hypot(d.x(), d.y()));
}

QJsonObject write(const Element &e) {
    const auto n = [](double v) { return std::round(v * 100) / 100; };
    QJsonObject o{{"id", e.id}, {"type", e.type}, {"ink", e.ink}, {"weight", e.weight}};
    if (e.type == "pen") {
        QJsonArray points;
        for (const auto &p : e.points) { points.append(n(p.x())); points.append(n(p.y())); }
        o["points"] = points;
    } else {
        o["box"] = QJsonArray{n(e.a.x()), n(e.a.y()), n(e.b.x()), n(e.b.y())};
    }
    if (!e.text.isEmpty()) o["text"] = e.text;
    if (e.fill) o["fill"] = true;
    if (e.from) o["from"] = e.from;
    if (e.to) o["to"] = e.to;
    return o;
}

bool read(const QJsonObject &o, Element &e) {
    static const QSet<QString> types{"pen", "line", "arrow", "rect", "ellipse", "diamond", "text"};
    e.id = o["id"].toInt();
    e.type = o["type"].toString();
    if (e.id <= 0 || !types.contains(e.type)) return false;
    e.ink = qBound(0, o["ink"].toInt(), int(paperInks.size()) - 1);
    e.weight = qBound(0, o["weight"].toInt(1), 2);
    e.text = o["text"].toString();
    e.fill = o["fill"].toBool();
    e.from = o["from"].toInt();
    e.to = o["to"].toInt();
    const auto points = o["points"].toArray(), box = o["box"].toArray();
    if (e.type == "pen") {
        for (int i = 0; i + 1 < points.size(); i += 2)
            e.points << QPointF(points[i].toDouble(), points[i + 1].toDouble());
        return !e.points.isEmpty();
    }
    if (box.size() != 4) return false;
    e.a = {box[0].toDouble(), box[1].toDouble()};
    e.b = {box[2].toDouble(), box[3].toDouble()};
    return true;
}

QList<Element> &clipboard() {
    static QList<Element> items;
    return items;
}
}

BoardItem::BoardItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    boards().append(this);
    m_saver.setSingleShot(true);
    m_saver.setInterval(500);
    connect(&m_saver, &QTimer::timeout, this, &BoardItem::save);
    connect(this, &BoardItem::inksChanged, this, [this] { settle(); update(); });
}

BoardItem::~BoardItem() {
    boards().removeOne(this);
    save();
}

QString BoardItem::locate(const QString &target, const QUrl &note, const QString &root, const QString &folder) {
    const QString path = note.toLocalFile();
    if (path.isEmpty() && root.isEmpty()) return {};
    const QString dir = path.isEmpty() ? root : QFileInfo(path).absolutePath();
    const QString vault = root.isEmpty() ? dir : root;
    for (const auto &base : {dir, vault, QDir(vault).filePath(folder)}) {
        const QFileInfo info(QDir(base), target);
        const auto canonical = info.canonicalFilePath();
        if (info.isFile() && NoteIndex::inside(vault, canonical)) return canonical;
    }
    return {};
}

QString BoardItem::create(const QString &root, const QString &folder, const QString &name) {
    if (root.isEmpty() || !QFileInfo(root).isDir() || QDir::isAbsolutePath(folder)) return {};
    QDir dir(root);
    for (const auto &part : folder.split('/', Qt::SkipEmptyParts))
        if (part == ".." || QFileInfo(dir.filePath(part)).isSymLink()
            || (!dir.exists(part) && !dir.mkdir(part)) || !dir.cd(part)
            || !NoteIndex::inside(root, dir.canonicalPath())) return {};
    for (int i = 1; i < 1000; ++i) {
        const QString file = name + (i > 1 ? " " + QString::number(i) : QString()) + ".board.svg";
        QFile out(dir.filePath(file));
        if (out.exists()) continue;
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return {};
        const auto data = BoardItem().svg();
        if (out.write(data) == data.size() && out.flush()) return file;
        out.remove();
        return {};
    }
    return {};
}

void BoardItem::setEditable(bool on) {
    if (m_editable == on) return;
    m_editable = on;
    setAcceptedMouseButtons(on ? Qt::LeftButton | Qt::MiddleButton : Qt::NoButton);
    setAcceptHoverEvents(on);
    updateCursor({});
    emit editableChanged();
    update();
}

void BoardItem::setPath(const QString &path) {
    if (m_path == path) return;
    save();
    m_path = path;
    m_undo.clear();
    m_redo.clear();
    m_fitted = false;
    load();
    emit pathChanged();
}

void BoardItem::load() {
    QList<Element> items;
    m_problem.clear();
    QFile file(m_path);
    if (m_path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        m_problem = QStringLiteral("missing");
    } else {
        // Refuse anything that isn't ours: saving over it would lose it.
        m_problem = QStringLiteral("damaged");
        QXmlStreamReader xml(&file);
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("metadata")
                || xml.attributes().value("id") != QLatin1String("corvus-board")) continue;
            QJsonParseError error;
            const auto board = QJsonDocument::fromJson(xml.readElementText().toUtf8(), &error).object();
            if (error.error || xml.hasError() || board["version"].toInt() != 1 || !board["items"].isArray()) break;
            m_problem.clear();
            for (const auto &value : board["items"].toArray()) {
                Element e;
                if (!read(value.toObject(), e)) { m_problem = QStringLiteral("damaged"); break; }
                items << e;
            }
            break;
        }
    }
    m_items = m_problem.isEmpty() ? items : QList<Element>();
    m_next = 1;
    for (const auto &e : std::as_const(m_items)) m_next = std::max(m_next, e.id + 1);
    m_dirty = false;
    m_mode = Idle;
    m_editing = -1;
    settle();
    select({});
    if (!m_editable || !m_fitted) fit();
    emit changed();
    update();
}

bool BoardItem::save() {
    m_saver.stop();
    if (!m_dirty || m_path.isEmpty() || !m_problem.isEmpty()) return true;
    QSaveFile file(m_path);
    const auto data = svg();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        emit saveFailed();
        return false;
    }
    m_dirty = false;
    for (auto *other : std::as_const(boards()))
        if (other != this && other->m_path == m_path && !other->m_dirty && other->m_mode == Idle) other->load();
    return true;
}

QByteArray BoardItem::svg() const {
    const QRectF area = m_items.isEmpty() ? QRectF(0, 0, 640, 320) : bounds();
    QByteArray out;
    QXmlStreamWriter xml(&out);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeStartElement("svg");
    xml.writeDefaultNamespace("http://www.w3.org/2000/svg");
    xml.writeAttribute("width", number(area.width()));
    xml.writeAttribute("height", number(area.height()));
    xml.writeAttribute("viewBox", QStringList{number(area.x()), number(area.y()), number(area.width()), number(area.height())}.join(' '));
    QJsonArray items;
    for (const auto &e : m_items) items.append(write(e));
    xml.writeStartElement("metadata");
    xml.writeAttribute("id", "corvus-board");
    xml.writeCharacters(QString::fromUtf8(QJsonDocument(QJsonObject{{"version", 1}, {"items", items}}).toJson(QJsonDocument::Compact)));
    xml.writeEndElement();
    xml.writeEmptyElement("rect");
    xml.writeAttribute("x", number(area.x()));
    xml.writeAttribute("y", number(area.y()));
    xml.writeAttribute("width", number(area.width()));
    xml.writeAttribute("height", number(area.height()));
    xml.writeAttribute("fill", "#ffffff");
    for (const auto &e : m_items) {
        const QString ink = paperInks[e.ink];
        if (e.type != "text") {
            xml.writeEmptyElement("path");
            xml.writeAttribute("d", pathData(outline(e)) + (isShape(e) ? "Z" : ""));
            xml.writeAttribute("fill", e.fill && isShape(e) ? ink : "none");
            if (e.fill && isShape(e)) xml.writeAttribute("fill-opacity", "0.16");
            xml.writeAttribute("stroke", ink);
            xml.writeAttribute("stroke-width", number(strokes[e.weight]));
            xml.writeAttribute("stroke-linecap", "round");
            xml.writeAttribute("stroke-linejoin", "round");
        }
        if (e.text.isEmpty()) continue;
        const auto font = face("sans-serif", e.weight);
        const QFontMetricsF metrics(font);
        const bool centered = e.type != "text";
        const auto lines = wrapped(e.text, font, centered ? labelWidth(e) : 0);
        const QRectF r = box(e);
        double y = centered ? r.center().y() - metrics.lineSpacing() * lines.size() / 2 : r.top();
        for (const auto &line : lines) {
            xml.writeStartElement("text");
            xml.writeAttribute("x", number(centered ? r.center().x() : r.left()));
            xml.writeAttribute("y", number(y + metrics.ascent()));
            xml.writeAttribute("font-family", "sans-serif");
            xml.writeAttribute("font-size", number(letters[e.weight]));
            xml.writeAttribute("fill", ink);
            if (centered) xml.writeAttribute("text-anchor", "middle");
            xml.writeCharacters(line);
            xml.writeEndElement();
            y += metrics.lineSpacing();
        }
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    return out;
}

QRectF BoardItem::box(const Element &e) const {
    if (e.type == "pen") return QPolygonF(e.points).boundingRect();
    if (e.type == "text") return {e.a, textSize(e, m_family)};
    return QRectF(e.a, e.b).normalized();
}

QRectF BoardItem::bounds() const {
    QRectF all;
    for (const auto &e : m_items) {
        // A straight line has an empty box, which united() would skip.
        const double pad = strokes[e.weight] / 2 + 1 + (e.type == "arrow" ? 8 : 0);
        all = all.united(box(e).adjusted(-pad, -pad, pad, pad));
    }
    return all.adjusted(-margin, -margin, margin, margin);
}

QColor BoardItem::color(int ink) const {
    const auto c = m_inks.value(ink).value<QColor>();
    return c.isValid() ? c : QColor(paperInks[ink]);
}

void BoardItem::setInks(const QVariantList &inks) {
    if (m_inks == inks) return;
    m_inks = inks;
    emit inksChanged();
}

int BoardItem::indexOf(int id) const {
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items[i].id == id) return i;
    return -1;
}

int BoardItem::hit(const QPointF &p) const {
    const double reach = 7 / m_zoom;
    int inside = 0;
    double smallest = 0;
    for (auto it = m_items.crbegin(); it != m_items.crend(); ++it) {
        const auto r = box(*it).adjusted(-reach, -reach, reach, reach);
        if (!r.contains(p)) continue;
        if (it->type == "text") return it->id;
        QPainterPathStroker stroker;
        stroker.setWidth(strokes[it->weight] + reach * 2);
        const auto path = outline(*it);
        if (stroker.createStroke(path).contains(p) || (it->fill && path.contains(p))) return it->id;
        // The hollow middle of a shape counts too, but never hides what is in it.
        const double area = r.width() * r.height();
        if (isShape(*it) && path.contains(p) && (!inside || area < smallest)) {
            inside = it->id;
            smallest = area;
        }
    }
    return inside;
}

int BoardItem::shapeAt(const QPointF &p, int except) const {
    int found = 0;
    double smallest = 0;
    for (const auto &e : m_items) {
        if (e.id == except || !(isShape(e) || e.type == "text")) continue;
        const auto r = box(e).adjusted(-8, -8, 8, 8);
        const double area = r.width() * r.height();
        if (r.contains(p) && (!found || area <= smallest)) {
            found = e.id;
            smallest = area;
        }
    }
    return found;
}

// Lines that hold on to a shape follow it.
void BoardItem::settle() {
    for (auto &e : m_items) {
        if (!isLine(e) || (!e.from && !e.to)) continue;
        const int from = e.from ? indexOf(e.from) : -1, to = e.to ? indexOf(e.to) : -1;
        if (from < 0) e.from = 0;
        if (to < 0) e.to = 0;
        const QRectF first = from < 0 ? QRectF() : box(m_items[from]);
        const QRectF last = to < 0 ? QRectF() : box(m_items[to]);
        const QPointF start = from < 0 ? e.a : first.center(), end = to < 0 ? e.b : last.center();
        if (from >= 0) e.a = edge(m_items[from], first, end);
        if (to >= 0) e.b = edge(m_items[to], last, start);
    }
}

void BoardItem::touch() {
    m_dirty = true;
    if (!m_path.isEmpty()) m_saver.start();
    settle();
    emit changed();
    update();
}

void BoardItem::push(const QList<Element> &before) {
    m_undo.append(before);
    if (m_undo.size() > 200) m_undo.removeFirst();
    m_redo.clear();
    touch();
}

void BoardItem::undo() {
    if (m_undo.isEmpty() || m_mode != Idle) return;
    m_redo.append(m_items);
    m_items = m_undo.takeLast();
    select({});
    touch();
}

void BoardItem::redo() {
    if (m_redo.isEmpty() || m_mode != Idle) return;
    m_undo.append(m_items);
    m_items = m_redo.takeLast();
    select({});
    touch();
}

void BoardItem::select(const QSet<int> &ids) {
    if (m_selection == ids) return;
    m_selection = ids;
    // The style buttons show what is picked.
    if (ids.size() == 1) {
        const auto &e = m_items[indexOf(*ids.begin())];
        m_ink = e.ink;
        m_weight = e.weight;
        m_filled = e.fill;
        emit styleChanged();
    }
    emit selectionChanged();
    update();
}

void BoardItem::setTool(const QString &tool) {
    if (m_tool == tool) return;
    m_tool = tool;
    if (tool != "select") select({});
    updateCursor({});
    emit toolChanged();
}

void BoardItem::restyle(const std::function<void(Element &)> &change) {
    emit styleChanged();
    if (m_selection.isEmpty()) return;
    const auto before = m_items;
    for (auto &e : m_items)
        if (m_selection.contains(e.id)) change(e);
    push(before);
}

void BoardItem::setInk(int ink) {
    if (ink < 0 || ink >= paperInks.size() || ink == m_ink) return;
    m_ink = ink;
    restyle([ink](Element &e) { e.ink = ink; });
}

void BoardItem::setWeight(int weight) {
    if (weight < 0 || weight > 2 || weight == m_weight) return;
    m_weight = weight;
    restyle([weight](Element &e) { e.weight = weight; });
}

void BoardItem::setFilled(bool filled) {
    if (filled == m_filled) return;
    m_filled = filled;
    restyle([filled](Element &e) { if (isShape(e)) e.fill = filled; });
}

void BoardItem::erase(const QSet<int> &ids) {
    m_items.removeIf([&](const Element &e) { return ids.contains(e.id); });
    select(QSet<int>(m_selection).subtract(ids));
}

void BoardItem::removeSelection() {
    if (m_selection.isEmpty()) return;
    const auto before = m_items;
    erase(m_selection);
    push(before);
}

QList<Element> BoardItem::chosen() const {
    QList<Element> out;
    for (const auto &e : m_items)
        if (m_selection.contains(e.id)) out << e;
    return out;
}

void BoardItem::insert(QList<Element> items) {
    if (items.isEmpty()) return;
    const auto before = m_items;
    QHash<int, int> ids;
    for (auto &e : items) {
        ids[e.id] = m_next;
        e.id = m_next++;
    }
    QSet<int> added;
    for (auto &e : items) {
        e.from = ids.value(e.from);
        e.to = ids.value(e.to);
        e.a += QPointF(24, 24);
        e.b += QPointF(24, 24);
        for (auto &p : e.points) p += QPointF(24, 24);
        added << e.id;
    }
    m_items += items;
    setTool("select");
    select(added);
    push(before);
}

void BoardItem::duplicate() { insert(chosen()); }

void BoardItem::fit() {
    if (width() <= 0 || height() <= 0) return;
    m_fitted = true;
    if (m_items.isEmpty()) {
        m_zoom = 1;
        m_offset = {-width() / 2, -height() / 2};
    } else {
        const auto area = bounds();
        m_zoom = qBound(.05, std::min({1.0, width() / area.width(), height() / area.height()}), 1.0);
        m_offset = area.center() - QPointF(width(), height()) / (2 * m_zoom);
    }
    emit viewChanged();
    update();
}

void BoardItem::zoomAt(double factor, const QPointF &point) {
    const auto held = toBoard(point);
    m_zoom = qBound(.1, m_zoom * factor, 8.0);
    m_offset = held - point / m_zoom;
    emit viewChanged();
    update();
}

void BoardItem::geometryChange(const QRectF &now, const QRectF &old) {
    QQuickPaintedItem::geometryChange(now, old);
    if (now.size() != old.size() && (!m_editable || !m_fitted)) fit();
}

QList<QPointF> BoardItem::handles() const {
    if (m_selection.size() != 1) return {};
    const auto &e = m_items[indexOf(*m_selection.begin())];
    if (e.type == "text") return {};
    if (isLine(e)) return {toView(e.a), toView(e.b)};
    const auto r = box(e);
    const QPointF pad(6, 6), other(6, -6);
    return {toView(r.topLeft()) - pad, toView(r.topRight()) + other,
            toView(r.bottomRight()) + pad, toView(r.bottomLeft()) - other};
}

int BoardItem::handleAt(const QPointF &view) const {
    const auto points = handles();
    for (int i = 0; i < points.size(); ++i)
        if (QLineF(points[i], view).length() <= 9) return i;
    return -1;
}

void BoardItem::updateCursor(const QPointF &view) {
    if (!m_editable) { unsetCursor(); return; }
    if (m_mode == Panning) setCursor(Qt::ClosedHandCursor);
    else if (m_space) setCursor(Qt::OpenHandCursor);
    else if (m_tool == "text") setCursor(Qt::IBeamCursor);
    else if (m_tool == "eraser") setCursor(Qt::PointingHandCursor);
    else if (m_tool != "select") setCursor(Qt::CrossCursor);
    else if (const int handle = handleAt(view); handle >= 0)
        setCursor(handles().size() == 2 ? Qt::SizeAllCursor : handle % 2 ? Qt::SizeBDiagCursor : Qt::SizeFDiagCursor);
    else setCursor(hit(toBoard(view)) ? Qt::SizeAllCursor : Qt::ArrowCursor);
}

void BoardItem::move(const QPointF &by) {
    for (auto &e : m_items) {
        if (!m_selection.contains(e.id)) continue;
        // Dragged away on its own, a line lets go of what it held.
        if (!m_selection.contains(e.from)) e.from = 0;
        if (!m_selection.contains(e.to)) e.to = 0;
        e.a += by;
        e.b += by;
        for (auto &p : e.points) p += by;
    }
}

void BoardItem::erase(const QPointF &p) {
    if (const int id = hit(p)) {
        erase(QSet<int>{id});
        m_moved = true;
        settle();
        update();
    }
}

void BoardItem::mousePressEvent(QMouseEvent *event) {
    event->accept();
    forceActiveFocus();
    if (!m_problem.isEmpty() || m_mode != Idle) return;
    setKeepMouseGrab(true);
    m_press = m_last = event->position();
    m_before = m_base = m_items;
    m_moved = false;
    const auto p = toBoard(m_press);
    if (event->button() == Qt::MiddleButton || m_space) {
        m_mode = Panning;
    } else if (m_tool == "text") {
        const int id = hit(p);
        const int at = indexOf(id);
        requestText(at >= 0 && (isShape(m_items[at]) || m_items[at].type == "text") ? id : 0, p);
    } else if (m_tool == "eraser") {
        m_mode = Erasing;
        erase(p);
    } else if (m_tool == "select") {
        m_handle = handleAt(m_press);
        const int id = hit(p);
        const bool add = event->modifiers() & Qt::ShiftModifier;
        if (m_handle >= 0) {
            m_mode = Resizing;
        } else if (id) {
            auto ids = m_selection;
            if (add && ids.contains(id)) ids.remove(id);
            else if (!ids.contains(id)) { if (!add) ids.clear(); ids << id; }
            select(ids);
            m_mode = Moving;
        } else {
            if (!add) select({});
            m_selectionBefore = m_selection;
            m_mode = Marquee;
        }
    } else {
        Element e;
        e.id = m_next++;
        e.type = m_tool;
        e.a = e.b = p;
        e.ink = m_ink;
        e.weight = m_weight;
        e.fill = m_filled && isShape(e);
        if (e.type == "pen") e.points << p;
        if (isLine(e)) e.from = shapeAt(p, e.id);
        m_items << e;
        m_mode = Drawing;
        m_moved = e.type == "pen";
    }
    updateCursor(m_press);
    update();
}

void BoardItem::mouseMoveEvent(QMouseEvent *event) {
    event->accept();
    const auto view = event->position();
    auto p = toBoard(view);
    const auto start = toBoard(m_press);
    const bool shift = event->modifiers() & Qt::ShiftModifier;
    if (m_mode == Panning) {
        m_offset -= (view - m_last) / m_zoom;
        emit viewChanged();
    } else if (m_mode == Erasing) {
        // Walk the way there, so a quick sweep skips nothing.
        const QLineF way(toBoard(m_last), p);
        const int steps = std::max(1, int(way.length() * m_zoom / 5));
        for (int i = 1; i <= steps; ++i) erase(way.pointAt(double(i) / steps));
    } else if (m_mode == Marquee) {
        const auto area = QRectF(start, p).normalized();
        auto ids = m_selectionBefore;
        for (const auto &e : std::as_const(m_items))
            if (area.contains(box(e).adjusted(-.5, -.5, .5, .5))) ids << e.id;
        select(ids);
    } else if (m_mode != Idle) {
        if (m_mode != Drawing && !m_moved && QLineF(m_press, view).length() < 4) return;
        if (m_mode == Moving) {
            m_items = m_base;
            move(p - start);
        } else if (m_mode == Drawing && m_items.last().type == "pen") {
            auto &points = m_items.last().points;
            if (QLineF(points.last(), p).length() * m_zoom >= 2) points << p;
        } else {
            const int at = m_mode == Drawing ? m_items.size() - 1 : indexOf(*m_selection.begin());
            auto &e = m_items[at];
            const auto &was = m_base.value(at);
            if (isLine(e)) {
                const bool first = m_mode == Resizing && m_handle == 0;
                const QPointF fixed = first ? e.b : m_mode == Drawing ? start : e.a;
                if (shift) {
                    QLineF line(fixed, p);
                    line.setAngle(std::round(line.angle() / 45) * 45);
                    p = line.p2();
                }
                if (m_mode == Drawing) e.a = start;
                (first ? e.a : e.b) = p;
                const int holds = shapeAt(p, e.id);
                (first ? e.from : e.to) = holds != (first ? e.to : e.from) ? holds : 0;
            } else {
                const QRectF r = m_mode == Drawing ? QRectF(start, start) : box(was);
                const QPointF corners[] = {r.bottomRight(), r.bottomLeft(), r.topLeft(), r.topRight()};
                const QPointF fixed = m_mode == Drawing ? start : corners[m_handle];
                if (shift) {
                    const auto d = p - fixed;
                    const double size = std::max(std::abs(d.x()), std::abs(d.y()));
                    p = fixed + QPointF(d.x() < 0 ? -size : size, d.y() < 0 ? -size : size);
                }
                if (e.type == "pen") {
                    const auto far = corners[(m_handle + 2) % 4];
                    const double x = std::abs(far.x() - fixed.x()) < 1 ? 1 : (p.x() - fixed.x()) / (far.x() - fixed.x());
                    const double y = std::abs(far.y() - fixed.y()) < 1 ? 1 : (p.y() - fixed.y()) / (far.y() - fixed.y());
                    for (int i = 0; i < e.points.size(); ++i)
                        e.points[i] = {fixed.x() + (was.points[i].x() - fixed.x()) * x,
                                       fixed.y() + (was.points[i].y() - fixed.y()) * y};
                } else {
                    e.a = fixed;
                    e.b = p;
                }
            }
        }
        m_moved = true;
        settle();
    }
    m_last = view;
    update();
}

void BoardItem::mouseReleaseEvent(QMouseEvent *event) {
    event->accept();
    m_last = event->position();
    finish();
    updateCursor(m_last);
}

void BoardItem::mouseUngrabEvent() { finish(); }

void BoardItem::finish() {
    const auto mode = m_mode;
    m_mode = Idle;
    setKeepMouseGrab(false);
    if (mode == Drawing) {
        auto &e = m_items.last();
        const int id = e.id;
        if (e.type != "pen") {
            // A click without a drag still puts a shape down, at a usable size.
            if (QLineF(m_press, m_last).length() < 5) {
                if (isLine(e)) { m_items = m_before; update(); return; }
                e.b = e.a + QPointF(70, 40);
                e.a -= QPointF(70, 40);
            }
            const auto r = QRectF(e.a, e.b).normalized();
            if (isShape(e)) { e.a = r.topLeft(); e.b = r.bottomRight(); }
            setTool("select");
            settle();
            select({id});
        }
        push(m_before);
    } else if ((mode == Moving || mode == Resizing || mode == Erasing) && m_moved) {
        for (auto &e : m_items)
            if (isShape(e)) {
                const auto r = QRectF(e.a, e.b).normalized();
                e.a = r.topLeft();
                e.b = r.bottomRight();
            }
        push(m_before);
    }
    update();
}

void BoardItem::mouseDoubleClickEvent(QMouseEvent *event) {
    event->accept();
    if (m_tool != "select" || !m_problem.isEmpty() || event->button() != Qt::LeftButton) return;
    const auto p = toBoard(event->position());
    const int id = hit(p), at = indexOf(id);
    if (at >= 0 && !isShape(m_items[at]) && m_items[at].type != "text") return;
    requestText(id, p);
}

void BoardItem::requestText(int id, const QPointF &at) {
    m_editing = id;
    m_textAt = at;
    Element e;
    e.weight = m_weight;
    if (id) {
        e = m_items[indexOf(id)];
        select({id});
    }
    const bool centered = id && e.type != "text";
    const double line = QFontMetricsF(face(m_family, e.weight)).lineSpacing();
    if (!id) m_textAt.ry() -= line / 2;
    const QRectF r = id ? box(e) : QRectF(m_textAt, QSizeF(8, line));
    update();
    emit textRequested({toView(r.topLeft()), r.size() * m_zoom}, e.text, letters[e.weight] * m_zoom, centered);
}

void BoardItem::commitText(const QString &typed) {
    if (m_editing < 0) return;
    const int id = m_editing, at = indexOf(id);
    m_editing = -1;
    const QString text = typed.trimmed();
    const auto before = m_items;
    setTool("select");
    if (at >= 0) {
        if (m_items[at].text == text) { update(); return; }
        if (text.isEmpty() && m_items[at].type == "text") erase(QSet<int>{id});
        else m_items[at].text = text;
        push(before);
    } else if (!text.isEmpty()) {
        Element e;
        e.id = m_next++;
        e.type = "text";
        e.a = e.b = m_textAt;
        e.text = text;
        e.ink = m_ink;
        e.weight = m_weight;
        m_items << e;
        select({e.id});
        push(before);
    }
    update();
}

void BoardItem::hoverMoveEvent(QHoverEvent *event) {
    if (m_mode == Idle) updateCursor(event->position());
}

void BoardItem::wheelEvent(QWheelEvent *event) {
    if (!m_editable) { event->ignore(); return; }
    event->accept();
    if (m_editing >= 0) return;
    if (event->modifiers() & Qt::ControlModifier) {
        zoomAt(std::pow(1.0015, event->angleDelta().y()), event->position());
        return;
    }
    QPointF by = event->pixelDelta().isNull() ? QPointF(event->angleDelta()) / 2 : QPointF(event->pixelDelta());
    if (event->modifiers() & Qt::ShiftModifier && !by.x()) by = {by.y(), 0};
    m_offset -= by / m_zoom;
    emit viewChanged();
    update();
}

// Qt asks first whether a key is wanted here, before the window's own
// shortcuts (Ctrl+Z, Ctrl+D) see it.
bool BoardItem::event(QEvent *event) {
    if (event->type() == QEvent::ShortcutOverride && m_editable && key(static_cast<QKeyEvent *>(event), false)) {
        event->accept();
        return true;
    }
    return QQuickPaintedItem::event(event);
}

void BoardItem::keyPressEvent(QKeyEvent *event) {
    if (!m_editable || !key(event, true)) event->ignore();
}

void BoardItem::keyReleaseEvent(QKeyEvent *event) {
    if (event->key() != Qt::Key_Space || event->isAutoRepeat()) { event->ignore(); return; }
    m_space = false;
    updateCursor(m_last);
}

bool BoardItem::key(QKeyEvent *event, bool act) {
    const int k = event->key();
    const bool ctrl = event->modifiers() & Qt::ControlModifier, shift = event->modifiers() & Qt::ShiftModifier;
    if (event->modifiers() & (Qt::AltModifier | Qt::MetaModifier)) return false;
    const auto run = [act](auto f) { if (act) f(); return true; };
    if (ctrl) {
        switch (k) {
        case Qt::Key_Z: return run([&] { shift ? redo() : undo(); });
        case Qt::Key_Y: return run([&] { redo(); });
        case Qt::Key_D: return run([&] { duplicate(); });
        case Qt::Key_C: return run([&] { if (selected()) clipboard() = chosen(); });
        case Qt::Key_X: return run([&] { if (selected()) { clipboard() = chosen(); removeSelection(); } });
        case Qt::Key_V: return run([&] { insert(clipboard()); });
        case Qt::Key_A: return run([&] {
            QSet<int> all;
            for (const auto &e : std::as_const(m_items)) all << e.id;
            setTool("select");
            select(all);
        });
        case Qt::Key_0: return run([&] { fit(); });
        case Qt::Key_Plus: case Qt::Key_Equal: return run([&] { zoomBy(1.2); });
        case Qt::Key_Minus: return run([&] { zoomBy(1 / 1.2); });
        }
        return false;
    }
    static const QHash<int, QString> tools{{Qt::Key_V, "select"}, {Qt::Key_P, "pen"}, {Qt::Key_R, "rect"},
        {Qt::Key_O, "ellipse"}, {Qt::Key_D, "diamond"}, {Qt::Key_A, "arrow"}, {Qt::Key_L, "line"},
        {Qt::Key_T, "text"}, {Qt::Key_E, "eraser"}};
    if (const auto tool = tools.value(k); !tool.isEmpty()) return run([&] { if (m_mode == Idle) setTool(tool); });
    const double step = shift ? 24 : 4;
    const auto nudge = [&](double x, double y) {
        return run([&] {
            if (m_selection.isEmpty() || m_mode != Idle) return;
            const auto before = m_items;
            move({x, y});
            push(before);
        });
    };
    switch (k) {
    case Qt::Key_Delete: case Qt::Key_Backspace: return run([&] { if (m_mode == Idle) removeSelection(); });
    case Qt::Key_Left: return nudge(-step, 0);
    case Qt::Key_Right: return nudge(step, 0);
    case Qt::Key_Up: return nudge(0, -step);
    case Qt::Key_Down: return nudge(0, step);
    case Qt::Key_Space: return run([&] { m_space = true; updateCursor(m_last); });
    case Qt::Key_Return: case Qt::Key_Enter: return run([&] {
        if (m_selection.size() != 1) return;
        const auto &e = m_items[indexOf(*m_selection.begin())];
        if (isShape(e) || e.type == "text") requestText(e.id, e.a);
    });
    case Qt::Key_Escape: return run([&] {
        if (m_mode != Idle) {
            m_mode = Idle;
            m_items = m_before;
            settle();
            select({});
        } else if (m_tool != "select") setTool("select");
        else if (!m_selection.isEmpty()) select({});
        else emit closeRequested();
        update();
    });
    }
    return false;
}

void BoardItem::paint(QPainter *painter) {
    painter->setRenderHint(QPainter::Antialiasing);
    if (m_editable) {
        double space = 24 * m_zoom;
        while (space < 16) space *= 2;
        QList<QPointF> dots;
        const double x0 = std::fmod(-m_offset.x() * m_zoom, space), y0 = std::fmod(-m_offset.y() * m_zoom, space);
        for (double y = y0; y < height(); y += space)
            for (double x = x0; x < width(); x += space) dots << QPointF(x, y);
        auto dot = color(0);
        dot.setAlphaF(.16f);
        painter->setPen(QPen(dot, 1.6, Qt::SolidLine, Qt::RoundCap));
        painter->drawPoints(dots.constData(), dots.size());
    }
    painter->save();
    painter->scale(m_zoom, m_zoom);
    painter->translate(-m_offset);
    for (const auto &e : std::as_const(m_items)) {
        const auto ink = color(e.ink);
        if (e.type != "text") {
            auto fill = ink;
            fill.setAlphaF(.16f);
            painter->setPen(QPen(ink, strokes[e.weight], Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(e.fill && isShape(e) ? QBrush(fill) : QBrush(Qt::NoBrush));
            painter->drawPath(outline(e));
        }
        if (e.text.isEmpty() || e.id == m_editing) continue;
        const auto font = face(m_family, e.weight);
        const QFontMetricsF metrics(font);
        const bool centered = e.type != "text";
        const auto lines = wrapped(e.text, font, centered ? labelWidth(e) : 0);
        const auto r = box(e);
        painter->setFont(font);
        painter->setPen(ink);
        double y = centered ? r.center().y() - metrics.lineSpacing() * lines.size() / 2 : r.top();
        for (const auto &line : lines) {
            const double x = centered ? r.center().x() - metrics.horizontalAdvance(line) / 2 : r.left();
            painter->drawText(QPointF(x, y + metrics.ascent()), line);
            y += metrics.lineSpacing();
        }
    }
    painter->restore();
    if (!m_editable) return;
    painter->setPen(QPen(m_accent, 1));
    painter->setBrush(Qt::NoBrush);
    for (const auto &e : std::as_const(m_items)) {
        if (!m_selection.contains(e.id) || (isLine(e) && m_selection.size() == 1)) continue;
        const auto r = box(e);
        painter->drawRect(QRectF(toView(r.topLeft()), r.size() * m_zoom).adjusted(-6, -6, 6, 6));
    }
    painter->setBrush(m_accent);
    for (const auto &p : handles()) painter->drawEllipse(p, 4.5, 4.5);
    // Show which shape a line is about to hold on to.
    if ((m_mode == Drawing || m_mode == Resizing) && !m_items.isEmpty()) {
        const auto &e = m_mode == Drawing ? m_items.last() : m_items[indexOf(*m_selection.begin())];
        painter->setPen(QPen(m_accent, 2));
        painter->setBrush(Qt::NoBrush);
        for (const int id : {e.from, e.to})
            if (const int at = id ? indexOf(id) : -1; at >= 0) {
                const auto r = box(m_items[at]);
                painter->drawRoundedRect(QRectF(toView(r.topLeft()), r.size() * m_zoom).adjusted(-5, -5, 5, 5), 8, 8);
            }
    }
    if (m_mode == Marquee) {
        auto wash = m_accent;
        wash.setAlphaF(.12f);
        painter->setPen(QPen(m_accent, 1));
        painter->setBrush(wash);
        painter->drawRect(QRectF(m_press, m_last).normalized());
    }
}
