#pragma once

#include <QFutureWatcher>
#include <QObject>
#include <QPdfDocument>
#include <QPointF>
#include <QRectF>
#include <QUrl>
#include <QVariantList>

// The text side of a PDF tab: which characters a drag covers, the line bands
// that cover a passage, and the passages the vault's notes link to.
//
// A passage is a character range on a page, written into links as
// [[Paper.pdf#page=3&chars=120-184&color=yellow|p. 3]]. Obsidian ignores the
// parameters it doesn't know and still opens the page.
class PdfText : public QObject {
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString vault READ vault WRITE setVault NOTIFY vaultChanged)
    Q_PROPERTY(QVariantList marks READ marks NOTIFY marksChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
public:
    explicit PdfText(QObject *parent = nullptr);
    ~PdfText() override;

    QUrl source() const { return m_source; }
    void setSource(const QUrl &source);
    QString vault() const { return m_vault; }
    void setVault(const QString &vault);
    QVariantList marks() const { return m_marks; }
    bool scanning() const { return m_scan.isRunning(); }

    // From and to are in page points. Returns {start, end, text, bands}, or
    // an empty map when the drag covers no text.
    Q_INVOKABLE QVariantMap select(int page, const QPointF &from, const QPointF &to);
    // The text and line bands of characters [start, end) on a page.
    Q_INVOKABLE QVariantMap range(int page, int start, int end);
    // Looks for the notes that link to passages of this PDF again.
    Q_INVOKABLE void rescan();
    // Adds a passage to "<name> (highlights).md" beside the PDF, made if
    // missing. Returns that note's path, or an empty string on failure.
    Q_INVOKABLE QString appendHighlight(const QString &markdown);

    // Glyph boxes merged into one band per line, in reading order.
    static QList<QRectF> lineBands(QList<QRectF> boxes);
    // The links in a note's text that point at pdfPath with a character range.
    static QVariantList findCitations(const QString &text, const QString &notePath,
                                      const QString &pdfPath, const QString &vault);
    static QString highlightsPath(const QString &pdfPath);

signals:
    void sourceChanged();
    void vaultChanged();
    void marksChanged();
    void scanningChanged();

private:
    void finishScan();
    QVariantList bandList(int page, int start, int end, QString *text = nullptr);

    QUrl m_source;
    QString m_vault;
    QPdfDocument m_document;
    QVariantList m_marks;
    QFutureWatcher<QVariantList> m_scan;
    bool m_rescanQueued = false;
};
