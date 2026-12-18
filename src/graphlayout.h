#pragma once

#include "graphmodel.h"
#include <QPointF>
#include <QTimer>

class GraphLayout {
public:
    explicit GraphLayout(quint32 seed = 17) : m_seed(seed) {}
    void setGraph(const GraphData &graph);
    void setForces(const QVariantMap &settings);
    void pin(const QString &key, QPointF point);
    void unpin();
    bool step();
    const QList<QPointF> &positions() const { return m_positions; }
    bool settled() const { return m_heat < 0.01; }

private:
    GraphData m_graph;
    quint32 m_seed;
    QList<QPointF> m_positions, m_velocity;
    QHash<QString, QPointF> m_pins;
    double m_heat = 0, m_center = 0.003, m_repel = 54, m_link = 0.08, m_distance = 68;
};

// Lives entirely on the worker thread, including the timer. Frames are
// implicitly shared and versioned so filtering never reuses stale node ids.
class GraphWorker : public QObject {
    Q_OBJECT
public:
    GraphWorker();
    void rebuild(const NoteIndex &index, const QVariantMap &options, int revision);
    void setForces(const QVariantMap &settings);
    void pin(const QString &key, QPointF point);
    void unpin();
signals:
    void frame(int revision, const GraphData &graph, const QList<QPointF> &positions, bool settled);

private:
    void tick();
    GraphModel m_model;
    GraphLayout m_layout;
    GraphData m_graph;
    int m_revision = 0;
    QTimer m_timer{this};
};
