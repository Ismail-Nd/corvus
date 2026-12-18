#include "graphitem.h"

#include <QGuiApplication>
#include <QHoverEvent>
#include <QPainter>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGSimpleTextureNode>
#include <QSGVertexColorMaterial>
#include <QStyleHints>
#include <cmath>

GraphItem::GraphItem(QQuickItem *parent) : QQuickItem(parent), m_worker(new GraphWorker) {
    setFlag(ItemHasContents);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setClip(true);
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &GraphWorker::frame, this,
            [this](int revision, const GraphData &graph, const QList<QPointF> &points, bool settled) {
        if (revision != m_revision)
            return;
        const bool changed = m_graph.nodes.constData() != graph.nodes.constData() || graph.error != m_graph.error;
        m_graph = graph;
        m_positions = points;
        if (changed) {
            hover(-1);
            m_pressed = -1;
            emit graphChanged();
        }
        if (m_settled != settled) {
            m_settled = settled;
            emit settledChanged();
        }
        if (m_fit)
            fit();
        update();
    });
    connect(this, &GraphItem::filtersChanged, this, [this] { m_fit = true; refresh(); });
    connect(this, &GraphItem::forcesChanged, this, [this] {
        QMetaObject::invokeMethod(m_worker, [w = m_worker, settings = m_forces] { w->setForces(settings); });
    });
    connect(this, &GraphItem::displayChanged, this, [this] {
        m_size = m_display.value("size", 1).toDouble();
        update();
    });
    connect(this, &GraphItem::currentPathChanged, this, &GraphItem::update);
    m_thread.start();
}

GraphItem::~GraphItem() {
    m_thread.quit();
    m_thread.wait();
}

void GraphItem::setLibrary(NotesLibrary *library) {
    if (m_library == library)
        return;
    if (m_library)
        disconnect(m_library, nullptr, this, nullptr);
    m_library = library;
    if (library)
        connect(library, &NotesLibrary::indexChanged, this, &GraphItem::refresh);
    emit libraryChanged();
    refresh();
}

void GraphItem::refresh() {
    const NoteIndex index = m_library ? m_library->index() : NoteIndex{};
    QMetaObject::invokeMethod(m_worker, [w = m_worker, index, filters = m_filters, revision = ++m_revision] {
        w->rebuild(index, filters, revision);
    });
}

QPointF GraphItem::nodePosition(int index) const {
    return m_offset + m_positions.value(index) * m_zoom;
}

double GraphItem::radius(int i) const {
    return m_size * (3 + std::sqrt(m_graph.nodes[i].degree) * 1.2) * qBound(0.45, std::sqrt(m_zoom), 2.);
}

void GraphItem::geometryChange(const QRectF &now, const QRectF &old) {
    QQuickItem::geometryChange(now, old);
    if (now.size() != old.size() && m_fit)
        fit();
}

void GraphItem::fit() {
    m_fit = true;
    if (m_positions.isEmpty() || width() < 1 || height() < 1)
        return;
    auto low = m_positions.first(), high = low;
    for (const auto p : std::as_const(m_positions)) {
        low = {std::min(low.x(), p.x()), std::min(low.y(), p.y())};
        high = {std::max(high.x(), p.x()), std::max(high.y(), p.y())};
    }
    const double pad = std::min({48., width() / 8, height() / 8});
    const auto span = high - low;
    m_zoom = std::min({2.0, (width() - 2 * pad) / std::max(1., span.x()),
                            (height() - 2 * pad) / std::max(1., span.y())});
    m_offset = boundingRect().center() - (low + high) * (m_zoom / 2);
    emit zoomChanged();
    update();
}

void GraphItem::unpin() {
    QMetaObject::invokeMethod(m_worker, &GraphWorker::unpin);
    fit();
}

void GraphItem::zoomAt(double factor, QPointF point) {
    m_fit = false;
    const double zoom = qBound(0.005, m_zoom * factor, 12.);
    m_offset = point + (m_offset - point) * (zoom / m_zoom);
    m_zoom = zoom;
    emit zoomChanged();
    update();
}

void GraphItem::magnify(double factor) { zoomAt(factor, boundingRect().center()); }

int GraphItem::hit(QPointF position) const {
    int index = -1;
    double best = std::numeric_limits<double>::max();
    for (int i = 0; i < count(); ++i) {
        const auto delta = position - nodePosition(i);
        const double d2 = QPointF::dotProduct(delta, delta);
        if (d2 >= best)
            continue;
        const auto r = std::max(7., radius(i) + 3);
        if (d2 <= r * r) {
            best = d2;
            index = i;
        }
    }
    return index;
}

void GraphItem::hover(int index) {
    if (index == m_hover)
        return;
    m_hover = index;
    setCursor(index >= 0 ? Qt::PointingHandCursor : Qt::OpenHandCursor);
    update();
}

void GraphItem::hoverMoveEvent(QHoverEvent *event) {
    hover(hit(event->position()));
    const auto path = m_hover >= 0 && m_graph.nodes.at(m_hover).kind == GraphData::Note
                      ? m_graph.nodes.at(m_hover).key : QString();
    emit preview(path, event->position(), int(event->modifiers()));
}

void GraphItem::hoverLeaveEvent(QHoverEvent *) {
    hover(-1);
    emit preview({}, {}, 0);
}

void GraphItem::mousePressEvent(QMouseEvent *event) {
    forceActiveFocus();
    m_start = event->position();
    m_origin = m_offset;
    m_pressed = hit(m_start);
    m_drag = false;
    emit preview({}, {}, 0);
}

void GraphItem::mouseMoveEvent(QMouseEvent *event) {
    const auto delta = event->position() - m_start;
    if (!m_drag && delta.manhattanLength() < QGuiApplication::styleHints()->startDragDistance())
        return;
    m_drag = true;
    m_fit = false;
    setCursor(Qt::ClosedHandCursor);
    if (m_pressed >= 0) {
        const auto key = m_graph.nodes.at(m_pressed).key;
        const auto point = (event->position() - m_offset) / m_zoom;
        QMetaObject::invokeMethod(m_worker, [w = m_worker, key, point] { w->pin(key, point); });
    } else {
        m_offset = m_origin + delta;
        update();
    }
}

void GraphItem::mouseReleaseEvent(QMouseEvent *event) {
    const int index = std::exchange(m_pressed, -1);
    setCursor(index >= 0 ? Qt::PointingHandCursor : Qt::OpenHandCursor);
    if (!m_drag && index >= 0 && m_graph.nodes.at(index).kind == GraphData::Note)
        emit activated(QUrl::fromLocalFile(m_graph.nodes.at(index).key), event->modifiers().testFlag(Qt::ControlModifier));
}

void GraphItem::wheelEvent(QWheelEvent *event) {
    zoomAt(std::pow(1.15, event->angleDelta().y() / 120.), event->position());
    event->accept();
}

namespace {
QColor graphColor(QColor color, double alpha) {
    color.setAlphaF(alpha);
    return color;
}

// One triangle batch for the entire graph, plus a single texture for
// collision-checked labels. Qt's software backend ignores custom geometry,
// so it draws the same primitives into the label texture instead.
class Batch {
    using Vertex = QSGGeometry::ColoredPoint2D;
    QList<Vertex> vertices;
    QPainter *painter;

    void vertex(QPointF p, QRgb color) {
        vertices.append({float(p.x()), float(p.y()), uchar(qRed(color)), uchar(qGreen(color)),
                         uchar(qBlue(color)), uchar(qAlpha(color))});
    }

public:
    Batch(QPainter *software, int count) : painter(software) {
        if (!painter)
            vertices.reserve(count * 120);
    }

    void line(QPointF a, QPointF b, double width, QColor color) {
        if (painter) {
            painter->setPen(QPen(color, width));
            painter->drawLine(a, b);
            return;
        }
        const auto d = b - a;
        const auto n = QPointF(-d.y(), d.x()) * (width / (2 * std::max(0.01, std::hypot(d.x(), d.y()))));
        const auto c = qPremultiply(color.rgba());
        vertex(a - n, c); vertex(a + n, c); vertex(b - n, c);
        vertex(a + n, c); vertex(b + n, c); vertex(b - n, c);
    }

    void circle(QPointF center, double r, QColor color, bool ring) {
        if (painter) {
            painter->setPen(ring ? QPen(color, 1.6) : QPen(Qt::NoPen));
            painter->setBrush(ring ? QBrush(Qt::NoBrush) : QBrush(color));
            painter->drawEllipse(center, r, r);
            return;
        }
        static const auto directions = [] {
            std::array<QPointF, 25> points;
            for (int i = 0; i <= 24; ++i)
                points[i] = {std::cos(i * M_PI / 12), std::sin(i * M_PI / 12)};
            return points;
        }();
        const auto c = qPremultiply(color.rgba());
        const int stride = r > 5 ? 1 : 2;
        for (int i = 0; i < 24; i += stride) {
            const auto u = directions[i], v = directions[i + stride];
            const auto a = center + u * (r - 0.4), b = center + v * (r - 0.4);
            const auto x = a + u, y = b + v;
            if (ring) {
                const auto l = a - u * 1.2, h = b - v * 1.2;
                vertex(l, c); vertex(h, c); vertex(a, c);
                vertex(a, c); vertex(h, c); vertex(b, c);
            } else {
                vertex(center, c); vertex(a, c); vertex(b, c);
            }
            vertex(a, c); vertex(x, 0); vertex(y, 0);
            vertex(a, c); vertex(y, 0); vertex(b, c);
        }
    }

    void appendTo(QSGNode *root) const {
        if (vertices.isEmpty())
            return;
        auto *node = new QSGGeometryNode;
        auto *geo = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), vertices.size());
        geo->setDrawingMode(QSGGeometry::DrawTriangles);
        std::copy(vertices.cbegin(), vertices.cend(), geo->vertexDataAsColoredPoint2D());
        node->setGeometry(geo);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
        root->appendChildNode(node);
    }
};
}

QSGNode *GraphItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    delete old;
    if (!count() || width() < 1 || height() < 1)
        return nullptr;
    const auto ink = m_display.value("ink", QColor(Qt::gray)).value<QColor>();
    const auto accent = m_display.value("accent", QColor(Qt::blue)).value<QColor>();
    const auto lineWidth = m_display.value("width", 1).toDouble();
    const auto arrows = m_display.value("arrows").toBool();
    const double opacityFactor = qBound(0., (m_zoom - m_display.value("threshold", 1.5).toDouble()) * 4., 1.);
    const bool software = window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software;
    const auto dpr = window()->effectiveDevicePixelRatio();
    QImage image;
    QPainter painter;
    if (software || m_hover >= 0 || opacityFactor > 0) {
        image = QImage((size() * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::transparent);
        painter.begin(&image);
        painter.setRenderHint(QPainter::Antialiasing);
    }
    Batch batch(software ? &painter : nullptr, count());
    QList<bool> highlighted(count(), false);
    if (m_hover >= 0)
        highlighted[m_hover] = true;
    const auto bounds = boundingRect();
    for (const auto edge : std::as_const(m_graph.edges)) {
        const bool hot = edge.from == m_hover || edge.to == m_hover;
        if (hot)
            highlighted[edge.from] = highlighted[edge.to] = true;
        const auto a = nodePosition(edge.from), b = nodePosition(edge.to);
        if (!bounds.intersects(QRectF(a, b).normalized().adjusted(-2, -2, 2, 2)))
            continue;
        const auto color = hot ? graphColor(accent, 0.6) : graphColor(ink, m_hover < 0 ? 0.12 : 0.025);
        batch.line(a, b, lineWidth, color);
        if (arrows) {
            const auto delta = b - a;
            const auto length = std::hypot(delta.x(), delta.y());
            if (length < radius(edge.to) + 12)
                continue;
            const auto u = delta / length, side = QPointF(-u.y(), u.x()) * 3;
            const auto tip = b - u * (radius(edge.to) + 2);
            batch.line(tip, tip - u * 5 + side, lineWidth, color);
            batch.line(tip, tip - u * 5 - side, lineWidth, color);
        }
    }

    QList<int> labels;
    for (int i = 0; i < count(); ++i) {
        const auto p = nodePosition(i);
        const auto r = radius(i);
        if (!bounds.adjusted(-r, -r, r, r).contains(p))
            continue;
        const auto &node = m_graph.nodes.at(i);
        const bool current = node.key == m_current;
        const auto color = highlighted[i] || current ? accent : m_hover >= 0 ? graphColor(ink, 0.15)
            : node.color.isValid() ? node.color : graphColor(ink, 0.55);
        batch.circle(p, r, color, node.kind == GraphData::Missing);
        if (current)
            batch.circle(p, r + 4, accent, true);
        if (highlighted[i] || (m_hover < 0 && opacityFactor > 0)) {
            if (i == m_hover || current)
                labels.prepend(i);
            else
                labels.append(i);
        }
    }

    auto *root = new QSGNode;
    batch.appendTo(root);
    if (!image.isNull()) {
        QFont font(m_display.value("family").toString());
        font.setPixelSize(m_display.value("pixels", 11).toInt());
        painter.setFont(font);
        painter.setPen(graphColor(ink, m_hover >= 0 ? 0.9 : opacityFactor * 0.65));
        const QFontMetrics metrics(font);
        QRegion taken;
        int printed = 0;
        for (int i : std::as_const(labels)) {
            const auto title = metrics.elidedText(m_graph.nodes.at(i).title, Qt::ElideRight, 150);
            const auto pos = nodePosition(i);
            auto rect = QRect(0, 0, metrics.horizontalAdvance(title) + 4, metrics.height() + 2);
            rect.moveTopLeft({qRound(pos.x() - rect.width() / 2.), qRound(pos.y() + radius(i) + 4)});
            if (rect.bottom() > height())
                rect.moveBottom(qRound(pos.y() - radius(i) - 4));
            rect.moveLeft(qBound(0, rect.left(), std::max(0, int(width()) - rect.width())));
            if (taken.intersects(rect))
                continue;
            painter.drawText(rect, Qt::AlignCenter, title);
            taken += rect;
            if (++printed == 160)
                break;
        }
        painter.end();
        auto *texture = new QSGSimpleTextureNode;
        texture->setTexture(window()->createTextureFromImage(image));
        texture->setOwnsTexture(true);
        texture->setRect(bounds);
        root->appendChildNode(texture);
    }
    return root;
}
