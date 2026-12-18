#pragma once

#include "graphlayout.h"
#include "noteslibrary.h"
#include <QPointer>
#include <QQuickItem>
#include <QThread>

class GraphItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(NotesLibrary *library READ library WRITE setLibrary NOTIFY libraryChanged)
    Q_PROPERTY(QVariantMap filters MEMBER m_filters NOTIFY filtersChanged)
    Q_PROPERTY(QVariantMap forces MEMBER m_forces NOTIFY forcesChanged)
    Q_PROPERTY(QVariantMap display MEMBER m_display NOTIFY displayChanged)
    Q_PROPERTY(QString currentPath MEMBER m_current NOTIFY currentPathChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY zoomChanged)
    Q_PROPERTY(int count READ count NOTIFY graphChanged)
    Q_PROPERTY(QString error READ error NOTIFY graphChanged)
    Q_PROPERTY(bool settled READ settled NOTIFY settledChanged)
public:
    explicit GraphItem(QQuickItem *parent = nullptr);
    ~GraphItem() override;
    NotesLibrary *library() const { return m_library; }
    void setLibrary(NotesLibrary *library);
    double zoom() const { return m_zoom; }
    int count() const { return m_graph.nodes.size(); }
    QString error() const { return m_graph.error; }
    bool settled() const { return m_settled; }
    Q_INVOKABLE void fit();
    Q_INVOKABLE void unpin();
    Q_INVOKABLE void magnify(double factor);
    QPointF nodePosition(int index) const;

signals:
    void libraryChanged();
    void filtersChanged();
    void forcesChanged();
    void displayChanged();
    void currentPathChanged();
    void zoomChanged();
    void graphChanged();
    void settledChanged();
    void activated(const QUrl &url, bool newTab);
    void preview(const QString &path, QPointF point, int modifiers);

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &old) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void refresh();
    void zoomAt(double factor, QPointF point);
    int hit(QPointF position) const;
    double radius(int i) const;
    void hover(int index);
    QPointer<NotesLibrary> m_library;
    GraphWorker *m_worker;
    QThread m_thread;
    GraphData m_graph;
    QList<QPointF> m_positions;
    QVariantMap m_filters, m_forces, m_display;
    QString m_current;
    int m_revision = 0, m_hover = -1, m_pressed = -1;
    bool m_fit = true, m_drag = false, m_settled = false;
    double m_zoom = 1, m_size = 1;
    QPointF m_offset, m_start, m_origin;
};
