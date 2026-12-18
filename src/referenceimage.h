#pragma once

#include <QFutureWatcher>
#include <QImage>
#include <QQuickItem>

// Decode away from the UI thread. A failed decode is normal view state, not
// a QML Image warning. Keep one texture even when zoomed far into a photo.
class ReferenceImage : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(bool failed READ failed NOTIFY loaded)
    Q_PROPERTY(bool ready READ ready NOTIFY loaded)
public:
    explicit ReferenceImage(QQuickItem *parent = nullptr);
    Q_INVOKABLE void load(const QUrl &url);
    bool failed() const { return m_failed; }
    bool ready() const { return !m_image.isNull(); }
signals:
    void loaded();
protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
private:
    QFutureWatcher<QImage> m_decoder;
    QImage m_image;
    bool m_failed = false;
};
