#pragma once

#include <QColor>
#include <QJsonObject>
#include <QPainterPath>
#include <QQuickPaintedItem>
#include <QSet>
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
    Q_PROPERTY(int selected READ selected NOTIFY selectionChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(QVariantList inks READ inks WRITE setInks NOTIFY inksChanged)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY inksChanged)
    Q_PROPERTY(QString fontFamily MEMBER m_family NOTIFY inksChanged)
public:
    struct Element {
        int id = 0;
        QString type;            // pen, line, arrow, rect, ellipse, diamond, text
        QPointF a, b;            // corners, or the two ends of a line
        QList<QPointF> points;   // pen only
        QString text;
        int ink = 0, weight = 1;
        bool fill = false;
        int from = 0, to = 0;    // shapes a line's ends hold on to
    };

    explicit BoardItem(QQuickItem *parent = nullptr);
    ~BoardItem() override;

    Q_INVOKABLE static QString locate(const QString &target, const QUrl &note, const QString &root, const QString &folder);
    // The new board's file name, or "" when it could not be written.
    Q_INVOKABLE static QString create(const QString &root, const QString &folder, const QString &name);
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
    void inksChanged();
    void saveFailed();
    void closeRequested();
    // Where the words go, in view pixels, and what is there already.
    void textRequested(const QRectF &area, const QString &text, double pixelSize, bool centered);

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
    void wheelEvent(QWheelEvent *event) override;
    void geometryChange(const QRectF &now, const QRectF &old) override;

private:
    enum Mode { Idle, Drawing, Moving, Resizing, Marquee, Panning, Erasing };

    void load();
    QByteArray svg() const;
    QRectF bounds() const;
    QRectF box(const Element &e) const;
    QPointF toBoard(const QPointF &p) const { return p / m_zoom + m_offset; }
    int hit(const QPointF &p) const;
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
    QColor color(int ink) const;

    QString m_path, m_problem, m_tool = QStringLiteral("select"), m_family = QStringLiteral("sans-serif");
    QList<Element> m_items, m_before, m_base;
    QList<QList<Element>> m_undo, m_redo;
    QSet<int> m_selection, m_selectionBefore;
    QVariantList m_inks;
    QColor m_accent = QColor("#a796fa");
    QTimer m_saver;
    QPointF m_offset, m_press, m_last, m_textAt;
    double m_zoom = 1;
    int m_ink = 0, m_weight = 1, m_next = 1, m_handle = -1, m_editing = -1;
    Mode m_mode = Idle;
    bool m_editable = false, m_filled = false, m_dirty = false, m_moved = false, m_space = false, m_fitted = false;
};
