#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QQuickTextDocument>
#include <QTextDocument>
#include <QTimer>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextBlock>

// Layout observations only. None of the items painted by the editor are
// inserted into the text, even temporarily.
class BlockDecorations : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(int caret READ caret WRITE setCaret NOTIFY caretChanged)
    // Extra room at each blank line between paragraphs, in ems
    // (Settings › Editor › Paragraph spacing).
    Q_PROPERTY(qreal paragraphSpacing READ paragraphSpacing WRITE setParagraphSpacing NOTIFY paragraphSpacingChanged)
    Q_PROPERTY(QPoint location READ location NOTIFY locationChanged)
    Q_PROPERTY(QRectF viewport READ viewport WRITE setViewport NOTIFY viewportChanged)
    Q_PROPERTY(int foldCount READ foldCount NOTIFY foldsChanged)
public:
    explicit BlockDecorations(QObject *parent = nullptr);
    Q_INVOKABLE void attach(QQuickTextDocument *quick);
    Q_INVOKABLE int words(const QString &text) const;
    Q_INVOKABLE void copyCode(int position) const;
    // Called when the editor's font changes, since margins follow its size.
    Q_INVOKABLE void scheduleSpacing();
    Q_INVOKABLE void settleSpacing();
    // Heading folds: a folded heading hides every line up to the next heading
    // of its level or higher. The text is untouched and nothing reaches the
    // undo history; moving the caret into a folded section opens it.
    Q_INVOKABLE bool toggleFold(int position);
    Q_INVOKABLE bool isFolded(int position) const;
    Q_INVOKABLE void setAllFolded(bool folded);
    Q_INVOKABLE QStringList foldedHeadings() const;
    Q_INVOKABLE void restoreFolds(const QStringList &headings);
    // The heading line at or above `position`, or -1.
    Q_INVOKABLE int headingAt(int position) const;
    int foldCount() const { return m_folds.size(); }
    QString mode() const { return m_mode; }
    int caret() const { return m_caret; }
    QPoint location() const { return m_location; }
    QRectF viewport() const { return m_viewport; }
    void setMode(const QString &mode);
    qreal paragraphSpacing() const { return m_paragraphSpacing; }
    void setParagraphSpacing(qreal ems);
    void setCaret(int position);
    void setViewport(const QRectF &rect);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
signals:
    void modeChanged();
    void paragraphSpacingChanged();
    void caretChanged();
    void locationChanged();
    void viewportChanged();
    void foldsChanged();
private:
    void refresh();
    void updateLocation();
    void applyMode();
    // Block spacing (redesign spec §8.1): real block margins, computed from
    // the text alone and folded into the edit that needed them, so an undo
    // takes the text and its spacing back together and nothing extra lands
    // on the undo stack. Never changes a character.
    void applySpacing();
    int headingLevel(const QTextBlock &block) const;
    void pruneFolds();
    void applyFolds();
    void revealCaret();
    QList<QTextCursor> m_folds;
    bool m_applyingFolds = false;
    bool m_foldQueued = false;
    QTimer m_spacing;
    bool m_applyingSpacing = false;
    QTimer m_batch;
    QPointer<QTextDocument> m_doc;
    QString m_mode = QStringLiteral("live");
    qreal m_paragraphSpacing = 0;
    int m_caret = 0;
    QPoint m_location{1, 1};
    QRectF m_viewport;
    struct Row {
        QString kind;
        QRectF rect;
        int position;
        QVariant detail;
        QString key = {};   // kind, block and order in it: the same decoration from one pass to the next
    };
    QList<Row> m_rows;
};
