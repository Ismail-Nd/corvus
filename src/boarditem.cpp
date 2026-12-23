#include "boarditem.h"
#include "noteindex.h"

#include <QBuffer>
#include <QClipboard>
#include <QCryptographicHash>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLineF>
#include <QMimeData>
#include <QPainter>
#include <QSaveFile>
#include <QTextLayout>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
using Element = BoardItem::Element;

// The file is a picture on light paper, so it reads the same in any program
// and in print. On screen the board wears the theme's own colours instead.
const QStringList paperInks{"#1b1928", "#d6453d", "#b57a00", "#2e8b57", "#2f6fde", "#7a4fd6"};
constexpr double strokes[] = {2, 3.5, 6};
constexpr double markers[] = {12, 20, 30};
constexpr double letters[] = {16, 22, 32};
constexpr double lineLabel = 180, sprout = 20;
const QString mimeType = QStringLiteral("application/x-corvus-board");
constexpr double margin = 24, gap = 6;

// Every board on screen, so one that is saved refreshes where it is shown.
QList<BoardItem *> &boards() {
    static QList<BoardItem *> list;
    return list;
}

// Pictures by name, a hash of their bytes. Shapes share them, so undo and
// duplicates never copy the pixels, and the last shape to go frees them.
using PicturePtr = QSharedPointer<const BoardItem::Picture>;

PicturePtr keep(const QByteArray &data, QString *name = nullptr) {
    static QHash<QString, QWeakPointer<const BoardItem::Picture>> known;
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex().first(16));
    if (name) *name = hash;
    if (auto picture = known.value(hash).toStrongRef()) return picture;
    QBuffer buffer;
    buffer.setData(data);
    QImageReader reader(&buffer);
    const auto format = reader.format();
    const auto size = reader.size();
    if ((format != "png" && format != "jpeg") || !size.isValid() || qint64(size.width()) * size.height() > 40'000'000) return {};
    const auto image = reader.read();
    if (image.isNull()) return {};
    known.removeIf([](auto it) { return it.value().isNull(); });
    PicturePtr picture(new BoardItem::Picture{data, format, image});
    known[hash] = picture;
    return picture;
}

QByteArray dataUri(const BoardItem::Picture &p) { return "data:image/" + p.format + ";base64," + p.data.toBase64(); }
PicturePtr keepUri(const QString &uri, QString *name = nullptr) {
    const int comma = uri.indexOf(',');
    if (!uri.startsWith("data:image/") || comma < 0) return {};
    return keep(QByteArray::fromBase64(QStringView(uri).mid(comma + 1).toLatin1()), name);
}

QFont face(const QString &family, int size) {
    QFont font(family);
    font.setPixelSize(int(letters[size]));
    return font;
}

bool isLine(const Element &e) { return e.type == "line" || e.type == "arrow"; }
bool isShape(const Element &e) { return e.type == "rect" || e.type == "ellipse" || e.type == "diamond"; }
bool isInk(const Element &e) { return e.type == "pen" || e.type == "marker"; }
bool isLabelled(const Element &e) { return isShape(e) || e.type == "note"; }
// What a line can hold on to, and other things line up with.
bool isBox(const Element &e) { return isLabelled(e) || e.type == "image" || e.type == "link" || e.type == "text"; }
bool isClosed(const Element &e) { return isLabelled(e) || e.type == "image" || e.type == "link"; }
double strokeOf(const Element &e) { return e.type == "marker" ? markers[e.weight] : strokes[e.weight]; }

QColor mix(const QColor &a, const QColor &b, double amount) {
    const auto part = [amount](float x, float y) { return float(x * amount + y * (1 - amount)); };
    return QColor::fromRgbF(part(a.redF(), b.redF()), part(a.greenF(), b.greenF()), part(a.blueF(), b.blueF()));
}

QList<double> dashes(const Element &e) { return {e.weight == 2 ? 1.6 : 2.4, e.weight == 2 ? 2.2 : 2.8}; }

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
    if (isLine(e)) return lineLabel;
    if (e.type == "link") return std::max(24.0, std::abs(e.b.x() - e.a.x()) - 44);
    const double width = std::abs(e.b.x() - e.a.x());
    return std::max(24.0, width * (e.type == "diamond" ? .55 : e.type == "ellipse" ? .72 : 1) - 16);
}

QSizeF textSize(const Element &e, const QString &family) {
    const QFontMetricsF metrics(face(family, e.size));
    double width = 8;
    const auto lines = e.text.split('\n');
    for (const auto &line : lines) width = std::max(width, metrics.horizontalAdvance(line));
    return {width, metrics.lineSpacing() * lines.size()};
}

// A line's way from one end to the other: straight, squared off or curved.
QPainterPath route(const Element &e) {
    QPainterPath path(e.a);
    const QPointF d = e.b - e.a;
    const QPointF half = e.upright ? QPointF(0, d.y() / 2) : QPointF(d.x() / 2, 0);
    const QPointF first = e.a + half, second = e.b - half;
    if (e.bend == 2) {
        path.cubicTo(first, second, e.b);
        return path;
    }
    const double out = QLineF(e.a, first).length(), across = QLineF(first, second).length();
    const double radius = std::min({12.0, out, across / 2});
    if (e.bend == 1 && radius > .5) {
        const QPointF ahead = (first - e.a) / out * radius, aside = (second - first) / across * radius;
        path.lineTo(first - ahead);
        path.quadTo(first, first + aside);
        path.lineTo(second - aside);
        path.quadTo(second, second + ahead);
    }
    path.lineTo(e.b);
    return path;
}

QString noteTitle(const QString &target) { return target.section('/', -1); }

QPainterPath arrowhead(const Element &e) {
    QPainterPath path;
    const auto way = route(e);
    const double length = way.length();
    if (e.type != "arrow" || length <= 1) return path;
    const double size = std::min(length * .5, 10 + strokes[e.weight] * 2);
    const QLineF line(e.b, e.bend == 1 ? way.pointAtPercent(1 - std::min(.5, 2 / length))
                                       : way.pointAtPercent(1 - size / length));
    for (const double turn : {-28.0, 28.0}) {
        QLineF wing = line;
        wing.setLength(size);
        wing.setAngle(line.angle() + turn);
        path.moveTo(e.b);
        path.lineTo(wing.p2());
    }
    return path;
}

// The page beside a note card's name.
QPainterPath pageMark(const QRectF &card) {
    const QRectF r(card.left() + 14, card.center().y() - 8, 13, 16);
    QPainterPath path(r.topLeft());
    path.lineTo(r.right() - 4, r.top());
    path.lineTo(r.right(), r.top() + 4);
    path.lineTo(r.bottomRight());
    path.lineTo(r.bottomLeft());
    path.closeSubpath();
    path.moveTo(r.left() + 3.5, r.center().y());
    path.lineTo(r.right() - 3.5, r.center().y());
    path.moveTo(r.left() + 3.5, r.center().y() + 3.5);
    path.lineTo(r.right() - 3.5, r.center().y() + 3.5);
    return path;
}

QPainterPath outline(const Element &e) {
    QPainterPath path;
    const QRectF r = QRectF(e.a, e.b).normalized();
    if (isInk(e)) {
        if (e.points.isEmpty()) return path;
        path.moveTo(e.points.first());
        if (e.points.size() == 1) path.lineTo(e.points.first() + QPointF(.01, 0));
        for (int i = 1; i + 1 < e.points.size(); ++i)
            path.quadTo(e.points[i], (e.points[i] + e.points[i + 1]) / 2);
        if (e.points.size() > 1) path.lineTo(e.points.last());
    } else if (isLine(e)) {
        path = route(e);
        path.addPath(arrowhead(e));
    } else if (e.type == "rect" || e.type == "link") {
        const double radius = std::min({12.0, r.width() / 4, r.height() / 4});
        path.addRoundedRect(r, radius, radius);
    } else if (e.type == "note") {
        path.addRoundedRect(r, 4, 4);
    } else if (e.type == "image") {
        path.addRect(r);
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
    QJsonObject o{{"id", e.id}, {"type", e.type}, {"ink", e.ink}, {"weight", e.weight}, {"size", e.size}};
    if (isInk(e)) {
        QJsonArray points;
        for (const auto &p : e.points) { points.append(n(p.x())); points.append(n(p.y())); }
        o["points"] = points;
    } else {
        o["box"] = QJsonArray{n(e.a.x()), n(e.a.y()), n(e.b.x()), n(e.b.y())};
    }
    if (!e.text.isEmpty()) o["text"] = e.text;
    if (e.fill) o["fill"] = true;
    if (e.dash) o["dash"] = true;
    if (e.locked) o["locked"] = true;
    if (e.bend) o["bend"] = e.bend;
    if (e.group) o["group"] = e.group;
    if (!e.image.isEmpty()) o["image"] = e.image;
    if (e.from) o["from"] = e.from;
    if (e.to) o["to"] = e.to;
    return o;
}

bool read(const QJsonObject &o, Element &e) {
    static const QSet<QString> types{"pen", "line", "arrow", "rect", "ellipse", "diamond", "text", "marker", "note", "image", "link"};
    e.id = o["id"].toInt();
    e.type = o["type"].toString();
    if (e.id <= 0 || !types.contains(e.type)) return false;
    e.ink = qBound(0, o["ink"].toInt(), int(paperInks.size()) - 1);
    e.weight = qBound(0, o["weight"].toInt(1), 2);
    e.text = o["text"].toString();
    e.fill = o["fill"].toBool();
    e.size = qBound(0, o["size"].toInt(e.weight), 2);
    e.bend = qBound(0, o["bend"].toInt(), 2);
    e.group = std::max(0, o["group"].toInt());
    e.dash = o["dash"].toBool();
    e.locked = o["locked"].toBool();
    e.image = o["image"].toString();
    e.from = o["from"].toInt();
    e.to = o["to"].toInt();
    const auto points = o["points"].toArray(), box = o["box"].toArray();
    if (isInk(e)) {
        for (int i = 0; i + 1 < points.size(); i += 2)
            e.points << QPointF(points[i].toDouble(), points[i + 1].toDouble());
        return !e.points.isEmpty();
    }
    if (box.size() != 4) return false;
    e.a = {box[0].toDouble(), box[1].toDouble()};
    e.b = {box[2].toDouble(), box[3].toDouble()};
    return true;
}
}

QStringList BoardItem::cardsIn(const QString &path) {
    QStringList names;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return names;
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("metadata")
            || xml.attributes().value("id") != QLatin1String("corvus-board")) continue;
        const auto items = QJsonDocument::fromJson(xml.readElementText().toUtf8()).object()["items"].toArray();
        for (const auto &value : items) {
            const auto item = value.toObject();
            if (item["type"] == QLatin1String("link") && !names.contains(item["text"].toString())) names << item["text"].toString();
        }
        break;
    }
    return names;
}

bool BoardItem::renameCards(const QString &path, const QHash<QString, QString> &names) {
    const auto change = [&](BoardItem &board) {
        const auto rename = [&](QList<Element> &items) {
            for (auto &e : items) if (e.type == "link") e.text = names.value(e.text, e.text);
        };
        rename(board.m_items);
        // Undo must not bring the old name back.
        for (auto &step : board.m_undo) rename(step);
        for (auto &step : board.m_redo) rename(step);
        board.touch();
        return board.save();
    };
    for (auto *open : std::as_const(boards()))
        if (open->m_editable && QFileInfo(open->m_path).canonicalFilePath() == path && open->m_problem.isEmpty()) return change(*open);
    BoardItem board;
    board.setPath(path);
    return board.m_problem.isEmpty() && change(board);
}

void BoardItem::saveAll() {
    for (auto *board : std::as_const(boards())) if (board->m_dirty) board->save();
}

BoardItem::BoardItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    boards().append(this);
    m_saver.setSingleShot(true);
    m_saver.setInterval(500);
    connect(&m_saver, &QTimer::timeout, this, [this] {
        // Half a stroke is not worth keeping: it may still be given up.
        if (m_mode == Idle || m_mode == Panning) save();
        else m_saver.start();
    });
    connect(this, &BoardItem::inksChanged, this, [this] { settle(); update(); });
    for (const auto signal : {&BoardItem::selectionChanged, &BoardItem::viewChanged, &BoardItem::changed, &BoardItem::styleChanged})
        connect(this, signal, this, &BoardItem::pickedChanged);
}

BoardItem::~BoardItem() {
    boards().removeOne(this);
    if (m_mode != Idle && m_mode != Panning) m_items = m_before;
    m_mode = Idle;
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
    setAcceptedMouseButtons(on ? Qt::LeftButton | Qt::MiddleButton | Qt::RightButton : Qt::NoButton);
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
            // The pictures follow, each named by the shape that shows it.
            QHash<QString, PicturePtr> found;
            while (m_problem.isEmpty() && !xml.atEnd())
                if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("image")) {
                    QString name;
                    if (const auto picture = keepUri(xml.attributes().value("href").toString(), &name)) found[name] = picture;
                }
            // A cut-off file or a lost picture must not be saved over.
            if (xml.hasError()) m_problem = QStringLiteral("damaged");
            for (auto &e : items) {
                if (e.type != "image") continue;
                e.picture = found.value(e.image);
                if (!e.picture) m_problem = QStringLiteral("damaged");
            }
            break;
        }
    }
    m_items = m_problem.isEmpty() ? items : QList<Element>();
    // Steps from before no longer lead to what the file holds now.
    m_undo.clear();
    m_redo.clear();
    m_hover = 0;
    m_next = 1;
    for (const auto &e : std::as_const(m_items)) m_next = std::max({m_next, e.id + 1, e.group + 1});
    m_dirty = false;
    setMode(Idle);
    m_editing = -1;
    settle();
    select({});
    if (!m_editable || !m_fitted) fit();
    emit changed();
    update();
}

// Leaves off whatever is being drawn or dragged, as Esc does.
void BoardItem::dropGesture() {
    if (m_mode == Idle) return;
    const bool changing = m_mode != Panning;
    setMode(Idle);
    if (!changing) return;
    m_items = m_before;
    settle();
    select({});
    update();
}

bool BoardItem::save() {
    m_saver.stop();
    dropGesture();
    if (!m_dirty || m_path.isEmpty() || !m_problem.isEmpty()) return true;
    QSaveFile file(m_path);
    const auto data = svg();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        emit saveFailed();
        return false;
    }
    m_dirty = false;
    for (auto *other : std::as_const(boards()))
        if (other != this && other->m_path == m_path && !other->m_dirty && other->m_mode == Idle && other->m_editing < 0) other->load();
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
    // What it says, for anyone who meets the picture through a screen reader.
    xml.writeAttribute("role", "img");
    xml.writeTextElement("title", summary());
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
    const auto stroke = [&](const Element &e, const QPainterPath &path, const QString &fill, bool dash) {
        const bool closed = isShape(e) || e.type == "note";
        xml.writeEmptyElement("path");
        xml.writeAttribute("d", pathData(path) + (closed ? "Z" : ""));
        xml.writeAttribute("fill", fill);
        if (isShape(e) && e.fill) xml.writeAttribute("fill-opacity", "0.16");
        if (e.type == "note") return;
        xml.writeAttribute("stroke", paperInks[e.ink]);
        if (e.type == "marker") xml.writeAttribute("stroke-opacity", "0.35");
        xml.writeAttribute("stroke-width", number(strokeOf(e)));
        xml.writeAttribute("stroke-linecap", "round");
        xml.writeAttribute("stroke-linejoin", "round");
        if (!dash) return;
        const auto pattern = dashes(e);
        xml.writeAttribute("stroke-dasharray", number(pattern[0] * strokeOf(e)) + ' ' + number(pattern[1] * strokeOf(e)));
    };
    for (const auto &e : m_items) {
        const QString ink = paperInks[e.ink];
        const QRectF r = box(e);
        if (e.type == "image") {
            if (!e.picture) continue;
            xml.writeEmptyElement("image");
            xml.writeAttribute("x", number(r.x()));
            xml.writeAttribute("y", number(r.y()));
            xml.writeAttribute("width", number(r.width()));
            xml.writeAttribute("height", number(r.height()));
            xml.writeAttribute("preserveAspectRatio", "none");
            xml.writeAttribute("href", QString::fromLatin1(dataUri(*e.picture)));
            continue;
        }
        const auto font = face("sans-serif", e.size);
        const QFontMetricsF metrics(font);
        if (e.type == "link") {
            stroke(e, outline(e), "#ffffff", false);
            stroke(e, pageMark(r), "none", false);
            xml.writeStartElement("text");
            xml.writeAttribute("x", number(r.left() + 36));
            xml.writeAttribute("y", number(r.center().y() - metrics.height() / 2 + metrics.ascent()));
            xml.writeAttribute("font-family", "sans-serif");
            xml.writeAttribute("font-size", number(letters[e.size]));
            xml.writeAttribute("fill", paperInks[0]);
            xml.writeCharacters(metrics.elidedText(noteTitle(e.text), Qt::ElideRight, labelWidth(e)));
            xml.writeEndElement();
            continue;
        }
        if (isLine(e)) {
            stroke(e, route(e), "none", e.dash);
            if (e.type == "arrow") stroke(e, arrowhead(e), "none", false);
        } else if (e.type != "text") {
            stroke(e, outline(e), e.type == "note" ? mix(QColor(ink), Qt::white, .3).name() : e.fill && isShape(e) ? ink : "none", e.dash);
        }
        if (e.text.isEmpty()) continue;
        const bool centered = e.type != "text";
        const auto lines = wrapped(e.text, font, centered ? labelWidth(e) : 0);
        const QRectF words = centered ? label(e) : r;
        if (isLine(e)) {
            xml.writeEmptyElement("rect");
            xml.writeAttribute("x", number(words.x()));
            xml.writeAttribute("y", number(words.y()));
            xml.writeAttribute("width", number(words.width()));
            xml.writeAttribute("height", number(words.height()));
            xml.writeAttribute("fill", "#ffffff");
        }
        double y = centered ? words.center().y() - metrics.lineSpacing() * lines.size() / 2 : words.top();
        for (const auto &line : lines) {
            xml.writeStartElement("text");
            xml.writeAttribute("x", number(centered ? words.center().x() : words.left()));
            xml.writeAttribute("y", number(y + metrics.ascent()));
            xml.writeAttribute("font-family", "sans-serif");
            xml.writeAttribute("font-size", number(letters[e.size]));
            xml.writeAttribute("fill", e.type == "note" ? paperInks[0] : ink);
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
    if (isInk(e)) return QPolygonF(e.points).boundingRect();
    if (e.type == "text") return {e.a, textSize(e, m_family)};
    return QRectF(e.a, e.b).normalized();
}

// The words in a shape or on a line, with the room around them.
QRectF BoardItem::label(const Element &e) const {
    const auto font = face(m_family, e.size);
    const QFontMetricsF metrics(font);
    const auto lines = wrapped(e.text, font, labelWidth(e));
    double width = 0;
    for (const auto &line : lines) width = std::max(width, metrics.horizontalAdvance(line));
    const QSizeF size(width + 12, metrics.lineSpacing() * lines.size() + 4);
    const QPointF middle = isLine(e) ? route(e).pointAtPercent(.5) : box(e).center();
    return {middle - QPointF(size.width(), size.height()) / 2, size};
}

// A shape grows down to hold what is written in it.
void BoardItem::makeRoom(Element &e) const {
    if (!isLabelled(e) || e.text.isEmpty()) return;
    const double need = label(e).height() / (e.type == "diamond" ? .5 : e.type == "ellipse" ? .7 : 1) + 16;
    const auto r = box(e);
    if (r.height() >= need) return;
    e.a = r.topLeft();
    e.b = {r.right(), r.top() + need};
}

QRectF BoardItem::bounds() const {
    QRectF all;
    for (const auto &e : m_items) {
        // A straight line has an empty box, which united() would skip.
        const double pad = strokeOf(e) / 2 + 1 + (e.type == "arrow" ? 8 : 0);
        all = all.united(box(e).adjusted(-pad, -pad, pad, pad));
        if ((isLine(e) || isLabelled(e)) && !e.text.isEmpty()) all = all.united(label(e));
    }
    return all.adjusted(-margin, -margin, margin, margin);
}

QColor BoardItem::color(int ink, bool print) const {
    if (print) return QColor(paperInks[ink]);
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

int BoardItem::hit(const QPointF &p, bool locked) const {
    const double reach = 7 / m_zoom;
    int inside = 0;
    double smallest = 0;
    for (auto it = m_items.crbegin(); it != m_items.crend(); ++it) {
        if (it->locked && !locked) continue;
        if (isLine(*it) && !it->text.isEmpty() && label(*it).contains(p)) return it->id;
        const double around = reach + strokeOf(*it) / 2;
        const auto r = box(*it).adjusted(-around, -around, around, around);
        if (!r.contains(p)) continue;
        if (it->type == "text" || it->type == "note" || it->type == "image" || it->type == "link") return it->id;
        QPainterPathStroker stroker;
        stroker.setWidth(strokeOf(*it) + reach * 2);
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
        if (e.id == except || !isBox(e)) continue;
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
        if (!isLine(e) || (!e.from && !e.to && !e.bend)) continue;
        const int from = e.from ? indexOf(e.from) : -1, to = e.to ? indexOf(e.to) : -1;
        if (from < 0) e.from = 0;
        if (to < 0) e.to = 0;
        const QRectF first = from < 0 ? QRectF(e.a, QSizeF()) : box(m_items[from]);
        const QRectF last = to < 0 ? QRectF(e.b, QSizeF()) : box(m_items[to]);
        const QPointF start = first.center(), end = last.center();
        if (!e.bend) {
            if (from >= 0) e.a = edge(m_items[from], first, end);
            if (to >= 0) e.b = edge(m_items[to], last, start);
            continue;
        }
        // A bent line leaves and arrives in the middle of a side.
        const double across = std::max(last.left() - first.right(), first.left() - last.right());
        const double down = std::max(last.top() - first.bottom(), first.top() - last.bottom());
        e.upright = down > across;
        const bool ahead = e.upright ? end.y() >= start.y() : end.x() >= start.x();
        const auto side = [&](const QRectF &r, bool far) -> QPointF {
            if (e.upright) return {r.center().x(), far ? r.bottom() + gap : r.top() - gap};
            return {far ? r.right() + gap : r.left() - gap, r.center().y()};
        };
        if (from >= 0) e.a = side(first, ahead);
        if (to >= 0) e.b = side(last, !ahead);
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
        m_dashed = e.dash;
        if (isLine(e)) m_bend = e.bend;
        m_wordy = e.type == "text";
        m_sizes[m_wordy] = e.size;
        emit styleChanged();
    }
    emit selectionChanged();
    update();
}

void BoardItem::setTool(const QString &tool) {
    if (m_tool == tool) return;
    m_tool = tool;
    if (tool == "select") m_keepTool = false;
    else m_wordy = tool == "text";
    if (tool != "select") select({});
    updateCursor({});
    emit toolChanged();
    emit styleChanged();
}

void BoardItem::setMode(Mode mode) {
    if (m_mode == mode) return;
    m_mode = mode;
    if (mode == Idle) m_guides.clear();
    emit busyChanged();
}

void BoardItem::restyle(const std::function<void(Element &)> &change) {
    emit styleChanged();
    if (m_selection.isEmpty()) return;
    const auto before = m_items;
    bool changed = false;
    for (auto &e : m_items) {
        if (!m_selection.contains(e.id) || e.locked) continue;
        const auto was = write(e);
        change(e);
        changed |= write(e) != was;
    }
    if (changed) push(before);
}

void BoardItem::setInk(int ink) {
    if (ink < 0 || ink >= paperInks.size()) return;
    m_ink = ink;
    restyle([ink](Element &e) { e.ink = ink; });
}

void BoardItem::setWeight(int weight) {
    if (weight < 0 || weight > 2) return;
    m_weight = weight;
    restyle([weight](Element &e) { e.weight = weight; });
}

void BoardItem::setFilled(bool filled) {
    m_filled = filled;
    restyle([filled](Element &e) { if (isShape(e)) e.fill = filled; });
}

void BoardItem::setDashed(bool dashed) {
    m_dashed = dashed;
    restyle([dashed](Element &e) { if (isShape(e) || isLine(e)) e.dash = dashed; });
}

void BoardItem::setBend(int bend) {
    if (bend < 0 || bend > 2) return;
    m_bend = bend;
    restyle([bend](Element &e) { if (isLine(e)) e.bend = bend; });
}

void BoardItem::setWordSize(int size) {
    if (size < 0 || size > 2) return;
    m_sizes[m_wordy] = size;
    restyle([&](Element &e) { e.size = size; makeRoom(e); });
}

void BoardItem::setKind(const QString &type) {
    Element to;
    to.type = type;
    const auto family = isLabelled(to) ? isLabelled : isLine(to) ? isLine : isInk(to) ? isInk : nullptr;
    if (family) restyle([&](Element &e) { if (family(e)) { e.type = type; makeRoom(e); } });
}

QVariantMap BoardItem::picked() const {
    const auto items = chosen();
    if (items.isEmpty()) return {{"kind", ""}, {"type", ""}, {"count", 0}, {"locked", false}, {"grouped", false},
                                 {"x", 0.0}, {"y", 0.0}, {"width", 0.0}, {"height", 0.0}};
    QRectF area;
    bool locked = false, grouped = true;
    for (const auto &e : items) {
        area = area.united(box(e).adjusted(-.5, -.5, .5, .5));
        locked |= e.locked;
        grouped = grouped && e.group && e.group == items.first().group;
    }
    const auto &e = items.first();
    const QString kind = items.size() > 1 ? "many" : isShape(e) ? "shape" : isLine(e) ? "line" : isInk(e) ? "pen" : e.type;
    area.adjust(.5, .5, -.5, -.5);
    const auto at = toView(area.topLeft());
    return {{"kind", kind}, {"type", e.type}, {"count", int(items.size())}, {"locked", locked}, {"grouped", grouped},
            {"x", at.x()}, {"y", at.y()}, {"width", area.width() * m_zoom}, {"height", area.height() * m_zoom}};
}

QSet<int> BoardItem::grouped(QSet<int> ids) const {
    QSet<int> groups;
    for (const auto &e : m_items) if (e.group && ids.contains(e.id)) groups << e.group;
    for (const auto &e : m_items) if (groups.contains(e.group)) ids << e.id;
    return ids;
}

void BoardItem::toggleGroup() {
    const bool apart = picked()["grouped"].toBool();
    if (!apart && m_selection.size() < 2) return;
    const int group = apart ? 0 : m_next++;
    restyle([group](Element &e) { e.group = group; });
}

void BoardItem::toggleLock() {
    if (m_selection.isEmpty()) return;
    const bool lock = !picked()["locked"].toBool();
    const auto before = m_items;
    for (auto &e : m_items) if (m_selection.contains(e.id)) e.locked = lock;
    if (lock) select({});
    push(before);
}

void BoardItem::arrange(bool front) {
    const auto before = m_items;
    std::stable_partition(m_items.begin(), m_items.end(),
                          [&](const Element &e) { return (m_selection.contains(e.id) && !e.locked) != front; });
    if (!std::equal(before.cbegin(), before.cend(), m_items.cbegin(), [](const Element &a, const Element &b) { return a.id == b.id; }))
        push(before);
}

// Lines up what is selected; a group moves as one piece.
void BoardItem::align(const QString &how) {
    struct Piece { QRectF area; QSet<int> ids; };
    QList<Piece> pieces;
    QHash<int, int> groups;
    QRectF all;
    for (const auto &e : std::as_const(m_items)) {
        // A line held by a shape follows it, so it has no place of its own.
        if (!m_selection.contains(e.id) || e.locked || (isLine(e) && (e.from || e.to))) continue;
        const auto area = box(e).adjusted(-.001, -.001, .001, .001);
        all = all.united(area);
        const int at = e.group ? groups.value(e.group, -1) : -1;
        if (at >= 0) {
            pieces[at].area = pieces[at].area.united(area);
            pieces[at].ids << e.id;
            continue;
        }
        if (e.group) groups[e.group] = pieces.size();
        pieces << Piece{area, {e.id}};
    }
    const bool spread = how == "across" || how == "down";
    if (pieces.size() < (spread ? 3 : 2)) return;
    double at = 0, space = 0;
    if (spread) {
        const bool across = how == "across";
        std::sort(pieces.begin(), pieces.end(), [&](const Piece &a, const Piece &b) {
            return across ? a.area.left() < b.area.left() : a.area.top() < b.area.top();
        });
        space = across ? all.width() : all.height();
        for (const auto &p : std::as_const(pieces)) space -= across ? p.area.width() : p.area.height();
        space /= pieces.size() - 1;
        at = across ? all.left() : all.top();
    }
    const auto before = m_items;
    bool moved = false;
    for (const auto &p : std::as_const(pieces)) {
        QPointF by;
        if (how == "left") by.setX(all.left() - p.area.left());
        else if (how == "center") by.setX(all.center().x() - p.area.center().x());
        else if (how == "right") by.setX(all.right() - p.area.right());
        else if (how == "top") by.setY(all.top() - p.area.top());
        else if (how == "middle") by.setY(all.center().y() - p.area.center().y());
        else if (how == "bottom") by.setY(all.bottom() - p.area.bottom());
        else if (how == "across") { by.setX(at - p.area.left()); at += p.area.width() + space; }
        else if (how == "down") { by.setY(at - p.area.top()); at += p.area.height() + space; }
        moved |= QLineF({}, by).length() > .01;
        for (auto &e : m_items) {
            if (!p.ids.contains(e.id)) continue;
            e.a += by;
            e.b += by;
            for (auto &q : e.points) q += by;
        }
    }
    if (moved) push(before);
    else m_items = before;
}

void BoardItem::erase(const QSet<int> &ids) {
    m_items.removeIf([&](const Element &e) { return ids.contains(e.id); });
    select(QSet<int>(m_selection).subtract(ids));
}

void BoardItem::removeSelection() {
    QSet<int> ids;
    for (const auto &e : chosen()) if (!e.locked) ids << e.id;
    if (ids.isEmpty()) return;
    const auto before = m_items;
    erase(ids);
    push(before);
}

QList<Element> BoardItem::chosen() const {
    QList<Element> out;
    for (const auto &e : m_items)
        if (m_selection.contains(e.id)) out << e;
    return out;
}

// Copies with ids of their own, still tied to each other as before.
QList<Element> BoardItem::renamed(QList<Element> items, const QPointF &by) {
    QHash<int, int> ids, groups;
    for (auto &e : items) {
        ids[e.id] = m_next;
        e.id = m_next++;
        if (e.group && !groups.contains(e.group)) groups[e.group] = m_next++;
    }
    for (auto &e : items) {
        e.from = ids.value(e.from);
        e.to = ids.value(e.to);
        e.group = groups.value(e.group);
        e.locked = false;
        e.a += by;
        e.b += by;
        for (auto &p : e.points) p += by;
    }
    return items;
}

void BoardItem::insert(QList<Element> items) {
    if (items.isEmpty() || m_mode != Idle || !m_problem.isEmpty()) return;
    const auto before = m_items;
    // Next to the original, or in the middle when that is out of sight.
    QRectF area;
    for (const auto &e : std::as_const(items)) area = area.united(box(e).adjusted(-.5, -.5, .5, .5));
    const QRectF view(m_offset, QSizeF(width(), height()) / m_zoom);
    items = renamed(items, view.intersects(area.translated(24, 24)) ? QPointF(24, 24) : view.center() - area.center());
    QSet<int> added;
    for (const auto &e : std::as_const(items)) added << e.id;
    m_items += items;
    setTool("select");
    select(added);
    push(before);
}

void BoardItem::selectAll() {
    QSet<int> all;
    for (const auto &e : std::as_const(m_items)) if (!e.locked) all << e.id;
    setTool("select");
    select(all);
}

void BoardItem::copy() {
    const auto items = chosen();
    if (items.isEmpty()) return;
    QJsonArray list;
    QJsonObject images;
    QStringList words;
    for (const auto &e : items) {
        list.append(write(e));
        if (!e.text.isEmpty()) words << e.text;
        if (e.picture) images[e.image] = QString::fromLatin1(dataUri(*e.picture));
    }
    auto *mime = new QMimeData;
    mime->setData(mimeType, QJsonDocument(QJsonObject{{"items", list}, {"images", images}}).toJson(QJsonDocument::Compact));
    if (!words.isEmpty()) mime->setText(words.join('\n'));
    QGuiApplication::clipboard()->setMimeData(mime);
}

void BoardItem::paste() {
    const auto *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || m_mode != Idle || !m_problem.isEmpty()) return;
    if (mime->hasFormat(mimeType)) {
        const auto board = QJsonDocument::fromJson(mime->data(mimeType)).object();
        const auto images = board["images"].toObject();
        QList<Element> items;
        for (const auto &value : board["items"].toArray()) {
            Element e;
            if (!read(value.toObject(), e)) continue;
            if (e.type == "image" && !(e.picture = keepUri(images[e.image].toString()))) continue;
            items << e;
        }
        insert(items);
        return;
    }
    const QPointF view = QRectF(0, 0, width(), height()).contains(m_last) && !m_last.isNull() ? m_last : QPointF(width(), height()) / 2;
    if (mime->hasUrls() && addPictures(mime->urls(), view)) return;
    if (mime->hasImage()) { addPicture(qvariant_cast<QImage>(mime->imageData()), toBoard(view)); return; }
    const QString text = mime->text().trimmed().left(5000);
    if (text.isEmpty()) return;
    Element e;
    e.type = "text";
    e.id = m_next++;
    e.ink = m_ink;
    e.size = m_sizes[1];
    e.text = wrapped(text, face(m_family, e.size), 480).join('\n');
    e.a = e.b = toBoard(view);
    const auto before = m_items;
    m_items << e;
    setTool("select");
    select({e.id});
    push(before);
}

bool BoardItem::addPictures(const QList<QUrl> &files, const QPointF &view) {
    int added = 0;
    for (const auto &url : files) {
        if (!url.isLocalFile()) continue;
        QImageReader reader(url.toLocalFile());
        reader.setAutoTransform(true);
        if (reader.canRead() && addPicture(reader.read(), toBoard(view) + QPointF(24, 24) * added)) ++added;
    }
    return added > 0;
}

bool BoardItem::addPicture(const QImage &source, const QPointF &p) {
    if (source.isNull() || !m_editable || m_mode != Idle || !m_problem.isEmpty()) return false;
    // The picture lives in the board's file, so keep it to a sensible size.
    QImage image = source;
    if (std::max(image.width(), image.height()) > 1600) image = image.scaled(1600, 1600, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    const bool photo = !image.hasAlphaChannel() && image.width() * image.height() > 400 * 400;
    if (!image.save(&buffer, photo ? "JPEG" : "PNG", photo ? 88 : -1)) return false;
    Element e;
    e.type = "image";
    e.picture = keep(data, &e.image);
    if (!e.picture) return false;
    e.id = m_next++;
    QSizeF size = image.size();
    if (size.width() > 360 || size.height() > 360) size.scale(360, 360, Qt::KeepAspectRatio);
    e.a = p - QPointF(size.width(), size.height()) / 2;
    e.b = e.a + QPointF(size.width(), size.height());
    const auto before = m_items;
    m_items << e;
    setTool("select");
    select({e.id});
    push(before);
    return true;
}

void BoardItem::addNote(const QString &name) {
    if (name.isEmpty() || m_mode != Idle || !m_problem.isEmpty()) return;
    Element e;
    e.type = "link";
    e.id = m_next++;
    e.text = name;
    e.weight = e.size = 0;
    const double width = qBound(120.0, QFontMetricsF(face(m_family, 0)).horizontalAdvance(noteTitle(name)) + 56, 300.0);
    const QPointF half(width / 2, 24), at = toBoard(QPointF(this->width(), height()) / 2);
    e.a = at - half;
    e.b = at + half;
    // Not on top of what is there.
    for (int i = 0; i < 40; ++i) {
        const auto area = box(e).adjusted(-8, -8, 8, 8);
        if (std::none_of(m_items.cbegin(), m_items.cend(), [&](const Element &o) { return isBox(o) && box(o).intersects(area); })) break;
        e.a.ry() += 64;
        e.b.ry() += 64;
    }
    const auto before = m_items;
    m_items << e;
    setTool("select");
    select({e.id});
    push(before);
}

QString BoardItem::words(const Element &e) const {
    const QStringList inks{QString(), tr("red"), tr("yellow"), tr("green"), tr("blue"), tr("purple")};
    const QString kind = e.type == "pen" ? tr("Drawing") : e.type == "marker" ? tr("Highlight") : e.type == "line" ? tr("Line")
        : e.type == "arrow" ? tr("Arrow") : e.type == "rect" ? tr("Box") : e.type == "ellipse" ? tr("Circle")
        : e.type == "diamond" ? tr("Diamond") : e.type == "note" ? tr("Sticky note") : e.type == "image" ? tr("Picture")
        : e.type == "link" ? tr("Card for a note") : tr("Text");
    QStringList parts{kind};
    if (isLine(e)) {
        const auto end = [&](int id) {
            const int at = id ? indexOf(id) : -1;
            return at < 0 ? QString() : !m_items[at].text.isEmpty() ? m_items[at].text : words(m_items[at]);
        };
        if (const auto from = end(e.from); !from.isEmpty()) parts << tr("from %1").arg(from);
        if (const auto to = end(e.to); !to.isEmpty()) parts << tr("to %1").arg(to);
    }
    if (!e.text.isEmpty()) parts << (e.type == "link" ? noteTitle(e.text) : e.text);
    if (e.ink) parts << inks[e.ink];
    if (e.locked) parts << tr("locked");
    return parts.join(", ");
}

QString BoardItem::describe() const {
    if (m_selection.isEmpty()) return summary();
    if (m_selection.size() > 1) return tr("%1 items selected").arg(m_selection.size());
    const int at = indexOf(*m_selection.begin());
    return tr("%1. %2 of %3").arg(words(m_items[at])).arg(at + 1).arg(m_items.size());
}

QString BoardItem::summary() const {
    if (m_items.isEmpty()) return tr("Empty board");
    QStringList texts;
    for (const auto &e : m_items) if (!e.text.isEmpty()) texts << (e.type == "link" ? noteTitle(e.text) : e.text);
    const QString count = m_items.size() == 1 ? tr("Board with 1 item") : tr("Board with %1 items").arg(m_items.size());
    return texts.isEmpty() ? count : count + ": " + texts.join(", ");
}

// Moves the view just enough to show something.
void BoardItem::reveal(const QRectF &area) {
    const QRectF view(m_offset, QSizeF(width(), height()) / m_zoom);
    const double room = 80 / m_zoom;
    const QRectF want = area.adjusted(-room, -room, room, room);
    if (view.contains(want)) return;
    m_offset += {std::max(0.0, want.right() - view.right()) + std::min(0.0, want.left() - view.left()),
                 std::max(0.0, want.bottom() - view.bottom()) + std::min(0.0, want.top() - view.top())};
    emit viewChanged();
}

void BoardItem::step(int by) {
    if (m_items.isEmpty()) return;
    int at = -1;
    for (int i = 0; i < m_items.size(); ++i)
        if (m_selection.contains(m_items[i].id)) { at = i; if (by < 0) break; }
    at = at < 0 ? (by > 0 ? 0 : m_items.size() - 1) : (at + by + m_items.size()) % m_items.size();
    setTool("select");
    select({m_items[at].id});
    reveal(box(m_items[at]));
}

// Puts down what the tool makes without a pointer, in the first free spot.
void BoardItem::place() {
    const QPointF middle = toBoard(QPointF(width(), height()) / 2);
    if (m_tool == "text") { requestText(0, middle); return; }
    Element e;
    e.type = m_tool;
    if (!isLabelled(e) && !isLine(e)) return;
    const bool sticky = e.type == "note";
    const QPointF half = isLine(e) ? QPointF(70, 0) : sticky ? QPointF(80, 80) : QPointF(70, 40);
    e.id = m_next++;
    e.ink = sticky && !m_ink ? 2 : m_ink;
    e.weight = m_weight;
    e.size = m_sizes[0];
    e.fill = m_filled && isShape(e);
    e.dash = m_dashed && !sticky;
    if (isLine(e)) e.bend = m_bend;
    e.a = middle - half;
    e.b = middle + half;
    const auto taken = [&] {
        const auto area = QRectF(e.a, e.b).normalized().adjusted(-12, -12, 12, 12);
        return std::any_of(m_items.cbegin(), m_items.cend(), [&](const Element &o) { return isBox(o) && box(o).intersects(area); });
    };
    for (int i = 0; i < 40 && taken(); ++i) { e.a.rx() += half.x() * 2 + 32; e.b.rx() += half.x() * 2 + 32; }
    const auto before = m_items;
    m_items << e;
    setTool("select");
    select({e.id});
    push(before);
    reveal(box(e));
    if (sticky) requestText(e.id, {});
}

void BoardItem::stretch(const QPointF &by) {
    restyle([&](Element &e) {
        if (!isClosed(e)) return;
        const auto r = box(e);
        QSizeF size(std::max(24.0, r.width() + by.x()), std::max(24.0, r.height() + by.y()));
        // A picture keeps its proportions.
        if (e.type == "image") {
            const double scale = by.x() ? size.width() / r.width() : size.height() / r.height();
            size = r.size() * scale;
        }
        e.a = r.topLeft();
        e.b = e.a + QPointF(size.width(), size.height());
        makeRoom(e);
    });
}

void BoardItem::copyImage(bool all) {
    const auto items = all || m_selection.isEmpty() ? m_items : chosen();
    if (items.isEmpty()) return;
    BoardItem part;
    part.m_family = m_family;
    part.m_items = items;
    const auto area = part.bounds();
    const double scale = std::min(2.0, 6000 / std::max(area.width(), area.height()));
    QImage image((area.size() * scale).toSize(), QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    painter.scale(scale, scale);
    painter.translate(-area.topLeft());
    part.draw(&painter, items, true);
    painter.end();
    QGuiApplication::clipboard()->setImage(image);
}

void BoardItem::grow(int side) {
    if (m_selection.size() != 1 || m_mode != Idle || side < 0 || side > 3) return;
    const auto from = m_items[indexOf(*m_selection.begin())];
    if (!isClosed(from) || from.locked) return;
    const auto before = m_items;
    Element e = from;
    e.id = m_next++;
    e.text.clear();
    e.image.clear();
    e.picture.reset();
    e.group = 0;
    QRectF r = box(from);
    if (e.type == "image" || e.type == "link") { e.type = "rect"; r = QRectF(r.center() - QPointF(70, 40), QSizeF(140, 80)); }
    const bool across = side % 2 == 0;
    const QRectF was = box(from);
    const double away = (across ? was.width() + r.width() : was.height() + r.height()) / 2 + 80;
    r.translate((across ? QPointF(away, 0) : QPointF(0, away)) * (side < 2 ? 1 : -1));
    // Step aside until it covers nothing.
    const auto taken = [&] {
        return std::any_of(m_items.cbegin(), m_items.cend(), [&](const Element &o) {
            return isBox(o) && box(o).intersects(r.adjusted(-12, -12, 12, 12));
        });
    };
    for (int i = 0; i < 40 && taken(); ++i) r.translate(across ? QPointF(0, r.height() + 32) : QPointF(r.width() + 32, 0));
    e.a = r.topLeft();
    e.b = r.bottomRight();
    Element line;
    line.id = m_next++;
    line.type = "arrow";
    line.size = 0;
    line.weight = !isShape(from) ? 0 : from.weight;
    line.bend = m_bend;
    line.from = from.id;
    line.to = e.id;
    m_items << e << line;
    select({e.id});
    push(before);
    reveal(r);
    requestText(e.id, e.a);
}

void BoardItem::duplicate() { insert(chosen()); }

void BoardItem::fit() {
    if (width() <= 0 || height() <= 0) return;
    m_fitted = true;
    if (m_items.isEmpty()) {
        m_zoom = 1;
        m_offset = {-width() / 2, -height() / 2};
        emit viewChanged();
        update();
    } else {
        frame(bounds(), 1);
    }
}

void BoardItem::frame(const QRectF &area, double most) {
    // Clear of the bars above and below while drawing.
    const double room = m_editable ? std::min(64.0, height() / 6) : 0;
    m_zoom = qBound(.05, std::min(width() / area.width(), (height() - 2 * room) / area.height()), most);
    m_offset = area.center() - QPointF(width(), height()) / (2 * m_zoom);
    emit viewChanged();
    update();
}

void BoardItem::zoomToSelection() {
    QRectF area;
    for (const auto &e : chosen()) area = area.united(box(e).adjusted(-.5, -.5, .5, .5));
    if (!area.isEmpty()) frame(area.adjusted(-margin, -margin, margin, margin), 2);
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
    if (e.type == "text" || e.locked) return {};
    if (isLine(e)) return {toView(e.a), toView(e.b)};
    const auto r = box(e);
    const QPointF pad(6, 6), other(6, -6);
    return {toView(r.topLeft()) - pad, toView(r.topRight()) + other,
            toView(r.bottomRight()) + pad, toView(r.bottomLeft()) - other};
}

// The dots around a shape that grow a connected one, or start an arrow.
int BoardItem::sproutOwner() const {
    if (!m_editable || m_mode != Idle || m_editing >= 0 || m_tool != "select" || m_selection.size() > 1) return 0;
    if (indexOf(m_hover) >= 0) return m_hover;
    return m_selection.isEmpty() ? 0 : *m_selection.begin();
}

QList<QPointF> BoardItem::sprouts() const {
    const int at = indexOf(sproutOwner());
    if (at < 0) return {};
    const auto &e = m_items[at];
    if (!isClosed(e) || e.locked) return {};
    const QRectF r(toView(box(e).topLeft()), box(e).size() * m_zoom);
    if (std::min(r.width(), r.height()) < 28) return {};
    const auto c = r.center();
    return {{r.right() + sprout, c.y()}, {c.x(), r.bottom() + sprout}, {r.left() - sprout, c.y()}, {c.x(), r.top() - sprout}};
}

int BoardItem::sproutAt(const QPointF &view) const {
    const auto points = sprouts();
    for (int i = 0; i < points.size(); ++i)
        if (QLineF(points[i], view).length() <= 10) return i;
    return -1;
}

// How far `mine` should shift to line up with something near, noting the
// lines to show for it.
QPointF BoardItem::snap(const QRectF &mine, const QSet<int> &except) {
    m_guides.clear();
    const double reach = 6 / m_zoom;
    double dx = reach, dy = reach;
    const auto xs = [](const QRectF &r) { return std::array{r.center().x(), r.left(), r.right()}; };
    const auto ys = [](const QRectF &r) { return std::array{r.center().y(), r.top(), r.bottom()}; };
    QList<QRectF> others;
    for (const auto &e : std::as_const(m_items))
        if (isBox(e) && !except.contains(e.id)) others << box(e);
    for (const auto &r : std::as_const(others)) {
        for (const double x : xs(r)) for (const double m : xs(mine)) if (std::abs(x - m) < std::abs(dx)) dx = x - m;
        for (const double y : ys(r)) for (const double m : ys(mine)) if (std::abs(y - m) < std::abs(dy)) dy = y - m;
    }
    const QPointF by(dx == reach ? 0 : dx, dy == reach ? 0 : dy);
    const QRectF now = mine.translated(by);
    for (const auto &r : std::as_const(others)) {
        if (dx != reach)
            for (const double x : xs(r)) for (const double m : xs(now))
                if (std::abs(x - m) < .01) m_guides << QLineF(x, std::min(r.top(), now.top()), x, std::max(r.bottom(), now.bottom()));
        if (dy != reach)
            for (const double y : ys(r)) for (const double m : ys(now))
                if (std::abs(y - m) < .01) m_guides << QLineF(std::min(r.left(), now.left()), y, std::max(r.right(), now.right()), y);
    }
    return by;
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
    else if (sproutAt(view) >= 0) setCursor(Qt::PointingHandCursor);
    else setCursor(hit(toBoard(view)) ? Qt::SizeAllCursor : Qt::ArrowCursor);
}

void BoardItem::move(const QPointF &by) {
    for (auto &e : m_items) {
        if (!m_selection.contains(e.id) || e.locked) continue;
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
    m_moved = m_copying = false;
    m_side = -1;
    const auto p = toBoard(m_press);
    if (event->button() == Qt::RightButton) {
        setKeepMouseGrab(false);
        const int id = hit(p, true);
        setTool("select");
        if (!m_selection.contains(id)) select(id ? grouped({id}) : QSet<int>());
        emit menuRequested(m_press);
        return;
    }
    if (event->button() == Qt::MiddleButton || m_space) {
        setMode(Panning);
    } else if (m_tool == "text") {
        const int id = hit(p);
        const int at = indexOf(id);
        requestText(at >= 0 && (isLabelled(m_items[at]) || isLine(m_items[at]) || m_items[at].type == "text") ? id : 0, p);
    } else if (m_tool == "eraser") {
        setMode(Erasing);
        erase(p);
    } else if (m_tool == "select") {
        m_handle = handleAt(m_press);
        m_side = m_handle < 0 ? sproutAt(m_press) : -1;
        const int id = hit(p);
        const bool add = event->modifiers() & Qt::ShiftModifier;
        if (m_handle >= 0) {
            setMode(Resizing);
        } else if (m_side >= 0) {
            Element e;
            e.id = m_next++;
            e.type = "arrow";
            e.a = e.b = p;
            e.weight = m_weight;
            e.size = 0;
            e.bend = m_bend;
            e.from = sproutOwner();
            m_items << e;
            setMode(Drawing);
        } else if (id) {
            auto ids = m_selection;
            const auto whole = grouped({id});
            if (add && ids.contains(id)) ids.subtract(whole);
            else if (!ids.contains(id)) { if (!add) ids.clear(); ids.unite(whole); }
            select(ids);
            m_copying = event->modifiers() & Qt::AltModifier;
            setMode(Moving);
        } else {
            if (!add) select({});
            m_selectionBefore = m_selection;
            setMode(Marquee);
        }
    } else {
        Element e;
        e.id = m_next++;
        e.type = m_tool;
        e.a = e.b = p;
        e.ink = m_ink;
        e.weight = m_weight;
        e.fill = m_filled && isShape(e);
        e.dash = m_dashed && (isShape(e) || isLine(e));
        e.size = m_sizes[0];
        if (isLine(e)) e.bend = m_bend;
        // Sticky notes and the highlighter come in colour.
        if (!e.ink && (e.type == "note" || e.type == "marker")) e.ink = 2;
        if (isInk(e)) e.points << p;
        if (isLine(e)) e.from = shapeAt(p, e.id);
        m_items << e;
        setMode(Drawing);
        m_moved = isInk(e);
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
    const bool free = event->modifiers() & Qt::ControlModifier;   // of the guides
    m_guides.clear();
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
            if (!e.locked && area.contains(box(e).adjusted(-.5, -.5, .5, .5))) ids << e.id;
        select(grouped(ids));
    } else if (m_mode != Idle) {
        if (m_mode != Drawing && !m_moved && QLineF(m_press, view).length() < 4) return;
        if (m_mode == Moving) {
            if (m_copying) {
                m_copying = false;
                const auto copies = renamed(chosen(), {});
                QSet<int> ids;
                for (const auto &e : copies) ids << e.id;
                m_items += copies;
                m_base = m_items;
                select(ids);
            }
            m_items = m_base;
            QPointF by = p - start;
            if (shift) (std::abs(by.x()) > std::abs(by.y()) ? by.ry() : by.rx()) = 0;
            QRectF area;
            for (const auto &e : chosen()) if (isBox(e)) area = area.united(box(e));
            if (!free && !area.isEmpty()) {
                auto near = snap(area.translated(by), m_selection);
                if (shift) (by.x() == 0 ? near.rx() : near.ry()) = 0;
                by += near;
            }
            move(by);
        } else if (m_mode == Drawing && isInk(m_items.last())) {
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
                const bool picture = e.type == "image";
                if (!shift && !free && !picture && !isInk(e)) p += snap(QRectF(p, QSizeF()), {e.id});
                if (picture && !shift) {
                    // A picture keeps its proportions unless asked not to.
                    const double scale = std::max(16 / std::max(1.0, r.width()),
                        std::max(std::abs(p.x() - fixed.x()) / std::max(1.0, r.width()), std::abs(p.y() - fixed.y()) / std::max(1.0, r.height())));
                    const auto out = corners[(m_handle + 2) % 4] - fixed;
                    p = fixed + out * scale;
                } else if (shift && !picture) {
                    const auto d = p - fixed;
                    const double size = std::max(std::abs(d.x()), std::abs(d.y()));
                    p = fixed + QPointF(d.x() < 0 ? -size : size, d.y() < 0 ? -size : size);
                }
                if (isInk(e)) {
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
    setMode(Idle);
    setKeepMouseGrab(false);
    if (mode == Drawing) {
        auto &e = m_items.last();
        const int id = e.id;
        const bool sticky = e.type == "note";
        if (m_side >= 0 && QLineF(m_press, m_last).length() < 5) {
            const int side = m_side, owner = e.from;
            m_items = m_before;
            select({owner});
            m_side = -1;
            grow(side);
            return;
        }
        if (!isInk(e)) {
            // A click without a drag still puts a shape down, at a usable size.
            if (QLineF(m_press, m_last).length() < 5) {
                if (isLine(e)) { m_items = m_before; update(); return; }
                const QPointF half = sticky ? QPointF(80, 80) : QPointF(70, 40);
                e.b = e.a + half;
                e.a -= half;
            }
            const auto r = QRectF(e.a, e.b).normalized();
            if (isClosed(e)) { e.a = r.topLeft(); e.b = r.bottomRight(); }
            if (!m_keepTool) setTool("select");
            settle();
            if (!m_keepTool) select({id});
        }
        push(m_before);
        if (sticky && !m_keepTool) requestText(id, {});
    } else if ((mode == Moving || mode == Resizing || mode == Erasing) && m_moved) {
        for (auto &e : m_items)
            if (isClosed(e)) {
                const auto r = QRectF(e.a, e.b).normalized();
                e.a = r.topLeft();
                e.b = r.bottomRight();
                if (mode == Resizing && m_selection.contains(e.id)) makeRoom(e);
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
    if (sproutAt(event->position()) >= 0) return;
    if (at >= 0 && m_items[at].type == "link") { emit noteRequested(m_items[at].text); return; }
    if (at >= 0 && (isInk(m_items[at]) || m_items[at].type == "image")) return;
    requestText(id, p);
}

void BoardItem::requestText(int id, const QPointF &at) {
    m_editing = id;
    m_textAt = at;
    Element e;
    e.size = m_sizes[1];
    e.ink = m_ink;
    if (id) {
        e = m_items[indexOf(id)];
        select(grouped({id}));
    }
    const bool centered = id && e.type != "text";
    const double line = QFontMetricsF(face(m_family, e.size)).lineSpacing();
    if (!id) m_textAt.ry() -= line / 2;
    QRectF r = id ? box(e) : QRectF(m_textAt, QSizeF(8, line));
    if (centered) {
        const double width = labelWidth(e);
        r = QRectF(label(e).center() - QPointF(width, line) / 2, QSizeF(width, line));
    }
    update();
    emit textRequested({toView(r.topLeft()), r.size() * m_zoom}, e.text, letters[e.size] * m_zoom, centered, e.type == "note" ? 0 : e.ink);
}

void BoardItem::editText() {
    if (m_selection.size() != 1 || m_mode != Idle) return;
    const auto &e = m_items[indexOf(*m_selection.begin())];
    if (e.type == "link") emit noteRequested(QString(e.text));
    else if (!e.locked && !isInk(e) && e.type != "image") requestText(e.id, e.a);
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
        if (at < m_items.size() && m_items[at].id == id) makeRoom(m_items[at]);
        push(before);
    } else if (!text.isEmpty()) {
        Element e;
        e.id = m_next++;
        e.type = "text";
        e.a = e.b = m_textAt;
        e.text = text;
        e.ink = m_ink;
        e.size = m_sizes[1];
        m_items << e;
        select({e.id});
        push(before);
    }
    update();
}

void BoardItem::hoverMoveEvent(QHoverEvent *event) {
    if (m_mode != Idle) return;
    m_last = event->position();
    // The dots stay while the pointer is on the way to them.
    const auto p = toBoard(m_last);
    int over = m_tool == "select" ? hit(p) : 0;
    if (const int at = indexOf(over); at < 0 || !isClosed(m_items[at])) over = 0;
    const double around = (sprout + 14) / m_zoom;
    if (const int at = indexOf(m_hover); !over && at >= 0 && box(m_items[at]).adjusted(-around, -around, around, around).contains(p)) over = m_hover;
    m_hover = over;
    updateCursor(m_last);
    update();
}

void BoardItem::hoverLeaveEvent(QHoverEvent *) {
    m_hover = 0;
    update();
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
    const bool alt = event->modifiers() & Qt::AltModifier;
    if (event->modifiers() & Qt::MetaModifier) return false;
    // Mid-drag only Esc counts: anything else could pull the shape from under it.
    const bool ready = m_mode == Idle || k == Qt::Key_Escape || k == Qt::Key_Space;
    const auto run = [act, ready](auto f) { if (act && ready) f(); return true; };
    if (alt) {
        const double by = shift ? 24 : 8;
        switch (ctrl ? 0 : k) {
        case Qt::Key_Left: return run([&] { stretch({-by, 0}); });
        case Qt::Key_Right: return run([&] { stretch({by, 0}); });
        case Qt::Key_Up: return run([&] { stretch({0, -by}); });
        case Qt::Key_Down: return run([&] { stretch({0, by}); });
        }
        return false;
    }
    if (ctrl) {
        switch (k) {
        case Qt::Key_Z: return run([&] { shift ? redo() : undo(); });
        case Qt::Key_Y: return run([&] { redo(); });
        case Qt::Key_D: return run([&] { duplicate(); });
        case Qt::Key_C: return run([&] { shift ? copyImage() : copy(); });
        case Qt::Key_X: return run([&] { cut(); });
        case Qt::Key_V: return run([&] { paste(); });
        case Qt::Key_A: return run([&] { selectAll(); });
        case Qt::Key_G: return run([&] { toggleGroup(); });
        case Qt::Key_L: return run([&] { toggleLock(); });
        case Qt::Key_Right: return run([&] { grow(0); });
        case Qt::Key_Down: return run([&] { grow(1); });
        case Qt::Key_Left: return run([&] { grow(2); });
        case Qt::Key_Up: return run([&] { grow(3); });
        case Qt::Key_1: return run([&] { zoomBy(1 / m_zoom); });
        case Qt::Key_2: return run([&] { zoomToSelection(); });
        case Qt::Key_0: return run([&] { fit(); });
        case Qt::Key_Plus: case Qt::Key_Equal: return run([&] { zoomBy(1.2); });
        case Qt::Key_Minus: return run([&] { zoomBy(1 / 1.2); });
        }
        return false;
    }
    static const QHash<int, QString> tools{{Qt::Key_V, "select"}, {Qt::Key_P, "pen"}, {Qt::Key_R, "rect"},
        {Qt::Key_O, "ellipse"}, {Qt::Key_C, "ellipse"}, {Qt::Key_D, "diamond"}, {Qt::Key_A, "arrow"}, {Qt::Key_L, "line"},
        {Qt::Key_T, "text"}, {Qt::Key_E, "eraser"},
        {Qt::Key_S, "note"}, {Qt::Key_H, "marker"}};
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
    case Qt::Key_Tab: return run([&] { this->step(shift ? -1 : 1); });
    case Qt::Key_Backtab: return run([&] { this->step(-1); });
    case Qt::Key_F6: return run([&] { emit barRequested(); });
    case Qt::Key_F10: if (!shift) return false; [[fallthrough]];
    case Qt::Key_Menu: return run([&] {
        const auto at = picked();
        emit menuRequested(m_selection.isEmpty() ? QPointF(width(), height()) / 2
            : QPointF(at["x"].toDouble() + at["width"].toDouble() / 2, at["y"].toDouble() + at["height"].toDouble() / 2));
    });
    case Qt::Key_I: return run([&] { emit insertRequested("picture"); });
    case Qt::Key_N: return run([&] { emit insertRequested("note"); });
    case Qt::Key_Question: return run([&] { emit helpRequested(); });
    case Qt::Key_BracketRight: return run([&] { arrange(true); });
    case Qt::Key_BracketLeft: return run([&] { arrange(false); });
    case Qt::Key_Space: return run([&] { m_space = true; updateCursor(m_last); });
    case Qt::Key_Return: case Qt::Key_Enter: return run([&] {
        m_tool == "select" ? editText() : place();
    });
    case Qt::Key_Escape: return run([&] {
        if (m_mode != Idle) {
            dropGesture();
        } else if (m_tool != "select") setTool("select");
        else if (!m_selection.isEmpty()) select({});
        else emit closeRequested();
        update();
    });
    }
    return false;
}

void BoardItem::draw(QPainter *painter, const QList<Element> &items, bool print) const {
    const QColor paper = print ? QColor(Qt::white) : m_paper;
    for (const auto &e : items) {
        const auto ink = color(e.ink, print);
        const auto r = box(e);
        if (e.type == "image") {
            if (e.picture) painter->drawImage(r, e.picture->image);
            continue;
        }
        if (e.type == "link") {
            const auto font = face(m_family, e.size);
            const QFontMetricsF metrics(font);
            painter->setPen(QPen(mix(ink, paper, .5), 1.5));
            painter->setBrush(mix(ink, paper, .07));
            painter->drawPath(outline(e));
            painter->setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(pageMark(r));
            painter->setFont(font);
            painter->setPen(color(0, print));
            painter->drawText(QPointF(r.left() + 36, r.center().y() - metrics.height() / 2 + metrics.ascent()),
                              metrics.elidedText(noteTitle(e.text), Qt::ElideRight, labelWidth(e)));
            continue;
        }
        if (e.type != "text") {
            auto line = ink, fill = ink;
            fill.setAlphaF(.16f);
            if (e.type == "marker") line.setAlphaF(.35f);
            if (e.type == "note") fill = mix(ink, paper, .34);
            QPen pen(line, strokeOf(e), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            const QPen solid = pen;
            if (e.dash) pen.setDashPattern(dashes(e));
            painter->setPen(e.type == "note" ? QPen(Qt::NoPen) : pen);
            painter->setBrush(e.type == "note" || (e.fill && isShape(e)) ? QBrush(fill) : QBrush(Qt::NoBrush));
            if (isLine(e)) {
                painter->drawPath(route(e));
                painter->setPen(solid);
                painter->drawPath(arrowhead(e));
            } else {
                painter->drawPath(outline(e));
            }
        }
        if (e.text.isEmpty() || e.id == m_editing) continue;
        const auto font = face(m_family, e.size);
        const QFontMetricsF metrics(font);
        const bool centered = e.type != "text";
        const auto lines = wrapped(e.text, font, centered ? labelWidth(e) : 0);
        const QRectF words = centered ? label(e) : r;
        if (isLine(e)) painter->fillRect(words, paper);
        painter->setFont(font);
        painter->setPen(e.type == "note" ? color(0, print) : ink);
        double y = centered ? words.center().y() - metrics.lineSpacing() * lines.size() / 2 : words.top();
        for (const auto &line : lines) {
            const double x = centered ? words.center().x() - metrics.horizontalAdvance(line) / 2 : words.left();
            painter->drawText(QPointF(x, y + metrics.ascent()), line);
            y += metrics.lineSpacing();
        }
    }
}

void BoardItem::paint(QPainter *painter) {
    painter->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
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
    draw(painter, m_items, false);
    painter->restore();
    if (!m_editable) return;
    painter->setPen(QPen(m_accent, 1));
    painter->setBrush(Qt::NoBrush);
    for (const auto &e : std::as_const(m_items)) {
        if (!m_selection.contains(e.id) || (isLine(e) && (m_selection.size() == 1 || e.from || e.to))) continue;
        const auto r = box(e);
        painter->drawRect(QRectF(toView(r.topLeft()), r.size() * m_zoom).adjusted(-6, -6, 6, 6));
    }
    painter->setBrush(m_accent);
    for (const auto &p : handles()) painter->drawEllipse(p, 4.5, 4.5);
    // Rings that fill in under the pointer: click for a connected shape, drag for an arrow.
    const auto grows = sprouts();
    const int over = sproutAt(m_last);
    for (int i = 0; i < grows.size(); ++i) {
        const auto &p = grows[i];
        const double size = i == over ? 8 : 3.5;
        painter->setPen(Qt::NoPen);
        painter->setBrush(m_accent);
        painter->setOpacity(i == over ? 1 : .55);
        painter->drawEllipse(p, size, size);
        if (i != over) continue;
        painter->setPen(QPen(m_paper, 1.6, Qt::SolidLine, Qt::RoundCap));
        painter->drawLine(p - QPointF(3.5, 0), p + QPointF(3.5, 0));
        painter->drawLine(p - QPointF(0, 3.5), p + QPointF(0, 3.5));
    }
    painter->setOpacity(1);
    painter->setPen(QPen(m_accent, 1));
    for (const auto &g : std::as_const(m_guides)) painter->drawLine(toView(g.p1()), toView(g.p2()));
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
