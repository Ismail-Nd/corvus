#pragma once

#include <QColor>
#include <QImage>
#include <QJsonObject>
#include <QPainterPath>
#include <QQuickPaintedItem>
#include <QSet>
#include <QSharedPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <functional>

// A drawing board kept as `Name.board.svg`: an ordinary picture any program
// can show, which carries its own shapes as JSON in <metadata>. The same item
// shows a board inside a note and, with `editable` set, draws on it.
class BoardItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(bool editable READ editable WRITE setEditable NOTIFY editableChanged)
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    // "" when ready, or "empty", "missing" or "damaged".
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QSizeF contentSize READ contentSize NOTIFY changed)
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(int ink READ ink WRITE setInk NOTIFY styleChanged)
    Q_PROPERTY(int weight READ weight WRITE setWeight NOTIFY styleChanged)
    Q_PROPERTY(bool filled READ filled WRITE setFilled NOTIFY styleChanged)
    Q_PROPERTY(bool dashed READ dashed WRITE setDashed NOTIFY styleChanged)
    Q_PROPERTY(int bend READ bend WRITE setBend NOTIFY styleChanged)   // straight, elbow, curve
    Q_PROPERTY(int wordSize READ wordSize WRITE setWordSize NOTIFY styleChanged)   // of the words
    // Keep the tool after drawing with it, instead of going back to select.
    Q_PROPERTY(bool keepTool MEMBER m_keepTool NOTIFY toolChanged)
    // What is selected and where, in view pixels, for the bar that floats by it.
    Q_PROPERTY(QVariantMap picked READ picked NOTIFY pickedChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int selected READ selected NOTIFY selectionChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(QVariantList inks READ inks WRITE setInks NOTIFY inksChanged)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY inksChanged)
    Q_PROPERTY(QColor paper MEMBER m_paper NOTIFY inksChanged)
    Q_PROPERTY(QString fontFamily MEMBER m_family NOTIFY inksChanged)
public:
    struct Picture { QByteArray data, format; QImage image; };
    struct Element {
        int id = 0;
        QString type;            // pen, marker, line, arrow, rect, ellipse, diamond, note, image, link, text
        QPointF a, b;            // corners, or the two ends of a line
        QList<QPointF> points;   // pen and marker only
        QString text, image;     // image names the picture in the file
        QSharedPointer<const Picture> picture;   // kept as long as a shape or an undo step shows it
        int ink = 0, weight = 1, size = 1, bend = 0, group = 0;
        bool fill = false, dash = false, locked = false;
        bool upright = false;    // a bent line leaves by the top or bottom; worked out, not saved
        int from = 0, to = 0;    // shapes a line's ends hold on to
    };

    explicit BoardItem(QQuickItem *parent = nullptr);
    ~BoardItem() override;

    Q_INVOKABLE static QString locate(const QString &target, const QUrl &note, const QString &root, const QString &folder);
    // The new board's file name, or "" when it could not be written.
    Q_INVOKABLE static QString create(const QString &root, const QString &folder, const QString &name);
    // The notes a board's cards open. Only reads the file, so any thread may ask.
    static QStringList cardsIn(const QString &path);
    // Points a board's cards at notes' new names, also where it is open.
    static bool renameCards(const QString &path, const QHash<QString, QString> &names);
    static void saveAll();
    static bool isBoard(const QString &target) { return target.endsWith(QLatin1String(".board.svg"), Qt::CaseInsensitive); }

    bool editable() const { return m_editable; }
    void setEditable(bool on);
    QString path() const { return m_path; }
    void setPath(const QString &path);
    QString status() const { return !m_problem.isEmpty() ? m_problem : m_items.isEmpty() ? QStringLiteral("empty") : QString(); }
    QSizeF contentSize() const { return bounds().size(); }
    QString tool() const { return m_tool; }
    void setTool(const QString &tool);
    int ink() const { return m_ink; }
    void setInk(int ink);
    int weight() const { return m_weight; }
    void setWeight(int weight);
    bool filled() const { return m_filled; }
    void setFilled(bool filled);
    bool dashed() const { return m_dashed; }
    void setDashed(bool dashed);
    int bend() const { return m_bend; }
    void setBend(int bend);
    int wordSize() const { return m_sizes[m_wordy]; }
    void setWordSize(int size);
    QVariantMap picked() const;
    bool busy() const { return m_mode != Idle; }
    int selected() const { return m_selection.size(); }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    double zoom() const { return m_zoom; }
    QVariantList inks() const { return m_inks; }
    void setInks(const QVariantList &inks);
    const QList<Element> &elements() const { return m_items; }

    Q_INVOKABLE bool save();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void removeSelection();
    Q_INVOKABLE void duplicate();
    Q_INVOKABLE void copy();
    Q_INVOKABLE void cut() { copy(); removeSelection(); }
    Q_INVOKABLE void paste();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void copyImage(bool all = false);
    // Puts pictures on the board, centred on a point of the view.
    Q_INVOKABLE bool addPictures(const QList<QUrl> &files, const QPointF &view);
    // A card for another note, which opens it.
    Q_INVOKABLE void addNote(const QString &name);
    Q_INVOKABLE void toggleGroup();
    Q_INVOKABLE void toggleLock();
    Q_INVOKABLE void arrange(bool front);
    Q_INVOKABLE void align(const QString &how);
    Q_INVOKABLE void setKind(const QString &type);
    Q_INVOKABLE void editText();
    // A connected copy of the selected shape: 0 right, 1 below, 2 left, 3 above.
    Q_INVOKABLE void grow(int side);
    Q_INVOKABLE void zoomToSelection();
    // The selection, or the whole board, in words, for a screen reader.
    Q_INVOKABLE QString describe() const;
    Q_INVOKABLE QString summary() const;
    Q_INVOKABLE void fit();
    Q_INVOKABLE void zoomBy(double factor) { zoomAt(factor, QPointF(width() / 2, height() / 2)); }
    Q_INVOKABLE void zoomAt(double factor, const QPointF &point);
    Q_INVOKABLE void commitText(const QString &text);
    Q_INVOKABLE QPointF toView(const QPointF &p) const { return (p - m_offset) * m_zoom; }

    void paint(QPainter *painter) override;

signals:
    void editableChanged();
    void pathChanged();
    void changed();
    void toolChanged();
    void styleChanged();
    void selectionChanged();
    void viewChanged();
    void pickedChanged();
    void busyChanged();
    void noteRequested(const QString &name);
    void helpRequested();
    void barRequested();
    void insertRequested(const QString &what);   // "picture" or "note"
    void menuRequested(const QPointF &view);
    void inksChanged();
    void saveFailed();
    void closeRequested();
    // Where the words go, in view pixels, and what is there already.
    void textRequested(const QRectF &area, const QString &text, double pixelSize, bool centered, int ink);

protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void geometryChange(const QRectF &now, const QRectF &old) override;

private:
    enum Mode { Idle, Drawing, Moving, Resizing, Marquee, Panning, Erasing };

    void load();
    QByteArray svg() const;
    QRectF bounds() const;
    QRectF box(const Element &e) const;
    QPointF toBoard(const QPointF &p) const { return p / m_zoom + m_offset; }
    void setMode(Mode mode);
    void frame(const QRectF &area, double most);
    void draw(QPainter *painter, const QList<Element> &items, bool print) const;
    QRectF label(const Element &e) const;
    QString words(const Element &e) const;
    void step(int by);
    void place();
    void stretch(const QPointF &by);
    void reveal(const QRectF &area);
    void makeRoom(Element &e) const;
    void dropGesture();
    QList<Element> renamed(QList<Element> items, const QPointF &by);
    QSet<int> grouped(QSet<int> ids) const;
    int sproutOwner() const;
    QList<QPointF> sprouts() const;
    int sproutAt(const QPointF &view) const;
    QPointF snap(const QRectF &mine, const QSet<int> &except);
    bool addPicture(const QImage &image, const QPointF &p);
    int hit(const QPointF &p, bool locked = false) const;
    int shapeAt(const QPointF &p, int except) const;
    int indexOf(int id) const;
    int handleAt(const QPointF &view) const;
    QList<QPointF> handles() const;
    void settle();
    void push(const QList<Element> &before);
    void touch();
    void restyle(const std::function<void(Element &)> &change);
    void select(const QSet<int> &ids);
    void move(const QPointF &by);
    void erase(const QPointF &p);
    void erase(const QSet<int> &ids);
    void insert(QList<Element> items);
    QList<Element> chosen() const;
    void requestText(int id, const QPointF &at);
    void updateCursor(const QPointF &view);
    bool key(QKeyEvent *event, bool act);
    void finish();
    QColor color(int ink, bool print = false) const;

    QString m_path, m_problem, m_tool = QStringLiteral("select"), m_family = QStringLiteral("sans-serif");
    QList<Element> m_items, m_before, m_base;
    QList<QList<Element>> m_undo, m_redo;
    QSet<int> m_selection, m_selectionBefore;
    QVariantList m_inks;
    QColor m_accent = QColor("#a796fa"), m_paper = Qt::white;
    QList<QLineF> m_guides;
    QTimer m_saver;
    QPointF m_offset, m_press, m_last, m_textAt;
    double m_zoom = 1;
    int m_ink = 0, m_weight = 1, m_next = 1, m_handle = -1, m_editing = -1, m_side = -1, m_hover = 0;
    int m_bend = 0, m_sizes[2] = {0, 1}, m_wordy = 0;
    Mode m_mode = Idle;
    bool m_editable = false, m_filled = false, m_dirty = false, m_moved = false, m_space = false, m_fitted = false;
    bool m_dashed = false, m_keepTool = false, m_copying = false;
};
