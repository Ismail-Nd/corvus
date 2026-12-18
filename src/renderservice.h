#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTimer>
#include <QUrl>

// One lightweight client per Live pane or reader, one lazy worker for the app.
class RenderService : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QVariantList overlays READ overlays NOTIFY overlaysChanged)
    Q_PROPERTY(QString masked READ masked NOTIFY sourceChanged)
    Q_PROPERTY(int revision READ revision NOTIFY ready)
public:
    explicit RenderService(QObject *parent = nullptr);
    QString source() const { return m_source; }
    QString masked() const { return m_masked; }
    int revision() const { return m_revision; }
    QVariantList overlays() const { return m_overlays; }
    void setSource(const QString &text);
    Q_INVOKABLE void theme(QColor ink, QColor accent, QColor paper);
    Q_INVOKABLE void layout(QQuickTextDocument *document, int caret, int base, int width);
    Q_INVOKABLE QVariantMap expand(QVariantMap page, int base, int width, int limit, int revision) const;
    static bool available();

signals:
    void sourceChanged();
    void overlaysChanged();
    void ready();

private:
    struct Snippet {
        int start, end;
        QString kind, text, marker;
        QByteArray key;
        QUrl image;
        QSize size;
        QString error;
        QSizeF scaled(int base, int width, int limit) const;
    };
    void parse();
    void request();
    void refresh();
    bool m_unavailable = false;
    QString m_source, m_masked;
    QColor m_ink, m_accent, m_paper;
    QList<Snippet> m_items;
    QTimer m_debounce, m_refresh;
    int m_revision = 0;
    QPointer<QTextDocument> m_doc;
    int m_caret = 0, m_base = 14, m_width = 0;
    QVariantList m_overlays;
    QList<QTextBlock> m_formatted;
};
