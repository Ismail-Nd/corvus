#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QQuickTextDocument>
#include <QTextDocument>
#include <QTimer>
#include <QTextBlockFormat>

// Layout observations only. None of the items painted by the editor are
// inserted into the text, even temporarily.
class BlockDecorations : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(int caret READ caret WRITE setCaret NOTIFY caretChanged)
    Q_PROPERTY(QPoint location READ location NOTIFY locationChanged)
    Q_PROPERTY(QRectF viewport READ viewport WRITE setViewport NOTIFY viewportChanged)
public:
    explicit BlockDecorations(QObject *parent = nullptr);
    Q_INVOKABLE void attach(QQuickTextDocument *quick);
    Q_INVOKABLE int words(const QString &text) const;
    Q_INVOKABLE void copyCode(int position) const;
    // Called when the editor's font changes, since margins follow its size.
    Q_INVOKABLE void scheduleSpacing();
    Q_INVOKABLE void settleSpacing();
    QString mode() const { return m_mode; }
    int caret() const { return m_caret; }
    QPoint location() const { return m_location; }
    QRectF viewport() const { return m_viewport; }
    void setMode(const QString &mode);
    void setCaret(int position);
    void setViewport(const QRectF &rect);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
signals:
    void modeChanged();
    void caretChanged();
    void locationChanged();
    void viewportChanged();
private:
    void refresh();
    void updateLocation();
    void applyMode();
    // Block spacing (redesign spec §8.1): real block margins, computed from
    // the text alone and folded into the edit that needed them, so an undo
    // takes the text and its spacing back together and nothing extra lands
    // on the undo stack. Never changes a character.
    void applySpacing();
    QTimer m_spacing;
    bool m_applyingSpacing = false;
    QTimer m_batch;
    QPointer<QTextDocument> m_doc;
    QString m_mode = QStringLiteral("live");
    int m_caret = 0;
    QPoint m_location{1, 1};
    QRectF m_viewport;
    struct Row {
        QString kind;
        QRectF rect;
        int position;
        QVariant detail;
    };
    QList<Row> m_rows;
};
