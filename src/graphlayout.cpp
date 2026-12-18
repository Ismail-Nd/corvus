#include "graphlayout.h"
#include <cmath>

namespace {
// Barnes–Hut. Children of each square are contiguous. Aggregate distant
// squares and stop splitting coincident points at sub-pixel scale.
class Tree {
    struct Cell {
        QPointF middle, sum;
        double half;
        int count = 0, first = -1;
    };
    QList<Cell> cells;

    void insert(int i, QPointF point) {
        const Cell old = cells.at(i);
        cells[i].sum += point;
        ++cells[i].count;
        if (!old.count || old.half < 0.01)
            return;
        if (old.first < 0) {
            cells[i].first = cells.size();
            const double h = old.half / 2;
            for (int q = 0; q < 4; ++q)
                cells.append({old.middle + QPointF(q & 1 ? h : -h, q & 2 ? h : -h), {}, h});
            insert(child(i, old.sum), old.sum);
        }
        insert(child(i, point), point);
    }

    int child(int i, QPointF p) const {
        const Cell &c = cells[i];
        return c.first + (p.x() >= c.middle.x()) + 2 * (p.y() >= c.middle.y());
    }

public:
    explicit Tree(const QList<QPointF> &points) {
        double h = 1;
        for (const auto p : points)
            h = std::max({h, std::abs(p.x()), std::abs(p.y())});
        cells.reserve(points.size() * 4);
        cells.append({{}, {}, h});
        for (const auto p : points)
            insert(0, p);
    }

    QPointF repulsion(QPointF p, int i = 0) const {
        const auto &c = cells[i];
        const QPointF delta = p - c.sum / c.count;
        const double d2 = QPointF::dotProduct(delta, delta);
        if (c.first < 0 || d2 > 5 * c.half * c.half)
            return delta * (c.count / (d2 + 16));
        QPointF force;
        for (int j = c.first; j < c.first + 4; ++j)
            if (cells[j].count)
                force += repulsion(p, j);
        return force;
    }
};
}

void GraphLayout::setGraph(const GraphData &graph) {
    bool changed = graph.nodes.size() != m_graph.nodes.size() || graph.edges != m_graph.edges;
    for (int i = 0; !changed && i < graph.nodes.size(); ++i)
        changed = graph.nodes[i].key != m_graph.nodes.at(i).key;
    if (!changed)
        return;
    QHash<QString, QPointF> old;
    for (int i = 0; i < m_graph.nodes.size(); ++i)
        old.insert(m_graph.nodes.at(i).key, m_positions.at(i));

    m_graph = graph;
    m_positions.resize(graph.nodes.size());
    m_velocity.fill({}, graph.nodes.size());
    int retained = 0;
    for (int i = 0; i < graph.nodes.size(); ++i) {
        const QString &key = graph.nodes[i].key;
        const double angle = i * 2.399963229728653 + m_seed * 0.071;
        const auto start = QPointF(std::cos(angle), std::sin(angle)) * (30 * std::sqrt(i));
        m_positions[i] = m_pins.value(key, old.value(key, start));
        retained += old.contains(key);
    }
    m_heat = graph.nodes.isEmpty() ? 0 : retained ? std::max(0.35, m_heat) : 1;
}

void GraphLayout::setForces(const QVariantMap &settings) {
    m_center = settings.value("center", 1).toDouble() * 0.003;
    m_repel = settings.value("repel", 1).toDouble() * 54;
    m_link = settings.value("link", 1).toDouble() * 0.08;
    m_distance = settings.value("distance", 68).toDouble();
    m_heat = 1;
}

void GraphLayout::pin(const QString &key, QPointF point) {
    m_pins.insert(key, point);
    m_heat = std::max(m_heat, 0.5);
}

void GraphLayout::unpin() {
    m_pins.clear();
    m_heat = 1;
}

bool GraphLayout::step() {
    if (settled() || m_positions.isEmpty()) {
        m_heat = 0;
        return false;
    }
    const Tree tree(m_positions);
    const auto &positions = std::as_const(m_positions);
    const auto &nodes = std::as_const(m_graph.nodes);
    for (int i = 0; i < positions.size(); ++i) {
        const auto p = positions[i];
        m_velocity[i] = m_velocity.at(i) * 0.68 + (tree.repulsion(p) * m_repel - p * m_center) * m_heat;
    }
    for (const auto edge : std::as_const(m_graph.edges)) {
        const auto delta = positions[edge.to] - positions[edge.from];
        const double length = std::sqrt(QPointF::dotProduct(delta, delta) + 0.01);
        const auto force = delta * (m_link * m_heat * (1 - m_distance / length));
        // Keep a popular hub from receiving thousands of full-strength impulses.
        m_velocity[edge.from] += force / std::sqrt(nodes[edge.from].degree);
        m_velocity[edge.to] -= force / std::sqrt(nodes[edge.to].degree);
    }
    double movement = 0;
    for (int i = 0; i < positions.size(); ++i) {
        auto &v = m_velocity[i];
        if (!m_pins.isEmpty() && m_pins.contains(nodes[i].key)) {
            m_positions[i] = m_pins.value(nodes[i].key);
            v = {};
            continue;
        }
        const double speed2 = QPointF::dotProduct(v, v);
        if (speed2 > 225)
            v *= 15 / std::sqrt(speed2);
        m_positions[i] += v;
        movement = std::max(movement, speed2);
    }
    m_heat = movement < 0.0001 ? 0 : m_heat * 0.965;
    return true;
}

GraphWorker::GraphWorker() {
    m_timer.setInterval(16);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &GraphWorker::tick);
}

void GraphWorker::rebuild(const NoteIndex &index, const QVariantMap &options, int revision) {
    m_graph = m_model.update(index, options);
    m_revision = revision;
    m_layout.setGraph(m_graph);
    tick();
}

void GraphWorker::setForces(const QVariantMap &settings) {
    m_layout.setForces(settings);
    m_timer.start();
}

void GraphWorker::pin(const QString &key, QPointF point) {
    m_layout.pin(key, point);
    tick();
}

void GraphWorker::unpin() {
    m_layout.unpin();
    m_timer.start();
}

void GraphWorker::tick() {
    m_layout.step();
    emit frame(m_revision, m_graph, m_layout.positions(), m_layout.settled());
    if (m_layout.settled())
        m_timer.stop();
    else if (!m_timer.isActive())
        m_timer.start();
}
