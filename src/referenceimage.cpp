#include "referenceimage.h"
#include <QImageReader>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QtConcurrent/QtConcurrentRun>

ReferenceImage::ReferenceImage(QQuickItem *parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    connect(&m_decoder, &QFutureWatcher<QImage>::finished, this, [this] {
        m_image = m_decoder.result();
        m_failed = m_image.isNull();
        setImplicitSize(m_image.width(), m_image.height());
        emit loaded();
        update();
    });
}

void ReferenceImage::load(const QUrl &url) {
    m_decoder.setFuture(QtConcurrent::run([path = url.toLocalFile()] {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        return reader.read();
    }));
}

QSGNode *ReferenceImage::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = static_cast<QSGImageNode *>(old);
    if (!ready() || boundingRect().isEmpty()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        auto *texture = window()->createTextureFromImage(m_image);
        if (!texture)
            return nullptr;
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setTexture(texture);
        node->setFiltering(QSGTexture::Linear);
    }
    node->setRect(boundingRect());
    return node;
}
