#include "homestats.h"
#include <QStyleHints>
#include <QImageReader>
#include <QPainter>
#include <QPdfWriter>
#include <QPointer>
#include <QtTest>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QRegularExpression>
#include <QThreadPool>
#include <QSignalSpy>
#include <QSemaphore>
#include <QFont>
#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QQmlExpression>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QQuickItem>
#include <QQuickTextDocument>
#include <QStandardPaths>
#include <QClipboard>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDesktopServices>
#include "cli.h"

#include "backend.h"
#include "themestore.h"
#include "blockdecorations.h"
#include "tableeditor.h"
#include "embedlayout.h"
#include "boarditem.h"
#include "renderservice.h"
#include "notecomposer.h"
#include "markdownrenderer.h"
#include "linkpreview.h"
#include "vaultsync.h"
#include "frontmatterwriter.h"
#include "baseview.h"
#include "baseyaml.h"
#include "coverrenderer.h"
#include "graphitem.h"
#include "referenceimage.h"
#ifdef CORVUS_PDF
#include "pdftext.h"
#endif
#include "noteindex.h"
#include "workspace.h"
#include "snapshots.h"
#include "templates.h"
#include <QCryptographicHash>
#include "noteslibrary.h"
#include "vaultindex.h"
#include "graphmodel.h"
#include "graphlayout.h"
#include "searchquery.h"
#include "translator.h"
#include "markdownhighlighter.h"

// Repeater delegates belong to the visual tree, which can differ from QObject ownership.
template<typename T> T findInWindow(QObject *root, const QString &name) {
    if (!root) return nullptr;
    if (root->objectName() == name) return qobject_cast<T>(root);
    if (auto found = root->findChild<T>(name)) return found;
    if (auto *window = qobject_cast<QQuickWindow *>(root))
        return findInWindow<T>(window->contentItem(), name);
    if (auto *item = qobject_cast<QQuickItem *>(root))
        for (auto *child : item->childItems())
            if (auto found = findInWindow<T>(child, name)) return found;
    return nullptr;
}

template<typename T> QList<T> findAllInWindow(QObject *root, const QString &name) {
    QList<T> found;
    if (!root) return found;
    if (auto *window = qobject_cast<QQuickWindow *>(root)) return findAllInWindow<T>(window->contentItem(), name);
    if (root->objectName() == name)
        if (auto cast = qobject_cast<T>(root)) found << cast;
    QObjectList children = root->children();
    if (auto *item = qobject_cast<QQuickItem *>(root))
        for (auto *child : item->childItems()) if (!children.contains(child)) children << child;
    for (auto *child : children)
        for (auto item : findAllInWindow<T>(child, name))
            if (!found.contains(item)) found << item;
    return found;
}

namespace {

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

// Counts QML "Binding loop detected" warnings while it is alive, forwarding
// everything to the previous handler so test output stays intact.
class BindingLoopCounter {
public:
    BindingLoopCounter() {
        s_count = 0;
        m_previous = qInstallMessageHandler(handle);
        s_previous = m_previous;
    }
    ~BindingLoopCounter() { qInstallMessageHandler(m_previous); }
    int count() const { return s_count; }

private:
    static void handle(QtMsgType type, const QMessageLogContext &context, const QString &message) {
        if (message.contains(QLatin1String("Binding loop detected")))
            ++s_count;
        if (s_previous)
            s_previous(type, context, message);
    }
    static inline int s_count = 0;
    static inline QtMessageHandler s_previous = nullptr;
    QtMessageHandler m_previous = nullptr;
};

// Collects every warning printed while it is alive, apart from the offscreen
// platform's note that it cannot size windows to their hints.
class WarningCollector {
public:
    WarningCollector() {
        s_messages.clear();
        m_previous = qInstallMessageHandler(handle);
        s_previous = m_previous;
    }
    ~WarningCollector() { qInstallMessageHandler(m_previous); }
    QStringList messages() const { return s_messages; }

private:
    static void handle(QtMsgType type, const QMessageLogContext &context, const QString &message) {
        if (type != QtDebugMsg && type != QtInfoMsg
            && !message.contains(QLatin1String("propagateSizeHints")))
            s_messages << message;
        if (s_previous)
            s_previous(type, context, message);
    }
    static inline QStringList s_messages;
    static inline QtMessageHandler s_previous = nullptr;
    QtMessageHandler m_previous = nullptr;
};

// Web addresses the app opens land here instead of in a browser.
class OpenedUrls : public QObject {
    Q_OBJECT
public:
    QList<QUrl> urls;
public slots:
    void open(const QUrl &url) { urls << url; }
};

class CorvusTest : public QObject {
    Q_OBJECT
    OpenedUrls openedUrls;

private slots:
    void readsImageBesideEditableNote() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Ridge.md");
        writeFile(path, "Ridge");
        QImage image(800, 600, QImage::Format_RGB32);
        image.fill(Qt::blue);
        const auto url = QUrl::fromLocalFile(dir.filePath("Map.png"));
        QVERIFY(image.save(url.toLocalFile()));
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        auto *workspace = workspaceOf(notes);
        QMimeData mime;
        mime.setUrls({url});
        const auto point = editor->mapToScene(QPointF(3, 5));
        QDragEnterEvent enter(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::ShiftModifier);
        QCoreApplication::sendEvent(notes.window, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::ShiftModifier);
        QCoreApplication::sendEvent(notes.window, &drop);
        QVERIFY(drop.isAccepted());
        // It opens as a tab in this pane; a split only comes from dragging it to an edge.
        QCOMPARE(workspace->panes().size(), 1);
        QVERIFY(notes.pane());
        QCOMPARE(notes.pane()->objectName(), "referencePane");
        QTRY_VERIFY(notes.pane()->property("ready").toBool());
        workspace->dropNotes({workspace->activeIndex()}, {}, 0, 0, "right", false);
        QCOMPARE(workspace->panes().size(), 2);
        workspace->focusPane(1);
        QCOMPARE(workspace->activeBackend()->fileUrl(), url);
        QTRY_VERIFY(notes.pane() && notes.pane()->property("ready").toBool());
        // The second pane shows only its tabs: no sidebar, back or forward buttons of its own.
        auto *island = findInWindow<QQuickItem *>(notes.window, "paneIsland1");
        QVERIFY(island);
        auto *side = findInWindow<QQuickItem *>(island, "sidebarToggle");
        QVERIFY(side && !side->isVisible());
        QVERIFY(!findInWindow<QQuickItem *>(island, "backButton")->isVisible());
        QVERIFY(!findInWindow<QQuickItem *>(island, "bookmarkButton")->isVisible());
        // The sidebar button lives on the icon rail, not in any pane's bar.
        auto *first = findInWindow<QQuickItem *>(notes.window, "documentIsland");
        QVERIFY(!findInWindow<QQuickItem *>(first, "sidebarToggle")->isVisible());
        QVERIFY(findInWindow<QQuickItem *>(notes.window, "railShowSidebar")->isVisible());
        QTest::keyClick(notes.window, Qt::Key_B, Qt::ControlModifier);
        QTest::keyClick(notes.window, Qt::Key_X);
        QCOMPARE(editor->property("text").toString(), "Ridge");
        workspace->focusPane(0);
        editor->forceActiveFocus();
        QTest::keyClick(notes.window, Qt::Key_End);
        QTest::keyClick(notes.window, Qt::Key_X);
        QCOMPARE(editor->property("text").toString(), "Ridgex");
        workspace->openReference(url);
        QCOMPARE(workspace->panes().size(), 2);
        QCOMPARE(workspace->activePane(), 1);
        QTest::keyClick(notes.window, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(workspace->panes().size(), 1);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void homeActivityAndStreaks() {
        QTemporaryDir dir;
        const auto today = QDate::currentDate();
        QSettings settings;
        settings.beginGroup("stats/written");
        const auto saved = settings.childKeys();
        QVariantMap previous;
        for (const auto &key : saved) previous[key] = settings.value(key);
        const auto cleanup = qScopeGuard([&] {
            settings.remove("");
            for (auto it = previous.cbegin(); it != previous.cend(); ++it)
                settings.setValue(it.key(), it.value());
        });
        settings.remove("");
        for (int ago : {0, 2, 5, 6, 7, 8})
            settings.setValue(today.addDays(-ago).toString(Qt::ISODate), 412);
        for (const auto &name : {"One.md", "Two.md"}) {
            const auto path = dir.filePath(name);
            writeFile(path, "Last edited yesterday");
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(today.addDays(-1).startOfDay().addSecs(3600), QFile::FileModificationTime));
        }
        NoteIndex index;
        index.root = dir.path();
        index.update();
        const auto data = HomeStats::collect(index, today);
        QCOMPARE(data.summary["streak"].toInt(), 3);
        QCOMPARE(data.summary["longest"].toInt(), 4);
        const auto days = data.summary["days"].toList();
        QCOMPARE(days.size(), 371);
        const int current = 363 + today.dayOfWeek();
        QCOMPARE(days[current].toMap()["words"].toInt(), 412);
        QCOMPARE(days[current - 1].toMap()["edits"].toInt(), 2);
        QCOMPARE(days[current - 3].toMap()["level"].toInt(), 0);
        QCOMPARE(HomeStats::collect(index, today.addDays(2)).summary["streak"].toInt(), 0);
    }

    void homeShortcutAndSession() {
        QTemporaryDir dir;
        auto path = dir.filePath("Draft.md");
        writeFile(path, "Draft");
        {
            NotesWindow notes(dir.path());
            QVERIFY(notes.ok);
            QVERIFY(notes.open(path));
            auto *workspace = workspaceOf(notes);
            const int count = workspace->rowCount();
            QTest::keyClick(notes.window, Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
            QTRY_VERIFY(notes.window->property("homeActive").toBool());
            QCOMPARE(workspace->rowCount(), count + 1);
            workspace->openFile(QUrl::fromLocalFile(path));
            QTest::keyClick(notes.window, Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
            QTRY_VERIFY(notes.window->property("homeActive").toBool());
            QCOMPARE(workspace->rowCount(), count + 1);
            notes.keepUiState = true;
            QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
        }
        NotesWindow restored(dir.path());
        QVERIFY(restored.ok);
        auto *workspace = workspaceOf(restored);
        QTRY_VERIFY(restored.window->property("homeActive").toBool());
        QCOMPARE(workspace->rowCount(), 2);
        workspace->openFile(QUrl::fromLocalFile(path));
        QSettings().setValue("ui/prefs/openHome", false);
        workspace->openStartupHome();
        QCOMPARE(restored.currentPath(), path);
        QSettings().setValue("ui/prefs/openHome", true);
        workspace->openStartupHome();
        QCOMPARE(workspace->activeIndex(), 0);
        QCOMPARE(workspace->data(workspace->index(0), Workspace::ReferenceRole).toString(), "home");
        QTRY_VERIFY(restored.window->property("homeActive").toBool());
        QVERIFY2(restored.warnings.messages().isEmpty(), qPrintable(restored.warnings.messages().join('\n')));
    }

    // Folding, bare web links, the right panel's vault graph, the bookmark
    // button and the Sync page, in the real window.
    void foldsLinksGraphAndSync() {
        QTemporaryDir dir;
        const QByteArray note =
            "# Alpha\n"
            "Read https://example.com and [Example](https://example.org) or www.corvus.test/page. ~~gone~~\n"
            "- item one\n"
            "    - nested item\n"
            "        - deeper item\n"
            "## Section B\n"
            "para b\n"
            "\n"
            "more b\n"
            "### Sub of B\n"
            "inside sub\n"
            "## Section C\n"
            "#work/client #idea\n";
        writeFile(dir.filePath("Alpha.md"), note);
        writeFile(dir.filePath("Beta.md"), "# Beta\nSee [[Alpha#Section B]] #idea\n");
        const QString shots = qEnvironmentVariable("CORVUS_PROBE_DIR");
        const auto shot = [&](QQuickWindow *window, const char *name) {
            if (shots.isEmpty()) return;
            QTest::qWait(250);
            window->grabWindow().save(shots + "/" + name + ".png");
        };
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(dir.filePath("Alpha.md"));
        QVERIFY(editor);
        notes.window->setProperty("inspectorVisible", true);
        auto *pane = notes.pane();
        auto *backend = workspaceOf(notes)->activeBackend();

        // Bare addresses are links; [text](url) keeps its own destination.
        const QString text = editor->property("text").toString();
        QCOMPARE(backend->linkUrlAt(text.indexOf("example.com")), QString("https://example.com"));
        QCOMPARE(backend->linkUrlAt(text.indexOf("corvus.test")), QString("https://www.corvus.test/page"));
        QCOMPARE(backend->linkUrlAt(text.indexOf("Example]") + 1), QString("https://example.org"));
        QVERIFY(backend->linkUrlAt(text.indexOf("Read")).isEmpty());
        shot(notes.window, "01-note");

        // Folding Section B hides its lines and its subheading, not Section C.
        auto *decorations = findInWindow<QObject *>(pane, "blockDecorations");
        QVERIFY(decorations);
        const int sectionB = text.indexOf("## Section B");
        const auto rectOf = [&](int position) {
            QRectF rect;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, rect), Q_ARG(int, position));
            return rect;
        };
        const qreal cBefore = rectOf(text.indexOf("## Section C")).y();
        QVariant folded;
        QMetaObject::invokeMethod(pane, "toggleHeadingFold", Q_RETURN_ARG(QVariant, folded), Q_ARG(QVariant, sectionB));
        QVERIFY(folded.toBool());
        QCOMPARE(decorations->property("foldCount").toInt(), 1);
        QTRY_VERIFY(rectOf(text.indexOf("## Section C")).y() < cBefore - 40);
        QCOMPARE(editor->property("text").toString(), text);
        QVERIFY(!backend->property("modified").toBool());
        QTRY_VERIFY(findInWindow<QQuickItem *>(pane, "foldedEllipsis"));
        shot(notes.window, "02-folded");
        // The fold is remembered for the note.
        QTRY_VERIFY(QSettings().value("ui/folds/" + QString(QCryptographicHash::hash(
            QUrl::fromLocalFile(dir.filePath("Alpha.md")).toString().toUtf8(), QCryptographicHash::Md5).toHex())).toString().contains("Section B"));
        // The caret walking into the folded lines opens them again.
        editor->setProperty("cursorPosition", text.indexOf("inside sub"));
        QTRY_COMPARE(decorations->property("foldCount").toInt(), 0);
        QTRY_COMPARE(rectOf(text.indexOf("## Section C")).y(), cBefore);
        // Copy link to heading.
        QMetaObject::invokeMethod(pane, "copyHeadingLink", Q_ARG(QVariant, sectionB + 3));
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("[[Alpha#Section B]]"));

        // The right panel's Graph tab shows the whole vault, tags coloured.
        auto *panel = findInWindow<QObject *>(notes.window, "inspector");
        QVERIFY(panel);
        panel->setProperty("tab", "graph");
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "globalGraph"));
        auto *graph = findInWindow<QQuickItem *>(notes.window, "globalGraph");
        QTRY_VERIFY(graph->property("count").toInt() >= 2);
        shot(notes.window, "03-graph-tab");

        // The bookmark button bookmarks the open note.
        auto *bookmark = findInWindow<QQuickItem *>(notes.window, "bookmarkButton");
        QVERIFY(bookmark && bookmark->isVisible());
        QMetaObject::invokeMethod(bookmark, "clicked");
        QTRY_VERIFY(notes.library->currentPinned());
        QCOMPARE(bookmark->property("iconName").toString(), QString("bookmark-filled"));
        QMetaObject::invokeMethod(bookmark, "clicked");
        QTRY_VERIFY(!notes.library->currentPinned());

        // Tab nests a list item and Shift+Tab lifts it back out.
        const int itemOne = text.indexOf("item one") + 3;
        editor->setProperty("cursorPosition", itemOne);
        QTest::keyClick(notes.window, Qt::Key_Tab);
        QTRY_VERIFY(editor->property("text").toString().contains("    - item one\n"));
        QTest::keyClick(notes.window, Qt::Key_Backtab, Qt::ShiftModifier);
        QTRY_COMPARE(editor->property("text").toString(), text);
        // Nested items get indentation guides.
        QTRY_VERIFY(findInWindow<QQuickItem *>(pane, "indentGuide"));

        // Settings › Sync opens, off for a vault that was never connected.
        auto *sheet = findInWindow<QObject *>(notes.window, "settingsSheet");
        QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, "sync"));
        QTRY_VERIFY(sheet->property("opened").toBool());
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "syncStatus"));
        auto *sync = notes.window->property("vaultSync").value<QObject *>();
        QVERIFY(sync);
        QCOMPARE(sync->property("state").toString(), QString("off"));
        shot(notes.window, "04-sync");
        QMetaObject::invokeMethod(sheet, "close");
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Embeds of a section and a YouTube video, #tag clicks, tables (picker
    // and pasted cells), dropped files and the vertical properties.
    // Pictures show in the live editor wherever they live in the vault, a
    // link to one never offers to make a note, and #sections embed even when
    // their heading is numbered.
    void picturesAndSectionsInTheLiveEditor() {
        QTemporaryDir dir;
        QImage photo(640, 320, QImage::Format_RGB32);
        photo.fill(QColor("#3a7bd5"));
        QVERIFY(photo.save(dir.filePath("images.jpg")));
        QDir(dir.path()).mkpath("attachments");
        QDir(dir.path()).mkpath("Learning");
        QImage small(200, 100, QImage::Format_RGB32);
        small.fill(QColor("#d53a3a"));
        QVERIFY(small.save(dir.filePath("attachments/shot.png")));
        const auto path = dir.filePath("Learning/Understanding Linux.md");
        writeFile(path,
            "---\nStatus: Active\n---\n# Understanding Linux\n\n#learn #linux\n\n"
            ">Linux is an ecosystem of components that work together\n\n"
            "![[Understanding Linux#Linux kernel]]\n"
            "![[images.jpg]]\n\n"
            "![[shot.png|120]]\n\n"
            "![A caption](../attachments/shot.png)\n\n"
            "![[nowhere.png]]\n\n"
            "!![pinterest](https://www.pinterest.com/search/pins/?q=kaggle&rs=typed)\n\n"
            "### 3. System services\n\n- systemd\n\n"
            "### 4. Linux kernel\n\n- Hardware\n- Drivers\n\n"
            "### 5. Hardware\n\n- GPU\n");
        const QString shots = qEnvironmentVariable("CORVUS_PROBE_DIR");
        const auto shot = [&](QQuickWindow *window, const char *name) {
            if (shots.isEmpty()) return;
            QTest::qWait(400);
            window->grabWindow().save(shots + "/" + name + ".png");
        };
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        auto *pane = notes.pane();
        editor->setProperty("cursorPosition", editor->property("text").toString().indexOf("### 5"));
        QList<QQuickItem *> pictures;
        const auto visibleNamed = [&](const char *name) {
            QList<QQuickItem *> shown;
            for (auto *item : findAllInWindow<QQuickItem *>(pane, name))
                if (item->isVisible() && item->window()) shown << item;
            return shown;
        };
        QTRY_VERIFY2_WITH_TIMEOUT((pictures = visibleNamed("livePicture")).size() == 3,
                                  qPrintable(QString::number(pictures.size())), 5000);
        for (auto *picture : pictures)
            QTRY_COMPARE(picture->property("status").toInt(), 1);   // Image.Ready
        QList<qreal> widths;
        for (auto *picture : pictures) widths << picture->width();
        std::sort(widths.begin(), widths.end());
        QCOMPARE(widths.value(0), 120.0);          // ![[shot.png|120]]
        QCOMPARE(widths.value(1), 200.0);          // its own width
        QVERIFY(widths.value(2) > 300);            // the wide one, fitted to the column
        QVERIFY(widths.value(2) <= editor->width() + 1);
        QTRY_COMPARE(visibleNamed("missingPicture").size(), 1);
        // Section embed of a numbered heading shows that section only.
        bool section = false;
        for (auto *card : visibleNamed("liveEmbed")) {
            const auto note = card->property("note").toMap();
            if (note.value("text").toString().contains("Drivers")) {
                section = !note.value("missingAnchor").toBool() && !note.value("text").toString().contains("GPU");
            }
        }
        QVERIFY(section);
        shot(notes.window, "08-pictures");
        if (auto *flick = findInWindow<QQuickItem *>(pane, "editorScroll")) {
            flick->setProperty("contentY", 0);
            shot(notes.window, "09-pictures-top");
        }
        // The reading view finds the same pictures and the same section.
        MarkdownRenderer renderer;
        const auto read = renderer.renderNote(notes.library->index(), path, editor->property("text").toString());
        QCOMPARE(read.value("images").toStringList().size(), 3);
        const auto html = read.value("html").toString();
        QVERIFY(html.contains("Drivers"));
        QVERIFY(html.indexOf("Drivers") < html.indexOf("nowhere.png"));   // inside the embed, above the rest
        // Clicking a picture link opens it as a tab in the same pane, never a "create note" question.
        auto *workspace = workspaceOf(notes);
        QVariant handled;
        QMetaObject::invokeMethod(pane, "openWikiLink", Q_RETURN_ARG(QVariant, handled), Q_ARG(QVariant, "images.jpg"));
        QTRY_COMPARE(workspace->activeBackend()->fileUrl().fileName(), QString("images.jpg"));
        QCOMPARE(workspace->panes().size(), 1);
        auto *create = findInWindow<QObject *>(notes.window, "createLinkDialog");
        QVERIFY(!create || !create->property("visible").toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Typing keeps picture and note cards and the decorations around the
    // text; rebuilding them each key made the page flicker. Scrolling with
    // two fingers glides on after they lift.
    void typingKeepsCardsAndScrollGlides() {
        QTemporaryDir dir;
        QImage photo(400, 200, QImage::Format_RGB32);
        photo.fill(Qt::darkCyan);
        QVERIFY(photo.save(dir.filePath("pic.png")));
        writeFile(dir.filePath("Other.md"), "# Other\n\n## Part\n\nsome text\n");
        QString body = "# Typing\n\n![[pic.png]]\n\n![[Other#Part]]\n\n## Heading\n\n- one\n    - two\n\n";
        for (int i = 0; i < 120; ++i) body += "Line " + QString::number(i) + " of filler text.\n\n";
        const auto path = dir.filePath("Typing.md");
        writeFile(path, body.toUtf8());
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        auto *pane = notes.pane();
        const auto shown = [&](const char *name) {
            QList<QQuickItem *> items;
            for (auto *item : findAllInWindow<QQuickItem *>(pane, name))
                if (item->isVisible()) items << item;
            return items;
        };
        QTRY_COMPARE(shown("livePicture").size(), 1);
        QTRY_COMPARE(shown("liveEmbed").size(), 2);
        editor->setProperty("cursorPosition", 0);
        findInWindow<QQuickItem *>(pane, "editorScroll")->setProperty("contentY", 0);
        QTRY_VERIFY(!findAllInWindow<QQuickItem *>(pane, "headingFold").isEmpty());
        const auto cards = shown("liveEmbed");
        const auto picture = shown("livePicture").first();
        const auto guides = findAllInWindow<QQuickItem *>(pane, "headingFold");
        // Type at the end of the first line, above every card.
        editor->setProperty("cursorPosition", QString("# Typing").length());
        for (const char *chunk : {" a", "b", "c", " more"}) {
            typeInto(notes.window, chunk);
            QTest::qWait(60);
        }
        QTRY_VERIFY(editor->property("text").toString().startsWith("# Typing abc more\n"));
        QTest::qWait(200);
        QCOMPARE(shown("liveEmbed"), cards);
        QCOMPARE(shown("livePicture").value(0), picture);
        QCOMPARE(findAllInWindow<QQuickItem *>(pane, "headingFold"), guides);

        // Two-finger scroll: follows the fingers, then glides after lifting.
        auto *flick = findInWindow<QQuickItem *>(pane, "editorScroll");
        QVERIFY(flick);
        flick->setProperty("contentY", 0);
        const QPointF at = flick->mapToScene(QPointF(flick->width() / 2, flick->height() / 2));
        const auto wheel = [&](int dy, Qt::ScrollPhase phase) {
            QWheelEvent event(at, notes.window->mapToGlobal(at), QPoint(0, dy), QPoint(0, dy * 2),
                              Qt::NoButton, Qt::NoModifier, phase, false);
            QCoreApplication::sendEvent(notes.window, &event);
        };
        wheel(0, Qt::ScrollBegin);
        for (int i = 0; i < 6; ++i) { wheel(-30, Qt::ScrollUpdate); QTest::qWait(10); }
        const qreal lifted = flick->property("contentY").toReal();
        // Further than the fingers' pixels: the desktop scales those down.
        QVERIFY2(lifted >= 300 || lifted >= flick->property("contentHeight").toReal() - flick->height() - 1,
                 qPrintable(QString::number(lifted)));
        wheel(0, Qt::ScrollEnd);
        QTRY_VERIFY(flick->property("contentY").toReal() > lifted + 40);
        auto *glide = findInWindow<QObject *>(pane, "scrollGlide");
        QVERIFY(glide);
        QTRY_VERIFY_WITH_TIMEOUT(!glide->property("running").toBool(), 4000);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void embedsTagsTablesAndDrops() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Alpha.md"), "# Alpha\n## Section B\nbody of b\n## Section C\nc\n");
        writeFile(dir.filePath("Beta.md"),
                  "---\nstatus: draft\ndue: 2026-12-31\ntags: [idea, work]\n---\n"
                  "# Beta\n![[Alpha#Section B]]\n\nhttps://www.youtube.com/watch?v=dQw4w9WgXcQ\n\nA #idea here.\n");
        const QString shots = qEnvironmentVariable("CORVUS_PROBE_DIR");
        const auto shot = [&](QQuickWindow *window, const char *name) {
            if (shots.isEmpty()) return;
            QTest::qWait(300);
            window->grabWindow().save(shots + "/" + name + ".png");
        };
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(dir.filePath("Beta.md"));
        QVERIFY(editor);
        auto *pane = notes.pane();
        // The section card and the video card.
        {
            EmbedLayout layout;
            const auto cards = layout.scan(readFile(dir.filePath("Beta.md")), false).value("cards").toList();
            QCOMPARE(cards.size(), 2);
            QCOMPARE(cards.at(1).toMap().value("video").toString(), QString("dQw4w9WgXcQ"));
        }
        QTRY_VERIFY(findInWindow<QQuickItem *>(pane, "liveEmbed"));
        QTRY_VERIFY(findInWindow<QQuickItem *>(pane, "videoThumbnail"));
        QTRY_VERIFY(findInWindow<QQuickItem *>(pane, "playVideo"));
        auto *properties = findInWindow<QQuickItem *>(pane, "propertyChip-status");
        auto *due = findInWindow<QQuickItem *>(pane, "propertyChip-due");
        QVERIFY(properties && due);
        QCOMPARE(due->mapToScene({0, 0}).x(), properties->mapToScene({0, 0}).x()); // one per line
        QTRY_VERIFY2(qAbs(due->mapToScene({0, 0}).y() - properties->mapToScene({0, 0}).y()) >= properties->height(),
                     qPrintable(QString("%1 %2 %3 %4 %5").arg(due->mapToScene({0, 0}).y()).arg(properties->mapToScene({0, 0}).y())
                                .arg(properties->height()).arg(due->isVisible()).arg(properties->width())));
        shot(notes.window, "05-embeds");

        // A #tag clicked in the text searches for it.
        auto *backend = workspaceOf(notes)->activeBackend();
        const QString text = editor->property("text").toString();
        QCOMPARE(backend->tagAt(text.indexOf("#idea") + 2), QString("idea"));
        QVERIFY(backend->tagAt(text.indexOf("# Beta")).isEmpty());
        QMetaObject::invokeMethod(notes.window->property("sidebarView").value<QObject *>(), "searchTag", Q_ARG(QVariant, "idea"));
        QTRY_COMPARE(notes.window->property("sidebarView").value<QObject *>()->property("view").toString(), QString("search"));
        shot(notes.window, "06-tag-search");

        // Tables: pick 4 × 2 on the grid.
        editor->forceActiveFocus();
        editor->setProperty("cursorPosition", editor->property("length").toInt());
        QMetaObject::invokeMethod(pane, "insertBlock", Q_ARG(QVariant, "table"));
        auto *picker = findInWindow<QObject *>(pane, "tableSizePicker");
        QVERIFY(picker);
        QTRY_VERIFY(picker->property("opened").toBool());
        shot(notes.window, "07-table-picker");
        picker->setProperty("columns", 4);
        picker->setProperty("rows", 2);
        QMetaObject::invokeMethod(picker, "choose");
        QTRY_VERIFY(editor->property("text").toString().contains("| Column 1 | Column 2 | Column 3 | Column 4 |\n| --- | --- | --- | --- |\n|   |   |   |   |"));
        // Spreadsheet cells paste as a table.
        QVariant table;
        QMetaObject::invokeMethod(pane, "tableFromTabs", Q_RETURN_ARG(QVariant, table), Q_ARG(QVariant, "Name\tAge\nAda\t36\n"));
        QCOMPARE(table.toString(), QString("| Name | Age |\n| --- | --- |\n| Ada | 36 |"));

        // A dropped picture is copied and embedded; another file is linked.
        const QString outside = QDir(dir.path()).filePath("../drop-" + QString::number(QCoreApplication::applicationPid()));
        QDir().mkpath(outside);
        const auto cleanup = qScopeGuard([&] { QDir(outside).removeRecursively(); });
        QImage picture(8, 8, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(outside + "/Holiday photo.jpg"));
        writeFile(outside + "/report.pdf", "%PDF-1.4\n");
        QVariant count;
        QMetaObject::invokeMethod(pane, "insertImages", Q_RETURN_ARG(QVariant, count),
                                  Q_ARG(QVariant, QVariant::fromValue(QList<QUrl>{QUrl::fromLocalFile(outside + "/Holiday photo.jpg"),
                                                                                    QUrl::fromLocalFile(outside + "/report.pdf")})),
                                  Q_ARG(QVariant, 0), Q_ARG(QVariant, 0));
        QCOMPARE(count.toInt(), 2);
        QVERIFY(editor->property("text").toString().startsWith("![[Holiday photo.jpg]]\n[[report.pdf]]\n"));
        QVERIFY(QFileInfo::exists(dir.filePath("attachments/Holiday photo.jpg")));
        QVERIFY(QFileInfo::exists(dir.filePath("attachments/report.pdf")));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void bloomHomeFollowsPreset() {
        const auto cleanup = qScopeGuard([] { QSettings().remove("ui/appearance"); });
        QTemporaryDir dir;
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        workspaceOf(notes)->openStartupHome();
        QTRY_VERIFY(notes.pane() && notes.pane()->property("welcome").toBool());
        auto *prefs = notes.window->findChild<ThemeStore *>();
        QVERIFY(prefs);
        prefs->set("preset", "bloom");
        prefs->set("mode", "dark");
        QCOMPARE(prefs->colors().value("background").toString(), "#000000");
        auto *art = findInWindow<QQuickItem *>(notes.window, "bloomHero");
        QVERIFY(art && art->isVisible());
        QTRY_VERIFY(art->property("active").toBool());
        auto *pill = findInWindow<QQuickItem *>(notes.window, "bloomAction");
        QVERIFY(pill && pill->property("active").toBool());
        const auto seed = art->property("seed");
        QVERIFY(seed.isValid() && seed != pill->property("seed"));
        QCOMPARE(prefs->texture(), 1);
        prefs->set("texture", 2);
        QCOMPARE(art->property("strength").toInt(), 2);
        QCOMPARE(art->property("seed"), seed);
        prefs->set("texture", 1);
        if (!qEnvironmentVariableIsEmpty("CORVUS_BLOOM_SHOT")) {
            QTest::qWait(300);
            QVERIFY(notes.window->grabWindow().save(qEnvironmentVariable("CORVUS_BLOOM_SHOT")));
        }
        prefs->set("mode", "light");
        QVERIFY(art->isVisible());
        prefs->set("preset", "system");
        QVERIFY(!art->isVisible());
        QVERIFY(!art->property("active").toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void iconFollowsTheTheme() {
        const auto cleanup = qScopeGuard([] { QSettings().remove("ui/appearance"); });
        QFile art(":/icons/corvus-template.svg");
        QVERIFY(art.open(QIODevice::ReadOnly));
        const QByteArray original = art.readAll();
        for (auto role : {"#ffd400", "#0c0b09", "#fffaf0", "#e8711a"})
            QVERIFY2(original.contains(role), role);
        // A theme whose colours collide with the template's still lands
        // every role on its own colour.
        const QVariantMap clash{{"background", "#0c0b09"}, {"foreground", "#ffd400"}, {"accent", "#fffaf0"}};
        const QByteArray swapped = ThemeStore::iconSvg(clash, true);
        QVERIFY(!swapped.contains("@role"));
        QCOMPARE(swapped.count("#0c0b09"), original.count("#ffd400") + original.count("#e8711a"));
        QCOMPARE(swapped.count("#ffd400"), original.count("#0c0b09"));

        QTemporaryDir dir;
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *prefs = notes.window->findChild<ThemeStore *>();
        QVERIFY(prefs);
        QVERIFY(prefs->presets().contains("saffron"));
        prefs->set("preset", "saffron");
        prefs->set("mode", "light");
        QCOMPARE(prefs->colors().value("background").toString(), "#ffe15c");
        auto *mark = findInWindow<QQuickItem *>(notes.window, "corvusMark");
        QVERIFY(mark);
        const auto light = mark->property("source").toUrl();
        QVERIFY(light.toString().startsWith("data:image/svg+xml;base64,"));
        const QByteArray lightSvg = QByteArray::fromBase64(light.toString().section(',', 1).toLatin1());
        QVERIFY(lightSvg.contains("#ffe15c") && lightSvg.contains("#16130a") && lightSvg.contains("#b8400a"));
        QTRY_COMPARE(mark->property("status").toInt(), 1);
        // The running app gives each colouring a file of its own and points
        // the local launcher entry at it, so launchers can't show a stale one.
        const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        const QString apps = data + "/icons/hicolor/scalable/apps";
        const auto unexport = qScopeGuard([data, apps] {
            ThemeStore::setExportsDesktopIcon(false);
            QDir(apps).removeRecursively();
            QFile::remove(data + "/applications/corvus.desktop");
        });
        QDir().mkpath(data + "/applications");
        QFile entry(data + "/applications/corvus.desktop");
        QVERIFY(entry.open(QIODevice::WriteOnly));
        entry.write(("[Desktop Entry]\nName=Corvus\nIcon=" + apps + "/corvus.svg\nExec=corvus %f\n").toUtf8());
        entry.close();
        ThemeStore::setExportsDesktopIcon(true);
        auto iconLine = [&] {
            QFile f(entry.fileName());
            f.open(QIODevice::ReadOnly);
            for (const auto &line : f.readAll().split('\n'))
                if (line.startsWith("Icon=")) return QString::fromUtf8(line.mid(5));
            return QString();
        };
        prefs->set("mode", "dark");
        const QString darkIcon = iconLine();
        QVERIFY2(darkIcon.startsWith(apps + "/corvus-") && QFile::exists(darkIcon), qPrintable(darkIcon));
        QFile darkFile(darkIcon);
        QVERIFY(darkFile.open(QIODevice::ReadOnly));
        QCOMPARE(darkFile.readAll(), ThemeStore::iconSvg(prefs->colors(), true));
        QVERIFY(QFile::exists(apps + "/corvus.svg"));
        prefs->set("mode", "light");
        QVERIFY(iconLine() != darkIcon && QFile::exists(iconLine()));
        QVERIFY(!QFile::exists(darkIcon));
        QCOMPARE(QDir(apps).entryList({"corvus-*.svg"}, QDir::Files).size(), 1);
        prefs->set("mode", "dark");
        QVERIFY(mark->property("source").toUrl() != light);
        QVERIFY(mark->property("source").toUrl().toString() == prefs->icon().toString());
        QTRY_COMPARE(mark->property("status").toInt(), 1);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void homeWelcome() {
        QTemporaryDir dir;
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        workspaceOf(notes)->openStartupHome();
        QCOMPARE(workspaceOf(notes)->rowCount(), 1);
        QTRY_VERIFY(notes.pane() && notes.pane()->property("welcome").toBool());
        auto *button = findInWindow<QQuickItem *>(notes.window, "homeChooseFolder");
        QVERIFY(button && button->isVisible());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void homeTasksAndReading() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Notes.md");
        {
            QPdfWriter writer(dir.filePath("Paper.pdf"));
            QPainter painter(&writer);
            painter.drawText(10, 30, "Paper");
        }
        const QByteArray raw = "---\r\nsource: \"[[Paper.pdf]]\"\r\n---\r\n# Notes\r\n- [ ] Read\r\n- [x] Done\r\n```\r\n- [ ] Code\r\n```\r\n";
        writeFile(path, raw);
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        workspaceOf(notes)->openStartupHome();
        auto *stats = qobject_cast<HomeStats *>(notes.library->homeStats());
        QTRY_COMPARE(stats->summary()["tasks"].toList().size(), 1);
        QCOMPARE(stats->summary()["reading"].toList().first().toMap()["paper"].toString(), "Paper.pdf");
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "homePaper"));
        auto *check = findInWindow<QQuickItem *>(notes.window, "homeTaskCheck");
        QVERIFY(check);
        QVERIFY(QMetaObject::invokeMethod(check, "click"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray(raw).replace("[ ] Read", "[x] Read"));
        QTRY_COMPARE(stats->summary()["taskCount"].toInt(), 0);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void basesReadTheirYaml() {
        QString error;
        const QVariantMap base = BaseYaml::parse(
            "# comment\n"
            "filters:\n"
            "  and:\n"
            "  - file.hasTag(\"book\")   # trailing comment\n"
            "  - 'status != \"done\"'\n"
            "  - title == \"a: b\"\n"
            "formulas:\n"
            "  left: pages - read\n"
            "views:\n"
            "  - type: table\n"
            "    name: Reading\n"
            "    order: [file.name, status, \"formula.left\"]\n"
            "    sort:\n"
            "      - property: status\n"
            "        direction: DESC\n"
            "    limit: 5\n"
            "  - type: cards\n"
            "    groupBy: {property: status, direction: ASC}\n", &error).toMap();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const QVariantList filters = base["filters"].toMap()["and"].toList();
        QCOMPARE(filters, (QVariantList{"file.hasTag(\"book\")", "status != \"done\"", "title == \"a: b\""}));
        QCOMPARE(base["formulas"].toMap()["left"].toString(), QString("pages - read"));
        const QVariantList views = base["views"].toList();
        QCOMPARE(views.size(), 2);
        QCOMPARE(views[0].toMap()["order"].toList(), (QVariantList{"file.name", "status", "formula.left"}));
        QCOMPARE(views[0].toMap()["sort"].toList()[0].toMap()["direction"].toString(), QString("DESC"));
        QCOMPARE(views[0].toMap()["limit"].toDouble(), 5.0);
        QCOMPARE(views[1].toMap()["groupBy"].toMap()["property"].toString(), QString("status"));
        BaseYaml::parse("views:\n\t- type: table\n", &error);
        QVERIFY(!error.isEmpty());
        BaseYaml::parse("formulas:\n  text: |\n    hi\n", &error);
        QVERIFY(!error.isEmpty());
        // What write() gives back reads the same.
        const QVariant again = BaseYaml::parse(BaseYaml::write(base), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(again, QVariant(base));
    }

    void basesFilterSortAndEditNotes() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        const QString a = dir.filePath("Alpha.md"), b = dir.filePath("Beta.md"), d = dir.filePath("Projects/Delta.md");
        writeFile(a, "---\nstatus: reading\npages: 300\nread: 100\ndue: 2026-01-10\ntags: [book]\n---\n# Alpha\n");
        writeFile(b, "---\nstatus: done\npages: 200\nread: 200\ntags: [book]\n---\n# Beta\n");
        writeFile(dir.filePath("Gamma.md"), "---\nstatus: reading\n---\n# Gamma\n");
        QVERIFY(QDir(dir.path()).mkpath("Projects"));
        writeFile(d, "---\nstatus: reading\npages: 50\nread: 0\ntags: [book/fiction]\n---\n# Delta\nSee [[Alpha]].\n");
        const QString basePath = dir.filePath("Books.base");
        writeFile(basePath,
                  "filters:\n"
                  "  and:\n"
                  "    - file.hasTag(\"book\")\n"
                  "    - 'status != \"done\"'\n"
                  "formulas:\n"
                  "  left: pages - read\n"
                  "  size: if(formula.left > 100, \"long\", \"short\")\n"
                  "properties:\n"
                  "  status:\n"
                  "    displayName: State\n"
                  "views:\n"
                  "  - type: table\n"
                  "    name: Left\n"
                  "    order: [file.name, status, formula.left, formula.size, missing]\n"
                  "    sort:\n"
                  "      - property: formula.left\n"
                  "        direction: DESC\n"
                  "  - type: table\n"
                  "    name: Projects\n"
                  "    filters: file.inFolder(\"Projects\") && file.hasLink(\"Alpha\")\n"
                  "  - type: table\n"
                  "    name: Due\n"
                  "    filters: due && due < date(\"2026-02-01\") && missing == null\n"
                  "  - type: cards\n"
                  "    name: Broken\n"
                  "    filters: 'status ==== 1'\n");
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        QCOMPARE(Workspace::referenceKind(QUrl::fromLocalFile(basePath)), QString("base"));
        NotesLibrary library(workspace);
        QTRY_COMPARE(library.noteCount(), 4);
        BaseView view;
        view.setLibrary(&library);
        view.setSource(QUrl::fromLocalFile(basePath));
        QTRY_COMPARE(view.rows().size(), 2);
        QVERIFY2(view.error().isEmpty(), qPrintable(view.error()));
        QCOMPARE(view.views().size(), 4);
        const QVariantList columns = view.columns();
        QCOMPARE(columns.size(), 5);
        QCOMPARE(columns[1].toMap()["name"].toString(), QString("State"));
        QVERIFY(columns[1].toMap()["editable"].toBool());
        QVERIFY(!columns[2].toMap()["editable"].toBool());
        const auto text = [&](int row) { return view.rows()[row].toMap()["text"].toStringList(); };
        QCOMPARE(text(0), (QStringList{"Alpha", "reading", "200", "long", ""}));
        QCOMPARE(text(1), (QStringList{"Delta", "reading", "50", "short", ""}));

        // A header click sorts by that column instead.
        view.setSortColumn("file.name");
        view.setSortAscending(false);
        QTRY_COMPARE(text(0).first(), QString("Delta"));

        view.setViewIndex(1);
        QTRY_COMPARE(view.rows().size(), 1);
        QCOMPARE(view.rows()[0].toMap()["path"].toString(), d);
        view.setViewIndex(2);
        QTRY_COMPARE(view.rows().value(0).toMap()["path"].toString(), a);
        QCOMPARE(view.rows().size(), 1);
        view.setViewIndex(3);
        QTRY_VERIFY(!view.error().isEmpty());
        QCOMPARE(view.viewType(), QString("cards"));
        view.setViewIndex(0);
        QTRY_COMPARE(view.rows().size(), 2);

        // Editing a cell writes the note, and the view follows the index.
        QVariantMap result = view.setCell(a, "note.status", "done");
        QVERIFY2(result["ok"].toBool(), qPrintable(result["error"].toString()));
        QFile file(a);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(file.readAll().contains("status: done\n"));
        file.close();
        QTRY_COMPARE(view.rows().size(), 1);
        result = view.setCell(d, "rating", "5");
        QVERIFY2(result["ok"].toBool(), qPrintable(result["error"].toString()));
        file.setFileName(d);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray delta = file.readAll();
        QVERIFY2(delta.contains("rating: 5") && delta.endsWith("See [[Alpha]].\n"), delta.constData());
        file.close();
        QVERIFY(!view.setCell(d, "formula.left", "1")["ok"].toBool());

        // The source can be rewritten from the tab.
        result = view.saveSource("views:\n  - type: cards\n    name: All\n");
        QVERIFY(result["ok"].toBool());
        QTRY_COMPARE(view.rows().size(), 4);
        QCOMPARE(view.viewType(), QString("cards"));

        const QString created = view.createBase("", "Reading list");
        QCOMPARE(created, dir.filePath("Reading list.base"));
        QCOMPARE(view.createBase("", "Reading list"), dir.filePath("Reading list 2.base"));
        QVERIFY(view.createBase("/tmp", "Elsewhere").isEmpty());
        QCOMPARE(BaseDefinition::parse(BaseView::starterDefinition()).error, QString());
    }

    void basesSummarizeColumns() {
        const QVariantList numbers{3.0, QVariant(), 1.0, QString("2"), QString()};
        QCOMPARE(BaseEngine::summarize("Sum", numbers), QString("6"));
        QCOMPARE(BaseEngine::summarize("Average", numbers), QString("2"));
        QCOMPARE(BaseEngine::summarize("Median", numbers), QString("2"));
        QCOMPARE(BaseEngine::summarize("Min", numbers), QString("1"));
        QCOMPARE(BaseEngine::summarize("Range", numbers), QString("2"));
        QCOMPARE(BaseEngine::summarize("Empty", numbers), QString("2"));
        QCOMPARE(BaseEngine::summarize("Filled", numbers), QString("3"));
        QCOMPARE(BaseEngine::summarize("Sum", {}), QString("0"));
        QCOMPARE(BaseEngine::summarize("Average", {QString("x")}), QString());
        const QVariantList days{QDateTime(QDate(2026, 3, 1), QTime(0, 0)), QDateTime(QDate(2025, 1, 9), QTime(0, 0))};
        QCOMPARE(BaseEngine::summarize("Earliest", days), QString("2025-01-09"));
        QCOMPARE(BaseEngine::summarize("Latest", days), QString("2026-03-01"));
        QCOMPARE(BaseEngine::summarize("Checked", {true, false, true, QVariant()}), QString("2"));
        QCOMPARE(BaseEngine::summarize("Unchecked", {true, false, true, QVariant()}), QString("2"));
        QCOMPARE(BaseEngine::summarize("Unique", {QString("a"), QString("a"), QString("b")}), QString("2"));
        QCOMPARE(BaseEngine::summarize("Nope", numbers), QString());
    }

    void basesEditTheirViews() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        writeFile(dir.filePath("Alpha.md"), "---\nstatus: reading\npages: 300\n---\n# Alpha\n");
        writeFile(dir.filePath("Beta.md"), "---\nstatus: done\npages: 200\n---\n# Beta\n");
        writeFile(dir.filePath("Gamma.md"), "---\nstatus: reading\npages: 40\n---\n# Gamma\n");
        const QString basePath = dir.filePath("Books.base");
        writeFile(basePath, BaseView::starterDefinition().toUtf8());
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary library(workspace);
        QTRY_COMPARE(library.noteCount(), 3);
        BaseView view;
        view.setLibrary(&library);
        view.setSource(QUrl::fromLocalFile(basePath));
        QTRY_COMPARE(view.rows().size(), 3);
        const auto read = [&] {
            QFile file(basePath);
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        const auto ok = [](const QVariantMap &result) {
            if (!result.value("ok").toBool()) qWarning() << result;
            return result.value("ok").toBool();
        };
        const auto names = [&] {
            QStringList list;
            for (const auto &row : view.rows()) list.append(row.toMap()["text"].toStringList().value(0));
            return list;
        };

        QVERIFY(ok(view.updateView({{"order", QStringList{"file.name", "note.status", "pages"}},
                                    {"sort", QVariantList{QVariantMap{{"property", "pages"}, {"direction", "DESC"}}}},
                                    {"summaries", QVariantMap{{"note.pages", "Sum"}, {"status", "Unique"}}}})));
        QString text = read();
        QVERIFY2(text.contains("order: [file.name, status, pages]"), qPrintable(text));
        QVERIFY2(text.indexOf("type: table") < text.indexOf("order:"), qPrintable(text));
        QVERIFY(!text.contains("# Which notes")); // comments are not kept
        QTRY_COMPARE(names(), (QStringList{"Alpha", "Beta", "Gamma"}));
        QCOMPARE(view.summaries(), (QStringList{"", "2", "540"}));
        QCOMPARE(view.viewSpec()["order"].toStringList(), (QStringList{"file.name", "note.status", "note.pages"}));
        QCOMPARE(view.viewSpec()["sort"].toList()[0].toMap()["direction"].toString(), QString("DESC"));

        QVERIFY(ok(view.updateView({{"groupBy", QVariantMap{{"property", "status"}, {"direction", "ASC"}}}, {"limit", 2}})));
        QTRY_COMPARE(view.groupBy(), QString("note.status"));
        QTRY_COMPARE(names(), (QStringList{"Beta", "Alpha"}));
        QCOMPARE(view.total(), 3);
        QCOMPARE(view.summaries().value(2), QString("540")); // the limit does not shrink summaries
        QVERIFY(ok(view.updateView({{"groupBy", QVariant()}, {"limit", 0}, {"summaries", QVariantMap()}})));
        QTRY_VERIFY(view.groupBy().isEmpty());
        QVERIFY(!read().contains("limit") && !read().contains("summaries") && !read().contains("groupBy"));

        QVERIFY(ok(view.setViewFilters("or", {"status == \"done\"", "pages < 50", " "})));
        QTRY_COMPARE(view.rows().size(), 2);
        QCOMPARE(view.viewSpec()["filterMode"].toString(), QString("or"));
        QCOMPARE(view.viewSpec()["filterItems"].toStringList(), (QStringList{"status == \"done\"", "pages < 50"}));
        QVERIFY(view.viewSpec()["filtersEditable"].toBool());
        QVERIFY(ok(view.setViewFilters("and", {})));
        QTRY_COMPARE(view.rows().size(), 3);

        QVERIFY(ok(view.setFormula("", "half", "pages / 2")));
        QVERIFY(ok(view.updateView({{"order", QStringList{"file.name", "formula.half"}}})));
        QTRY_COMPARE(view.rows()[0].toMap()["text"].toStringList().value(1), QString("150"));
        QVERIFY(ok(view.setFormula("half", "halved", "pages / 2")));
        QTRY_COMPARE(view.viewSpec()["order"].toStringList(), (QStringList{"file.name", "formula.halved"}));
        QVERIFY(!view.setFormula("", "bad name", "1")["ok"].toBool());
        QVERIFY(!view.setFormula("", "halved", "1")["ok"].toBool());
        QVERIFY(ok(view.setDisplayName("formula.halved", "Half")));
        QTRY_COMPARE(view.columns()[1].toMap()["name"].toString(), QString("Half"));
        bool listed = false;
        for (const auto &column : view.availableColumns())
            listed = listed || column.toMap()["id"].toString() == "formula.halved";
        QVERIFY(listed);

        const int views = view.views().size();
        QVariantMap added = view.addView("cards", "Shelf");
        QVERIFY(ok(added));
        QCOMPARE(added["index"].toInt(), views);
        QTRY_COMPARE(view.viewIndex(), views);
        QCOMPARE(view.viewType(), QString("cards"));
        QVERIFY(ok(view.updateView({{"image", "cover"}})));
        QTRY_COMPARE(view.viewSpec()["image"].toString(), QString("note.cover"));
        QVERIFY(ok(view.renameView(views, "Bookshelf")));
        QTRY_COMPARE(view.views().last().toMap()["name"].toString(), QString("Bookshelf"));
        QVERIFY(ok(view.removeView(views)));
        QTRY_COMPARE(view.views().size(), views);
        QVERIFY(view.viewIndex() < views);

        // Everything written reads back without errors.
        QCOMPARE(BaseDefinition::parse(read()).error, QString());
        QVERIFY(ok(view.saveSource("views: [")));
        QTRY_VERIFY(!view.error().isEmpty());
        QCOMPARE(view.updateView({{"limit", 3}})["error"].toString(), QString("Fix the base in Source first."));
    }

    void basesEmbedInNotes() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        const QString hub = dir.filePath("Hub.md");
        const QString block = "```base\nfilters: file.hasLink(this.file)\nviews:\n  - type: table\n    name: Links\n```";
        writeFile(hub, ("# Hub\n![[Books.base#Shelf]]\n\n" + block + "\nafter\n").toUtf8());
        writeFile(dir.filePath("One.md"), "---\nstatus: open\n---\nSee [[Hub]].\n");
        writeFile(dir.filePath("Two.md"), "Nothing here.\n");
        QVERIFY(QDir(dir.path()).mkpath("Lists/Deep"));
        writeFile(dir.filePath("Lists/Deep/Books.base"),
                  "filters: this.file.basename == \"Books\"\nviews:\n  - name: Table\n  - type: cards\n    name: Shelf\n");

        EmbedLayout layout;
        const QString text = QString::fromUtf8(readFile(hub));
        const QVariantList cards = layout.scan(text, false)["cards"].toList();
        QCOMPARE(cards.size(), 2);
        QVERIFY(cards[0].toMap()["base"].toBool());
        QCOMPARE(cards[0].toMap()["target"].toString(), QString("Books.base"));
        QCOMPARE(cards[0].toMap()["anchor"].toString(), QString("Shelf"));
        const QVariantMap fenced = cards[1].toMap();
        QVERIFY(fenced["base"].toBool());
        QCOMPARE(fenced["definition"].toString(), QString("filters: file.hasLink(this.file)\nviews:\n  - type: table\n    name: Links\n"));
        QCOMPARE(text.mid(fenced["start"].toInt(), fenced["end"].toInt() - fenced["start"].toInt()), block);
        // Reading keeps every later offset where it was.
        const QString masked = layout.scan(text, true)["source"].toString();
        QCOMPARE(masked.size(), text.size());
        QVERIFY(!masked.contains("```base"));
        QVERIFY(masked.endsWith("\nafter\n"));
        // An unclosed block is still being written and shows nothing yet.
        QCOMPARE(layout.scan("```base\nviews:\n", false)["cards"].toList().size(), 0);

        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary library(workspace);
        QTRY_COMPARE(library.noteCount(), 3);
        const QString books = layout.basePath(&library, QUrl::fromLocalFile(hub), "Books.base");
        QCOMPARE(books, dir.filePath("Lists/Deep/Books.base"));
        QCOMPARE(layout.basePath(&library, QUrl::fromLocalFile(hub), "Lists/Deep/Books"), books);
        QVERIFY(layout.basePath(&library, QUrl::fromLocalFile(hub), "Missing.base").isEmpty());

        // An inline base: `this` is the note that shows it.
        BaseView inline_;
        inline_.setLibrary(&library);
        inline_.setThisPath(hub);
        inline_.setDefinition(fenced["definition"].toString());
        QTRY_COMPARE(inline_.rows().size(), 1);
        QCOMPARE(inline_.rows()[0].toMap()["path"].toString(), dir.filePath("One.md"));
        QCOMPARE(inline_.definition(), fenced["definition"].toString());
        QCOMPARE(inline_.updateView({{"limit", 1}})["error"].toString(), QString("Edit this base in its note."));
        QVERIFY(inline_.setCell(dir.filePath("One.md"), "status", "closed")["ok"].toBool());
        QTRY_VERIFY(readFile(dir.filePath("One.md")).contains("status: closed"));

        // A base file opened on its own: `this` is the .base file. The
        // anchor's view name picks the view.
        BaseView file;
        file.setLibrary(&library);
        file.setViewName("shelf");
        file.setSource(QUrl::fromLocalFile(books));
        QTRY_COMPARE(file.rows().size(), 3);
        QVERIFY2(file.error().isEmpty(), qPrintable(file.error()));
        QCOMPARE(file.viewIndex(), 1);
        QCOMPARE(file.viewType(), QString("cards"));
        QVERIFY(file.definition().isEmpty());

        // In the live editor the card keeps the fence's first line for its
        // space and hides the YAML below it until the caret comes in.
        QTextDocument document(text);
        const auto visibleLines = [&] {
            QStringList lines;
            for (auto b = document.begin(); b.isValid(); b = b.next())
                if (b.isVisible()) lines << b.text();
            return lines;
        };
        const QVariantMap span{{"start", fenced["start"]}, {"end", fenced["end"]}, {"base", true}, {"height", 120}};
        EmbedLayout live;
        QVERIFY(live.space(&document, {span}));
        QCOMPARE(visibleLines(), (QStringList{"# Hub", "![[Books.base#Shelf]]", "", "```base", "after", ""}));
        QVERIFY(EmbedLayout::covered(document.findBlock(fenced["start"].toInt()).next()));
        live.space(&document, {});
        QCOMPARE(visibleLines().size(), text.count('\n') + 1);
        QVERIFY(!EmbedLayout::covered(document.findBlock(fenced["start"].toInt()).next()));
    }

    void basesLargeVault() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        const QStringList states{"reading", "done", "wishlist"};
        for (int i = 0; i < 5000; ++i)
            writeFile(dir.filePath(QString("Note %1.md").arg(i)),
                      QString("---\nstatus: %1\npages: %2\ndue: 2026-%3-10\ntags: [book, t%4]\n---\n# Note %5\nSee [[Note %6]].\n")
                          .arg(states[i % 3]).arg(100 + i % 400).arg(1 + i % 12, 2, 10, QChar('0'))
                          .arg(i % 7).arg(i).arg((i + 1) % 5000).toUtf8());
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary library(workspace);
        QTRY_COMPARE_WITH_TIMEOUT(library.noteCount(), 5000, 30000);
        const BaseDefinition base = BaseDefinition::parse(
            "filters:\n  and:\n    - file.hasTag(\"book\")\n    - 'status != \"done\"'\n"
            "formulas:\n  left: pages - 50\n  late: if(due && due < today(), \"late\", \"\")\n"
            "views:\n  - type: table\n    order: [file.name, status, pages, formula.left, formula.late]\n"
            "    sort:\n      - property: formula.left\n        direction: DESC\n"
            "    summaries:\n      pages: Sum\n");
        QCOMPARE(base.error, QString());
        BaseEngine engine;
        QElapsedTimer clock;
        clock.start();
        BaseResult first = engine.run(library.index(), base, 0);
        const qint64 cold = clock.restart();
        BaseResult second = engine.run(library.index(), base, 0);
        const qint64 warm = clock.elapsed();
        QCOMPARE(first.error, QString());
        QCOMPARE(first.rows.size(), 3333);
        QCOMPARE(second.rows.size(), first.rows.size());
        QCOMPARE(second.summaries, first.summaries);
        qInfo() << "Bases over 5000 notes: first run" << cold << "ms, again" << warm << "ms";
        QVERIFY2(warm < 1500, qPrintable(QString::number(warm)));

        // A hidden view leaves index changes for when it is shown again.
        const QString basePath = dir.filePath("Books.base");
        writeFile(basePath, "filters: 'status == \"wishlist\"'\n");
        BaseView view;
        view.setLibrary(&library);
        view.setSource(QUrl::fromLocalFile(basePath));
        QTRY_COMPARE(view.rows().size(), 1666);
        view.setActive(false);
        QSignalSpy results(&view, &BaseView::resultChanged);
        writeFile(dir.filePath("Note 0.md"), "---\nstatus: wishlist\n---\n# Note 0\n");
        const auto status = [&] {
            const IndexedNote note = library.index().notes.value(dir.filePath("Note 0.md"));
            const auto *prop = note.metadata.property("status");
            return prop ? prop->value.toString() : QString();
        };
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("wishlist"), 10000);
        QTest::qWait(100);
        QCOMPARE(results.count(), 0);
        QCOMPARE(view.rows().size(), 1666);
        view.setActive(true);
        QCOMPARE(view.rows().size(), 1667);
    }

    void homeLargeVault() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        for (int i = 0; i < 5000; ++i)
            writeFile(dir.filePath(QString::number(i) + ".md"), "# Entry\nNotes #tag\n- [ ] Later\n");
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary library(workspace);
        QTRY_COMPARE_WITH_TIMEOUT(library.noteCount(), 5000, 30000);
        auto *stats = qobject_cast<HomeStats *>(library.homeStats());
        QElapsedTimer clock;
        clock.start();
        stats->refresh();
        QVERIFY(clock.elapsed() < 100);
        QVERIFY(stats->summary().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(stats->summary()["notes"].toInt(), 5000, 10000);
        QCOMPARE(stats->summary()["tasks"].toList().size(), 8);
        QCOMPARE(stats->summary()["taskCount"].toInt(), 5000);
        qInfo() << "Home statistics for 5000 notes:" << clock.elapsed() << "ms";
    }

    void restoresImageReference() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Field.md");
        writeFile(path, "Field");
        QImage image(1200, 900, QImage::Format_RGB32);
        image.fill(Qt::green);
        const auto url = QUrl::fromLocalFile(dir.filePath("Field.png"));
        QVERIFY(image.save(url.toLocalFile()));
        {
            NotesWindow notes(dir.path());
            QVERIFY(notes.ok);
            notes.keepUiState = true;
            QVERIFY(notes.open(path));
            workspaceOf(notes)->openReference(url);
            QTRY_VERIFY(notes.pane() && notes.pane()->property("ready").toBool());
            QTest::keyClick(notes.window, Qt::Key_Equal, Qt::ControlModifier);
            auto *imageView = findInWindow<QQuickItem *>(notes.window, "imageReference");
            QVERIFY(imageView);
            QVERIFY(imageView->property("zoom").toReal() > 0);
            QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
        }
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *workspace = workspaceOf(notes);
        QCOMPARE(workspace->panes().size(), 1);
        QCOMPARE(workspace->activeBackend()->fileUrl(), url);
        QTRY_VERIFY(notes.pane() && notes.pane()->property("ready").toBool());
        auto *imageView = findInWindow<QQuickItem *>(notes.window, "imageReference");
        QVERIFY(imageView);
        QVERIFY(imageView->property("zoom").toReal() > 0);
        QVERIFY(notes.open(path));
        QCOMPARE(notes.currentPath(), path);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void quotesPdfAndFollowsPageLinks() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Paper.pdf");
        {
            QPdfWriter writer(path);
            QPainter painter(&writer);
            painter.drawText(100, 200, "Introduction");
            QVERIFY(writer.newPage());
            painter.drawText(100, 200, "Field observations");
        }
        const auto note = dir.filePath("Study.md");
        const auto source = "[[Paper.pdf#page=2]]\n\n[First page](" + QUrl::fromLocalFile(path).toEncoded() + "#page=1)";
        writeFile(note, source);
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(note);
        QVERIFY(editor);
        auto *workspace = workspaceOf(notes);
        const auto count = workspace->rowCount();
        editor->setProperty("cursorPosition", 5);
        QTest::keyClick(notes.window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(notes.currentPath(), path);
        QTRY_VERIFY(notes.pane()->property("ready").toBool() || !notes.pane()->property("errorText").toString().isEmpty());
        if (notes.pane()->property("errorText").toString().contains("qt6-webengine"))
            QSKIP("QtQuick.Pdf unavailable");
        auto *view = findInWindow<QQuickItem *>(notes.window, "pdfReference");
        QVERIFY(view);
        QTRY_COMPARE(view->property("page").toInt(), 1);
        QVERIFY(!notes.pane()->property("canQuote").toBool());
        QVERIFY(QMetaObject::invokeMethod(notes.pane(), "quoteSelection",
            Q_ARG(QVariant, QString("  Wild  flo-\r\n wers\n in bloom.  ")), Q_ARG(QVariant, 2)));
        QCOMPARE(editor->property("text").toString(), "---\nsource: \"[[Paper.pdf]]\"\n---\n" + QString::fromUtf8(source.left(5))
            + "\n\n> Wild flowers in bloom.\n> — [[Paper.pdf#page=2]]\n\n" + QString::fromUtf8(source.mid(5)));
        QCOMPARE(notes.currentPath(), path);
        QVERIFY(notes.pane()->hasActiveFocus());
        QCOMPARE(workspace->panes().size(), 1);
        for (int i = 0; i < workspace->rowCount(); ++i)
            if (workspace->documentAt(i)->fileUrl().toLocalFile() == note) workspace->setActiveIndex(i);
        QCOMPARE(notes.currentPath(), note);
        editor->forceActiveFocus();
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(editor->property("text").toString(), QString::fromUtf8(source));
        notes.window->setProperty("viewMode", "read");
        auto *body = findInWindow<QQuickItem *>(notes.pane(), "readText");
        QVERIFY(body);
        auto *doc = body->property("textDocument").value<QQuickTextDocument *>()->textDocument();
        QTRY_VERIFY(doc->toPlainText().contains("First page"));
        QRectF box;
        const int pos = doc->toPlainText().indexOf("First page") + 2;
        QVERIFY(QMetaObject::invokeMethod(body, "positionToRectangle", Q_RETURN_ARG(QRectF, box), Q_ARG(int, pos)));
        const auto point = body->mapToScene(box.center() + QPointF(3, 0)).toPoint();
        QTest::mouseMove(notes.window, point);
        auto *preview = findInWindow<QObject *>(notes.window, "hoverPreview");
        QTRY_VERIFY(preview && preview->property("opened").toBool());
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!preview->property("visible").toBool());
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, point);
        QTRY_COMPARE(notes.currentPath(), path);
        QTRY_COMPARE(view->property("page").toInt(), 0);
        QCOMPARE(workspace->rowCount(), count + 1);
        QVERIFY(!QFileInfo::exists(path + ".md"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void missingPdfIsNotANote() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Study.md");
        writeFile(path, "[[Missing.pdf#page=3]]");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        QTRY_COMPARE(notes.library->noteCount(), 1);
        QVERIFY(notes.library->index().outgoing(path).isEmpty());
        editor->setProperty("cursorPosition", 4);
        QTest::keyClick(notes.window, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(notes.currentPath(), path);
        auto *dialog = findInWindow<QObject *>(notes.window, "createLinkDialog");
        QVERIFY(dialog && !dialog->property("visible").toBool());
        QVERIFY(!QFileInfo::exists(dir.filePath("Missing.pdf.md")));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void opensNoteSources() {
        QTemporaryDir dir;
        const auto note = dir.filePath("Field.md");
        const auto image = dir.filePath("Map.png");
        QImage picture(64, 64, QImage::Format_RGB32);
        picture.fill(Qt::green);
        QVERIFY(picture.save(image));
        QVERIFY(picture.save(dir.filePath("Other.png")));
        const QByteArray header = "---\nsource:\n  - Map.png\n  - \"" + QUrl::fromLocalFile(dir.filePath("Other.png")).toEncoded() + "\"\n---\n";
        writeFile(note, header + "Field");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(note);
        QVERIFY(editor);
        auto *pill = findInWindow<QQuickItem *>(notes.pane(), "openSource");
        QVERIFY(pill && pill->isVisible());
        QCOMPARE(pill->property("text").toString(), "Open source · Map.png");
        pill->parentItem()->ensurePolished();
        clickItem(notes.window, pill);
        QTRY_COMPARE(notes.currentPath(), image);
        QTRY_VERIFY(notes.pane()->property("ready").toBool());
        QTest::keyClick(notes.window, Qt::Key_Q, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(editor->property("text").toString().contains("![[Map.png]]"));
        QVERIFY(editor->property("text").toString().startsWith(QString::fromUtf8(header)));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void autoOpensSourceWithoutTakingFocus() {
        QTemporaryDir dir;
        const auto note = dir.filePath("Field.md");
        QImage picture(64, 64, QImage::Format_RGB32);
        picture.fill(Qt::green);
        QVERIFY(picture.save(dir.filePath("Map.png")));
        writeFile(note, "---\nsource: \"[[Map.png]]\"\n---\nField");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *settings = notes.window->property("settings").value<QObject *>();
        QVERIFY(settings && settings->setProperty("autoOpenSource", true));
        auto *editor = notes.open(note);
        QVERIFY(editor);
        QTRY_COMPARE(workspaceOf(notes)->panes().size(), 2);
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "imageReference"));
        QCOMPARE(notes.currentPath(), note);
        QVERIFY(editor->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(notes.pane()->property("searchOpen").toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void quotesImageReference() {
        QTemporaryDir dir;
        const auto note = dir.filePath("Field.md");
        writeFile(note, "Field");
        const auto image = dir.filePath("Map.png");
        QImage picture(64, 64, QImage::Format_RGB32);
        picture.fill(Qt::green);
        QVERIFY(picture.save(image));
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(note);
        QVERIFY(editor);
        editor->setProperty("cursorPosition", 5);
        workspaceOf(notes)->openReference(QUrl::fromLocalFile(image));
        QTRY_VERIFY(notes.pane()->property("ready").toBool());
        QTest::keyClick(notes.window, Qt::Key_Q, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(editor->property("text").toString(), "---\nsource: \"[[Map.png]]\"\n---\nField\n\n![[Map.png]]\nMap.png");
        QCOMPARE(notes.currentPath(), image);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Dragging over a PDF selects its text, down across lines too, and never
    // pans the page; the wheel scrolls it.
    void selectsPdfTextWithTheMouse() {
        const QString shots = qEnvironmentVariable("CORVUS_PROBE_DIR");
        const auto shot = [&](QQuickWindow *window, const char *name) {
            if (shots.isEmpty()) return;
            QTest::qWait(400);
            window->grabWindow().save(shots + "/" + name + ".png");
        };
        QTemporaryDir dir;
        const auto path = dir.filePath("Paper.pdf");
        {
            QPdfWriter writer(path);
            QPainter painter(&writer);
            QFont font = painter.font();
            font.setPointSize(28);
            painter.setFont(font);
            painter.drawText(200, 1200, "river bank and the long meadow beyond");
            QVERIFY(writer.newPage());
            painter.drawText(200, 1200, "second page");
            QVERIFY(writer.newPage());
            painter.drawText(200, 1200, "third page");
        }
        const auto note = dir.filePath("Field.md");
        writeFile(note, "Field");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(note));
        auto *workspace = workspaceOf(notes);
        workspace->openReference(QUrl::fromLocalFile(path));
        QTRY_VERIFY(notes.pane()->property("ready").toBool() || !notes.pane()->property("errorText").toString().isEmpty());
        if (notes.pane()->property("errorText").toString().contains("qt6-webengine"))
            QSKIP("QtQuick.Pdf unavailable");
        auto *view = findInWindow<QQuickItem *>(notes.window, "pdfReference");
        QVERIFY(view);
        QTRY_VERIFY(view->property("initialized").toBool());
        QTest::qWait(300);
        shot(notes.window, "pdf-before");
        auto *table = view->property("table").value<QQuickItem *>();
        QVERIFY(table);
        const qreal top = table->property("contentY").toReal();
        // Qt on Wayland reports a laptop's pointer as a touchpad; it must
        // select as a mouse does.
        static QPointingDevice touchpad("touchpad", 4242, QInputDevice::DeviceType::TouchPad,
                                        QPointingDevice::PointerType::Finger,
                                        QInputDevice::Capability::Position | QInputDevice::Capability::Scroll
                                            | QInputDevice::Capability::MouseEmulation,
                                        1, 3);
        ulong stamp = 500000;
        const auto pointer = [&](QEvent::Type type, QPoint at, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent event(type, at, at, notes.window->mapToGlobal(at), button, buttons, Qt::NoModifier, &touchpad);
            event.setTimestamp(stamp += 16);
            QCoreApplication::sendEvent(notes.window, &event);
        };
        for (int y = 20; y < 200; y += 6) {
            const QPoint a = view->mapToScene(QPointF(view->width() * 0.10, y)).toPoint();
            const QPoint b = view->mapToScene(QPointF(view->width() * 0.80, y)).toPoint();
            const QPoint below = a + QPoint(0, 120);
            pointer(QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
            // Down first, as a reader dragging across lines does, then along.
            for (int i = 1; i <= 10; ++i) pointer(QEvent::MouseMove, a + (below - a) * i / 10, Qt::NoButton, Qt::LeftButton);
            for (int i = 1; i <= 10; ++i) pointer(QEvent::MouseMove, below + (b - below) * i / 10, Qt::NoButton, Qt::LeftButton);
            pointer(QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
            QTest::qWait(50);
            if (!view->property("selectedText").toString().isEmpty()) {
                break;
            }
        }
        QVERIFY(!view->property("selectedText").toString().isEmpty());
        // Held a moment later too, and the page shows a text cursor.
        QTest::qWait(400);
        QVERIFY(!view->property("selectedText").toString().isEmpty());
        shot(notes.window, "pdf-after");
        if (!shots.isEmpty()) {
            QMetaObject::invokeMethod(notes.window, "toggleSidebar");
            QTest::qWait(70);
            notes.window->grabWindow().save(shots + "/sidebar-mid.png");
            shot(notes.window, "sidebar-closed");
        }
        QCOMPARE(table->property("contentY").toReal(), top);   // dragging never pans the page
        // The wheel still scrolls it.
        const QPoint middle = view->mapToScene(QPointF(view->width() / 2, view->height() / 2)).toPoint();
        QWheelEvent wheel(middle, notes.window->mapToGlobal(middle), QPoint(), QPoint(0, -120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(notes.window, &wheel);
        QTRY_VERIFY(table->property("contentY").toReal() > top + 50);
        // And a touchpad, which sends pixels in phases.
        QTest::qWait(600);
        const qreal before = table->property("contentY").toReal();
        QElapsedTimer clock;
        clock.start();
        const auto swipe = [&](Qt::ScrollPhase phase, int dy) {
            QWheelEvent event(middle, notes.window->mapToGlobal(middle), QPoint(0, dy), QPoint(0, dy * 2),
                              Qt::NoButton, Qt::NoModifier, phase, false);
            event.setTimestamp(ulong(clock.elapsed()) + 100000);
            QCoreApplication::sendEvent(notes.window, &event);
        };
        swipe(Qt::ScrollBegin, 0);
        for (int i = 0; i < 10; ++i) { swipe(Qt::ScrollUpdate, -20); QTest::qWait(10); }
        // With the fingers while they are down, undoing the desktop's
        // scaling down of touchpad pixels…
        const qreal scale = view->property("touchpadScale").toReal();
        QCOMPARE(table->property("contentY").toReal(), before + 200 * scale);
        swipe(Qt::ScrollEnd, 0);
        // …and a glide once they lift.
        QTRY_VERIFY(table->property("contentY").toReal() > before + 200 * scale + 60);
        // The scrollbar stays on screen to drag.
        QQuickItem *scrollBar = nullptr;
        for (auto *child : table->findChildren<QQuickItem *>())
            if (QByteArray(child->metaObject()->className()).contains("ScrollBar")
                    && child->property("orientation").toInt() == Qt::Vertical)
                scrollBar = child;
        QVERIFY(scrollBar);
        QTRY_VERIFY(scrollBar->isVisible() && scrollBar->opacity() > 0);
        // Ctrl+wheel still zooms.
        QVERIFY(view->property("fitting").toBool());
        QWheelEvent zoom(middle, notes.window->mapToGlobal(middle), QPoint(), QPoint(0, 120),
                         Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(notes.window, &zoom);
        QTRY_VERIFY(!view->property("fitting").toBool());
    }

#ifdef CORVUS_PDF
    // A passage is a character range: links name it, notes that cite it show
    // as highlights, and a link opens the PDF at it.
    void citesPdfPassages() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Paper.pdf");
        {
            QPdfWriter writer(path);
            QPainter painter(&writer);
            QFont font = painter.font();
            font.setPointSize(28);
            painter.setFont(font);
            painter.drawText(200, 1200, "river bank and the long meadow beyond");
            painter.drawText(200, 1800, "a second line of quiet words");
            QVERIFY(writer.newPage());
            painter.drawText(200, 1200, "second page");
        }
        // Glyph boxes on one line become one band; the next line its own.
        const auto bands = PdfText::lineBands({QRectF(0, 0, 5, 10), QRectF(5, 1, 5, 9), QRectF(0, 14, 5, 10)});
        QCOMPARE(bands.size(), 2);
        QCOMPARE(bands.first(), QRectF(0, 0, 10, 10));

        PdfText text;
        text.setSource(QUrl::fromLocalFile(path));
        const auto picked = text.select(0, QPointF(24, 72), QPointF(550, 76));
        QVERIFY(picked.value("text").toString().contains("meadow beyond"));
        const int start = picked.value("start").toInt(), end = picked.value("end").toInt();
        QVERIFY(end > start);
        QCOMPARE(text.range(0, start, end).value("text").toString(), picked.value("text").toString());
        QCOMPARE(picked.value("bands").toList().size(), 1);

        const auto fragment = NoteIndex::pdfFragment("page=3&chars=12-40&color=green");
        QCOMPARE(fragment.value("page").toInt(), 3);
        QCOMPARE(fragment.value("start").toInt(), 12);
        QCOMPARE(fragment.value("end").toInt(), 40);
        QCOMPARE(fragment.value("color").toString(), QString("green"));
        const auto link = NoteIndex::pdfLink("Paper.pdf#page=2&chars=3-9|Paper, p. 2", dir.filePath("Field.md"), dir.path(), true);
        QCOMPARE(link.value("page").toInt(), 2);
        QCOMPARE(link.value("end").toInt(), 9);
        QVERIFY(link.value("exists").toBool());

        const QString cited = "Intro\n\n> the long meadow\n> — [[Paper.pdf#page=1&chars=%1-%2&color=blue|Paper, p. 1]]\n\n"
                              "See [this](Paper.pdf#page=1&chars=0-4) and [[Other.pdf#page=1&chars=1-2]].\n";
        const auto found = PdfText::findCitations(cited.arg(start).arg(end), dir.filePath("Field.md"), path, dir.path());
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.first().toMap().value("quote").toString(), QString("the long meadow"));
        QCOMPARE(found.first().toMap().value("color").toString(), QString("blue"));

        // In the app: select, quote, highlight, then follow a link back.
        const auto note = dir.filePath("Field.md");
        writeFile(note, "Field\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(note);
        QVERIFY(editor);
        auto *workspace = workspaceOf(notes);
        workspace->openReference(QUrl::fromLocalFile(path));
        QTRY_VERIFY(notes.pane()->property("ready").toBool());
        auto *pane = notes.pane();
        auto *view = findInWindow<QQuickItem *>(notes.window, "pdfReference");
        QTRY_VERIFY(view->property("initialized").toBool());
        QTest::qWait(300);
        for (int y = 20; y < 260 && !view->property("picked").value<QVariantMap>().size(); y += 6) {
            const QPoint a = view->mapToScene(QPointF(view->width() * 0.05, y)).toPoint();
            const QPoint b = view->mapToScene(QPointF(view->width() * 0.9, y + 4)).toPoint();
            QTest::mousePress(notes.window, Qt::LeftButton, Qt::NoModifier, a);
            for (int i = 1; i <= 10; ++i) QTest::mouseMove(notes.window, a + (b - a) * i / 10);
            QTest::mouseRelease(notes.window, Qt::LeftButton, Qt::NoModifier, b);
            QTest::qWait(50);
        }
        const auto selection = view->property("picked").toMap();
        QVERIFY(!selection.isEmpty());
        QVERIFY(!selection.value("bands").toList().isEmpty());
        auto *bar = findInWindow<QQuickItem *>(notes.window, "pdfSelectionBar");
        QTRY_VERIFY(bar && bar->isVisible());
        const QString shots = qEnvironmentVariable("CORVUS_PROBE_DIR");
        if (!shots.isEmpty()) notes.window->grabWindow().save(shots + "/cite-selection.png");
        pane->setProperty("markColor", "green");
        QMetaObject::invokeMethod(pane, "quote");
        const QString chars = QString("chars=%1-%2&color=green").arg(selection.value("start").toInt())
                                  .arg(selection.value("end").toInt());
        QTRY_VERIFY(editor->property("text").toString().contains(chars));
        QTRY_COMPARE(view->property("marks").toList().size(), 1);

        // Highlight writes "Paper (highlights).md" beside the PDF.
        for (int y = 20; y < 260 && !view->property("picked").value<QVariantMap>().size(); y += 6) {
            const QPoint a = view->mapToScene(QPointF(view->width() * 0.05, y)).toPoint();
            const QPoint b = view->mapToScene(QPointF(view->width() * 0.9, y + 4)).toPoint();
            QTest::mousePress(notes.window, Qt::LeftButton, Qt::NoModifier, a);
            for (int i = 1; i <= 10; ++i) QTest::mouseMove(notes.window, a + (b - a) * i / 10);
            QTest::mouseRelease(notes.window, Qt::LeftButton, Qt::NoModifier, b);
            QTest::qWait(50);
        }
        QVERIFY(!view->property("picked").toMap().isEmpty());
        QMetaObject::invokeMethod(pane, "highlight");
        const auto highlights = dir.filePath("Paper (highlights).md");
        QTRY_VERIFY(QFileInfo::exists(highlights));
        QVERIFY(readFile(highlights).contains("[[Paper.pdf#page=1&chars="));
        // The saved highlight is found by the scan and drawn on the page.
        QTRY_VERIFY(view->property("marks").toList().size() >= 2);
        auto *marks = findInWindow<QQuickItem *>(notes.window, "pdfMarks");
        QVERIFY(marks);
        QTRY_VERIFY(std::any_of(marks->childItems().begin(), marks->childItems().end(),
                                [](QQuickItem *band) { return band->isVisible() && band->width() > 20; }));
        if (!shots.isEmpty()) { QTest::qWait(300); notes.window->grabWindow().save(shots + "/cite-marks.png"); }

        // A link to the passage opens the PDF there and flashes it.
        const auto back = workspace->pdfLink("Paper.pdf#page=2&chars=0-6|Paper, p. 2", QUrl::fromLocalFile(note), true);
        QMetaObject::invokeMethod(notes.window, "openPdf", Q_ARG(QVariant, back));
        QTRY_COMPARE(view->property("flashPage").toInt(), 1);
        QVERIFY(!view->property("flashBands").toList().isEmpty());
    }
#endif

    // F2 and the palette's Rename note both name the open note in place.
    void renamesTheOpenNote() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Lake.md");
        writeFile(path, "Calm water\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        QTRY_COMPARE(notes.library->noteCount(), 1);
        // F2 from the editor names the note in the sidebar.
        QTest::keyClick(notes.window, Qt::Key_F2);
        auto *field = findInWindow<QQuickItem *>(notes.window, "renameField");
        QTRY_VERIFY(field && field->isVisible());
        QTRY_VERIFY(field->hasActiveFocus());
        typeInto(notes.window, "Pond");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_VERIFY(QFileInfo::exists(dir.filePath("Pond.md")));
        QCOMPARE(notes.currentPath(), dir.filePath("Pond.md"));
        // From the command palette.
        editor = notes.editor();
        editor->forceActiveFocus();
        auto *palette = findInWindow<QObject *>(notes.window, "commandPalette");
        QTest::keyClick(notes.window, Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(palette->property("opened").toBool());
        typeInto(notes.window, "Rename note");
        QTest::qWait(100);
        QTest::keyClick(notes.window, Qt::Key_Return);
        field = findInWindow<QQuickItem *>(notes.window, "renameField");
        QTRY_VERIFY(field && field->isVisible() && field->hasActiveFocus());
        typeInto(notes.window, "Marsh");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_VERIFY(QFileInfo::exists(dir.filePath("Marsh.md")));
        QCOMPARE(notes.currentPath(), dir.filePath("Marsh.md"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // In a split, a click puts the caret where it lands in that pane's note,
    // and typing goes there; switching tabs in a pane keeps the keyboard in it.
    void focusesTheClickedPaneInASplit() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Left.md"), "left side text\n");
        writeFile(dir.filePath("Right.md"), "right side text\n");
        writeFile(dir.filePath("Other.md"), "other note\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(dir.filePath("Left.md")));
        QVERIFY(notes.open(dir.filePath("Right.md")));
        auto *workspace = workspaceOf(notes);
        workspace->dropNotes({workspace->activeIndex()}, {}, 0, 0, "right", false);
        QTRY_COMPARE(workspace->panes().size(), 2);
        QTest::qWait(400);
        const auto editorIn = [&](int pane) -> QQuickItem * {
            auto *container = notes.window->property("paneContainer").value<QQuickItem *>();
            QVariant item;
            QMetaObject::invokeMethod(container, "itemAt", Q_RETURN_ARG(QVariant, item),
                                      Q_ARG(QVariant, workspace->panes().at(pane).toMap().value("active")));
            auto *paneItem = item.value<QQuickItem *>();
            return paneItem ? findInWindow<QQuickItem *>(paneItem, "sourceEditor") : nullptr;
        };
        auto *left = editorIn(0), *right = editorIn(1);
        QVERIFY(left && right && left != right);
        const auto clickAt = [&](QQuickItem *editor, int position) {
            QRectF box;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, box), Q_ARG(int, position));
            QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, editor->mapToScene(box.center()).toPoint());
        };
        for (int round = 0; round < 2; ++round) {
            clickAt(left, 4);
            QTRY_VERIFY(left->hasActiveFocus());
            QCOMPARE(workspace->activePane(), 0);
            QTest::keyClick(notes.window, Qt::Key_X);
            QVERIFY2(left->property("text").toString().startsWith("leftx"), qPrintable(left->property("text").toString()));
            QTest::keyClick(notes.window, Qt::Key_Backspace);
            clickAt(right, 5);
            QTRY_VERIFY(right->hasActiveFocus());
            QCOMPARE(workspace->activePane(), 1);
            QTest::keyClick(notes.window, Qt::Key_X);
            QVERIFY2(right->property("text").toString().startsWith("rightx"), qPrintable(right->property("text").toString()));
            QTest::keyClick(notes.window, Qt::Key_Backspace);
        }
        // A tab opened in the right pane takes the keyboard there.
        QVERIFY(notes.open(dir.filePath("Other.md")));
        QCOMPARE(workspace->activePane(), 1);
        auto *other = editorIn(1);
        QTRY_VERIFY(other && other->hasActiveFocus());
        // Clicking the left pane's tab bar gives the keyboard to the left note.
        auto *island = findInWindow<QQuickItem *>(notes.window, "documentIsland");
        auto *tab = findInWindow<QQuickItem *>(island, "tabPill");
        QVERIFY(tab);
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, tab->mapToScene(tab->boundingRect().center()).toPoint());
        QTRY_COMPARE(workspace->activePane(), 0);
        QTRY_VERIFY(editorIn(0)->hasActiveFocus());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Inter and Poppins come with Corvus; the spacing settings reach the
    // editor's lines, letters, words and paragraph gaps.
    void bundledFontsAndTextSpacing() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Spacing.md");
        writeFile(path, "First paragraph line\n\nSecond paragraph\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        const QStringList families = QFontDatabase::families();
        QVERIFY(families.contains("Inter"));
        QVERIFY(families.contains("Poppins"));
        auto *settings = notes.window->property("settings").value<QObject *>();
        QVERIFY(settings);
        auto *doc = editor->property("textDocument").value<QQuickTextDocument *>()->textDocument();
        QTRY_COMPARE(doc->firstBlock().blockFormat().lineHeight(), 150.0);
        const auto restore = qScopeGuard([&] { QMetaObject::invokeMethod(settings, "resetSpacing"); });
        QVERIFY(QMetaObject::invokeMethod(settings, "setLineSpacing", Q_ARG(QVariant, 180)));
        QTRY_COMPARE(doc->firstBlock().blockFormat().lineHeight(), 180.0);
        QVERIFY(QMetaObject::invokeMethod(settings, "set", Q_ARG(QVariant, "letterSpacing"), Q_ARG(QVariant, 10)));
        QVERIFY(QMetaObject::invokeMethod(settings, "set", Q_ARG(QVariant, "wordSpacing"), Q_ARG(QVariant, 20)));
        const auto font = editor->property("font").value<QFont>();
        QVERIFY(font.letterSpacing() > 0);
        QVERIFY(font.wordSpacing() > 0);
        const auto blank = doc->firstBlock().next();
        QVERIFY(blank.text().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(settings, "set", Q_ARG(QVariant, "paragraphSpacing"), Q_ARG(QVariant, 100)));
        QTRY_VERIFY(doc->firstBlock().next().blockFormat().topMargin() > 5);
        QVERIFY(QMetaObject::invokeMethod(settings, "resetSpacing"));
        QTRY_COMPARE(doc->firstBlock().blockFormat().lineHeight(), 150.0);
        QTRY_COMPARE(doc->firstBlock().next().blockFormat().topMargin(), 0.0);
        QCOMPARE(editor->property("font").value<QFont>().letterSpacing(), 0.0);
        // The presets include the bundled fonts.
        QVERIFY(QMetaObject::invokeMethod(settings, "setFontPreset", Q_ARG(QVariant, "poppins")));
        QTRY_COMPARE(editor->property("font").value<QFont>().family(), QString("Poppins"));
        QCOMPARE(settings->property("fontPreset").toString(), QString("poppins"));
        QVERIFY(QMetaObject::invokeMethod(settings, "setFontPreset", Q_ARG(QVariant, "mono")));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void searchesPdfBesideNote() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Paper.pdf");
        {
            QPdfWriter writer(path);
            QPainter painter(&writer);
            painter.drawText(100, 1200, "river bank");
            QVERIFY(writer.newPage());
            painter.drawText(100, 1200, "river bed");
        }
        const auto note = dir.filePath("Field.md");
        writeFile(note, "Field");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(note));
        auto *workspace = workspaceOf(notes);
        workspace->openReference(QUrl::fromLocalFile(path));
        QTRY_VERIFY(notes.pane()->property("ready").toBool() || !notes.pane()->property("errorText").toString().isEmpty());
        if (notes.pane()->property("errorText").toString().contains("qt6-webengine"))
            QSKIP("QtQuick.Pdf unavailable");
        auto *view = findInWindow<QQuickItem *>(notes.window, "pdfReference");
        QVERIFY(view);
        QTest::keyClick(notes.window, Qt::Key_F, Qt::ControlModifier);
        auto *field = findInWindow<QQuickItem *>(notes.pane(), "pdfSearchField");
        QTRY_VERIFY(field && field->hasActiveFocus());
        typeInto(notes.window, "river");
        QTRY_COMPARE(view->property("matchCount").toInt(), 2);
        QTRY_COMPARE(view->property("matchIndex").toInt(), 0);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(view->property("page").toInt(), 1);
        QTest::keyClick(notes.window, Qt::Key_Return, Qt::ShiftModifier);
        QTRY_COMPARE(view->property("page").toInt(), 0);
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!field->isVisible());
        workspace->focusPane(0);
        QTest::keyClick(notes.window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(notes.pane()->property("searchOpen").toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void readsPdfAndReportsCorruption() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Paper.pdf");
        {
            QPdfWriter writer(path);
            QPainter painter(&writer);
            painter.drawText(100, 200, "Field notes");
            QVERIFY(writer.newPage());
            painter.drawText(100, 200, "References");
        }
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *workspace = workspaceOf(notes);
        workspace->openReference(QUrl::fromLocalFile(path));
        QVERIFY(notes.pane());
        QTRY_VERIFY(notes.pane()->property("ready").toBool() || !notes.pane()->property("errorText").toString().isEmpty());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
        if (notes.pane()->property("errorText").toString().contains("qt6-webengine"))
            QSKIP("QtQuick.Pdf unavailable");
        QVERIFY(notes.pane()->property("ready").toBool());
        auto *view = findInWindow<QQuickItem *>(notes.window, "pdfReference");
        QVERIFY(view);
        QCOMPARE(view->property("pages").toInt(), 2);
        auto *input = findInWindow<QQuickItem *>(notes.pane(), "referencePageInput");
        QVERIFY(input);
        input->forceActiveFocus();
        QTest::keyClick(notes.window, Qt::Key_2);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(view->property("page").toInt(), 1);
        const auto bad = dir.filePath("Broken.pdf");
        writeFile(bad, "not a PDF");
        workspace->openReference(QUrl::fromLocalFile(bad));
        QCOMPARE(workspace->panes().size(), 1);
        QTRY_VERIFY(!notes.pane()->property("errorText").toString().isEmpty());
        QVERIFY(!notes.pane()->property("ready").toBool());
        workspace->openReference(QUrl::fromLocalFile(dir.filePath("Missing.png")));
        QTRY_VERIFY(!notes.pane()->property("errorText").toString().isEmpty());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void splitsMovesAndRestoresPanes() {
        const auto organization = QCoreApplication::organizationName();
        const auto restore = qScopeGuard([organization] { QCoreApplication::setOrganizationName(organization); });
        QCoreApplication::setOrganizationName("CorvusTest");
        QTemporaryDir dir;
        const auto path = dir.filePath("Ridge.md");
        writeFile(path, "Ridge");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *first = notes.open(path);
        QVERIFY(first);
        auto *workspace = workspaceOf(notes);
        const auto mods = Qt::ControlModifier | Qt::AltModifier;
        QTest::keyClick(notes.window, Qt::Key_Backslash, mods);
        QTRY_COMPARE(workspace->activePane(), 1);
        auto *second = notes.editor();
        QVERIFY(second && second != first);
        QTRY_COMPARE(second->property("text").toString(), QString("Ridge"));
        workspace->activeBackend()->replaceRange(0, 5, "Lake");
        QTRY_COMPARE(first->property("text").toString(), QString("Lake"));
        workspace->activeBackend()->save();
        QTRY_VERIFY(!workspace->activeBackend()->modified());
        workspace->togglePin(workspace->activeIndex());
        const int count = workspace->rowCount();
        QTest::keyClick(notes.window, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(workspace->rowCount(), count);
        QTest::keyClick(notes.window, Qt::Key_Minus, mods);
        QTRY_COMPARE(workspace->panes().size(), 3);
        QTest::keyClick(notes.window, Qt::Key_Up, mods);
        QCOMPARE(workspace->activePane(), 1);
        QTest::keyClick(notes.window, Qt::Key_Left, mods);
        QCOMPARE(workspace->activePane(), 0);
        QTest::keyClick(notes.window, Qt::Key_Right, mods);
        QCOMPARE(workspace->activePane(), 1);
        QTest::keyClick(notes.window, Qt::Key_Down, mods);
        QCOMPARE(workspace->activePane(), 2);
        workspace->resizeSplit("b", 0.42);
        const auto tree = workspace->paneTree();
        QCOMPARE(tree.toMap()["b"].toMap()["ratio"].toDouble(), 0.42);
        workspace->toggleStacked();
        QVERIFY(workspace->saveWorkspace("Field", {{"sidebar", true}}));
        workspace->newTab();
        const int draft = workspace->activeIndex();
        workspace->moveTab(draft, 0);
        QCOMPARE(workspace->activePane(), 0);
        workspace->closePane(1);
        QCOMPARE(workspace->panes().size(), 2);
        workspace->activeBackend()->replaceRange(0, 0, "draft");
        QVERIFY(workspace->loadWorkspace("Field").isEmpty());
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        workspace->removeTab(draft);
        const auto state = workspace->loadWorkspace("Field");
        QVERIFY(state["loaded"].toBool());
        QVERIFY(state["sidebar"].toBool());
        QCOMPARE(workspace->paneTree(), tree);
        QCOMPARE(workspace->activePane(), 2);
        QCOMPARE(workspace->rowCount(), 3);
        QVERIFY(workspace->panes()[1].toMap()["activePinned"].toBool());
        QVERIFY(workspace->panes()[2].toMap()["stacked"].toBool());
        QTRY_COMPARE(notes.currentPath(), path);
        workspace->closePane(2);
        QCOMPARE(workspace->rowCount(), 2);
        QCOMPARE(workspace->activePane(), 1);
        QVERIFY(workspace->panes()[1].toMap()["activePinned"].toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void retainsRecentHourlyAndDailySnapshots() {
        QTemporaryDir dir;
        Snapshots revisions(dir.path(), dir.filePath("Note.md"));
        constexpr qint64 minute = 60000, hour = 60 * minute, day = 24 * hour, now = 20000 * day;
        for (const auto age : {91 * day, 8 * day, 2 * day, 2 * hour}) {
            const auto start = now - age;
            QVERIFY(revisions.capture(QString::number(start), false, start));
            QVERIFY(!revisions.capture("early", false, start + minute));
            QVERIFY(revisions.capture("later", false, start + 5 * minute));
            QVERIFY(!revisions.capture("later", true, start + 6 * minute));
            QVERIFY(revisions.capture("forced", true, start + 7 * minute));
            QVERIFY(revisions.capture("last", false, start + hour));
        }
        revisions.prune(now);
        const auto history = revisions.history();
        QCOMPARE(history.size(), 7);
        QVERIFY(!revisions.read(QString::number(now - 91 * day + hour)));
        QVERIFY(!revisions.read(QString::number(now - 8 * day + 7 * minute)));
        QVERIFY(revisions.read(QString::number(now - 8 * day + hour)));
        QVERIFY(revisions.read(QString::number(now - 2 * day + 7 * minute)));
        QVERIFY(revisions.read(QString::number(now - 2 * day + hour)));
        QVERIFY(revisions.read(QString::number(now - 2 * hour)));
    }

    void diffsCopiesAndUndoesSnapshotRestore() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Note.md");
        writeFile(path, "Start\nBefore\nEnd");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        auto *workspace = workspaceOf(notes);
        workspace->snapshotBeforeChange(path);
        const auto id = workspace->noteHistory().value(0).toMap()["id"].toString();
        QVERIFY(!id.isEmpty());
        workspace->activeBackend()->replaceRange(6, 12, "After");
        const auto diff = workspace->snapshotDiff(id);
        QCOMPARE(diff.size(), 4);
        QCOMPARE(diff[1].toMap()["kind"].toInt(), -1);
        QCOMPARE(diff[1].toMap()["line"].toString(), QString("After"));
        QCOMPARE(diff[2].toMap()["kind"].toInt(), 1);
        QCOMPARE(diff[2].toMap()["line"].toString(), QString("Before"));
        workspace->copySnapshot(id);
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("Start\nBefore\nEnd"));
        QVERIFY(workspace->restoreSnapshot(id));
        QCOMPARE(editor->property("text").toString(), QString("Start\nBefore\nEnd"));
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(editor->property("text").toString(), QString("Start\nAfter\nEnd"));
        QCOMPARE(workspace->noteHistory().size(), 2);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void extractsSelectionInOneEdit() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Journal.md");
        writeFile(path, "Start\nField work\nEnd");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        QTRY_COMPARE(notes.library->noteCount(), 1);
        NoteComposer composer;
        auto extract = [&](QString name, bool embed) {
            return composer.extract(notes.library, workspaceOf(notes), name, 6, 16, "Field work", embed);
        };
        QVERIFY(!extract("../Outside", false));
        QVERIFY(!extract("Journal", false));
        QVERIFY(extract("Details", true));
        QCOMPARE(readFile(dir.filePath("Details.md")), "Field work");
        QCOMPARE(editor->property("text").toString(), "Start\n![[Details]]\nEnd");
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(editor->property("text").toString(), "Start\nField work\nEnd");
        QVERIFY(QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 6), Q_ARG(int, 16)));
        auto *bar = findInWindow<QQuickItem *>(notes.pane(), "selectionToolbar");
        QVERIFY(bar);
        QTRY_VERIFY(bar->isVisible());
        QQuickItem *button = nullptr;
        for (auto *item : itemsUnder(bar))
            if (item->property("iconName").toString() == "file-plus") button = item;
        QVERIFY(button);
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                          button->mapToScene(button->boundingRect().center()).toPoint());
        QTRY_VERIFY(notes.window->activeFocusItem()
                    && notes.window->activeFocusItem()->objectName() == "extractedName");
        typeInto(notes.window, "link");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(editor->property("text").toString(), "Start\n[[link]]\nEnd");
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void mergesNotesAndUndoesBacklinks() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Field.md"), target = dir.filePath("Log book.md");
        const auto ref = dir.filePath("Links.md");
        const QByteArray links = "[[Field#Birds|here]] ![[Field^id]] [read](Field.md) `[[Field]]`\r\n";
        const QByteArray original = "---\ntags: field\n---\n### Birds\nHeron ^id";
        writeFile(path, original);
        writeFile(target, "Notes\n");
        writeFile(ref, links);
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(path));
        QTRY_COMPARE(notes.library->noteCount(), 3);
        auto *ws = workspaceOf(notes);
        NoteComposer composer;
        QVERIFY(!composer.merge(notes.library, ws, "Field.md"));
        QVERIFY(composer.merge(notes.library, ws, "Log book.md"));
        QVERIFY(!QFile::exists(path));
        QCOMPARE(readFile(target), "Notes\n\n## Field\n\n### Birds\nHeron ^id");
        QCOMPARE(readFile(ref), "[[Log book#Birds|here]] ![[Log book^id]] [read](Log%20book.md) `[[Field]]`\r\n");
        QTRY_COMPARE(notes.currentPath(), target);
        const auto updated = readFile(ref);
        writeFile(ref, "external edit");
        QVERIFY(!composer.undoMerge(notes.library, ws));
        QCOMPARE(readFile(ref), "external edit");
        writeFile(ref, updated);
        QVERIFY(composer.undoMerge(notes.library, ws));
        QCOMPARE(readFile(path), original);
        QCOMPARE(readFile(target), "Notes\n");
        QCOMPARE(readFile(ref), links);
        QTRY_COMPARE(notes.currentPath(), path);
    }

    void formulaFallbackKeepsSource() {
        const auto previous = qgetenv("CORVUS_DISABLE_RENDER");
        const auto restore = qScopeGuard([&] {
            if (previous.isNull()) qunsetenv("CORVUS_DISABLE_RENDER");
            else qputenv("CORVUS_DISABLE_RENDER", previous);
        });
        qputenv("CORVUS_DISABLE_RENDER", "1");
        RenderService service;
        QVERIFY(!service.available());
        service.setSource("`$code$` and $a<b$\n\n```mermaid\nflowchart LR\nA-->B\n```");
        QCOMPARE(service.masked().size(), service.source().size());
        QVERIFY(service.masked().contains("$code$"));
        QTRY_VERIFY(service.revision());
        const auto html = service.expand({{"html", service.masked()}}, 16, 500, 300, 0)["html"].toString();
        QVERIFY(html.contains("<code>$a&lt;b$</code>"));
        QVERIFY(html.contains("A--&gt;B"));
        QVERIFY(html.contains("qt6-webengine"));
        QVERIFY(!html.contains("<img"));
    }

    void cachesFormulaeBySourceAndTheme() {
        if (!RenderService::available()) QSKIP("Optional renderer unavailable");
        RenderService service;
        auto render = [&](QColor ink, QString text) {
            service.theme(ink, Qt::blue, Qt::white);
            service.setSource(text);
        };
        auto html = [&] {
            return service.expand({{"html", service.masked()}}, 16, 500, 300, 0)["html"].toString();
        };
        render(Qt::black, "$a+b$");
        QTRY_VERIFY_WITH_TIMEOUT(html().contains("<img"), 20000);
        const auto initial = html();
        render(Qt::black, "$a-b$");
        QTRY_VERIFY(html().contains("<img") && html() != initial);
        render(Qt::black, "$a+b$");
        QTRY_COMPARE(html(), initial);
        render(Qt::red, "$a+b$");
        QTRY_VERIFY(html().contains("<img") && html() != initial);
        render(Qt::red, "$\\badcommand$");
        QTRY_VERIFY(html().contains("Undefined control sequence"));
    }

    void showsLiveFormulaAndReadDiagram() {
        if (!RenderService::available()) QSKIP("Optional renderer unavailable");
        QTemporaryDir dir;
        const auto path = dir.filePath("Signal.md");
        const QByteArray text = "Start\n\n$$x^2$$\n\nEnd";
        writeFile(path, text);
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        editor->setProperty("cursorPosition", 0);
        auto overlay = [&] {
            auto *item = findInWindow<QQuickItem *>(notes.pane(), "liveFormula");
            return item ? item->property("modelData").toMap() : QVariantMap{};
        };
        QTRY_VERIFY_WITH_TIMEOUT(!overlay()["image"].toUrl().isEmpty(), 20000);
        QVERIFY(!overlay()["preview"].toBool());
        editor->setProperty("cursorPosition", 10);
        QTRY_VERIFY(overlay()["preview"].toBool());
        editor->setProperty("cursorPosition", 0);
        QTRY_VERIFY(!overlay()["preview"].toBool());
        QCOMPARE(editor->property("text").toString(), QString::fromUtf8(text));
        QVERIFY(!editor->property("canUndo").toBool());
        editor->setProperty("text", "Energy $x^2$\n\n```mermaid\nflowchart LR\nA-->B\n```");
        notes.window->setProperty("viewMode", "read");
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.pane(), "readText"));
        auto *body = findInWindow<QQuickItem *>(notes.pane(), "readText");
        QTRY_COMPARE_WITH_TIMEOUT(body->property("text").toString().count("<img"), 2, 20000);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void showsEmbeddedSectionsInBothModes() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Journal.md"), ref = dir.filePath("Field.md");
        writeFile(path, "Start\n\n![[Field#Morning]]\n\nEnd");
        writeFile(ref, "# Morning\nFirst sighting ^bird\n# Evening\nLast");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        QTRY_COMPARE(notes.library->noteCount(), 2);
        EmbedLayout layout;
        auto lookup = [&](QString name, QString anchor = {}) {
            return layout.content(notes.library, QUrl::fromLocalFile(path), name, anchor, {});
        };
        QVERIFY(lookup("Journal")["cycle"].toBool());
        QVERIFY(lookup("Missing")["missing"].toBool());
        QVERIFY(lookup("Field", "Gone")["missingAnchor"].toBool());
        QCOMPARE(lookup("Field", "^bird")["text"].toString(), "First sighting");
        auto *card = findInWindow<QQuickItem *>(notes.pane(), "liveEmbed");
        QVERIFY(card);
        QTRY_VERIFY(card->isVisible());
        QTRY_VERIFY(card->property("note").toMap()["text"].toString().contains("First sighting"));
        QVERIFY(!card->property("note").toMap()["text"].toString().contains("Last"));
        editor->setProperty("cursorPosition", 10);
        QTRY_VERIFY(!card->isVisible());
        editor->setProperty("cursorPosition", 0);
        QTRY_VERIFY(card->isVisible());
        QVERIFY(!editor->property("canUndo").toBool());
        const int journal = workspaceOf(notes)->activeIndex();
        QVERIFY(notes.open(ref));
        workspaceOf(notes)->activeBackend()->replaceRange(10, 15, "Updated");
        workspaceOf(notes)->setActiveIndex(journal);
        QTRY_VERIFY(card->property("note").toMap()["text"].toString().contains("Updated sighting"));
        notes.window->setProperty("viewMode", "read");
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.pane(), "readEmbed"));
        auto *read = findInWindow<QQuickItem *>(notes.pane(), "readEmbed");
        QTRY_VERIFY(read->isVisible() && read->y() > 0);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void drawsABoardInsideANote() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Plan.md");
        writeFile(path, "Start\n\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        editor->setProperty("cursorPosition", editor->property("length"));
        QVERIFY(QMetaObject::invokeMethod(notes.pane(), "insertBlock", Q_ARG(QVariant, "board")));
        QVERIFY(editor->property("text").toString().contains(QRegularExpression("!\\[\\[Board .*\\.board\\.svg\\]\\]\n$")));
        auto *board = findInWindow<BoardItem *>(notes.pane(), "boardCanvas");
        QVERIFY(board);
        QTRY_VERIFY(board->hasActiveFocus());
        QCOMPARE(board->status(), "empty");
        const auto at = [&](double x, double y) { return board->mapToScene({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(notes.window, Qt::LeftButton, {}, from);
            QTest::mouseMove(notes.window, (from + to) / 2);
            QTest::mouseMove(notes.window, to);
            QTest::mouseRelease(notes.window, Qt::LeftButton, {}, to);
        };
        // Two boxes and an arrow between them, each picked by its key.
        QTest::keyClick(notes.window, Qt::Key_R);
        QCOMPARE(board->tool(), "rect");
        drag(at(60, 120), at(160, 180));
        QCOMPARE(board->tool(), "select");
        QTest::keyClick(notes.window, Qt::Key_O);
        drag(at(300, 120), at(400, 180));
        QTest::keyClick(notes.window, Qt::Key_A);
        drag(at(110, 150), at(350, 150));
        QCOMPARE(board->elements().size(), 3);
        const auto arrow = [&] { return board->elements().at(2); };
        QCOMPARE(arrow().from, board->elements().at(0).id);
        QCOMPARE(arrow().to, board->elements().at(1).id);
        // Its ends stop at the edges, and follow a shape that is moved.
        QVERIFY(std::abs(board->toView(arrow().a).x() - 166) < 2);
        QVERIFY(std::abs(board->toView(arrow().b).x() - 294) < 2);
        const auto before = arrow().b;
        drag(at(350, 140), at(350, 260));
        QVERIFY(arrow().b.y() > before.y() + 40);
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(arrow().b, before);
        QVERIFY(editor->property("text").toString().contains(".board.svg"));
        // Words go inside a shape.
        QTest::mouseDClick(notes.window, Qt::LeftButton, {}, at(90, 135));
        auto *words = findInWindow<QQuickItem *>(notes.pane(), "boardText");
        QTRY_VERIFY(words->isVisible() && words->hasActiveFocus());
        for (const char c : QByteArray("idea")) QTest::keyClick(notes.window, c);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QCOMPARE(board->elements().at(0).text, "idea");
        QTRY_VERIFY(board->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_P);
        drag(at(100, 300), at(200, 340));
        QCOMPARE(board->elements().last().type, "pen");
        QTest::keyClick(notes.window, Qt::Key_E);
        drag(at(150, 280), at(150, 360));
        QCOMPARE(board->elements().size(), 3);
        // The file is a picture that carries the drawing.
        const auto file = board->path();
        QVERIFY(board->save());
        QImageReader picture(file);
        QVERIFY(picture.canRead() && !picture.read().isNull());
        BoardItem again;
        again.setPath(file);
        QCOMPARE(again.elements().size(), 3);
        QCOMPARE(again.elements().at(0).text, "idea");
        QCOMPARE(again.elements().at(2).to, arrow().to);
        // Esc steps out: tool, selection, board.
        for (int i = 0; i < 4 && notes.pane()->property("boardOpen").toBool(); ++i) QTest::keyClick(notes.window, Qt::Key_Escape);
        QVERIFY(!notes.pane()->property("boardOpen").toBool());
        QTRY_VERIFY(editor->hasActiveFocus());
        auto *shown = findInWindow<BoardItem *>(notes.pane(), "boardPicture");
        QVERIFY(shown);
        QTRY_VERIFY(shown->isVisible() && shown->height() > 50);
        QCOMPARE(shown->elements().size(), 3);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, shown->mapToScene({shown->width() / 2, 40}).toPoint());
        QTRY_VERIFY(notes.pane()->property("boardOpen").toBool());
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.pane(), "boardDone"));
        auto *done = findInWindow<QQuickItem *>(notes.pane(), "boardDone");
        QTest::qWait(50);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, done->mapToScene({10, 10}).toPoint());
        QTRY_VERIFY(!notes.pane()->property("boardOpen").toBool());
        // The / menu gets there too, and never reuses a board's name.
        QTRY_VERIFY(editor->hasActiveFocus());
        editor->setProperty("cursorPosition", editor->property("length"));
        for (const char c : QByteArray("/board")) QTest::keyClick(notes.window, c);
        QTest::qWait(100);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_VERIFY(notes.pane()->property("boardOpen").toBool());
        QTRY_VERIFY(findInWindow<BoardItem *>(notes.pane(), "boardCanvas"));
        QTRY_VERIFY(findInWindow<BoardItem *>(notes.pane(), "boardCanvas")->hasActiveFocus());
        QVERIFY(!editor->property("text").toString().contains("/board"));
        QVERIFY(editor->property("text").toString().endsWith(" 2.board.svg]]\n"));
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!notes.pane()->property("boardOpen").toBool());
        notes.window->setProperty("viewMode", "read");
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.pane(), "readEmbed"));
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.pane(), "readEmbed")->height() > 50);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void arrangesABoardWithItsControls() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Plan.md"), "Start\n\n");
        writeFile(dir.filePath("Field notes.md"), "Seen at dusk.\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(dir.filePath("Plan.md"));
        QVERIFY(editor);
        editor->setProperty("cursorPosition", editor->property("length"));
        QVERIFY(QMetaObject::invokeMethod(notes.pane(), "insertBlock", Q_ARG(QVariant, "board")));
        auto *board = findInWindow<BoardItem *>(notes.pane(), "boardCanvas");
        QVERIFY(board);
        QTRY_VERIFY(board->hasActiveFocus());
        const auto shot = [&](const char *name) {
            if (!qEnvironmentVariableIsSet("CORVUS_BOARD_SHOTS")) return;
            QTest::qWait(250);
            notes.window->grabWindow().save(qEnvironmentVariable("CORVUS_BOARD_SHOTS") + "/" + name + ".png");
        };
        const auto at = [&](double x, double y) { return board->mapToScene({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers keys = {}) {
            QTest::mousePress(notes.window, Qt::LeftButton, keys, from);
            // Movement carries the modifiers of a real drag, which mouseMove() leaves out.
            for (const auto &p : {(from + to) / 2, to}) {
                QMouseEvent move(QEvent::MouseMove, p, notes.window->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, keys);
                QCoreApplication::sendEvent(notes.window, &move);
            }
            QTest::mouseRelease(notes.window, Qt::LeftButton, keys, to);
        };
        const auto type = [&](const char *text) {
            auto *words = findInWindow<QQuickItem *>(notes.pane(), "boardText");
            QTRY_VERIFY(words->isVisible() && words->hasActiveFocus());
            for (const char c : QByteArray(text)) QTest::keyClick(notes.window, c);
            QTest::keyClick(notes.window, Qt::Key_Return);
            QTRY_VERIFY(board->hasActiveFocus());
        };
        const auto press = [&](const char *name) {
            QQuickItem *item = nullptr;
            QTRY_VERIFY2((item = findInWindow<QQuickItem *>(notes.window->contentItem(), name)) && item->isVisible(), name);
            QTest::qWait(130);
            QTest::mouseClick(notes.window, Qt::LeftButton, {}, item->mapToScene({item->width() / 2, item->height() / 2}).toPoint());
        };
        auto *options = findInWindow<QQuickItem *>(notes.pane(), "boardOptions");
        QVERIFY(options && !options->isVisible());
        shot("1-rest");
        // A sticky note opens for writing as soon as it is down.
        QTest::keyClick(notes.window, Qt::Key_S);
        QVERIFY(options->isVisible());
        shot("2-tool");
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, at(180, 260));
        type("idea");
        QCOMPARE(board->elements().at(0).type, "note");
        QCOMPARE(board->elements().at(0).ink, 2);
        QCOMPARE(board->elements().at(0).text, "idea");
        QTRY_VERIFY(options->isVisible());
        // Colour comes from the bar by the note, and is one step to undo.
        press("boardColour");
        press("boardInk-3");
        QCOMPARE(board->elements().at(0).ink, 3);
        // Ctrl+arrow grows a connected one, ready to write in.
        QTest::keyClick(notes.window, Qt::Key_Right, Qt::ControlModifier);
        type("plan");
        QCOMPARE(board->elements().size(), 3);
        QCOMPARE(board->elements().at(1).text, "plan");
        QCOMPARE(board->elements().at(2).from, board->elements().at(0).id);
        QCOMPARE(board->elements().at(2).to, board->elements().at(1).id);
        // So does the dot beside it.
        const auto dot = board->toView({board->elements().at(1).b.x(), (board->elements().at(1).a.y() + board->elements().at(1).b.y()) / 2}) + QPointF(20, 0);
        QTest::mouseMove(notes.window, at(dot.x(), dot.y()));
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, at(dot.x(), dot.y()));
        type("ship");
        QCOMPARE(board->elements().size(), 5);
        QCOMPARE(board->elements().at(4).from, board->elements().at(1).id);
        // A grown one below lines up with its parent; an elbow bends to it.
        QTest::keyClick(notes.window, Qt::Key_Down, Qt::ControlModifier);
        type("rest");
        press("boardKind-ellipse");
        QCOMPARE(board->elements().at(5).type, "ellipse");
        shot("3-shape");
        const auto line = [&] { const auto &e = board->elements().at(6); return at(board->toView((e.a + e.b) / 2).x(), board->toView((e.a + e.b) / 2).y()); };
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, line());
        QCOMPARE(board->picked()["kind"].toString(), "line");
        press("boardRoute");
        press("boardRoute-1");
        QCOMPARE(board->elements().at(6).bend, 1);
        press("boardStroke");
        press("boardDashed");
        QVERIFY(board->elements().at(6).dash);
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTest::mouseDClick(notes.window, Qt::LeftButton, {}, line());
        type("then");
        QCOMPARE(board->elements().at(6).text, "then");
        shot("4-line");
        // Dragging lines up with a neighbour unless Ctrl is held.
        const auto spot = [&](int i) { const auto &e = board->elements().at(i); return board->toView(e.a) + QPointF(12, 12); };
        QTest::keyClick(notes.window, Qt::Key_Escape);
        const double top = board->elements().at(1).a.y();
        const auto from = spot(0);
        drag(at(from.x(), from.y()), at(from.x(), from.y() + 40), Qt::ControlModifier);
        QCOMPARE(board->elements().at(0).a.y(), top + 40 / board->zoom());
        const auto back = spot(0);
        drag(at(back.x(), back.y()), at(back.x(), back.y() - 37));
        QVERIFY(std::abs(board->elements().at(0).a.y() - top) < .01);
        // Alt leaves the original behind.
        const int before = board->elements().size();
        const auto pull = spot(0);
        drag(at(pull.x(), pull.y()), at(pull.x() + 6, pull.y() + 210), Qt::AltModifier);
        QCOMPARE(board->elements().size(), before + 1);
        QVERIFY(std::abs(board->elements().at(0).a.y() - top) < .01);
        QCOMPARE(board->elements().last().text, "idea");
        // Several at once: line up, group, and move as one.
        QTest::keyClick(notes.window, Qt::Key_A, Qt::ControlModifier);
        QTRY_COMPARE(board->picked()["kind"].toString(), "many");
        shot("5-many");
        press("boardAlign");
        shot("6-align");
        press("boardAlign-top");
        QVERIFY(std::abs(board->elements().last().a.y() - board->elements().at(0).a.y()) < .01);
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(notes.window, Qt::Key_A, Qt::ControlModifier);
        press("boardGroup");
        QVERIFY(board->picked()["grouped"].toBool());
        QTest::keyClick(notes.window, Qt::Key_Escape);
        const auto one = spot(1);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, at(one.x(), one.y()));
        QCOMPARE(board->selected(), int(board->elements().size()));
        QTest::keyClick(notes.window, Qt::Key_G, Qt::ControlModifier);
        QVERIFY(!board->picked()["grouped"].toBool());
        QTest::keyClick(notes.window, Qt::Key_Escape);
        // A locked thing stays where it is until it is unlocked.
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, at(one.x(), one.y()));
        QTest::keyClick(notes.window, Qt::Key_L, Qt::ControlModifier);
        const auto held = board->elements().at(1).a;
        drag(at(one.x(), one.y()), at(one.x() + 60, one.y() + 60));
        QCOMPARE(board->elements().at(1).a, held);
        QTest::keyClick(notes.window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(notes.window, Qt::Key_Delete);
        QCOMPARE(board->elements().size(), 1);
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTest::mouseClick(notes.window, Qt::RightButton, {}, at(one.x(), one.y()));
        QTRY_VERIFY(findInWindow<QObject *>(notes.pane(), "boardItemMenu")->property("opened").toBool());
        shot("7-menu");
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(board->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_L, Qt::ControlModifier);
        QVERIFY(!board->elements().at(1).locked);
        QTest::keyClick(notes.window, Qt::Key_Escape);
        // Pictures live in the board's own file, and copy between boards.
        QImage photo(300, 200, QImage::Format_RGB32);
        photo.fill(QColor("#4477aa"));
        QGuiApplication::clipboard()->setImage(photo);
        QTest::keyClick(notes.window, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(board->elements().last().type, "image");
        QTest::keyClick(notes.window, Qt::Key_C, Qt::ControlModifier);
        QTest::keyClick(notes.window, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(board->elements().last().image, board->elements().at(board->elements().size() - 2).image);
        QTest::keyClick(notes.window, Qt::Key_Delete);
        QTest::keyClick(notes.window, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(QGuiApplication::clipboard()->image().width() > 300);
        QGuiApplication::clipboard()->clear();
        // A card for another note.
        press("boardInsert");
        QTRY_VERIFY(findInWindow<QObject *>(notes.pane(), "boardInsertMenu")->property("opened").toBool());
        shot("8-insert");
        QTest::keyClick(notes.window, Qt::Key_Down);
        QTest::keyClick(notes.window, Qt::Key_Down);
        QTest::keyClick(notes.window, Qt::Key_Return);
        auto *search = findInWindow<QQuickItem *>(notes.pane(), "boardNoteSearch");
        QTRY_VERIFY(search && search->hasActiveFocus());
        for (const char c : QByteArray("field")) QTest::keyClick(notes.window, c);
        QTest::qWait(300);
        shot("9-notes");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(board->elements().last().type, "link");
        QCOMPARE(board->elements().last().text, "Field notes");
        QTRY_VERIFY(board->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_0, Qt::ControlModifier);
        shot("10-all");
        QTest::keyClick(notes.window, Qt::Key_Question);
        QTRY_VERIFY(findInWindow<QObject *>(notes.pane(), "boardKeys")->property("opened").toBool());
        shot("11-keys");
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(board->hasActiveFocus());
        // The bars stay whole in a narrow pane.
        notes.window->resize(440, 820);
        QTRY_VERIFY2(board->width() < 500, qPrintable(QString::number(board->width())));
        QTRY_COMPARE(notes.window->property("sideReveal").toReal(), 0.0);
        QTRY_COMPARE(notes.window->property("panelReveal").toReal(), 0.0);
        for (const char *name : {"boardTools", "boardOptions", "boardHistory"}) {
            auto *bar = findInWindow<QQuickItem *>(notes.pane(), name);
            QTRY_VERIFY2(bar->isVisible() && bar->x() >= 0 && bar->x() + bar->width() <= board->width(), name);
        }
        shot("13-narrow");
        // The longest bar there is, a shape's.
        QTest::keyClick(notes.window, Qt::Key_R);
        drag(at(40, 520), at(140, 600));
        QCOMPARE(board->picked()["kind"].toString(), "shape");
        auto *bar = findInWindow<QQuickItem *>(notes.pane(), "boardOptions");
        QTRY_VERIFY(bar->isVisible() && bar->x() >= 0 && bar->x() + bar->width() <= std::min(420.0, board->width()));
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        const auto &link = board->elements().last();
        board->fit();
        const auto middle = board->toView((link.a + link.b) / 2);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, at(middle.x(), middle.y()));
        QCOMPARE(board->picked()["kind"].toString(), "link");
        notes.window->resize(1280, 820);
        QTRY_VERIFY(board->width() > 900);
        // Letters reach everything the tool bar does.
        QTest::keyClick(notes.window, Qt::Key_C);
        QCOMPARE(board->tool(), "ellipse");
        QTest::keyClick(notes.window, Qt::Key_V);
        QTest::keyClick(notes.window, Qt::Key_N);
        QTRY_VERIFY(search->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(board->hasActiveFocus());
        board->selectAll();
        QTest::keyClick(notes.window, Qt::Key_Escape);
        {
            const auto &card = board->elements().last();
            const auto spot = board->toView((card.a + card.b) / 2);
            QTest::mouseClick(notes.window, Qt::LeftButton, {}, at(spot.x(), spot.y()));
        }
        QCOMPARE(board->picked()["kind"].toString(), "link");
        // Everything comes back from the file, which any program can show.
        QVERIFY(board->save());
        QImageReader picture(board->path());
        const auto shown = picture.read();
        QVERIFY(!shown.isNull());
        if (qEnvironmentVariableIsSet("CORVUS_BOARD_SHOTS")) shown.save(qEnvironmentVariable("CORVUS_BOARD_SHOTS") + "/12-file.png");
        BoardItem again;
        again.setPath(board->path());
        QCOMPARE(again.elements().size(), board->elements().size());
        QVERIFY(again.elements().at(6).dash && again.elements().at(6).bend == 1);
        QCOMPARE(again.elements().at(6).text, "then");
        // Opening the card leaves the board for its note.
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_VERIFY(!notes.pane()->property("boardOpen").toBool());
        QTRY_VERIFY(notes.currentPath().endsWith("Field notes.md"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void renamesNoteCardsOnBoards() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Plan.md"), "Start\n\n");
        writeFile(dir.filePath("Field notes.md"), "Seen at dusk.\n");
        // A board nobody has open.
        const auto closed = BoardItem::create(dir.path(), "attachments", "Closed");
        QVERIFY(!closed.isEmpty());
        const auto closedPath = QDir(dir.filePath("attachments")).entryInfoList({"*.board.svg"}).constFirst().absoluteFilePath();
        {
            BoardItem board;
            board.setEditable(true);
            board.setPath(closedPath);
            board.addNote("Field notes");
            QVERIFY(board.save());
        }
        QCOMPARE(BoardItem::cardsIn(closedPath), QStringList{"Field notes"});
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(dir.filePath("Plan.md"));
        QVERIFY(editor);
        editor->setProperty("cursorPosition", editor->property("length"));
        QVERIFY(QMetaObject::invokeMethod(notes.pane(), "insertBlock", Q_ARG(QVariant, "board")));
        auto *board = findInWindow<BoardItem *>(notes.pane(), "boardCanvas");
        QVERIFY(board);
        QTRY_VERIFY(board->hasActiveFocus());
        board->addNote("Field notes");
        board->selectAll();
        QTest::keyClick(notes.window, Qt::Key_Right);
        const auto openPath = board->path();
        QTRY_VERIFY(!notes.library->indexing());
        QSignalSpy done(notes.library, &NotesLibrary::completed);
        notes.library->renameNote(dir.filePath("Field notes.md"), "Dusk", true);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(BoardItem::cardsIn(closedPath), QStringList{"Dusk"});
        QCOMPARE(BoardItem::cardsIn(openPath), QStringList{"Dusk"});
        QCOMPARE(board->elements().last().text, "Dusk");
        // Undoing the move does not undo the name.
        board->undo();
        QCOMPARE(board->elements().last().text, "Dusk");
        // With link updates off, cards stay as they are, like links.
        QTRY_VERIFY(!notes.library->indexing());
        notes.library->renameNote(dir.filePath("Dusk.md"), "Night", false);
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(BoardItem::cardsIn(closedPath), QStringList{"Dusk"});
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void drawsWithoutAPointer() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Plan.md"), "Start\n\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(dir.filePath("Plan.md"));
        QVERIFY(editor);
        editor->setProperty("cursorPosition", editor->property("length"));
        QVERIFY(QMetaObject::invokeMethod(notes.pane(), "insertBlock", Q_ARG(QVariant, "board")));
        auto *board = findInWindow<BoardItem *>(notes.pane(), "boardCanvas");
        QVERIFY(board);
        QTRY_VERIFY(board->hasActiveFocus());
        for (const auto key : {Qt::Key_R, Qt::Key_C}) {
            QTest::keyClick(notes.window, key);
            QTest::keyClick(notes.window, Qt::Key_Return);
        }
        QCOMPARE(board->elements().size(), 2);
        // The second finds a free place beside the first.
        QVERIFY(board->elements().at(1).a.x() >= board->elements().at(0).b.x());
        QCOMPARE(board->describe(), "Circle. 2 of 2");
        QTest::keyClick(notes.window, Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(board->describe(), "Box. 1 of 2");
        const auto width = board->elements().at(0).b.x() - board->elements().at(0).a.x();
        QTest::keyClick(notes.window, Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(board->elements().at(0).b.x() - board->elements().at(0).a.x(), width + 8);
        // F6 goes round the bars and back, and the arrows go along one.
        auto *options = findInWindow<QQuickItem *>(notes.pane(), "boardOptions");
        QTRY_VERIFY(options->isVisible());
        QTest::keyClick(notes.window, Qt::Key_F6);
        const auto *first = notes.window->activeFocusItem();
        QVERIFY(first && options->isAncestorOf(first));
        QTest::keyClick(notes.window, Qt::Key_Right);
        QVERIFY(notes.window->activeFocusItem() != first && options->isAncestorOf(notes.window->activeFocusItem()));
        QTest::keyClick(notes.window, Qt::Key_Return);
        QCOMPARE(board->elements().at(0).type, "ellipse");
        QTest::keyClick(notes.window, Qt::Key_F6);
        QTest::keyClick(notes.window, Qt::Key_F6);
        QVERIFY(!board->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_F6);
        QVERIFY(board->hasActiveFocus());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void reachesEveryAreaFromTheKeyboard() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Alpha.md"), "# Alpha\n");
        writeFile(dir.filePath("Beta.md"), "# Beta\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(dir.filePath("Beta.md")));
        notes.window->setProperty("sidebarVisible", true);
        notes.window->setProperty("inspectorVisible", true);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "sidebarIsland");
        auto *inspector = findInWindow<QQuickItem *>(notes.window, "rightIsland");
        QTRY_VERIFY(sidebar->isVisible() && inspector->isVisible());
        QTRY_VERIFY(findInWindow<QQuickItem *>(sidebar, "fileRow:Beta.md"));
        notes.editor()->forceActiveFocus();
        const auto in = [&](QQuickItem *area) { return area->isAncestorOf(notes.window->activeFocusItem()); };
        QTest::keyClick(notes.window, Qt::Key_F6);
        QVERIFY(in(sidebar));
        QVERIFY(findInWindow<QQuickItem *>(sidebar, "fileRow:Beta.md")->property("keySelected").toBool());
        // A sheet that closes without a choice gives the keyboard back.
        auto *palette = findInWindow<QObject *>(notes.window, "commandPalette");
        QTest::keyClick(notes.window, Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(palette->property("opened").toBool());
        QTRY_VERIFY(!in(sidebar));
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(in(sidebar));
        QTest::keyClick(notes.window, Qt::Key_F6);
        QVERIFY(in(inspector));
        QTest::keyClick(notes.window, Qt::Key_F6);
        QVERIFY(notes.editor()->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_F6, Qt::ShiftModifier);
        QVERIFY(in(inspector));
        // F6 also reaches Undo while a toast offers it.
        QQmlExpression offer(qmlContext(notes.window), notes.window,
                             "showToast('Moved', () => { sidebarSize = 321 })");
        offer.evaluate();
        QVERIFY2(!offer.hasError(), qPrintable(offer.error().toString()));
        auto *undo = findInWindow<QQuickItem *>(notes.window, "toastUndo");
        QTRY_VERIFY(undo && undo->isVisible());
        QTest::keyClick(notes.window, Qt::Key_F6);
        QTRY_VERIFY(undo->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_Return);
        QCOMPARE(notes.window->property("sidebarSize").toInt(), 321);
        QTRY_VERIFY(in(inspector));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Small text reads at 4.5 to 1 or better on every preset, and the larger
    // icons, higher contrast and still settings reach the whole window.
    void keepsTextReadableAndIconsLarge() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Note.md"), "# Note\n");
        const auto cleanup = qScopeGuard([] { QSettings().remove("ui"); });
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *ui = notes.window->findChild<QObject *>("uiTokens");
        auto *prefs = notes.window->findChild<ThemeStore *>();
        QVERIFY(ui && prefs);
        const auto light = [](const QColor &c) {
            const auto channel = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
            return .2126 * channel(c.redF()) + .7152 * channel(c.greenF()) + .0722 * channel(c.blueF());
        };
        QStringList weak;
        for (const auto &preset : prefs->presets().mid(1)) for (const char *mode : {"light", "dark"}) {
            prefs->set("preset", preset);
            prefs->set("mode", mode);
            const auto page = notes.window->property("pageColor").value<QColor>();
            for (const char *name : {"muted", "faint", "sectionLabel"}) {
                const auto ink = ui->property(name).value<QColor>();
                const double a = ink.alphaF();
                const auto shown = QColor::fromRgbF(ink.redF() * a + page.redF() * (1 - a), ink.greenF() * a + page.greenF() * (1 - a),
                                                    ink.blueF() * a + page.blueF() * (1 - a));
                const double one = light(shown), two = light(page), ratio = (std::max(one, two) + .05) / (std::min(one, two) + .05);
                if (ratio < 4.5) weak << QString("%1 %2 %3 %4").arg(preset, mode, name).arg(ratio);
            }
        }
        QVERIFY2(weak.isEmpty(), qPrintable(weak.join('\n')));
        const int icon = ui->property("iconSize").toInt(), body = ui->property("body").toInt();
        QVERIFY(icon >= 18);
        prefs->set("iconSize", 130);
        QVERIFY(ui->property("iconSize").toInt() > icon);
        QCOMPARE(ui->property("body").toInt(), body);
        const auto muted = ui->property("muted").value<QColor>().alphaF();
        prefs->set("contrast", true);
        QVERIFY(ui->property("muted").value<QColor>().alphaF() > muted);
        prefs->set("reduceMotion", true);
        QCOMPARE(ui->property("enterDuration").toInt(), 0);
        ThemeStore later;
        later.setSource(&notes.backend);
        QCOMPARE(later.iconSize(), 130);
        QVERIFY(later.contrast() && later.reduceMotion());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void keepsABoardSafe() {
        QTemporaryDir dir;
        const auto path = dir.filePath(BoardItem::create(dir.path(), "", "Safe"));
        QQuickWindow window;
        window.resize(800, 600);
        const auto open = [&](BoardItem &board) {
            board.setParentItem(window.contentItem());
            board.setSize({800, 600});
            board.setEditable(true);
            board.setPath(path);
        };
        BoardItem a;
        open(a);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        a.forceActiveFocus();
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(&window, Qt::LeftButton, {}, from);
            QTest::mouseMove(&window, to);
            QTest::mouseRelease(&window, Qt::LeftButton, {}, to);
        };
        a.setTool("rect");
        drag({100, 100}, {200, 200});
        QCOMPARE(a.elements().size(), 1);
        // Locking half way through a resize must not pull the shape away.
        QTest::mousePress(&window, Qt::LeftButton, {}, {206, 206});
        QTest::keyClick(&window, Qt::Key_L, Qt::ControlModifier);
        QTest::keyClick(&window, Qt::Key_Delete);
        QTest::mouseMove(&window, {260, 260});
        QTest::mouseRelease(&window, Qt::LeftButton, {}, {260, 260});
        QCOMPARE(a.elements().size(), 1);
        QVERIFY(!a.elements().at(0).locked && a.elements().at(0).b.x() > a.elements().at(0).a.x() + 120);
        // A stroke that is given up never reaches the file.
        a.setTool("marker");
        QTest::mousePress(&window, Qt::LeftButton, {}, {400, 400});
        QTest::mouseMove(&window, {460, 420});
        QTest::qWait(700);
        QTest::keyClick(&window, Qt::Key_Escape);
        QTest::mouseRelease(&window, Qt::LeftButton, {}, {460, 420});
        QTest::qWait(700);
        {
            BoardItem saved;
            saved.setPath(path);
            QCOMPARE(saved.elements().size(), 1);
        }
        // Order: nothing to undo when nothing moved, and a locked shape stays.
        a.setTool("rect");
        drag({300, 100}, {400, 200});
        QCOMPARE(a.elements().size(), 2);
        a.arrange(true);
        a.undo();
        QCOMPARE(a.elements().size(), 1);
        a.redo();
        a.selectAll();
        a.toggleLock();
        const int first = a.elements().at(0).id;
        QTest::mouseClick(&window, Qt::RightButton, {}, {150, 150});
        QCOMPARE(a.selected(), 1);
        a.arrange(true);
        QCOMPARE(a.elements().at(0).id, first);
        a.toggleLock();
        // Writing in one of a group keeps the group picked.
        a.undo();
        a.undo();
        a.selectAll();
        a.toggleGroup();
        QTest::keyClick(&window, Qt::Key_Escape);
        QTest::mouseDClick(&window, Qt::LeftButton, {}, {150, 150});
        const double tall = a.elements().at(0).b.y() - a.elements().at(0).a.y();
        a.commitText(QString("many words ").repeated(12));
        QCOMPARE(a.selected(), 2);
        // The words fit, also once they are larger.
        a.toggleGroup();
        const double written = a.elements().at(0).b.y() - a.elements().at(0).a.y();
        QVERIFY(written > tall);
        a.setWordSize(2);
        QVERIFY(a.elements().at(0).b.y() - a.elements().at(0).a.y() > written);
        // A second view's changes are not undone from the first.
        QVERIFY(a.save());
        {
            BoardItem b;
            open(b);
            b.selectAll();
            b.duplicate();
            QCOMPARE(b.elements().size(), 4);
            QVERIFY(b.save());
        }
        QCOMPARE(a.elements().size(), 4);
        a.undo();
        QCOMPARE(a.elements().size(), 4);
        // A file cut off inside its picture is left as it is.
        QImage photo(200, 200, QImage::Format_RGB32);
        photo.fill(Qt::red);
        QVERIFY(photo.save(dir.filePath("photo.png")));
        QVERIFY(a.addPictures({QUrl::fromLocalFile(dir.filePath("photo.png"))}, {400, 300}));
        QVERIFY(a.save());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto whole = file.readAll();
        const auto cut = whole.left(whole.indexOf("base64,") + 60);
        QVERIFY(whole.contains("base64,"));
        const auto broken = dir.filePath("Cut.board.svg");
        writeFile(broken, cut);
        BoardItem c;
        c.setEditable(true);
        c.setPath(broken);
        QCOMPARE(c.status(), "damaged");
    }

    void neverOverwritesAForeignBoard() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Other.board.svg");
        const QByteArray foreign = "<svg xmlns=\"http://www.w3.org/2000/svg\"><path d=\"M0 0L9 9\"/></svg>";
        writeFile(path, foreign);
        {
            BoardItem board;
            board.setEditable(true);
            board.setPath(path);
            QCOMPARE(board.status(), "damaged");
            QVERIFY(board.save());
        }
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), foreign);
        QCOMPARE(BoardItem::create(dir.path(), "attachments", "Other"), "Other.board.svg");
        QCOMPARE(BoardItem::create(dir.path(), "attachments", "Other"), "Other 2.board.svg");
        QCOMPARE(BoardItem::create(dir.path(), "../out", "Other"), "");
        QVERIFY(BoardItem::locate("../../etc/passwd", QUrl::fromLocalFile(dir.filePath("A.md")), dir.path(), "attachments").isEmpty());
    }

    void navigatesAndGrowsLiveTables() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Grid.md");
        const QByteArray source = "Start\n\n| Name | Day |\n| --- | --- |\n| Ada | Mon |\n\nEnd";
        writeFile(path, source);
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        editor->setProperty("cursorPosition", source.indexOf("Name"));
        auto *pill = findInWindow<QQuickItem *>(notes.pane(), "tablePill");
        QVERIFY(pill);
        QTRY_VERIFY(pill->isVisible());
        QTest::keyClick(notes.window, Qt::Key_Tab);
        QCOMPARE(editor->property("cursorPosition").toInt(), source.indexOf("Day"));
        QTest::keyClick(notes.window, Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(editor->property("cursorPosition").toInt(), source.indexOf("Name"));
        QTest::keyClick(notes.window, Qt::Key_Return);
        QCOMPARE(editor->property("cursorPosition").toInt(), source.indexOf("Ada"));
        QTest::keyClick(notes.window, Qt::Key_Return);
        QCOMPARE(editor->property("text").toString().count('\n'), source.count('\n') + 1);
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(editor->property("text").toString(), QString::fromUtf8(source));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void transformsMarkdownTableCells() {
        const QString table = "before\n| H | Count |\n|---|---:|\n| a\\|b | 2 |\nafter";
        const int start = table.indexOf('H'), last = table.indexOf('2');
        auto edit = [&](int pos, QString action) { return TableEditor::transform(table, pos, action); };
        QCOMPARE(edit(start, "next")["cursor"].toInt(), table.indexOf("Count"));
        QCOMPARE(edit(last, "previous")["cursor"].toInt(), table.indexOf("a\\|b"));
        QCOMPARE(edit(start, "enter")["cursor"].toInt(), table.indexOf("a\\|b"));
        QCOMPARE(edit(last, "enter")["replacement"].toString().count('\n'), 3);
        QCOMPARE(edit(start, "above")["replacement"].toString().count('\n'), 3);
        QCOMPARE(edit(start, "after")["replacement"].toString().section('\n', 0, 0).count('|'), 4);
        QVERIFY(edit(last, "center")["replacement"].toString().contains(":---:"));
        QVERIFY(!edit(last, "deleteColumn")["replacement"].toString().contains("Count"));
        QVERIFY(!edit(last, "deleteRow")["replacement"].toString().contains("a\\|b"));
        QVERIFY(edit(0, "next").isEmpty());
        const QString formatted = edit(start, "format")["replacement"].toString();
        QVERIFY(formatted.contains("a\\|b"));
        QVERIFY(!TableEditor::transform(formatted, 0, "format").contains("replacement"));
        QVERIFY(TableEditor::transform("not | a | table", 2, "next").isEmpty());
    }

    void initTestCase() {
        qputenv("QT_QUICK_CONTROLS_HOVER_ENABLED", "1");
        Backend::loadBundledFonts();
        for (const char *scheme : {"http", "https", "mailto", "ftp"})
            QDesktopServices::setUrlHandler(scheme, &openedUrls, "open");
        qmlRegisterType<BlockDecorations>("Corvus.Editor", 1, 0, "BlockDecorations");
        qmlRegisterType<TableEditor>("Corvus.Editor", 1, 0, "TableEditor");
        qmlRegisterType<EmbedLayout>("Corvus.Editor", 1, 0, "EmbedLayout");
        qmlRegisterType<BoardItem>("Corvus.Editor", 1, 0, "BoardItem");
        qmlRegisterType<NoteComposer>("Corvus.Editor", 1, 0, "NoteComposer");
        qmlRegisterType<MarkdownRenderer>("Corvus.Editor", 1, 0, "MarkdownRenderer");
        qmlRegisterType<LinkPreview>("Corvus.Editor", 1, 0, "LinkPreview");
        qmlRegisterType<VaultSync>("Corvus.Editor", 1, 0, "VaultSync");
        qmlRegisterType<FrontmatterWriter>("Corvus.Editor", 1, 0, "FrontmatterWriter");
        qmlRegisterType<BaseView>("Corvus.Editor", 1, 0, "BaseView");
        CoverRenderer::registerTypes();
        qmlRegisterType<GraphItem>("Corvus.Editor", 1, 0, "GraphItem");
        qmlRegisterType<ReferenceImage>("Corvus.Editor", 1, 0, "ReferenceImage");
#ifdef CORVUS_PDF
        qmlRegisterType<PdfText>("Corvus.Editor", 1, 0, "PdfText");
#endif
        QCoreApplication::setApplicationVersion(QStringLiteral("1.2.3-test"));
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_settingsDirectory.isValid());
        QQuickStyle::setStyle(QStringLiteral("Material"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           m_settingsDirectory.path());
    }

    void indexesNotesAndRanksFuzzyMatches() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("Projects/Ideas"));
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        const QString path = dir.filePath("Projects/Ideas/One.md");
        writeFile(path, "---\ntags: [Work, art]\n---\n# Café noir\nÎn țară, TARA! #work #glossary\n"
                        "`#code [[literal]]`\n~~~\n# ignored\n#hidden\n~~~\n");
        writeFile(dir.filePath("Two.MD"), "---\ntags:\n  - work\n---\n# Culture of northern regions\n");
        writeFile(dir.filePath("Readme.txt"), "# Not a library note");
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        NotesLibrary notes(workspace);
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        notes.setSortBy("title");
        QTRY_COMPARE(notes.noteList()->count(), 2);
        QCOMPARE(notes.folders()->count(), 2);
        QCOMPARE(notes.folders()->get(1).value("depth").toInt(), 1);
        QCOMPARE(notes.folders()->get(1).value("noteCount").toInt(), 1);
        QCOMPARE(notes.tags()->count(), 3);
        QCOMPARE(notes.tags()->get(2).value("tag").toString(), "work");
        QCOMPARE(notes.tags()->get(2).value("noteCount").toInt(), 2);
        const auto row = notes.noteList()->get(0);
        QCOMPARE(row.value("title").toString(), "Café noir");
        QCOMPARE(row.value("folder").toString(), "Projects/Ideas");
        QVERIFY(row.value("snippet").toString().startsWith("În țară"));
        QVERIFY(row.value("wordCount").toInt() > 0);
        QVERIFY(row.value("links").toStringList().isEmpty());
        QCOMPARE(notes.noteList()->get(1).value("folder").toString(), QString());
        notes.setSearchQuery("TaRa");
        notes.setQuickQuery("cnr");
        QTRY_COMPARE(notes.searchResults()->count(), 1);
        const auto result = notes.searchResults()->get(0);
        QCOMPARE(result.value("matchCount").toInt(), 2);
        const auto ranges = result.value("matchRanges").toList();
        QCOMPARE(ranges.size(), 2);
        QCOMPARE(result.value("snippet").toString().mid(ranges.first().toMap().value("start").toInt(), 4), "țară");
        QCOMPARE(notes.quickResults()->count(), 2);
        QCOMPARE(notes.quickResults()->get(0).value("path").toString(), path);
        notes.setQuickQuery("pjid");
        notes.setCurrentFolder("");
        QTRY_COMPARE(notes.quickResults()->count(), 1);
        QTRY_COMPARE(notes.noteList()->count(), 1);
        notes.setCurrentFolder("*");
        notes.setCurrentTag("#ART");
        QTRY_COMPARE(notes.noteList()->get(0).value("path").toString(), path);
    }

    void tracksVaultLinksAnchorsAndUnlinkedMentions() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("One"));
        QVERIFY(QDir(dir.path()).mkpath("Two"));
        const QString plan = dir.filePath("One/Plan.md");
        const QString ref = dir.filePath("One/Ref.md");
        const QString other = dir.filePath("Two/Plan.md");
        writeFile(plan, "---\naliases: [Journey]\ntags: [route/sea, route/land]\n"
                        "started: 2026-01-03\nbudget: 12\nready: true\n---\n# Voyage\n## Goal\nHome ^finish\n");
        writeFile(other, "# Other\n");
        writeFile(ref, "---\ntitle: Journey\n---\n![[Journey#Goal|Read]] [end](Plan.md#^finish)\n"
                       "Journey starts. Voyage soon. Planned.\n`Journey`\nhttps://example.org/Journey\n"
                       "~~~\nJourney\n~~~\n");
        NoteIndex index;
        index.root = dir.path();
        index.update();
        QCOMPARE(index.resolve("Plan", ref), plan);
        QCOMPARE(index.resolve("journey"), plan);
        QCOMPARE(index.resolve("TWO/plan"), other);
        QCOMPARE(index.linkTextFor(plan), "One/Plan");
        QCOMPARE(index.resolveAnchor("Journey#Goal", ref).value("line").toInt(), 8);
        QCOMPARE(index.resolveAnchor("[[#^finish]]", plan).value("line").toInt(), 9);
        QCOMPARE(index.outgoing(ref).size(), 1);
        QCOMPARE(index.outgoing(ref).first().value("count").toInt(), 2);
        const auto hits = index.inbound(plan).first().value("matches").toList();
        QCOMPARE(hits.size(), 2);
        QVERIFY(hits.first().toMap().value("embed").toBool());
        QCOMPARE(hits.first().toMap().value("display").toString(), "Read");
        QCOMPARE(hits.last().toMap().value("anchor").toString(), "^finish");
        const auto mentions = index.mentions(plan);
        QCOMPARE(mentions.size(), 1);
        QCOMPARE(mentions.first().value("matchCount").toInt(), 2);
        QCOMPARE(index.tagTree().size(), 3);
        QCOMPARE(index.tagTree().first().value("noteCount").toInt(), 1);
        QCOMPARE(index.propertyType("budget"), "number");
        QCOMPARE(index.propertyType("started"), "date");
        QCOMPARE(index.propertyType("ready"), "checkbox");
        QVERIFY(index.setPropertyType("budget", "text"));
        writeFile(ref, "# No more links\n");
        index.update({ref});
        QCOMPARE(index.propertyType("budget"), "text");
        QVERIFY(index.inbound(plan).isEmpty());
    }

    void evaluatesGroupedSearchOperators() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Plan.md"), "---\nstatus: In progress\ntags: [art/design]\nempty:\n---\n"
                  "# Overview\nCafé apple\norange\n\n- [ ] Send draft\n- [x] Send fee\n## Next\nPear\n");
        NoteIndex index;
        index.root = dir.path();
        index.update();
        const auto matches = [&](const QString &query) { return SearchQuery(query).search(index).size(); };
        QCOMPARE(matches("file:plan tag:#art [status:\"In progress\"] [empty:null]"), 1);
        QCOMPARE(matches("tag:ar"), 0);
        QCOMPARE(matches("line:(cafe orange)"), 0);
        QCOMPARE(matches("block:(cafe orange)"), 1);
        QCOMPARE(matches("section:(apple pear)"), 0);
        QCOMPARE(matches("task-todo:(send fee)"), 0);
        QCOMPARE(matches("task-done:(send fee) -(apple OR pear)"), 0);
        QCOMPARE(matches("task-done:/f.e/ OR no-such-term"), 1);
        QCOMPARE(matches("match-case:cafe"), 0);
        QCOMPARE(matches("path:plan content:pear"), 1);
        QCOMPARE(matches("content:plan"), 0);
        QVERIFY(!SearchQuery("line:(one").error().isEmpty());
        QVERIFY(!SearchQuery("/[/").error().isEmpty());
    }

    // is:orphan finds notes with no links in or out; is:unresolved finds notes
    // linking to a note that doesn't exist, with the link as the match. Web
    // addresses and attachments are neither.
    // A source written as a link, a path, or with the quotes YAML needs typed
    // into the property field too, all name the same file.
    void resolvesNoteSourcesInEveryForm() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Paper.pdf"), "%PDF-1.4\n");
        const auto note = QUrl::fromLocalFile(dir.filePath("Note.md"));
        for (const QString &value : {QStringLiteral("[[Paper.pdf]]"), QStringLiteral("\"[[Paper.pdf]]\""),
                                     QStringLiteral("'Paper.pdf'"), QStringLiteral("Paper.pdf"),
                                     QStringLiteral("[[Paper.pdf#page=3|the paper]]")}) {
            const auto found = Workspace::resolveSources({value}, note, dir.path());
            QCOMPARE(found.size(), 1);
            QCOMPARE(found.first().toMap().value("name").toString(), QString("Paper.pdf"));
        }
        QVERIFY(Workspace::resolveSources({QStringLiteral("\"[[]]\"")}, note, dir.path()).isEmpty());
    }

    void findsOrphansAndUnresolvedLinks() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Hub.md"), "See [[Leaf]] and [[Missing note]].\n");
        writeFile(dir.filePath("Leaf.md"), "A leaf.\n");
        writeFile(dir.filePath("Alone.md"), "Nothing links here. [site](https://example.com) ![[photo.png]]\n");
        writeFile(dir.filePath("Self.md"), "Points at [[Self]].\n");
        NoteIndex index;
        index.root = dir.path();
        index.update();
        const auto names = [&](const QString &query) {
            QStringList out;
            for (const auto &row : SearchQuery(query).search(index))
                out << row.value("title").toString();
            out.sort();
            return out;
        };
        QCOMPARE(names("is:orphan"), QStringList{"Alone"});
        QCOMPARE(names("is:unresolved"), QStringList{"Hub"});
        QCOMPARE(names("-is:orphan -is:unresolved"), (QStringList{"Leaf", "Self"}));
        const auto hub = SearchQuery("is:unresolved").match(index.notes.value(dir.filePath("Hub.md")));
        QCOMPARE(hub.value("matchCount").toInt(), 1);
        QVERIFY(!SearchQuery("is:lonely").error().isEmpty());

        // Writing the missing note resolves the link; linking to Alone adopts it.
        writeFile(dir.filePath("Missing note.md"), "Here now.\n");
        writeFile(dir.filePath("Leaf.md"), "A leaf, near [[Alone]].\n");
        index.update({dir.filePath("Missing note.md"), dir.filePath("Leaf.md")});
        QVERIFY(names("is:unresolved").isEmpty());
        QVERIFY(names("is:orphan").isEmpty());
    }

    void resolvesSharedNamesAndKeepsObsidianTypes() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("a/deep"));
        QVERIFY(QDir(dir.path()).mkpath("b"));
        writeFile(dir.filePath("a/deep/Plan.md"), "# Deep\n");
        writeFile(dir.filePath("b/Plan.md"), "---\nscore: 3\n---\n# B\n");
        writeFile(dir.filePath("b/Ref.md"), "[[plan]]\n");
        writeFile(dir.filePath("Top.md"), "[[Plan]] [[deep/plan]] [[Ghost]]\n");
        QVERIFY(QDir(dir.path()).mkpath(".corvus"));
        writeFile(dir.filePath(".corvus/types.json"), R"({"types":{"score":"text"},"other":1})");
        NoteIndex index;
        index.root = dir.path();
        index.update();
        // The source's own folder wins, then the shortest path.
        QCOMPARE(index.resolve("plan", dir.filePath("b/Ref.md")), dir.filePath("b/Plan.md"));
        QCOMPARE(index.resolve("Plan", dir.filePath("Top.md")), dir.filePath("b/Plan.md"));
        QCOMPARE(index.resolve("deep/plan", dir.filePath("Top.md")), dir.filePath("a/deep/Plan.md"));
        QCOMPARE(index.linkTextFor(dir.filePath("a/deep/Plan.md")), "deep/Plan");
        QCOMPARE(index.outgoing(dir.filePath("Top.md")).last().value("resolved").toBool(), false);
        // A new note re-resolves every link; an edit only the edited note's.
        writeFile(dir.filePath("Ghost.md"), "# Ghost\n");
        index.update({dir.filePath("Ghost.md")});
        QCOMPARE(index.inbound(dir.filePath("Ghost.md")).size(), 1);
        writeFile(dir.filePath("Top.md"), "[[Plan]]\n");
        index.update({dir.filePath("Top.md")});
        QVERIFY(index.inbound(dir.filePath("Ghost.md")).isEmpty());
        QVERIFY(index.inbound(dir.filePath("a/deep/Plan.md")).isEmpty());
        QCOMPARE(index.inbound(dir.filePath("b/Plan.md")).size(), 2);
        QCOMPARE(index.propertyType("score"), "text");
        QVERIFY(index.setPropertyType("score", "number"));
        const auto saved = QJsonDocument::fromJson(readFile(dir.filePath(".corvus/types.json"))).object();
        QCOMPARE(saved.value("types").toObject().value("score").toString(), "number");
        QCOMPARE(saved.value("other").toInt(), 1);
        QVERIFY(!index.setPropertyType("score", "colour"));
        const auto parsed = MarkdownMetadata::parse(
            "---\ntitle: \"Quoted: yes\" # note\nlist:\n  - one\n  - 'two'\nflow: [a, \"b, c\"]\nnone:\n---\n"
            "Para ^p1\n\n- [ ] open\n- [x] shut\n");
        QCOMPARE(parsed.property("title")->value.toString(), "Quoted: yes");
        QCOMPARE(parsed.property("LIST")->value.toStringList(), QStringList({"one", "two"}));
        QCOMPARE(parsed.property("flow")->value.toStringList(), QStringList({"a", "b, c"}));
        QVERIFY(!parsed.property("none")->value.isValid());
        QCOMPARE(parsed.blocks.size(), 1);
        QCOMPARE(parsed.blocks.first().id, "p1");
        QCOMPARE(parsed.tasks.size(), 2);
        QVERIFY(!parsed.tasks.first().done && parsed.tasks.last().done);
    }

    void refreshesVaultModelsAndDiscardsStaleSearches() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        const auto plan = dir.filePath("Plan.md");
        writeFile(plan, "# Trip\n## Places\n#work/travel\n");
        writeFile(dir.filePath("Reference.md"), "[[Plan]]\nTrip\n");
        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary notes(workspace);
        VaultIndex vault(&notes);
        backend.open(QUrl::fromLocalFile(plan));
        QTRY_COMPARE(vault.backlinks()->count(), 1);
        QCOMPARE(vault.headings()->count(), 2);
        QCOMPARE(vault.notesWithTag("work"), QStringList{plan});
        QCOMPARE(vault.unlinked()->count(), 0);
        vault.setUnlinkedEnabled(true);
        QTRY_COMPARE(vault.unlinked()->count(), 1);
        vault.setSearchQuery("file:reference");
        vault.setSearchQuery("tag:work");
        QTRY_COMPARE(vault.searchNoteCount(), 1);
        QCOMPARE(vault.searchResults()->get(0).value("path").toString(), plan);
        vault.setSearchQuery("unclosed (");
        QTRY_VERIFY(!vault.searchError().isEmpty());
        QCOMPARE(vault.searchNoteCount(), 0);
        vault.setSearchQuery("");
        QVERIFY(vault.searchError().isEmpty());
    }

    // 5,000 generated notes: full index < 2 s, an edit < 50 ms, a search < 100 ms.
    // Generous limits keep a loaded CI machine green; the timings are printed.
    void indexesFiveThousandNotesQuickly() {
        QTemporaryDir dir;
        const int count = 5000;
        for (int folder = 0; folder < 50; ++folder)
            QVERIFY(QDir(dir.path()).mkpath(QString("Area %1").arg(folder)));
        const auto notePath = [&](int i) { return dir.filePath(QString("Area %1/Note %2.md").arg(i % 50).arg(i)); };
        for (int i = 0; i < count; ++i) {
            QString text = QString("---\ntags: [area/a%1]\npriority: %2\n---\n# Note %3\n").arg(i % 50).arg(i % 5).arg(i);
            for (int p = 0; p < 12; ++p)
                text += QString("Paragraph %1 talks about apples, pears and the harbour. See [[Note %2]] and "
                                "[[Note %3#Section 2|there]]. #topic/t%4\n\n").arg(p).arg((i * 7 + p) % count)
                            .arg((i + p + 1) % count).arg(p);
            text += "## Section 2\n- [ ] task for Note " + QString::number(i) + "\n- [x] done ^b" + QString::number(i) + "\n";
            writeFile(notePath(i), text.toUtf8());
        }
        NoteIndex index;
        index.root = dir.path();
        QElapsedTimer timer;
        timer.start();
        index.update();
        const qint64 full = timer.elapsed();
        QCOMPARE(index.notes.size(), count);

        writeFile(notePath(42), "# Note 42\nNow about kiwis and [[Note 7]]. Note 7 says so too.\n");
        timer.restart();
        index.update({notePath(42)});
        const qint64 incremental = timer.elapsed();
        QCOMPARE(index.notes.value(notePath(42)).metadata.links.size(), 1);

        timer.restart();
        const auto results = SearchQuery("harbour tag:#area/a3 -kiwis").search(index);
        const qint64 search = timer.elapsed();
        QCOMPARE(results.size(), count / 50);

        timer.restart();
        const auto operators = SearchQuery("line:(apples \"the harbour\") task-todo:task [priority:2]").search(index);
        const qint64 scoped = timer.elapsed();
        QCOMPARE(operators.size(), count / 5 - 1); // Note 42, priority 2, was rewritten above

        timer.restart();
        const auto inbound = index.inbound(notePath(7));
        const qint64 backlinks = timer.elapsed();
        QVERIFY(!inbound.isEmpty());

        timer.restart();
        const auto mentions = index.mentions(notePath(7));
        const qint64 unlinked = timer.elapsed();
        QVERIFY(!mentions.isEmpty());

        qInfo("index %d notes: full %lld ms, incremental %lld ms, search %lld ms, scoped search %lld ms, "
              "backlinks %lld ms, unlinked mentions %lld ms",
              count, full, incremental, search, scoped, backlinks, unlinked);
        QVERIFY2(full < 4000, qPrintable(QString::number(full)));
        QVERIFY2(incremental < 100, qPrintable(QString::number(incremental)));
        QVERIFY2(search < 200, qPrintable(QString::number(search)));
    }

    void searchesAndListsMentionsFromTheCommandLine() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        QSettings().setValue("workspace/folder", QUrl::fromLocalFile(dir.path()));
        writeFile(dir.filePath("Plan.md"), "---\nstatus: open\n---\n# Plan\n- [ ] Call Bob\n");
        writeFile(dir.filePath("Notes.md"), "Bob asked about the plan.\n[[Plan]]\n");
        const auto run = [&](QStringList args, QString *text = nullptr) {
            QString output, error;
            QTextStream out(&output), err(&error);
            const int code = Cli::runNotes(args, out, err);
            out.flush();
            if (text)
                *text = output + error;
            return code;
        };
        QString output;
        QCOMPARE(run({"search", "task-todo:bob [status:open]", "--json"}, &output), 0);
        auto rows = QJsonDocument::fromJson(output.toUtf8()).array();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toObject().value("relativePath").toString(), "Plan.md");
        QCOMPARE(rows.first().toObject().value("matches").toArray().first().toObject().value("line").toInt(), 4);
        QCOMPARE(run({"search", "match-case:bob", "--json"}, &output), 0);
        QCOMPARE(QJsonDocument::fromJson(output.toUtf8()).array().size(), 0);
        QCOMPARE(run({"search", "Bob", "--case"}, &output), 0);
        QVERIFY(output.contains("Notes.md\tNotes\t1\n  1:Bob asked"));
        QCOMPARE(run({"search", "(broken"}, &output), 1);
        QCOMPARE(run({"backlinks", "Plan", "--unlinked", "--json"}, &output), 0);
        rows = QJsonDocument::fromJson(output.toUtf8()).array();
        QCOMPARE(rows.size(), 1);
        const auto hit = rows.first().toObject().value("matches").toArray().first().toObject();
        QCOMPARE(hit.value("context").toString().mid(hit.value("ranges").toArray().first().toObject()
                     .value("start").toInt(), 4), "plan");
    }

    void editsOnlyTheRequestedYamlProperty() {
        FrontmatterWriter writer;
        const auto apply = [&writer](QString text, QString from, QString to, QString type = {}, QVariant value = {}) {
            const auto change = writer.change(text, from, to, type, value);
            if (change.contains("error")) return change.value("error").toString();
            const int start = change.value("start").toInt();
            return text.replace(start, change.value("end").toInt() - start, change.value("replacement").toString());
        };
        const QString raw = "---\r\n# Leave alone\r\n'status'  :   'Draft #1'  # keep\r\n"
                            "goal: 001.50\r\n\r\ntags: [a, \"b\"] # here\r\n... \r\n# Hello 🌙\r\n";
        QCOMPARE(apply(raw, "status", "stage", "text", "It's done"),
                 QString(raw).replace("'status'", "'stage'").replace("'Draft #1'", "'It''s done'"));
        QCOMPARE(apply(raw, "goal", "target"), QString(raw).replace("goal:", "target:"));
        QCOMPARE(apply(raw, "goal", ""), QString(raw).remove("goal: 001.50\r\n"));
        QCOMPARE(apply(raw, "tags", "tags", "tags", QStringList{"#one", "two", "a/b"}),
                 QString(raw).replace("[a, \"b\"]", "[one, \"two\", a/b]"));
        QCOMPARE(apply(raw, "", "active", "checkbox", false), QString(raw).replace("... ", "active: false\r\n... "));
        QCOMPARE(apply("Body\r\n", "", "title", "text", "true"), "---\r\ntitle: 'true'\r\n---\r\nBody\r\n");
        QCOMPARE(apply("", "", "goal", "number", "123.450"), "---\ngoal: 123.450\n---\n");
        QCOMPARE(apply("---\n---", "", "due", "date", "2028-02-29"), "---\ndue: 2028-02-29\n---");
        QCOMPARE(apply("Body", "", "start", "datetime", "2027-04-03T13:45"),
                 "---\nstart: 2027-04-03T13:45\n---\nBody");
        QCOMPARE(apply("", "", "aliases", "aliases", QStringList{"One, two", "More"}),
                 "---\naliases: ['One, two', More]\n---\n");
        const QString block = "---\nlist: # keep\n  - 'cat' # kitty\n  # separator\n  - dog\n\nnext: 2\n---\n";
        QCOMPARE(apply(block, "list", "list", "list", QStringList{"other", "dog", "3"}),
                 QString(block).replace("'cat'", "'other'").replace("  - dog", "  - dog\n  - '3'"));
        QCOMPARE(apply(block, "list", ""), "---\n# keep\n # kitty\n  # separator\n\nnext: 2\n---\n");
        const QString dated = "---\ndue: '2026-05-02' # keep\nitems: [001,yes,  x]\n---";
        QCOMPARE(apply(dated, "due", "due", "date", "2026-05-03"), QString(dated).replace("02'", "03'"));
        QCOMPARE(apply(dated, "items", "items", "list", QStringList{"001", "yes", "new"}),
                 QString(dated).replace("  x]", "  new]"));
        QVERIFY(writer.change(raw, "goal", "status", "number", 3).contains("error"));
        QVERIFY(writer.change(raw, "", "new", "date", "2027-02-29").contains("error"));
        QVERIFY(writer.change(raw, "", "new", "number", "12x").contains("error"));
        QVERIFY(writer.change("---\na:\n  b: 1\n---\n", "a", "", {}, {}).contains("error"));
    }

    void editsPropertyChipsAsOneUndoableChange() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Garden.md");
        const QByteArray raw = "---\nstatus: 'Draft'  # retain\ntags: [spring, plants]\n"
                               "goal: 1500\ndue: 2027-05-01\ndone: false\n---\n# Garden\n";
        writeFile(path, raw);
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        const auto text = [editor] { return editor->property("text").toString().toUtf8(); };
        const int start = raw.indexOf("# Garden");
        auto *pane = notes.pane();
        QTRY_COMPARE(pane->property("bodyStart").toInt(), start);
        QTRY_VERIFY(editor->property("cursorPosition").toInt() >= start);
        const auto chip = [pane](QString key) { return findInWindow<QQuickItem *>(pane, "propertyChip-" + key); };
        QTRY_VERIFY(chip("status") && chip("status")->width() > 0);
        QVERIFY(chip("tags") && chip("due") && chip("goal") && chip("done"));
        QCOMPARE(chip("done")->property("valueText").toString(), QString("–"));
        QTest::keyClick(notes.window, Qt::Key_Home, Qt::ControlModifier);
        QCOMPARE(editor->property("cursorPosition").toInt(), start);
        QTest::keyClick(notes.window, Qt::Key_Backspace);
        QCOMPARE(text(), raw);
        QTest::keyClick(notes.window, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(editor->property("selectionStart").toInt(), start);
        editor->setProperty("cursorPosition", start);
        const auto click = [&notes](QQuickItem *item) {
            // Undo rebuilds the Flow's delegates before Qt lays them out.
            item->parentItem()->ensurePolished();
            QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                              item->mapToScene(item->boundingRect().center()).toPoint());
        };
        click(chip("status"));
        QTRY_VERIFY(notes.window->activeFocusItem() && notes.window->activeFocusItem()->objectName() == "propertyValue");
        auto *value = notes.window->activeFocusItem();
        QCOMPARE(value->property("text").toString(), "Draft");
        value->setProperty("text", "Published");
        QTest::keyClick(notes.window, Qt::Key_Return);
        const auto published = QByteArray(raw).replace("Draft", "Published");
        QTRY_COMPARE(text(), published);
        QTRY_VERIFY(editor->hasActiveFocus());
        QTRY_COMPARE(chip("status")->property("valueText").toString(), "Published");
        QTest::keyClick(notes.window, Qt::Key_S, Qt::ControlModifier);
        QTRY_COMPARE(readFile(path), published);
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(text(), raw);
        QTRY_COMPARE(chip("status")->property("valueText").toString(), "Draft");
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(text(), published);
        notes.window->setProperty("viewMode", "source");
        QTRY_VERIFY(!chip("status")->isVisible());
        editor->setProperty("cursorPosition", 1);
        QCOMPARE(editor->property("cursorPosition").toInt(), 1);
        notes.window->setProperty("viewMode", "live");
        QTRY_COMPARE(editor->property("cursorPosition").toInt(), published.indexOf("# Garden"));
        click(chip("tags"));
        QTRY_VERIFY(value->hasActiveFocus());
        value->setProperty("text", "seeds");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(text(), QByteArray(published).replace("plants]", "plants, seeds]"));
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(text(), published);
        click(chip("done"));
        QTRY_VERIFY(notes.window->activeFocusItem() && notes.window->activeFocusItem()->objectName() == "propertyCheckbox");
        QTest::keyClick(notes.window, Qt::Key_Space);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(text(), QByteArray(published).replace("false", "true"));
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(text(), published);
        click(chip("due"));
        QTRY_VERIFY(value->hasActiveFocus());
        QCOMPARE(value->property("text").toString(), "2027-05-01");
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(editor->hasActiveFocus());
        QCOMPARE(text(), published);
        notes.window->setProperty("viewMode", "read");
        auto *reader = findInWindow<QQuickItem *>(pane, "readView");
        QVERIFY(reader);
        QTRY_VERIFY(findInWindow<QQuickItem *>(reader, "propertyChip-status"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Reading mode scrolls with the fingers, undoing the desktop's scaling
    // down of touchpad pixels, glides after they lift, and eases on a wheel.
    void scrollsTheReadingViewWithATouchpad() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Long.md");
        QByteArray body = "# Long\n\n";
        for (int i = 0; i < 200; ++i) body += "A paragraph of reading, number " + QByteArray::number(i) + ".\n\n";
        writeFile(path, body);
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(path));
        notes.window->setProperty("viewMode", "read");
        auto *reader = findInWindow<QQuickItem *>(notes.pane(), "readView");
        QVERIFY(reader);
        QTRY_VERIFY(reader->property("contentHeight").toReal() > reader->height() + 2000);
        const QPointF at = reader->mapToScene(QPointF(reader->width() / 2, reader->height() / 2));
        const auto wheel = [&](QPoint pixels, QPoint angle, Qt::ScrollPhase phase) {
            QWheelEvent event(at, notes.window->mapToGlobal(at), pixels, angle, Qt::NoButton, Qt::NoModifier, phase, false);
            QCoreApplication::sendEvent(notes.window, &event);
        };
        const qreal scale = reader->property("ui").value<QObject *>()->property("touchpadScale").toReal();
        QVERIFY(scale > 1);
        wheel({}, {}, Qt::ScrollBegin);
        for (int i = 0; i < 10; ++i) { wheel(QPoint(0, -20), QPoint(0, -40), Qt::ScrollUpdate); QTest::qWait(10); }
        const qreal lifted = reader->property("contentY").toReal();
        QCOMPARE(lifted, 200 * scale);
        wheel({}, {}, Qt::ScrollEnd);
        QTRY_VERIFY(reader->property("contentY").toReal() > lifted + 60);
        auto *glide = findInWindow<QObject *>(reader, "readGlide");
        QVERIFY(glide);
        QTRY_VERIFY_WITH_TIMEOUT(!glide->property("running").toBool(), 4000);
        // A mouse wheel notch eases further down.
        const qreal before = reader->property("contentY").toReal();
        wheel({}, QPoint(0, -120), Qt::NoScrollPhase);
        QTRY_VERIFY(reader->property("contentY").toReal() > before + 80);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void startsTheBodyAfterAClosingDelimiterAtEof() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Empty.md");
        const QByteArray header = "---\nstatus: Draft\n---";
        writeFile(path, header);
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        QTRY_COMPARE(editor->property("cursorPosition").toInt(), header.size());
        QTest::keyClick(notes.window, Qt::Key_A);
        QTRY_COMPARE(editor->property("text").toString().toUtf8(), header + "\na");
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(editor->property("text").toString().toUtf8(), header);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void addsAPropertyFromTheKeyboard() {
        QTemporaryDir dir;
        const auto path = dir.filePath("New.md");
        writeFile(path, "Body");
        writeFile(dir.filePath("Other.md"), "---\ngoal: 1200\n---\nOther");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        QTRY_COMPARE(notes.library->noteCount(), 2);
        QTest::keyClick(notes.window, Qt::Key_Semicolon, Qt::ControlModifier);
        const auto focused = [&notes](const QString &name) {
            return notes.window->activeFocusItem() && notes.window->activeFocusItem()->objectName() == name;
        };
        QTRY_VERIFY(focused("propertyKey"));
        QTest::keyClick(notes.window, Qt::Key_G);
        QTest::keyClick(notes.window, Qt::Key_Down);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_VERIFY(focused("propertyValue"));
        QTest::keyClick(notes.window, Qt::Key_4);
        QTest::keyClick(notes.window, Qt::Key_2);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(editor->property("text").toString(), "---\ngoal: 42\n---\nBody");
        const auto types = QJsonDocument::fromJson(readFile(dir.filePath(".corvus/types.json"))).object();
        QCOMPARE(types.value("types").toObject().value("goal").toString(), "number");
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(editor->property("text").toString(), "Body");
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void resolvesLinksLikeObsidian() {
        QTemporaryDir dir;
        for (const auto &folder : {"a", "b/deep", "c"})
            QVERIFY(QDir(dir.path()).mkpath(folder));
        writeFile(dir.filePath("a/Same.md"), "# A\n");
        writeFile(dir.filePath("b/deep/Same.md"), "# Deep\n");
        writeFile(dir.filePath("c/From.md"), "# From\n");
        writeFile(dir.filePath("b/Here.md"), "# Here\n");
        writeFile(dir.filePath("b/deep/Inside.md"), "---\naliases:\n  - Shelter\n---\n# Inside\n");
        NoteIndex index;
        index.root = dir.path();
        index.update();
        // Shortest path when the source's folder holds none, the source's folder first otherwise.
        QCOMPARE(index.resolve("same", dir.filePath("c/From.md")), dir.filePath("a/Same.md"));
        QCOMPARE(index.resolve("Same", dir.filePath("b/deep/Inside.md")), dir.filePath("b/deep/Same.md"));
        QCOMPARE(index.resolve("DEEP/same"), dir.filePath("b/deep/Same.md"));
        QCOMPARE(index.resolve("[[shelter|x]]"), dir.filePath("b/deep/Inside.md"));
        QCOMPARE(index.resolve("Here.md", dir.filePath("b/deep/Inside.md")), dir.filePath("b/Here.md"));
        QCOMPARE(index.resolve("../Here.md", dir.filePath("b/deep/Inside.md"), false), dir.filePath("b/Here.md"));
        QCOMPARE(index.resolve("Missing"), QString());
        QCOMPARE(index.linkTextFor(dir.filePath("b/deep/Same.md")), "deep/Same");
        QCOMPARE(index.linkTextFor(dir.filePath("b/Here.md")), "Here");

        // Front matter properties keep their types; the registry is Obsidian's types.json.
        writeFile(dir.filePath("c/Props.md"), "---\ncount: 3\ndone: false\nwhen: 2026-12-17T09:30\n"
                  "list:\n  - one\n  - \"two, three\"\nnote: 'it''s' # comment\nempty:\n---\nBody\n");
        index.update({dir.filePath("c/Props.md")});
        const auto rows = index.properties(dir.filePath("c/Props.md"));
        QCOMPARE(rows.size(), 6);
        QCOMPARE(rows.at(0).value("value").toDouble(), 3.0);
        QCOMPARE(rows.at(1).value("type").toString(), "checkbox");
        QCOMPARE(rows.at(2).value("type").toString(), "datetime");
        QCOMPARE(rows.at(3).value("value").toStringList(), QStringList({"one", "two, three"}));
        QCOMPARE(rows.at(4).value("text").toString(), "it's");
        QVERIFY(!rows.at(5).value("value").isValid());
        QVERIFY(index.setPropertyType("Count", "text"));
        const auto types = QJsonDocument::fromJson(readFile(dir.filePath(".corvus/types.json"))).object();
        QCOMPARE(types.value("types").toObject().value("count").toString(), "text");
        QVERIFY(!index.setPropertyType("count", "bogus"));
        NoteIndex reread;
        reread.root = dir.path();
        reread.update();
        QCOMPARE(reread.propertyType("COUNT"), "text");
        QVERIFY(!reread.propertyKeys().isEmpty());
    }

    void followsBacklinksAndRenamesOnlyWikiTargets() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("Sub"));
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        const QString path = dir.filePath("Original.md");
        const QString ref = dir.filePath("Sub/Reference.md");
        writeFile(path, "# Original\n");
        writeFile(ref, "[[Original#Section|Read]] [[Original.md]]\r\n`[[Original]]`\r\n");
        writeFile(dir.filePath("Markdown.md"), "[here](Original.md#intro)");
        writeFile(dir.filePath("Skip.md"), "[outside](https://example.org/Original.md)");
        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary notes(workspace);
        backend.open(QUrl::fromLocalFile(path));
        QTRY_COMPARE(notes.backlinks()->count(), 2);
        QCOMPARE(notes.resolveWikiLink("[[Original#Title|alias]]"), path);
        notes.setPinned(path, true);
        QTRY_COMPARE(notes.pinned()->count(), 1);
        QSignalSpy completed(&notes, &NotesLibrary::completed);
        QSignalSpy failed(&notes, &NotesLibrary::failed);
        notes.renameNote(path, "Updated", true);
        QTRY_COMPARE(completed.count(), 1);
        QCOMPARE(failed.count(), 0);
        QCOMPARE(readFile(ref), QByteArray("[[Updated#Section|Read]] [[Updated.md]]\r\n`[[Original]]`\r\n"));
        QCOMPARE(readFile(dir.filePath("Markdown.md")), QByteArray("[here](Original.md#intro)"));
        const QString renamed = dir.filePath("Updated.md");
        QCOMPARE(notes.currentPath(), renamed);
        QCOMPARE(backend.fileUrl().toLocalFile(), renamed);
        QVERIFY(notes.currentPinned());
        QTRY_COMPARE(notes.backlinks()->count(), 1);
        notes.moveNote(renamed, "Sub");
        QCOMPARE(notes.currentPath(), dir.filePath("Sub/Updated.md"));
        NotesLibrary reopened(workspace);
        QTRY_COMPARE(reopened.pinned()->count(), 1);
        QCOMPARE(reopened.recent()->get(0).value("path").toString(), notes.currentPath());
    }

    void expandsTemplateDatesAndCursorOnce() {
        const QLocale saved;
        const auto restore = qScopeGuard([&] { QLocale::setDefault(saved); });
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        const QDateTime when(QDate(2024, 2, 29), QTime(16, 5, 9));
        const auto result = Templates::expand(
            "{{title}} {{date}} {{time}} {{cursor}}{{date:ddd dddd MMMM D, YYYY [at] HH:mm:ss}}\n"
            "{{yesterday}} / {{tomorrow:YYYYMMDD}} {{unknown}}", "📍 {{time}}", when);
        const QString prefix = QStringLiteral("📍 {{time}} 2024-02-29 16:05 ");
        QCOMPARE(result.cursor, prefix.size());
        QCOMPARE(result.text, prefix + "Thu Thursday February 29, 2024 at 16:05:09\n2024-02-28 / 20240301 {{unknown}}");
        QCOMPARE(Templates::format(when, "YYYYMMDDHHmm"), "202402291605");
        QCOMPARE(Templates::expand("Keep this", "", when).cursor, -1);
    }

    void opensFormattedDailyAndUniqueNotes() {
        QTemporaryDir dir, other;
        QVERIFY(QDir(dir.path()).mkdir("Snippets"));
        writeFile(dir.filePath("Snippets/Log.md"), "# {{title}}\n{{date}} {{cursor}}to {{tomorrow}}");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *ws = qobject_cast<Workspace *>(notes.backend.workspace());
        ws->setTemplateFolder("Snippets");
        ws->setDailyFolder("Logs");
        ws->setDailyFormat("YYYY/MM/DD");
        ws->setDailyTemplate("Log.md");
        QTRY_COMPARE(notes.library->templates()->count(), 1);
        const QDate date(2024, 2, 29);
        const auto daily = dir.filePath("Logs/2024/02/29.md");
        QCOMPARE(notes.library->dailyPath(date), daily);
        notes.library->openDailyDate(date);
        QTRY_COMPARE(notes.currentPath(), daily);
        QCOMPARE(readFile(daily), QByteArray("# 29\n2024-02-29 to 2024-03-01"));
        QTRY_COMPARE(notes.editor()->property("cursorPosition").toInt(), 16);
        QTRY_COMPARE(notes.library->dailyDays(2024, 2), QVariantList{29});
        notes.library->stepDaily(1);
        QTRY_COMPARE(notes.currentPath(), dir.filePath("Logs/2024/03/01.md"));
        notes.library->stepDaily(-1);
        QTRY_COMPARE(notes.currentPath(), daily);
        QSignalSpy done(notes.library, &NotesLibrary::completed);
        notes.library->createUniqueNote();
        notes.library->createUniqueNote();
        QTRY_COMPARE(done.count(), 2);
        QVERIFY(done.at(0).at(1) != done.at(1).at(1));
        for (const auto &args : done) {
            const QString name = QFileInfo(args.at(1).toString()).fileName();
            QVERIFY(QRegularExpression(R"(^\d{12}( 2)?\.md$)").match(name).hasMatch());
        }
        ws->setFolder(QUrl::fromLocalFile(other.path()));
        QCOMPARE(ws->dailyFolder(), "Daily");
        ws->setFolder(QUrl::fromLocalFile(dir.path()));
        QCOMPARE(ws->dailyTemplate(), "Log.md");
        QCOMPARE(notes.library->dailyPath(date), daily);
        ws->setDailyFolder("../escape");
        QVERIFY(notes.library->dailyPath(date).isEmpty());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void insertsTemplatesAsOneEditAndOpensCalendar() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("Templates"));
        QVERIFY(QDir(dir.path()).mkdir("Daily"));
        const auto today = QDate::currentDate();
        const auto name = today.toString(Qt::ISODate);
        writeFile(dir.filePath("Daily/" + name + ".md"), "Today");
        writeFile(dir.filePath("Templates/Agenda.md"), "{{title}} {{cursor}}here");
        writeFile(dir.filePath("Start.md"), "abc");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(dir.filePath("Start.md"));
        QVERIFY(editor);
        QTRY_COMPARE(notes.library->templates()->count(), 1);
        editor->setProperty("cursorPosition", 1);
        QVERIFY(QMetaObject::invokeMethod(notes.window, "runCommand", Q_ARG(QVariant, QString("insert-template"))));
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(editor->property("text").toString(), "aStart herebc");
        QCOMPARE(editor->property("cursorPosition").toInt(), 7);
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(editor->property("text").toString(), "abc");
        editor->setProperty("cursorPosition", 0);
        typeInto(notes.window, "/template");
        QTRY_COMPARE(notes.pane()->property("popoverQuery").toString(), "template");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(notes.pane()->property("popoverKind").toString(), "template");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(editor->property("text").toString(), "Start hereabc");
        auto *button = findInWindow<QQuickItem *>(notes.window, "dailyNoteButton");
        QVERIFY(button);
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                          button->mapToScene(button->boundingRect().center()).toPoint());
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "calendarDay:" + name));
        auto *cell = findInWindow<QQuickItem *>(notes.window, "calendarDay:" + name);
        auto *dot = findInWindow<QQuickItem *>(cell, "dailyDot");
        QVERIFY(dot && dot->isVisible());
        QTest::keyClick(notes.window, Qt::Key_Right);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(notes.currentPath(), notes.library->dailyPath(today.addDays(1)));
        QTest::keyClick(notes.window, Qt::Key_D, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(notes.currentPath(), notes.library->dailyPath(today));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void migratesPinsAndReordersBookmarksWithoutChangingCli() {
        QTemporaryDir dir, other;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        const QString file = dir.filePath("Map.md");
        writeFile(file, "# Map\n## Route");
        const QString key = "notes/" + QString::fromLatin1(
            QCryptographicHash::hash(dir.path().toUtf8(), QCryptographicHash::Sha256).toHex()) + "/pins";
        QSettings().setValue(key, QStringList{file});
        Backend backend;
        auto *ws = qobject_cast<Workspace *>(backend.workspace());
        ws->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary library(ws);
        QTRY_COMPARE(library.pinned()->count(), 1);
        QCOMPARE(ws->bookmarks().size(), 1);
        QVERIFY(ws->addBookmark("file", file, "Route"));
        QVERIFY(ws->addBookmark("group", "Travel"));
        QVERIFY(ws->moveBookmark(2, 0, "inside"));
        QVERIFY(ws->moveBookmark(2, 0, "inside"));
        QVERIFY(!ws->moveBookmark(0, 1, "after"));
        QVERIFY(ws->renameBookmark(2, "Directions"));
        QVERIFY(ws->moveBookmark(2, 1, "before"));
        QVERIFY(ws->addBookmark("search", "tag:#travel", "", true, false));
        QVERIFY(ws->addBookmark("folder", "Trips"));
        const QString json = dir.filePath(".corvus/bookmarks.json");
        const auto saved = readFile(json);
        const auto items = QJsonDocument::fromJson(saved).object().value("items").toArray();
        QCOMPARE(items.at(2).toObject().value("items").toArray().first().toObject().value("title").toString(), "Directions");
        ws->setFolder(QUrl::fromLocalFile(other.path()));
        QVERIFY(ws->bookmarks().isEmpty());
        ws->setFolder(QUrl::fromLocalFile(dir.path()));
        QCOMPARE(ws->bookmarks().size(), 5);
        QCOMPARE(ws->bookmarks().at(3).toMap().value("subpath").toString(), "#Route");
        QString output, error;
        QTextStream out(&output), err(&error);
        QCOMPARE(Cli::runNotes({"list", "--json"}, out, err), 0);
        out.flush();
        QCOMPARE(QJsonDocument::fromJson(output.toUtf8()).array().size(), 1);
        QCOMPARE(readFile(json), saved);
        library.setPinned(file, false);
        QCOMPARE(ws->bookmarks().size(), 4);
        ws->setFolder(QUrl::fromLocalFile(dir.path()));
        QVERIFY(ws->bookmarkedFiles().isEmpty());
        writeFile(json, "external edit");
        QVERIFY(!ws->removeBookmark(0));
        QCOMPARE(readFile(json), QByteArray("external edit"));
    }

    void createsFromTheTemplatePickerAndOpensDailySettings() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("Templates"));
        writeFile(dir.filePath("Templates/Plan.md"), "# {{title}}\n{{cursor}}Body");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        QTRY_COMPARE(notes.library->templates()->count(), 1);
        QVERIFY(QMetaObject::invokeMethod(notes.window, "runCommand", Q_ARG(QVariant, QString("new-template"))));
        QTest::keyClick(notes.window, Qt::Key_Return);
        auto *dialog = findInWindow<QObject *>(notes.window, "fromTemplateDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        typeInto(notes.window, "work/atlas");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(notes.currentPath(), dir.filePath("work/atlas.md"));
        QCOMPARE(readFile(notes.currentPath()), QByteArray("# atlas\nBody"));
        QTRY_COMPARE(notes.editor()->property("cursorPosition").toInt(), 8);
        QVERIFY(QMetaObject::invokeMethod(notes.window, "runCommand", Q_ARG(QVariant, QString("calendar"))));
        auto *button = findInWindow<QQuickItem *>(notes.window, "dailySettingsButton");
        QVERIFY(button);
        QTRY_VERIFY(button->isVisible());
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                          button->mapToScene(button->boundingRect().center()).toPoint());
        auto *sheet = findInWindow<QObject *>(notes.window, "settingsSheet");
        QVERIFY(sheet);
        QTRY_VERIFY(sheet->property("opened").toBool());
        QCOMPARE(sheet->property("page").toString(), "daily");
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void restoresABookmarkedSearchWithBothToggles() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Map.md"), "# Map\n## Route");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *index = qvariant_cast<VaultIndex *>(notes.engine.rootContext()->contextProperty("vault"));
        QVERIFY(index);
        index->setSearchCaseSensitive(true);
        index->setSearchRegex(true);
        index->setSearchQuery("Rout.");
        QVERIFY(QMetaObject::invokeMethod(notes.window, "runCommand", Q_ARG(QVariant, QString("bookmark-search"))));
        index->setSearchQuery("other");
        index->setSearchCaseSensitive(false);
        index->setSearchRegex(false);
        QVERIFY(QMetaObject::invokeMethod(notes.window, "runCommand", Q_ARG(QVariant, QString("bookmarks"))));
        // The bookmark list lays out in two passes and recreates its delegates, so wait until the row
        // is the same item at the same place across a few frames before clicking it.
        QPointer<QQuickItem> row;
        QRectF placed;
        int steady = 0;
        QTRY_VERIFY_WITH_TIMEOUT([&] {
            auto *now = findInWindow<QQuickItem *>(notes.window, "bookmark:0");
            const QRectF rect = now && now->width() > 0 ? now->mapRectToScene(now->boundingRect()) : QRectF();
            steady = (now && now == row && rect == placed) ? steady + 1 : 0;
            row = now;
            placed = rect;
            QTest::qWait(20);
            return steady >= 3;
        }(), 3000);
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, placed.center().toPoint());
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "searchViewField"));
        auto *field = findInWindow<QQuickItem *>(notes.window, "searchViewField");
        QTRY_COMPARE(field->property("text").toString(), "Rout.");
        QVERIFY(index->searchCaseSensitive() && index->searchRegex());
        QTRY_COMPARE(index->searchResults()->count(), 1);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void dragsABookmarkIntoAGroup() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Map.md"), "# Map\n## Route");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *ws = qobject_cast<Workspace *>(notes.backend.workspace());
        QVERIFY(ws->addBookmark("file", dir.filePath("Map.md"), "Route"));
        QVERIFY(ws->addBookmark("group", "Travel"));
        QVERIFY(QMetaObject::invokeMethod(notes.window, "runCommand", Q_ARG(QVariant, QString("bookmarks"))));
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "bookmark:1"));
        auto *source = findInWindow<QQuickItem *>(notes.window, "bookmark:1");
        auto *target = findInWindow<QQuickItem *>(notes.window, "bookmark:0");
        QVERIFY(target);
        QTRY_VERIFY(source->width() > 0 && source->y() > 0);
        const QPoint start = source->mapToScene(source->boundingRect().center()).toPoint();
        const QPoint end = target->mapToScene(target->boundingRect().center()).toPoint();
        QTest::mousePress(notes.window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(notes.window, start + QPoint(30, 0), 30);
        QTest::mouseMove(notes.window, end, 50);
        QTest::mouseRelease(notes.window, Qt::LeftButton, Qt::NoModifier, end);
        QTRY_COMPARE(ws->bookmarks().at(1).toMap().value("depth").toInt(), 1);
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, start);
        QTRY_COMPARE(notes.currentPath(), dir.filePath("Map.md"));
        QTRY_COMPARE(notes.editor()->property("cursorPosition").toInt(), 6);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void createsNotesAtomicallyAndUsesDailyTemplate() {
        QTemporaryDir dir, outside;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        QVERIFY(QDir(dir.path()).mkdir("templates"));
        QVERIFY(QFile::link(outside.path(), dir.filePath("escape")));
        writeFile(dir.filePath("templates/Daily.md"), "# Journal {{title}}\n{{date}}");
        writeFile(dir.filePath("Plan.md"), "untouched");
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary notes(workspace);
        QSignalSpy completed(&notes, &NotesLibrary::completed);
        QSignalSpy failed(&notes, &NotesLibrary::failed);
        QTRY_COMPARE(notes.templates()->count(), 1);
        notes.createNote("", "Plan");
        notes.createNote("", "Plan.md");
        QTRY_COMPARE(completed.count(), 2);
        QCOMPARE(readFile(dir.filePath("Plan.md")), QByteArray("untouched"));
        QCOMPARE(readFile(dir.filePath("Plan 2.md")), QByteArray("# Plan\n\n"));
        QCOMPARE(readFile(dir.filePath("Plan 3.md")), QByteArray("# Plan\n\n"));
        notes.createNote("escape", "Outside");
        notes.createNote("", "../Outside");
        QTRY_COMPARE(failed.count(), 2);
        QVERIFY(!QFileInfo::exists(outside.filePath("Outside.md")));
        notes.openDailyNote();
        QTRY_COMPARE(completed.count(), 3);
        const QString today = QDate::currentDate().toString(Qt::ISODate);
        const QString daily = dir.filePath("Daily/" + today + ".md");
        QCOMPARE(readFile(daily), ("# Journal " + today + "\n" + today).toUtf8());
        writeFile(daily, "keep this");
        notes.openDailyNote();
        QTRY_COMPARE(completed.count(), 4);
        QCOMPARE(readFile(daily), QByteArray("keep this"));
        QCOMPARE(workspace->rowCount(), 4);
        notes.createFromTemplate(dir.filePath("templates/Daily.md"), "", "Custom");
        QTRY_COMPARE(completed.count(), 5);
        QCOMPARE(readFile(dir.filePath("Custom.md")), ("# Journal Custom\n" + today).toUtf8());
    }

    void watchesExternalChangesAndSwitchesRoots() {
        QTemporaryDir dir, other;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary notes(workspace);
        const QString file = dir.filePath("New/Watch.md");
        QVERIFY(QDir(dir.path()).mkdir("New"));
        writeFile(file, "# First");
        QTRY_COMPARE(notes.noteList()->get(0).value("title").toString(), "First");
        writeFile(file, "# Other");
        QTRY_COMPARE(notes.noteList()->get(0).value("title").toString(), "Other");
        QSaveFile replacement(file);
        QVERIFY(replacement.open(QIODevice::WriteOnly));
        replacement.write("# Replaced");
        QVERIFY(replacement.commit());
        QTRY_COMPARE(notes.noteList()->get(0).value("title").toString(), "Replaced");
        writeFile(file, "# Again");
        QTRY_COMPARE(notes.noteList()->get(0).value("title").toString(), "Again");
        QVERIFY(QFile::remove(file));
        QTRY_COMPARE(notes.noteCount(), 0);
        writeFile(other.filePath("Elsewhere.md"), "Other folder");
        workspace->setFolder(QUrl::fromLocalFile(other.path()));
        QTRY_COMPARE(notes.noteList()->get(0).value("title").toString(), "Elsewhere");
        QCOMPARE(notes.folders()->count(), 0);
    }

    void exportsLiveTextAndReportsOutline() {
        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        NotesLibrary notes(workspace);
        QTemporaryDir dir;
        const QString text = "# Hello\n\n## Section\n😀\n```\n# Ignore\n```";
        editor->setProperty("text", text);
        QVERIFY(backend.editorTextChanged());
        QTRY_COMPARE(backend.outline().size(), 2);
        QCOMPARE(backend.outline().at(1).toMap().value("position").toInt(), text.indexOf("##"));
        QCOMPARE(backend.characterCount(), text.size() - 1);
        QCOMPARE(backend.readingMinutes(), 1);
        QSignalSpy completed(&notes, &NotesLibrary::completed);
        notes.exportHtml(QUrl::fromLocalFile(dir.filePath("result.html")).toString());
        notes.exportPdf(dir.filePath("result.pdf"));
        QTRY_COMPARE(completed.count(), 2);
        QVERIFY(readFile(dir.filePath("result.html")).contains("Section"));
        QVERIFY(readFile(dir.filePath("result.pdf")).startsWith("%PDF-"));
        backend.discardRecovery();
    }

    void listsSearchesAndFindsBacklinksAsJson() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        QSettings().setValue("workspace/folder", QUrl::fromLocalFile(dir.path()));
        writeFile(dir.filePath("A.md"), "# Café");
        writeFile(dir.filePath("B.md"), "[[A]]");
        const auto run = [&](QStringList args) {
            QString output, error;
            QTextStream out(&output), err(&error);
            args.append("--json");
            if (Cli::runNotes(args, out, err) != 0)
                return QJsonArray();
            return QJsonDocument::fromJson(output.toUtf8()).array();
        };
        QCOMPARE(run({"list"}).size(), 2);
        const auto search = run({"search", "CAFE"});
        QCOMPARE(search.size(), 1);
        QCOMPARE(search.first().toObject().value("title").toString(), "Café");
        const auto backlinks = run({"backlinks", "A.md"});
        QCOMPARE(backlinks.size(), 1);
        QCOMPARE(backlinks.first().toObject().value("relativePath").toString(), "B.md");
    }

    void dockSwitchesAllThreeViews() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Modes.md"), "# Modes\n\nA paragraph.\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Modes.md")));
        auto *dock = findInWindow<QQuickItem *>(notes.window, "statusBar");
        QVERIFY(dock);
        for (const QString &mode : QStringList{"source", "read", "live"}) {
            auto *button = findInWindow<QQuickItem *>(dock, "viewMode_" + mode);
            QVERIFY(button && button->isVisible());
            QTest::mouseClick(notes.window, Qt::LeftButton, {},
                              button->mapToScene(button->boundingRect().center()).toPoint());
            QTRY_COMPARE(notes.window->property("viewMode").toString(), mode);
            QTRY_COMPARE(notes.editor()->isVisible(), mode != "read");
            if (mode == "read")
                QTRY_VERIFY(findInWindow<QQuickItem *>(notes.pane(), "readView"));
        }
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void dockFadesWhileTypingAndReappears() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Typing.md"), "The desk\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Typing.md")));
        auto *dock = findInWindow<QQuickItem *>(notes.window, "statusBar");
        QVERIFY(dock && dock->isVisible());
        QTest::keyClick(notes.window, Qt::Key_W);
        QTRY_COMPARE(dock->opacity(), 0.0);
        QVERIFY(!dock->isEnabled());
        QTest::mouseMove(notes.window, QPoint(700, 293));
        QTRY_COMPARE_WITH_TIMEOUT(dock->opacity(), 1.0, 700);
        typeInto(notes.window, "riting ");
        QTRY_COMPARE(dock->opacity(), 0.0);
        QTest::qWait(350);
        QCOMPARE(dock->opacity(), 0.0);
        QTRY_COMPARE(dock->opacity(), 1.0);
        QVERIFY(dock->isEnabled());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void dockFitsNarrowSplitPanes() {
        QTemporaryDir directory;
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        notes.window->resize(900, 640);
        workspaceOf(notes)->splitPane(false);
        workspaceOf(notes)->focusPane(0);
        workspaceOf(notes)->splitPane(false);
        auto *dock = findInWindow<QQuickItem *>(notes.window, "statusBar");
        QVERIFY(dock);
        auto *live = findInWindow<QQuickItem *>(dock, "viewMode_live");
        auto *menu = findInWindow<QQuickItem *>(dock, "noteMenuButton");
        QVERIFY(live && menu);
        QTRY_VERIFY(dock->width() > 0 && dock->width() < 350);
        QTRY_VERIFY(live->mapToItem(dock, QPointF()).x() >= 0);
        QTRY_VERIFY(menu->mapToItem(dock, QPointF(menu->width(), 0)).x() <= dock->width());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void dockTogglesRightIsland() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Tabs.md"), "# Tabs\n\n## A section\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Tabs.md")));
        auto *panel = findInWindow<QQuickItem *>(notes.window, "inspector");
        QVERIFY(panel && !panel->isVisible());
        for (const auto &[control, tab] : QList<QPair<QString, QString>>{
                 {"dockOutline", "outline"}, {"statusLinks", "links"}, {"dockInfo", "info"}}) {
            auto *button = findInWindow<QQuickItem *>(notes.window, control);
            QVERIFY(button);
            QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
            QTRY_VERIFY(panel->isVisible());
            QCOMPARE(panel->property("tab").toString(), tab);
        }
        QVERIFY(QMetaObject::invokeMethod(findInWindow<QQuickItem *>(notes.window, "dockInfo"), "clicked"));
        QTRY_VERIFY(!panel->isVisible());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void noteListOpensCardsAndRestoresLayout() {
        QTemporaryDir directory;
        const QString a = directory.filePath("First.md"), b = directory.filePath("Second.md");
        writeFile(a, "# First\n\nOn the desk.\n");
        writeFile(b, "# Second\n\nAn excerpt from the second note.\n");
        {
            NotesWindow notes(directory.path());
            QVERIFY(notes.ok);
            QVERIFY(notes.open(a));
            auto *list = findInWindow<QQuickItem *>(notes.window, "noteListColumn");
            auto *toggle = findInWindow<QQuickItem *>(notes.window, "noteListToggle");
            QVERIFY(list && !list->isVisible() && toggle && toggle->isVisible());
            QTest::mouseClick(notes.window, Qt::LeftButton, {},
                              toggle->mapToScene(toggle->boundingRect().center()).toPoint());
            QTRY_VERIFY(list->isVisible());
            auto card = [&] { return findInWindow<QQuickItem *>(list, "noteCard:" + b); };
            QTRY_VERIFY(card() && card()->width() > 0);
            QCOMPARE(card()->property("title").toString(), "Second");
            QVERIFY(card()->property("snippet").toString().contains("excerpt"));
            QTest::mouseClick(notes.window, Qt::LeftButton, {},
                              card()->mapToScene(card()->boundingRect().center()).toPoint());
            QTRY_COMPARE(notes.currentPath(), b);
            notes.window->setProperty("focusMode", true);
            QTRY_VERIFY(!list->isVisible());
            notes.window->setProperty("focusMode", false);
            QTRY_VERIFY(list->isVisible());
            notes.window->setProperty("inspectorVisible", true);
            QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
            notes.keepUiState = true;
        }
        NotesWindow restored(directory.path());
        QVERIFY(restored.ok);
        QTRY_VERIFY(restored.window->property("listShown").toBool());
        QVERIFY(restored.window->property("inspectorVisible").toBool());
        auto *toggle = findInWindow<QQuickItem *>(restored.window, "noteListToggle");
        QVERIFY(toggle && QMetaObject::invokeMethod(toggle, "clicked"));
        QTRY_VERIFY(!restored.window->property("listShown").toBool());
        QVERIFY2(restored.warnings.messages().isEmpty(), qPrintable(restored.warnings.messages().join('\n')));
    }

    void sidebarSearchShortcutStaysLocal() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Search.md"), "# Search\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Search.md")));
        auto *field = findInWindow<QQuickItem *>(notes.window, "sidebarSearchBox");
        QVERIFY(field && field->isVisible());
        field->forceActiveFocus();
        QTest::keyClick(notes.window, Qt::Key_K, Qt::ControlModifier);
        auto search = [&] { return findInWindow<QQuickItem *>(notes.window, "searchViewField"); };
        QTRY_VERIFY(search() && search()->hasActiveFocus());
        QCOMPARE(notes.editor()->property("text").toString(), "# Search\n");
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W3-A: a slim 34 px local header and a 46 px dock (at the
    // desktop's text scale), and no permanent formatting row under the tabs.
    void chromeHasLocalHeaderAndDockAndNoToolbar() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Roadmap.md"), "# Roadmap\n\nPlans for the year.\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Roadmap.md")));
        auto *topBar = findInWindow<QQuickItem *>(notes.window, "topBar");
        auto *statusBar = findInWindow<QQuickItem *>(notes.window, "statusBar");
        QVERIFY(topBar);
        QVERIFY(statusBar);
        const qreal scale = notes.backend.desktopTextScale();
        QCOMPARE(qRound(topBar->height()), std::max(1, int(std::lround(34 * scale))));
        QCOMPARE(qRound(statusBar->height()), std::max(1, int(std::lround(46 * scale))));
        // Formatting lives in the selection toolbar, the / menu and the keys:
        // no bold or heading button shows anywhere at rest.
        std::function<int(QQuickItem *)> formattingButtons = [&](QQuickItem *item) {
            if (!item->isVisible()) return 0;
            int found = 0;
            const QString icon = item->property("iconName").toString();
            if (icon == "bold" || icon == "italic" || icon == "heading1")
                ++found;
            for (auto *child : item->childItems()) found += formattingButtons(child);
            return found;
        };
        QCOMPARE(formattingButtons(notes.window->contentItem()), 0);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W1-A: the top bar's controls: back and forward through visited notes,
    // the Live · Source · Read switch, the right panel toggle and the ⋯ menu.
    void topBarNavigatesAndSwitchesViewMode() {
        QTemporaryDir directory;
        writeFile(directory.filePath("A.md"), "# A\n");
        writeFile(directory.filePath("B.md"), "# B\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("A.md")));
        QVERIFY(notes.open(directory.filePath("B.md")));
        auto *back = findInWindow<QQuickItem *>(notes.window, "backButton");
        auto *forward = findInWindow<QQuickItem *>(notes.window, "forwardButton");
        QVERIFY(back);
        QVERIFY(forward);
        QTRY_VERIFY(back->isEnabled());
        QVERIFY(!forward->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(back, "clicked"));
        QTRY_COMPARE(notes.currentPath(), directory.filePath("A.md"));
        QTRY_VERIFY(forward->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(forward, "clicked"));
        QTRY_COMPARE(notes.currentPath(), directory.filePath("B.md"));

        auto *source = findInWindow<QQuickItem *>(notes.window, "viewMode_source");
        QVERIFY(source);
        const QPointF centre = source->mapToScene(QPointF(source->width() / 2, source->height() / 2));
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
        QTRY_COMPARE(notes.window->property("viewMode").toString(), QString("source"));
        // Source mode puts the caret's line and column in the status bar.
        auto *position = findInWindow<QQuickItem *>(notes.window, "statusPosition");
        QVERIFY(position);
        QTRY_VERIFY(position->isVisible());
        QVERIFY(position->property("text").toString().startsWith("Ln "));
        notes.window->setProperty("viewMode", "live");
        QTRY_VERIFY(!position->isVisible());

        auto *panelToggle = findInWindow<QQuickItem *>(notes.window, "inspectorToggle");
        auto *inspector = findInWindow<QQuickItem *>(notes.window, "inspector");
        QVERIFY(panelToggle);
        QVERIFY(inspector);
        const bool wasShown = inspector->isVisible();
        QVERIFY(QMetaObject::invokeMethod(panelToggle, "clicked"));
        QTRY_COMPARE(inspector->isVisible(), !wasShown);
        QVERIFY(findInWindow<QQuickItem *>(notes.window, "noteMenuButton"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W1-A: the status bar shows the crumbs and the counts, the save dot
    // tracks unsaved changes, and focus mode hides the bar.
    void statusBarShowsCrumbsCountsAndSaveState() {
        QTemporaryDir directory;
        QVERIFY(QDir(directory.path()).mkdir("Projects"));
        writeFile(directory.filePath("Projects/Roadmap.md"), "# Roadmap\n\nThree more words.\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Projects/Roadmap.md")));
        auto *statusBar = findInWindow<QQuickItem *>(notes.window, "statusBar");
        QVERIFY(statusBar);
        QTRY_COMPARE(statusBar->property("crumbs").toStringList(), QStringList({"Projects", "Roadmap"}));
        auto *words = findInWindow<QQuickItem *>(statusBar, "wordCountLabel");
        QVERIFY(words);
        QTRY_COMPARE(words->property("text").toString(), QString("4 words"));
        auto *saveState = findInWindow<QQuickItem *>(statusBar, "saveState");
        QVERIFY(saveState);
        QCOMPARE(saveState->property("saveStatus").toString(), QString("saved"));
        auto *editor = notes.editor();
        QVERIFY(editor);
        QMetaObject::invokeMethod(editor, "insert", Q_ARG(int, 0), Q_ARG(QString, QString("x")));
        QTRY_COMPARE(saveState->property("saveStatus").toString(), QString("dirty"));
        notes.window->setProperty("focusMode", true);
        QTRY_VERIFY(!statusBar->isVisible());
        notes.window->setProperty("focusMode", false);
        QTRY_VERIFY(statusBar->isVisible());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W1-A: toasts say what happened, and narrow windows float the panels.
    void toastsAndNarrowWindowsFloatThePanels() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Roadmap.md"), "# Roadmap\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Roadmap.md")));
        QVERIFY(QMetaObject::invokeMethod(notes.window, "showToast", Q_ARG(QVariant, QString("Moved “Roadmap”")),
                                          Q_ARG(QVariant, QVariant())));
        auto *toast = findInWindow<QObject *>(notes.window, "toast");
        QVERIFY(toast);
        QTRY_VERIFY(toast->property("opened").toBool());
        QCOMPARE(toast->property("text").toString(), QString("Moved “Roadmap”"));

        notes.window->setProperty("sidebarVisible", true);
        notes.window->resize(700, 600);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        auto *dismiss = findInWindow<QQuickItem *>(notes.window, "overlayDismiss");
        QVERIFY(sidebar);
        QVERIFY(dismiss);
        // Docked while wide; under the breakpoint it hides until asked for,
        // then floats over the editor and goes on Esc.
        QTRY_VERIFY(notes.window->property("sidebarFloats").toBool());
        QTRY_VERIFY(!sidebar->isVisible());
        QVERIFY(QMetaObject::invokeMethod(notes.window, "toggleSidebar"));
        QTRY_VERIFY(sidebar->isVisible());
        QVERIFY(dismiss->isVisible());
        QVERIFY(QMetaObject::invokeMethod(notes.window, "closeOverlays"));
        QTRY_VERIFY(!sidebar->isVisible());
        QVERIFY(notes.window->property("sidebarVisible").toBool());
        notes.window->resize(1280, 820);
        QTRY_VERIFY(sidebar->isVisible());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void keepsSessionOverridesOutOfWorkspacePreferences() {
        QTemporaryDir original, sample;
        const auto cleanup = qScopeGuard([] {
            qunsetenv("CORVUS_NOTES_FOLDER");
            qunsetenv("OMARCHY_LOOK_SCREENSHOT");
            qunsetenv("OMARCHY_LOOK_SIZE");
            QSettings().remove("workspace/folder");
            QSettings().remove("window/maximized");
        });
        const auto url = QUrl::fromLocalFile(original.path());
        QSettings().setValue("workspace/folder", url);
        QSettings().setValue("window/maximized", true);
        qputenv("CORVUS_NOTES_FOLDER", sample.path().toUtf8());
        qputenv("OMARCHY_LOOK_SCREENSHOT", sample.filePath("test.png").toUtf8());
        qputenv("OMARCHY_LOOK_SIZE", "1000x700");
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        QCOMPARE(workspace->folderPath(), sample.path());
        QCOMPARE(QSettings().value("workspace/folder").toUrl(), url);
        QCOMPARE(backend.windowGeometry().value("width").toInt(), 1000);
        QVERIFY(!backend.windowGeometry().value("maximized").toBool());
        backend.saveWindowGeometry(0, 0, 1000, 700, false);
        QVERIFY(QSettings().value("window/maximized").toBool());
        backend.setDesktopTextScale(1.4);
        backend.increaseTextSize();
        QCOMPARE(backend.desktopTextScale(), 1.4);
        backend.resetTextSize();
    }

    void refusesToDiscardAnEditedNoteOrOverwriteAnEditedLink() {
        QTemporaryDir dir;
        const auto cleanup = qScopeGuard([] { QSettings().remove("workspace/folder"); });
        const QString original = dir.filePath("A.md");
        const QString link = dir.filePath("B.md");
        writeFile(original, "# A");
        writeFile(link, "[[A]]");
        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(dir.path()));
        NotesLibrary notes(workspace);
        backend.open(QUrl::fromLocalFile(link));
        backend.holdAutoSave(true);
        editor->setProperty("text", "An edited [[A]]");
        QVERIFY(backend.editorTextChanged());
        QSignalSpy failed(&notes, &NotesLibrary::failed);
        QTRY_COMPARE(notes.noteCount(), 2);
        notes.trashNote(link);
        QCOMPARE(failed.count(), 1);
        notes.renameNote(original, "Renamed", true);
        QTRY_COMPARE(failed.count(), 2);
        QCOMPARE(readFile(link), QByteArray("[[A]]"));
        QCOMPARE(backend.currentDocumentText(), "An edited [[A]]");
        QVERIFY(backend.modified());
        notes.createFolder("", "First/Second");
        QVERIFY(QFileInfo(dir.filePath("First/Second")).isDir());
        notes.createFolder("", "First/../Outside");
        QVERIFY(!QFileInfo::exists(dir.filePath("Outside")));
        backend.discardRecovery();
    }

    void followsLanguageChangesAndPluralForms() {
        QTemporaryDir dir;
        const QString language = dir.filePath("language");
        writeFile(language, "da\n");
        writeFile(dir.filePath("da.json"),
                  R"({"Note":"Notat","%n notes":{"one":"%n notat","other":"%n notater"}})");
        Translator translator(language, dir.path());
        QCOMPARE(translator.translate("", "Note"), "Notat");
        QCOMPARE(translator.translate("", "%n notes", nullptr, 2), "%n notater");
        writeFile(language, "en\n");
        QTRY_COMPARE(translator.language(), "en");
        QVERIFY(translator.translate("", "Note").isNull());
    }

    void workspaceCreatesNotesWithoutEscapingTheFolder() {
        QTemporaryDir directory;
        QTemporaryDir outside;
        Backend backend;
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        QVERIFY(workspace);
        workspace->setFolder(QUrl::fromLocalFile(directory.path()));
        QVERIFY(workspace->createEntry("Projects/meeting", false));
        QVERIFY(QFileInfo::exists(directory.filePath("Projects/meeting.md")));
        QCOMPARE(workspace->rowCount(), 2);
        QVERIFY(!workspace->createEntry("Projects/meeting", false));
        QVERIFY(!workspace->createEntry("../escape.md", false));
        QVERIFY(QFile::link(outside.path(), directory.filePath("outside")));
        QVERIFY(!workspace->createEntry("outside/secret.md", false));
        QVERIFY(!QFileInfo::exists(outside.filePath("secret.md")));
        QSettings().remove("workspace/folder");
    }

    void workspaceDoesNotDuplicateOpenFiles() {
        QTemporaryDir directory;
        const QString path=directory.filePath("note.md");
        writeFile(path, "# Note");
        Backend backend;
        auto *workspace=qobject_cast<Workspace *>(backend.workspace());
        workspace->openFile(QUrl::fromLocalFile(path));
        QCOMPARE(workspace->rowCount(), 2);
        workspace->setActiveIndex(0);
        workspace->openFile(QUrl::fromLocalFile(path));
        QCOMPARE(workspace->rowCount(), 2);
        QCOMPARE(workspace->activeIndex(), 1);
        workspace->removeTab(0);
        QCOMPARE(workspace->activeIndex(), 0);
    }

    void tabsKeepIndependentDraftsAndUndoHistory() {
        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine,QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY(window);
        auto *workspace=qobject_cast<Workspace *>(backend.workspace());
        auto *first=findInWindow<QObject *>(&*window,"sourceEditor");
        QVERIFY(first);
        first->setProperty("text", "first draft");
        QMetaObject::invokeMethod(first,"insert",Q_ARG(int,11),Q_ARG(QString,QString("!")));
        workspace->newTab();
        QCOMPARE(workspace->rowCount(),2);
        auto *secondBackend=workspace->activeBackend();
        QVERIFY(secondBackend!=&backend);
        QVERIFY(secondBackend->m_document);
        QCOMPARE(secondBackend->m_document->toPlainText(),QString());
        secondBackend->replaceRange(0,0,"second draft");
        workspace->setActiveIndex(0);
        QCOMPARE(first->property("text").toString(),QString("first draft!"));
        QMetaObject::invokeMethod(first,"undo");
        QCOMPARE(first->property("text").toString(),QString("first draft"));
        QCOMPARE(secondBackend->m_document->toPlainText(),QString("second draft"));
        backend.discardRecovery(); secondBackend->discardRecovery();
    }

    void closingATabConfirmsBeforeDiscardingItsDraft() {
        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine,QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window=qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        auto *workspace=qobject_cast<Workspace *>(backend.workspace());
        workspace->newTab();
        auto *second=workspace->activeBackend();
        second->replaceRange(0,0,"Do not lose this draft");
        QVERIFY(second->modified());
        QVERIFY(QMetaObject::invokeMethod(window,"requestTabClose",Q_ARG(QVariant,1)));
        QCOMPARE(workspace->rowCount(),2);
        auto *repeater=findInWindow<QObject *>(window,"documents");
        QVERIFY(repeater);
        QQuickItem *pane=nullptr;
        QVERIFY(QMetaObject::invokeMethod(repeater,"itemAt",Q_RETURN_ARG(QQuickItem*,pane),Q_ARG(int,1)));
        QVERIFY(pane);
        auto *dialog=pane->findChild<QObject *>("unsavedChangesDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog,"cancelRequested"));
        QVERIFY(QMetaObject::invokeMethod(dialog,"close"));
        QCOMPARE(workspace->rowCount(),2);
        QCOMPARE(second->m_document->toPlainText(),QString("Do not lose this draft"));
        QVERIFY(QMetaObject::invokeMethod(window,"requestTabClose",Q_ARG(QVariant,1)));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog,"discardRequested"));
        QTRY_COMPARE(workspace->rowCount(),1);
        QCOMPARE(workspace->activeBackend(),&backend);
    }

    void markdownToolbarPrefixesWholeLinesInOneUndoStep() {
        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine,QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY(window);
        auto *editor=findInWindow<QObject *>(&*window,"sourceEditor");
        auto *pane=findInWindow<QObject *>(&*window,"documentPane");
        QVERIFY(editor && pane);
        editor->setProperty("text","a note\nanother line");
        QMetaObject::invokeMethod(editor,"select",Q_ARG(int,0),Q_ARG(int,19));
        QVERIFY(QMetaObject::invokeMethod(pane,"prefixLines",Q_ARG(QVariant,QString("- [ ] "))));
        QCOMPARE(editor->property("text").toString(),QString("- [ ] a note\n- [ ] another line"));
        QMetaObject::invokeMethod(editor,"undo");
        QCOMPARE(editor->property("text").toString(),QString("a note\nanother line"));
        backend.discardRecovery();
    }

    void opensFiltersAndNavigatesGraph() {
        QTemporaryDir dir;
        const auto a = dir.filePath("Alder.md"), b = dir.filePath("Birch.md");
        writeFile(a, "See [[Birch]]");
        writeFile(b, "---\ncover: preset:ember\n---\nForest");
        writeFile(dir.filePath("Cedar.md"), "Lone tree");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(a));
        auto *ws = workspaceOf(notes);
        const int before = ws->rowCount();
        QTest::keyClick(notes.window, Qt::Key_G, Qt::ControlModifier);
        QTRY_VERIFY(notes.window->property("graphActive").toBool());
        auto *graph = findInWindow<GraphItem *>(notes.window, "globalGraph");
        QVERIFY(graph);
        QTRY_COMPARE(graph->count(), 3);
        QCOMPARE(graph->property("currentPath").toString(), a);
        QTest::keyClick(notes.window, Qt::Key_F, Qt::ControlModifier);
        QTRY_COMPARE(notes.window->activeFocusItem()->objectName(), "graphSearchInput");
        typeInto(notes.window, "file:Birch");
        QTRY_COMPARE(graph->count(), 1);
        auto click = [&](Qt::KeyboardModifiers modifiers) {
            QTest::mouseClick(notes.window, Qt::LeftButton, modifiers,
                              graph->mapToScene(graph->nodePosition(0)).toPoint());
        };
        click(Qt::NoModifier);
        QTRY_COMPARE(notes.currentPath(), b);
        QCOMPARE(ws->rowCount(), before + 2);
        QTest::keyClick(notes.window, Qt::Key_G, Qt::ControlModifier);
        QTRY_VERIFY(graph->isVisible());
        QCOMPARE(ws->rowCount(), before + 2);
        click(Qt::ControlModifier);
        QTRY_COMPARE(notes.currentPath(), b);
        QCOMPARE(ws->rowCount(), before + 3);
        QVERIFY(QMetaObject::invokeMethod(notes.window, "showPanelTab", Q_ARG(QVariant, "info")));
        QTRY_VERIFY(findInWindow<GraphItem *>(notes.window, "localGraph"));
        auto *local = findInWindow<GraphItem *>(notes.window, "localGraph");
        QTRY_COMPARE(local->count(), 2);
        QCOMPARE(local->property("currentPath").toString(), b);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void walksTheGraphFromTheKeyboard() {
        QTemporaryDir dir;
        const auto a = dir.filePath("Alder.md"), b = dir.filePath("Birch.md");
        writeFile(a, "See [[Birch]] and [[Dogwood]]");
        writeFile(b, "Forest [[Elm]]");
        writeFile(dir.filePath("Cedar.md"), "Lone tree");
        writeFile(dir.filePath("Dogwood.md"), "Shrub");
        writeFile(dir.filePath("Elm.md"), "Elm");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(a));
        auto *ws = workspaceOf(notes);
        const auto press = [&](int key, Qt::KeyboardModifiers modifiers = {}) {
            QTest::keyClick(notes.window, Qt::Key(key), modifiers);
        };
        press(Qt::Key_G, Qt::ControlModifier);
        QTRY_VERIFY(findInWindow<GraphItem *>(notes.window, "globalGraph"));
        auto *graph = findInWindow<GraphItem *>(notes.window, "globalGraph");
        QTRY_COMPARE(graph->count(), 5);
        QTRY_VERIFY_WITH_TIMEOUT(graph->property("settled").toBool(), 20000);
        QTRY_VERIFY(graph->hasActiveFocus());
        const auto on = [&] { return graph->selection().value("title").toString(); };
        // Nothing is marked until a key is pressed; that shows where it starts.
        QCOMPARE(on(), QString());
        press(Qt::Key_Right);
        QCOMPARE(on(), QString("Alder"));
        QCOMPARE(graph->selection().value("links").toInt(), 2);
        // Arrows alone get to every note, and only ever to one that way.
        const auto place = [&] {
            for (int i = 0; i < graph->count(); ++i)
                if (graph->titleAt(i) == on()) return graph->nodePosition(i);
            return QPointF();
        };
        QHash<QString, QString> cameFrom;
        QStringList queue{on()}, seen{on()};
        const QList<QPair<int, QPointF>> ways{{Qt::Key_Right, {1, 0}}, {Qt::Key_Left, {-1, 0}}, {Qt::Key_Down, {0, 1}}, {Qt::Key_Up, {0, -1}}};
        while (!queue.isEmpty()) {
            const auto from = queue.takeFirst();
            for (const auto &[key, way] : ways) {
                typeInto(notes.window, from);
                QCOMPARE(on(), from);
                const auto start = place();
                press(key);
                if (on() != from) QVERIFY(QPointF::dotProduct(place() - start, way) > 0);
                if (!seen.contains(on())) { seen << on(); queue << on(); }
            }
        }
        QCOMPARE(seen.size(), 5);
        // With Shift they keep to the links: Elm has only Birch.
        for (const auto &[key, way] : ways) {
            typeInto(notes.window, "Elm");
            press(key, Qt::ShiftModifier);
            QVERIFY(on() == "Elm" || on() == "Birch");
        }
        // Home, zoom about the selection, and moving a note.
        press(Qt::Key_Home);
        QCOMPARE(on(), QString("Alder"));
        const auto still = place();
        const double zoom = graph->zoom();
        press(Qt::Key_Plus);
        QVERIFY(graph->zoom() > zoom);
        QVERIFY((place() - still).manhattanLength() < 1);
        press(Qt::Key_Left, Qt::ControlModifier);
        QTRY_VERIFY(place().x() < still.x() - 10);
        press(Qt::Key_0);
        // F6 leaves and comes back to the same note; Tab goes to the controls.
        typeInto(notes.window, "Bir");
        QCOMPARE(on(), QString("Birch"));
        press(Qt::Key_F6);
        QVERIFY(!graph->hasActiveFocus());
        QCOMPARE(on(), QString());
        press(Qt::Key_F6, Qt::ShiftModifier);
        QVERIFY(graph->hasActiveFocus());
        QCOMPARE(on(), QString("Birch"));
        press(Qt::Key_Tab);
        QCOMPARE(notes.window->activeFocusItem()->objectName(), QString("graphControls"));
        press(Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(graph->hasActiveFocus());
        const auto shots = qEnvironmentVariable("CORVUS_SHOTS");
        if (!shots.isEmpty()) { QTest::qWait(300); notes.window->grabWindow().save(shots + "/graph.png"); }
        // Space previews, Enter opens, Ctrl+Enter opens a tab beside it.
        auto *preview = notes.window->property("pagePreview").value<QObject *>();
        press(Qt::Key_Space);
        QTRY_VERIFY(preview->property("visible").toBool());
        QVERIFY(graph->hasActiveFocus());
        press(Qt::Key_Home);
        QTRY_VERIFY(!preview->property("visible").toBool());
        typeInto(notes.window, "Birch");
        const int before = ws->rowCount();
        press(Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(notes.currentPath(), b);
        QCOMPARE(ws->rowCount(), before + 1);
        // The small graph in the inspector takes the same keys.
        QVERIFY(QMetaObject::invokeMethod(notes.window, "showPanelTab", Q_ARG(QVariant, "info")));
        QTRY_VERIFY(findInWindow<GraphItem *>(notes.window, "localGraph"));
        auto *local = findInWindow<GraphItem *>(notes.window, "localGraph");
        QTRY_COMPARE(local->count(), 3);
        local->forceActiveFocus(Qt::TabFocusReason);
        QCOMPARE(local->selection().value("title").toString(), QString("Birch"));
        typeInto(notes.window, "Alder");
        if (!shots.isEmpty()) { QTest::qWait(300); notes.window->grabWindow().save(shots + "/local.png"); }
        press(Qt::Key_Return);
        QTRY_COMPARE(notes.currentPath(), a);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void settlesGraphLayoutAndPreservesPins() {
        GraphData graph;
        for (int i = 0; i < 48; ++i) {
            graph.nodes.append({QString::number(i), {}, GraphData::Note, {}, 2});
            graph.edges.append({i, (i + 1) % 48});
        }
        GraphLayout first(13), second(13);
        first.setGraph(graph);
        second.setGraph(graph);
        const auto start = first.positions();
        int steps = 0;
        while (first.step()) {
            QVERIFY(second.step());
            QCOMPARE(first.positions(), second.positions());
            QVERIFY(++steps < 200);
        }
        QVERIFY(first.settled());
        QVERIFY(start != first.positions());
        const auto end = first.positions();
        first.setGraph(graph);
        QVERIFY(!first.step());
        QCOMPARE(first.positions(), end);
        first.pin("2", {42, 31});
        QVERIFY(first.step());
        QCOMPARE(first.positions().at(2), QPointF(42, 31));
        graph.nodes.prepend({"extra", {}, GraphData::Note, {}});
        for (auto &e : graph.edges) { ++e.from; ++e.to; }
        first.setGraph(graph);
        QVERIFY(first.step());
        QCOMPARE(first.positions().at(3), QPointF(42, 31));
    }

    void laysOutFiveThousandNotes() {
        NoteIndex index;
        for (int i = 0; i < 5000; ++i) {
            IndexedNote note;
            note.path = note.title = QString::number(i);
            for (int to : {(i + 1) % 5000, (i + 137) % 5000}) {
                note.metadata.links.append(MarkdownMetadata::Link{});
                note.resolved.append(QString::number(to));
            }
            index.notes.insert(note.path, note);
        }
        GraphModel model;
        QElapsedTimer time;
        time.start();
        const auto graph = model.update(index, {});
        const auto modelMs = time.restart();
        QCOMPARE(graph.nodes.size(), 5000);
        QCOMPARE(graph.edges.size(), 10000);
        GraphLayout layout(29);
        layout.setGraph(graph);
        int steps = 0;
        while (layout.step())
            QVERIFY(++steps < 200);
        const auto ms = time.elapsed();
        for (const auto p : layout.positions())
            QVERIFY(std::isfinite(p.x()) && std::isfinite(p.y()));
        qInfo() << "5000 notes, 10000 edges:" << modelMs << "ms model," << steps
                << "steps in" << ms << "ms," << double(ms) / steps << "ms/step";
    }

    void filtersGraphAndUpdatesResolvedEdges() {
        QTemporaryDir dir;
        const auto a = dir.filePath("A.md"), b = dir.filePath("B.md"), c = dir.filePath("C.md");
        writeFile(a, "# A\n[[B#Heading]] [again](B.md) [[#Local]] [[Unknown]]\n"
                     "#trip/sea ![photo](sea.png) ![[sea.png]] [web](https://example.org)\n");
        writeFile(b, "# B\n");
        writeFile(c, "# C\n[[B]]\n");
        writeFile(dir.filePath("D.md"), "# D\n");
        writeFile(dir.filePath("sea.png"), "attachment");
        NoteIndex index;
        index.root = dir.path();
        index.update();
        GraphModel model;
        auto graph = model.update(index, {});
        QCOMPARE(graph.nodes.size(), 4);
        QCOMPARE(graph.edges.size(), 2);
        QCOMPARE(graph.nodes.at(1).key, b);
        QCOMPARE(graph.nodes.at(1).degree, 2);
        QCOMPARE(model.update(index, {{"orphans", false}}).nodes.size(), 3);
        QCOMPARE(model.update(index, {{"center", a}, {"depth", 1}}).nodes.size(), 2);
        QCOMPARE(model.update(index, {{"center", a}, {"depth", 2}}).nodes.size(), 3);
        QCOMPARE(model.update(index, {{"center", b}, {"depth", 1}}).nodes.size(), 3);
        const QVariantList groups{QVariantMap{{"query", "tag:trip"}, {"color", QColor(Qt::red)}}};
        graph = model.update(index, {{"tags", true}, {"attachments", true}, {"missing", true}, {"groups", groups}});
        QCOMPARE(graph.nodes.size(), 7);
        QCOMPARE(graph.edges.size(), 5);
        QCOMPARE(graph.nodes.first().color, QColor(Qt::red));
        QVERIFY(!graph.nodes.at(1).color.isValid());
        QCOMPARE(model.update(index, {{"query", "tag:trip"}}).nodes.size(), 1);
        QCOMPARE(model.update(index, {{"query", "file:A OR file:B"}}).edges.size(), 1);

        graph = model.update(index, {});
        writeFile(dir.filePath("Unknown.md"), "# Found\n");
        index.update({dir.filePath("Unknown.md")});
        graph = model.update(index, {});
        QCOMPARE(graph.nodes.size(), 5);
        QCOMPARE(graph.edges.size(), 3);
        writeFile(c, "# Changed\n[[A]]\n");
        index.update({c});
        graph = model.update(index, {});
        QCOMPARE(graph.nodes.at(1).degree, 1);
        QCOMPARE(graph.nodes.at(2).title, "Changed");
        QCOMPARE(graph.nodes.at(0).degree, 3);
    }

    // Drives the real window from the keyboard over a throwaway notes folder,
    // failing on any warning QML prints along the way.
    void drivesTheNotesWindowFromTheKeyboard() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Alpha.md"), "# Alpha\n\n## One\n");
        writeFile(directory.filePath("Beta.md"), "# Beta\n\n## Two\n\n## Three\n");
        qputenv("CORVUS_NOTES_FOLDER", directory.path().toUtf8());
        const auto cleanup = qScopeGuard([] { qunsetenv("CORVUS_NOTES_FOLDER"); });
        WarningCollector warnings;

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        auto *library = qvariant_cast<NotesLibrary *>(engine.rootContext()->contextProperty("notes"));
        QVERIFY(library);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->resize(1280, 820);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_COMPARE(library->noteCount(), 2);
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        auto *palette = findInWindow<QObject *>(window, "commandPalette");
        auto *paletteList = findInWindow<QObject *>(palette, "paletteList");
        auto *sidebar = findInWindow<QQuickItem *>(window, "notesSidebar");
        auto *inspector = findInWindow<QQuickItem *>(window, "inspector");
        QVERIFY(palette && paletteList && sidebar && inspector);
        const auto currentPath = [workspace] { return workspace->activeBackend()->fileUrl().toLocalFile(); };
        const auto topRow = [palette] {
            const QVariantList rows = palette->property("rows").toList();
            return rows.isEmpty() ? QVariantMap() : rows.first().toMap();
        };
        const auto outlineTitles = [inspector] {
            QStringList titles;
            for (const QVariant &heading : inspector->property("outline").toList())
                titles << heading.toMap().value("title").toString();
            return titles;
        };

        // Ctrl+O switches notes: the top row for a query opens on Enter.
        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier);
        QTRY_VERIFY(palette->property("opened").toBool());
        QCOMPARE(palette->property("mode").toString(), QString("notes"));
        typeInto(window, "beta");
        QTRY_COMPARE(topRow().value("title").toString(), QString("Beta"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!palette->property("opened").toBool());
        QTRY_COMPARE(currentPath(), directory.filePath("Beta.md"));

        // Ctrl+Shift+P runs a command: here, showing the inspector.
        QVERIFY(!inspector->isVisible());
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(palette->property("opened").toBool());
        QCOMPARE(palette->property("mode").toString(), QString("commands"));
        typeInto(window, "show inspector");
        QTRY_COMPARE(topRow().value("id").toString(), QString("inspector"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!palette->property("opened").toBool());
        QTRY_VERIFY(inspector->isVisible());

        // The inspector's outline follows the current document.
        QTRY_COMPARE(outlineTitles(), QStringList({"Beta", "Two", "Three"}));
        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier);
        QTRY_VERIFY(palette->property("opened").toBool());
        typeInto(window, "alpha");
        QTRY_COMPARE(topRow().value("title").toString(), QString("Alpha"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(currentPath(), directory.filePath("Alpha.md"));
        QTRY_COMPARE(outlineTitles(), QStringList({"Alpha", "One"}));
        workspace->activeBackend()->replaceRange(0, 0, "# Added\n\n");
        QTRY_COMPARE(outlineTitles(), QStringList({"Added", "Alpha", "One"}));

        // Ctrl+Shift+Enter hides the sidebar and status bar; Esc brings them back.
        auto *pane = qvariant_cast<QQuickItem *>(window->property("activePane"));
        QVERIFY(pane);
        auto *statusBar = findInWindow<QQuickItem *>(window, "statusBar");
        QVERIFY(statusBar);
        QVERIFY(sidebar->isVisible());
        QVERIFY(statusBar->isVisible());
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(!sidebar->isVisible());
        QVERIFY(!statusBar->isVisible());
        QTRY_VERIFY(!inspector->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(sidebar->isVisible());
        QVERIFY(statusBar->isVisible());
        QVERIFY(inspector->isVisible());

        workspace->activeBackend()->discardRecovery();
        backend.discardRecovery();
        QSettings().remove("workspace/folder");
        QVERIFY2(warnings.messages().isEmpty(), qPrintable(warnings.messages().join('\n')));
    }

    void waveOneNavigationAndPalette() {
        QTemporaryDir directory;
        const QString first = directory.filePath("First.md");
        const QString second = directory.filePath("Second.md");
        writeFile(first, "# First\n\n## Details\n\n#planning\n");
        writeFile(second, "# Second\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        auto *window = notes.window;
        QVERIFY(notes.open(first));
        QTRY_VERIFY(notes.library->tags()->count() > 0);
        QTRY_VERIFY(window->property("visit").toInt() >= 0);
        auto *sheet = findInWindow<QObject *>(window, "commandPalette");
        auto *input = findInWindow<QObject *>(sheet, "paletteInput");
        QVERIFY(sheet && input);
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(sheet->property("opened").toBool());
        const auto row = [sheet] {
            return sheet->property("rows").toList().value(0).toMap();
        };
        input->setProperty("text", "@det");
        QTRY_COMPARE(row().value("title").toString(), QString("Details"));
        input->setProperty("text", "#plan");
        QTRY_COMPARE(row().value("title").toString(), QString("planning"));
        input->setProperty("text", "/table");
        QTRY_COMPARE(row().value("id").toString(), QString("insert-table"));
        input->setProperty("text", ">toggle markdown");
        QTRY_COMPARE(row().value("id").toString(), QString("toggle-source"));
        input->setProperty("text", "second");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(notes.currentPath(), second);
        QTRY_VERIFY(window->property("visit").toInt() > 0);
        QTest::keyClick(window, Qt::Key_Left, Qt::AltModifier);
        QTRY_COMPARE(notes.currentPath(), first);
        QTest::keyClick(window, Qt::Key_Right, Qt::AltModifier);
        QTRY_COMPARE(notes.currentPath(), second);
        QTest::keyClick(window, Qt::Key_E, Qt::ControlModifier);
        QTRY_COMPARE(window->property("viewMode").toString(), QString("source"));
        QTest::keyClick(window, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(window->property("viewMode").toString(), QString("read"));
        QTRY_VERIFY(notes.editor()->property("readOnly").toBool());
        QTest::keyClick(window, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(window->property("viewMode").toString(), QString("live"));
        auto *menu = findInWindow<QQuickItem *>(window, "noteMenuButton");
        QVERIFY(menu);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          menu->mapToScene(menu->boundingRect().center()).toPoint());
        QTRY_VERIFY(findInWindow<QObject *>(window, "noteActions")->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // [[ offers notes as they're typed, Enter writes the link, Esc leaves
    // what was typed, and Ctrl+Enter or Ctrl+click follows a link, asking
    // before making a note that isn't there.
    void completesAndFollowsWikiLinks() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Alpha.md"), "# Alpha\n");
        writeFile(directory.filePath("Beta Plan.md"), "# Beta Plan\n");
        writeFile(directory.filePath("Start.md"), "# Start\n\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QQuickWindow *window = notes.window;
        auto *start = notes.open(directory.filePath("Start.md"));
        QVERIFY(start);
        QQuickItem *editor = notes.editor();
        QObject *popover = notes.pane()->findChild<QObject *>("editorPopover");
        QVERIFY(editor && popover);
        const auto text = [&] { return editor->property("text").toString(); };
        const auto rows = [&] {
            QStringList titles;
            for (const QVariant &row : popover->property("rows").toList())
                titles << row.toMap().value("title").toString();
            return titles;
        };
        editor->setProperty("cursorPosition", text().length());

        typeInto(window, "[[");
        QTRY_VERIFY(popover->property("opened").toBool());
        QTRY_VERIFY(rows().contains("Alpha"));
        typeInto(window, "bet");
        QTRY_COMPARE(rows().value(0), QString("Beta Plan"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!popover->property("opened").toBool());
        QCOMPARE(text(), QString("# Start\n\n[[Beta Plan]]"));

        // Esc closes it and keeps the text as typed; typing on doesn't reopen it.
        typeInto(window, " [[al");
        QTRY_VERIFY(popover->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popover->property("opened").toBool());
        typeInto(window, "p");
        QTest::qWait(50);
        QVERIFY(!popover->property("opened").toBool());
        QCOMPARE(text(), QString("# Start\n\n[[Beta Plan]] [[alp"));

        // Keys that arrive in one burst, as from an input method, open it too.
        workspaceOf(notes)->activeBackend()->replaceRange(text().indexOf(" [[alp"), text().length(), "");
        editor->setProperty("cursorPosition", text().length());
        for (const QChar c : QString(" [[al")) {
            QKeyEvent press(QEvent::KeyPress, c == ' ' ? int(Qt::Key_Space) : int(c.toUpper().unicode()), Qt::NoModifier, QString(c));
            QCoreApplication::sendEvent(window, &press);
            QKeyEvent release(QEvent::KeyRelease, press.key(), Qt::NoModifier, QString(c));
            QCoreApplication::sendEvent(window, &release);
        }
        QTRY_VERIFY(popover->property("opened").toBool());
        QTRY_COMPARE(rows().value(0), QString("Alpha"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popover->property("opened").toBool());

        // A name no note has is offered as a new note: picking it makes the
        // note at once, without leaving the one being written.
        workspaceOf(notes)->activeBackend()->replaceRange(text().indexOf(" [[al"), text().length(), "");
        editor->setProperty("cursorPosition", text().length());
        typeInto(window, "[[Gamma");
        QTRY_COMPARE(rows().value(rows().size() - 1), QString("Link to “Gamma”"));
        QTest::keyClick(window, Qt::Key_Up);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(text(), QString("# Start\n\n[[Beta Plan]][[Gamma]]"));
        QTRY_VERIFY(QFileInfo::exists(directory.filePath("Gamma.md")));
        QCOMPARE(notes.currentPath(), directory.filePath("Start.md"));

        // A link typed by hand to a missing note stays a link still to be made.
        workspaceOf(notes)->activeBackend()->replaceRange(text().length(), text().length(), "[[Delta]]");

        // Missing links look apart from the ones that resolve.
        auto *highlighter = editor->property("textDocument").value<QQuickTextDocument *>()
            ->textDocument()->findChild<MarkdownHighlighter *>();
        QVERIFY(highlighter);
        editor->setProperty("cursorPosition", 0);
        const auto underlineAt = [&](int position) {
            const QTextBlock block = highlighter->document()->findBlock(position);
            for (const auto &range : block.layout()->formats())
                if (position - block.position() >= range.start
                        && position - block.position() < range.start + range.length)
                    return range.format.underlineStyle();
            return QTextCharFormat::NoUnderline;
        };
        QTRY_COMPARE(underlineAt(text().indexOf("Beta")), QTextCharFormat::SingleUnderline);
        QTRY_COMPARE(underlineAt(text().indexOf("Gamma")), QTextCharFormat::SingleUnderline);
        QTRY_COMPARE(underlineAt(text().indexOf("Delta")), QTextCharFormat::DashUnderline);

        // Ctrl+Enter on a missing link asks first; creating it opens it.
        auto *dialog = notes.pane()->findChild<QObject *>("createLinkDialog");
        QVERIFY(dialog);
        editor->setProperty("cursorPosition", text().indexOf("Delta") + 2);
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(text(), QString("# Start\n\n[[Beta Plan]][[Gamma]][[Delta]]"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "confirmed"));
        QMetaObject::invokeMethod(dialog, "close");
        QTRY_VERIFY(QFileInfo::exists(directory.filePath("Delta.md")));
        QTRY_COMPARE(notes.currentPath(), directory.filePath("Delta.md"));

        // Back on Start, Ctrl+click on the resolved link opens it.
        notes.open(directory.filePath("Start.md"));
        editor = notes.editor();
        QVERIFY(editor);
        QTRY_COMPARE(editor->property("text").toString(), QString("# Start\n\n[[Beta Plan]][[Gamma]][[Delta]]"));
        const int linkPosition = editor->property("text").toString().indexOf("Beta") + 1;
        QRectF box;
        QVERIFY(QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, box),
                                          Q_ARG(int, linkPosition)));
        const QPoint point = editor->mapToScene(box.center() + QPointF(2, 0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, point);
        QTRY_COMPARE(notes.currentPath(), directory.filePath("Beta Plan.md"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // / at the start of a line or after a space offers things to insert,
    // filtered as typed; Esc leaves the / as typed.
    void insertsFromTheSlashMenu() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Start.md"), "# Start\n\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QQuickWindow *window = notes.window;
        QVERIFY(notes.open(directory.filePath("Start.md")));
        QQuickItem *editor = notes.editor();
        QObject *popover = notes.pane()->findChild<QObject *>("editorPopover");
        QVERIFY(editor && popover);
        const auto text = [&] { return editor->property("text").toString(); };
        const auto rows = [&] {
            QStringList titles;
            for (const QVariant &row : popover->property("rows").toList())
                titles << row.toMap().value("title").toString();
            return titles;
        };
        const auto setText = [&](const QString &value) {
            auto *document = workspaceOf(notes)->activeBackend();
            document->replaceRange(0, text().length(), value);
            editor->setProperty("cursorPosition", value.length());
        };
        editor->setProperty("cursorPosition", text().length());

        typeInto(window, "/");
        QTRY_VERIFY(popover->property("opened").toBool());
        QCOMPARE(rows().size(), 17);
        typeInto(window, "tab");
        QTRY_COMPARE(rows().value(0), QString("Table"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!popover->property("opened").toBool());
        // A size grid opens on 3 x 3; Enter takes it.
        auto *picker = findInWindow<QObject *>(notes.pane(), "tableSizePicker");
        QVERIFY(picker);
        QTRY_VERIFY(picker->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(text(), QString("# Start\n\n| Column 1 | Column 2 | Column 3 |\n| --- | --- | --- |\n|   |   |   |\n|   |   |   |"));
        // The first header is selected, ready to be typed over.
        QCOMPARE(editor->property("selectedText").toString(), QString("Column 1"));

        // Headings by their short name, on a line of their own when the /
        // follows words.
        setText("Intro");
        typeInto(window, " /h2");
        QTRY_COMPARE(rows().value(0), QString("Heading 2"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(text(), QString("Intro \n## "));

        setText("");
        typeInto(window, "/task");
        QTRY_COMPARE(rows().value(0), QString("Task list"));
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_COMPARE(text(), QString("- [ ] "));

        setText("");
        typeInto(window, "/code");
        QTRY_COMPARE(rows().value(0), QString("Code block"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(text(), QString("```\n\n```"));
        QCOMPARE(editor->property("cursorPosition").toInt(), 4);

        setText("");
        typeInto(window, "/divi");
        QTRY_COMPARE(rows().value(0), QString("Divider"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(text(), QString("---\n"));

        // Esc leaves the slash and what follows it.
        setText("");
        typeInto(window, "/quo");
        QTRY_VERIFY(popover->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popover->property("opened").toBool());
        QCOMPARE(text(), QString("/quo"));

        // After a letter a slash is just a slash, and nothing matching closes it.
        setText("and");
        typeInto(window, "/or");
        QTest::qWait(50);
        QVERIFY(!popover->property("opened").toBool());
        setText("");
        typeInto(window, "/zzz");
        QTRY_VERIFY(!popover->property("opened").toBool());
        QCOMPARE(text(), QString("/zzz"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Ctrl+Enter on a task's line, or a click on its box, ticks it and
    // clears it again, one undo each.
    void togglesTaskBoxes() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Tasks.md"), "# Tasks\n\n- [ ] Buy milk\n- [x] Call home\nplain line\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QQuickWindow *window = notes.window;
        QVERIFY(notes.open(directory.filePath("Tasks.md")));
        QQuickItem *editor = notes.editor();
        QVERIFY(editor);
        const auto text = [&] { return editor->property("text").toString(); };

        editor->setProperty("cursorPosition", text().indexOf("milk"));
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(text().contains("- [x] Buy milk"));
        QCOMPARE(editor->property("cursorPosition").toInt(), text().indexOf("milk"));
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(text().contains("- [ ] Buy milk"));
        editor->setProperty("cursorPosition", text().indexOf("Call"));
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(text().contains("- [ ] Call home"));
        QMetaObject::invokeMethod(editor, "undo");
        QTRY_VERIFY(text().contains("- [x] Call home"));

        // Ctrl+Enter elsewhere leaves the text alone.
        const QString before = text();
        editor->setProperty("cursorPosition", text().indexOf("plain"));
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTest::qWait(20);
        QCOMPARE(text(), before);

        // A click on the box ticks it; a click on the words doesn't.
        const auto clickAt = [&](int position) {
            QRectF box;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, box),
                                      Q_ARG(int, position));
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              editor->mapToScene(box.center() + QPointF(2, 0)).toPoint());
        };
        clickAt(text().indexOf("[ ] Buy") + 1);
        QTRY_VERIFY(text().contains("- [x] Buy milk"));
        clickAt(text().indexOf("milk") + 1);
        QTest::qWait(20);
        QVERIFY(text().contains("- [x] Buy milk"));
        workspaceOf(notes)->activeBackend()->discardRecovery();
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void rendersReadingMarkupAndIndexedEmbeds() {
        QTemporaryDir dir;
        const auto here = dir.filePath("Start.md");
        const auto other = dir.filePath("Trail.md");
        writeFile(other, "---\naliases: [Walk]\n---\n# Trail\n## Route\nBlue signs\n![[Start]]\n## Next\nHidden turn\n");
        writeFile(here, "![[Trail]]\n");
        NoteIndex index;
        index.root = dir.path();
        index.update();
        MarkdownRenderer renderer;
        const QString text = "---\ntitle: Secret\n---\n# Start\n\n[[Walk#Route|Directions]] [[Unknown]]\n\n"
            "==mark== #road/trip ~~gone~~ https://example.org\n\n- [x] Done\n- [ ] Next\n\n"
            "> [!tip]+ Pack\n> Coat\n\n> [!warning]- Caution\n> Hidden detail\n\n"
            "|A|B|\n|---|---:|\n|a|b|\n\n![[Trail#Route]]\n\n"
            "Check[^abc]\n\n[^abc]: Extra\n\n```\n#code [[Unknown]]\n```\n";
        const auto result = renderer.renderNote(index, here, text);
        const auto html = result.value("html").toString();
        QTextDocument doc;
        doc.setHtml(html);
        const auto plain = doc.toPlainText();
        QVERIFY(!plain.contains("Secret"));
        QVERIFY(html.contains("name=\"0-source-"));
        QVERIFY(html.contains("background-color:"));
        QVERIFY(plain.contains("mark #road/trip") || plain.contains("mark  #road/trip"));
        QVERIFY(!plain.contains("=="));
        QVERIFY(html.contains("<s>gone</s>"));
        QVERIFY(html.contains("<th") && html.contains("align=\"right\""));
        QVERIFY(html.contains("fn-1") && plain.contains("Extra"));
        QVERIFY(plain.contains("Directions") && html.contains("<u>Unknown</u>"));
        QVERIFY(plain.contains("#code [[Unknown]]"));
        QVERIFY(plain.contains("Pack") && plain.contains("Coat"));
        QVERIFY(plain.contains("Caution") && !plain.contains("Hidden detail"));
        QVERIFY(plain.contains("Blue signs") && !plain.contains("Hidden turn"));
        QCOMPARE(plain.count("Blue signs"), 1);
        const auto actions = result.value("actions").toMap();
        bool found = false, task = false, external = false;
        for (const auto &value : actions) {
            const auto a = value.toMap();
            found |= a.value("path") == other && a.value("position").toInt() == index.notes[other].text.indexOf("## Route");
            task |= a.value("task", -1).toInt() == text.indexOf("- [ ]");
            external |= a.value("external") == "https://example.org";
        }
        QVERIFY(found && task && external);
        const auto expanded = renderer.renderNote(index, here, text, {{"folds", QStringList{"0", "1"}}});
        QVERIFY(expanded.value("html").toString().contains("Hidden detail"));
        QVERIFY(!expanded.value("html").toString().contains("Coat"));
        const auto cycle = renderer.renderNote(index, here, "![[Trail]]").value("html").toString();
        QCOMPARE(cycle.count("Blue signs"), 1);
        QVERIFY(cycle.contains("Hidden turn"));
    }

    void roundTripsCoverProperties() {
        CoverRenderer covers;
        const QString header = "---\ntags: [walk]\ncover: gradient(linear, 135, #1e2a4a, #6b4bd6)\n---\n";
        auto values = covers.parse(header);
        QCOMPARE(values.value("cover").toString(), QString("gradient(linear, 135, #1e2a4a, #6b4bd6)"));
        values["cover-grain"] = .25;
        values["cover-blur"] = 12;
        values["cover-y"] = .75;
        const auto updated = covers.change(header, values).value("replacement").toString();
        const auto result = covers.parse(updated);
        QCOMPARE(result.value("cover"), values.value("cover"));
        for (const auto key : {"cover-grain", "cover-blur", "cover-y"})
            QCOMPARE(result.value(key).toDouble(), values.value(key).toDouble());
        QCOMPARE(covers.change(updated, {}).value("replacement").toString(), QString("---\ntags: [walk]\n---\n"));
    }

    void rendersDeterministicCovers() {
        for (const auto spec : {"preset:aurora", "gradient(mesh, 42, accent, hue, #abcdef, #765432)",
                                "gradient(radial, 20, #000000, #ffffff)", "gradient(linear, 15, hue, accent)"}) {
            QVariantMap data{{"cover", spec}, {"cover-grain", .35}, {"cover-blur", 8}};
            const QSize size(123, 45);
            const auto image = CoverRenderer::render(data, size);
            QCOMPARE(image.size(), size);
            QCOMPARE(image, CoverRenderer::render(data, size));
            QVERIFY(image != CoverRenderer::render(data, size, 19));
            data["cover-blur"] = 0;
            QVERIFY(image != CoverRenderer::render(data, size));
        }
    }

    void importsCoverImagesInsideVault() {
        QTemporaryDir vault, outside;
        QImage photo(40, 40, QImage::Format_RGB32);
        photo.fill(Qt::red);
        CoverRenderer covers;
        const auto add = [&](const QString &path) {
            return covers.importImage(vault.path(), "media/images", QUrl::fromLocalFile(path));
        };
        QVERIFY(photo.save(outside.filePath("photo.png")));
        QVERIFY(add(outside.filePath("photo.png")).isEmpty());
        QVERIFY(QFile::link(outside.filePath("photo.png"), vault.filePath("link.png")));
        QVERIFY(add(vault.filePath("link.png")).isEmpty());
        QVERIFY(photo.save(vault.filePath("local.png")));
        const auto picked = add(vault.filePath("local.png"));
        QGuiApplication::clipboard()->setImage(photo);
        const auto pasted = covers.importImage(vault.path(), "media/images", {});
        QGuiApplication::clipboard()->clear();
        for (const auto &path : {picked, pasted}) {
            QVERIFY(path.startsWith("media/images/"));
            QCOMPARE(QImage(vault.filePath(path)).pixelColor(0, 0), QColor(Qt::red));
        }
    }

    void editsCoverInOneUndoStep() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Home.md");
        const QString original = "A short walk.\n";
        writeFile(path, original.toUtf8());
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(path));
        auto *band = findInWindow<QQuickItem *>(notes.pane(), "noteCover");
        QVERIFY(band && !band->isVisible());
        QVERIFY(QMetaObject::invokeMethod(band, "choose"));
        auto *picker = findInWindow<QObject *>(notes.window, "coverPicker");
        QTRY_VERIFY(picker && picker->property("opened").toBool());
        auto *preset = sheetItem(picker, "preset-ember");
        auto *apply = sheetItem(picker, "applyCover");
        QVERIFY(preset && apply);
        clickItem(notes.window, preset);
        picker->setProperty("grain", .37);
        picker->setProperty("blur", 9);
        QTRY_VERIFY(band->isVisible());
        const auto text = [&] { return notes.editor()->property("text").toString(); };
        QCOMPARE(text(), original);
        clickItem(notes.window, apply);
        QTRY_VERIFY(text().contains("preset:ember"));
        QVERIFY(text().contains("cover-grain: 0.37") && text().contains("cover-blur: 9"));
        QMetaObject::invokeMethod(notes.editor(), "undo");
        QTRY_COMPARE(text(), original);
        QTRY_VERIFY(!band->isVisible());
        QMetaObject::invokeMethod(notes.editor(), "redo");
        QTRY_VERIFY(band->isVisible());
        const auto middle = band->mapToScene(band->boundingRect().center()).toPoint();
        QTest::mouseMove(notes.window, middle);
        auto *move = findInWindow<QQuickItem *>(band, "repositionCover");
        QTRY_VERIFY(move && move->isVisible());
        move->parentItem()->ensurePolished();
        clickItem(notes.window, move);
        QTRY_VERIFY(band->property("repositioning").toBool());
        QTest::mousePress(notes.window, Qt::LeftButton, {}, middle);
        QTest::mouseMove(notes.window, middle - QPoint(0, 30));
        QTest::mouseRelease(notes.window, Qt::LeftButton, {}, middle - QPoint(0, 30));
        QTRY_VERIFY(CoverRenderer().parse(text()).value("cover-y").toDouble() > .5);
        auto *remove = findInWindow<QQuickItem *>(band, "removeCover");
        QTRY_VERIFY(remove && remove->isVisible());
        // Leaving reposition mode restores two buttons and changes the Flow layout.
        remove->parentItem()->ensurePolished();
        clickItem(notes.window, remove);
        QTRY_COMPARE(text(), original);
        QVERIFY(!band->isVisible());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void previewsGradientAndPastedCoverWithoutEditing() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Home.md");
        writeFile(path, "---\ncover: preset:moss\n---\nA walk.\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(path));
        const auto original = notes.editor()->property("text");
        auto *band = findInWindow<QQuickItem *>(notes.pane(), "noteCover");
        QVERIFY(band && band->isVisible());
        QTest::mouseMove(notes.window, band->mapToScene(band->boundingRect().center()).toPoint());
        auto *change = findInWindow<QQuickItem *>(band, "changeCover");
        QTRY_VERIFY(change && change->isVisible());
        clickItem(notes.window, change);
        auto *picker = findInWindow<QObject *>(notes.window, "coverPicker");
        QTRY_VERIFY(picker && picker->property("opened").toBool());
        const auto draft = [&] { return qjsEngine(band)->toScriptValue(band->property("shown")).property("cover").toString(); };
        for (const auto &value : {"gradient", "radial", "mesh", "image"}) {
            // Switching picker modes relays out the controls on the next frame.
            QSignalSpy frame(notes.window, &QQuickWindow::frameSwapped);
            notes.window->update();
            QVERIFY(frame.wait());
            auto *segment = sheetItem(picker, QString("segment:") + value);
            QVERIFY(segment && segment->isVisible());
            clickItem(notes.window, segment);
            if (QString(value) == "radial" || QString(value) == "mesh")
                QVERIFY2(draft().startsWith(QString("gradient(") + value), qPrintable(draft()));
        }
        QImage image(40, 40, QImage::Format_RGB32);
        image.fill(Qt::red);
        QGuiApplication::clipboard()->setImage(image);
        QTest::keyClick(notes.window, Qt::Key_V, Qt::ControlModifier);
        QGuiApplication::clipboard()->clear();
        QTRY_VERIFY(draft().startsWith("attachments/"));
        QVERIFY(QFileInfo::exists(dir.filePath(draft())));
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_COMPARE(draft(), QString("preset:moss"));
        QCOMPARE(notes.editor()->property("text"), original);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void navigatesConnectionCards_data() {
        QTest::addColumn<QString>("mode");
        QTest::newRow("live") << QString("live");
        QTest::newRow("read") << QString("read");
    }

    void navigatesConnectionCards() {
        QFETCH(QString, mode);
        QTemporaryDir dir;
        const auto path = dir.filePath("Basecamp.md");
        const auto destination = dir.filePath("Lake.md");
        writeFile(path, "---\ncover: preset:dusk\n---\n[[Lake]]\n");
        writeFile(destination, "---\ncover: preset:moss\n---\nBoat trip\n");
        writeFile(dir.filePath("Plan.md"), "Return to [[Basecamp]].\n");
        writeFile(dir.filePath("Gear.md"), "Leave at Basecamp.\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(destination) && notes.open(path));
        notes.window->setProperty("viewMode", mode);
        QTRY_COMPARE(notes.library->noteCount(), 4);
        auto *root = mode == "live" ? notes.pane() : findInWindow<QQuickItem *>(notes.pane(), "readView");
        QVERIFY(root);
        auto *cover = findInWindow<QQuickItem *>(root, mode == "live" ? "noteCover" : "readCover");
        QTRY_VERIFY(cover && cover->isVisible());
        const auto card = [&](const QString &kind) { return findInWindow<QQuickItem *>(root, "connection-" + kind); };
        for (const auto &kind : {"linked", "mention", "out"})
            QTRY_VERIFY(card(kind) && card(kind)->isVisible());
        QCOMPARE(card("linked")->property("note").toMap().value("title").toString(), QString("Plan"));
        QCOMPARE(card("mention")->property("note").toMap().value("title").toString(), QString("Gear"));
        const auto center = [&] { return card("out")->mapToScene(card("out")->boundingRect().center()).toPoint(); };
        QTest::mouseMove(notes.window, center());
        auto *preview = findInWindow<QObject *>(notes.window, "hoverPreview");
        QTRY_VERIFY(preview && preview->property("opened").toBool());
        QCOMPARE(preview->property("path").toString(), destination);
        auto *band = findInWindow<QQuickItem *>(notes.window, "previewCover");
        QVERIFY(band && band->isVisible());
        QTest::keyClick(notes.window, Qt::Key_Escape);
        const int tabs = workspaceOf(notes)->rowCount();
        const bool newTab = mode == "read";
        QTest::mouseClick(notes.window, Qt::LeftButton, newTab ? Qt::ControlModifier : Qt::NoModifier, center());
        QTRY_COMPARE(notes.currentPath(), destination);
        QCOMPARE(workspaceOf(notes)->rowCount(), tabs + int(newTab));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void clicksReadTasksAndPreviewsLinks() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Page.md");
        writeFile(path, "# Page\n\n[[Blue#Trail|Visit]]\n\n- [ ] Walk\n");
        writeFile(dir.filePath("Blue.md"), "# Blue\n\n## Trail\n\nFirst stop\n\n## Later\nSecond stop\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(path));
        QTRY_COMPARE(notes.library->noteCount(), 2);
        auto *window = notes.window;
        window->setProperty("viewMode", "read");
        auto *body = findInWindow<QQuickItem *>(notes.pane(), "readText");
        QVERIFY(body);
        auto *doc = body->property("textDocument").value<QQuickTextDocument *>()->textDocument();
        const auto point = [&](const QString &text) {
            QRectF box;
            const int pos = doc->toPlainText().indexOf(text);
            QMetaObject::invokeMethod(body, "positionToRectangle", Q_RETURN_ARG(QRectF, box), Q_ARG(int, pos));
            return body->mapToScene(box.center() + QPointF(3, 0)).toPoint();
        };
        QTRY_VERIFY(doc->toPlainText().contains("☐"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point("☐"));
        QTRY_VERIFY(notes.editor()->property("text").toString().contains("[x] Walk"));
        workspaceOf(notes)->activeBackend()->save();
        QTRY_VERIFY(readFile(path).contains("[x] Walk"));
        auto *preview = findInWindow<QObject *>(window, "hoverPreview");
        QVERIFY(preview);
        QTest::mouseMove(window, point("Visit"));
        QTRY_VERIFY(preview->property("opened").toBool());
        auto *text = findInWindow<QQuickItem *>(window, "previewText");
        QVERIFY(text);
        const auto section = text->property("textDocument").value<QQuickTextDocument *>()->textDocument()->toPlainText();
        QVERIFY(section.contains("First stop") && !section.contains("Second stop"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!preview->property("visible").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point("Visit"));
        QTRY_COMPARE(notes.currentPath(), dir.filePath("Blue.md"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void opensReadingImagesAndConfirmsWebLinks() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Images.md");
        QImage image(80, 60, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(dir.filePath("a.png")));
        writeFile(path, "# Photos\n\n![[a.png]]\n\n![](a.png)\n\n[Example](ssh://example.org)\n\n"
                        "> [!note]- Expand\n> Hidden\n\n## Details\n\nEnd\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(path));
        auto *window = notes.window;
        window->setProperty("viewMode", "read");
        auto *body = findInWindow<QQuickItem *>(notes.pane(), "readText");
        QVERIFY(body);
        auto *quick = body->property("textDocument").value<QQuickTextDocument *>();
        auto *doc = quick->textDocument();
        const auto click = [&](const QString &text) {
            const int pos = doc->toPlainText().indexOf(text);
            QVERIFY(pos >= 0);
            QRectF box;
            QVERIFY(QMetaObject::invokeMethod(body, "positionToRectangle", Q_RETURN_ARG(QRectF, box), Q_ARG(int, pos)));
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              body->mapToScene(box.center() + QPointF(4, 0)).toPoint());
        };
        auto *box = findInWindow<QObject *>(notes.pane(), "readLightbox");
        QVERIFY(box);
        QTRY_COMPARE(doc->toPlainText().count(QChar::ObjectReplacementCharacter), 2);
        click(QString(QChar::ObjectReplacementCharacter));
        QTRY_VERIFY(box->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(box->property("index").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!box->property("visible").toBool());
        click("Example");
        auto *confirm = findInWindow<QObject *>(window, "externalLinkConfirmation");
        QVERIFY(confirm);
        QTRY_VERIFY(confirm->property("opened").toBool());
        // Web addresses open straight away; other schemes still ask.
        QCOMPARE(confirm->property("message").toString(), "ssh://example.org");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!confirm->property("visible").toBool());
        QVERIFY(!doc->toPlainText().contains("Hidden"));
        click("Expand");
        QTRY_VERIFY(doc->toPlainText().contains("Hidden"));
        MarkdownRenderer renderer;
        const int at = notes.editor()->property("text").toString().indexOf("## Details");
        QCOMPARE(renderer.anchorPosition(quick, "0-source-" + QString::number(at)), doc->toPlainText().indexOf("Details"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Lines set apart by one Return stay lines in the reading view and in
    // whatever leaves the app.
    void keepsSingleLineBreaks() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Lines.md");
        const QString text = "# Title\nOne\nTwo\n\n> [!tip] Pack\n> Coat\n> Hat\n\n```\na\nb\n```\n\n"
                             "|A|B|\n|---|---|\n|c|d|\n\n- x\n- y\n";
        writeFile(path, text.toUtf8());
        NoteIndex index;
        index.root = dir.path();
        index.update();
        MarkdownRenderer renderer;
        const auto html = renderer.renderNote(index, path, text).value("html").toString();
        QTextDocument read;
        read.setHtml(html);
        const auto lines = [](const QTextDocument &doc) {
            QStringList found;
            for (const QString &line : doc.toPlainText().split('\n'))
                if (!line.trimmed().isEmpty()) found << line.trimmed();
            return found;
        };
        for (const char *line : {"Title", "One", "Two", "Pack", "Coat", "Hat", "a", "b"})
            QVERIFY2(lines(read).contains(line), qPrintable(QString(line) + ": " + html));
        QVERIFY2(!QRegularExpression("Pack\\s*<br").match(html).hasMatch(), qPrintable(html));
        QTextDocument out;
        out.setMarkdown(withLineBreaks(text));
        QCOMPARE(withLineBreaks("One\r\nTwo\r\n"), QString("One  \nTwo\n"));
        for (const char *line : {"Title", "One", "Two", "a", "b", "A", "d", "x", "y"})
            QVERIFY2(lines(out).contains(line), qPrintable(QString(line) + ": " + out.toPlainText()));
        QVERIFY(out.toHtml().contains("<table"));
        QVERIFY(withLineBreaks(text).contains("```\na\nb\n```"));
    }

    void previewsLiveAndSidebarNotes() {
        QTemporaryDir dir;
        const auto page = dir.filePath("Home.md");
        const auto dest = dir.filePath("Lake.md");
        writeFile(page, "Go to [[Lake]] today.\n");
        writeFile(dest, "# Lake\n\nBoat trip\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(page));
        QTRY_COMPARE(notes.library->noteCount(), 2);
        auto *preview = findInWindow<QObject *>(notes.window, "hoverPreview");
        QVERIFY(preview);
        auto *source = notes.editor();
        QRectF box;
        QVERIFY(QMetaObject::invokeMethod(source, "positionToRectangle", Q_RETURN_ARG(QRectF, box), Q_ARG(int, 9)));
        QTest::mouseMove(notes.window, source->mapToScene(box.center() + QPointF(2, 0)).toPoint());
        QTRY_VERIFY(preview->property("opened").toBool());
        QCOMPARE(preview->property("path").toString(), dest);
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!preview->property("visible").toBool());
        auto *file = findInWindow<QQuickItem *>(notes.window, "fileRow:Lake.md");
        QVERIFY(file);
        QTest::mouseMove(notes.window, file->mapToScene(file->boundingRect().center()).toPoint());
        QTRY_VERIFY(preview->property("opened").toBool());
        QCOMPARE(preview->property("path").toString(), dest);
        auto *target = findInWindow<QQuickItem *>(notes.window, "previewText");
        QVERIFY(target);
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                          target->mapToScene(QPointF(16, 12)).toPoint());
        QTRY_COMPARE(notes.currentPath(), dest);
        notes.window->setProperty("inspectorVisible", true);
        QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "backlinkCard"));
        auto *card = findInWindow<QQuickItem *>(notes.window, "backlinkCard");
        QTRY_VERIFY(card->isVisible() && card->width() > 0 && card->height() > 0);
        QTest::mouseMove(notes.window, card->mapToScene(card->boundingRect().center()).toPoint());
        QTRY_VERIFY(preview->property("opened").toBool());
        QCOMPARE(preview->property("path").toString(), page);
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!preview->property("visible").toBool());
        QTest::keyClick(notes.window, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        auto *field = findInWindow<QQuickItem *>(notes.window, "searchViewField");
        QVERIFY(field);
        QTRY_VERIFY(field->hasActiveFocus());
        typeInto(notes.window, "today");
        QQuickItem *hit = nullptr;
        QTRY_VERIFY((hit = findInWindow<QQuickItem *>(notes.window, "searchMatch:Home.md:0")) && hit->width() > 0);
        QTest::mouseMove(notes.window, hit->mapToScene(hit->boundingRect().center()).toPoint());
        QTRY_VERIFY(preview->property("opened").toBool());
        QCOMPARE(preview->property("path").toString(), page);
        QCOMPARE(preview->property("position").toInt(), 15);
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!preview->property("visible").toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void pastesImagesAndRendersBothImageForms() {
        QTemporaryDir dir;
        const auto path = dir.filePath("Pictures.md");
        writeFile(path, "Hello\n");
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok && notes.open(path));
        QImage picture(80, 50, QImage::Format_ARGB32);
        picture.fill(Qt::green);
        QGuiApplication::clipboard()->setImage(picture);
        QTest::keyClick(notes.window, Qt::Key_V, Qt::ControlModifier);
        QGuiApplication::clipboard()->clear();
        const QDir folder(dir.filePath("attachments"));
        const auto files = folder.entryList({"*.png"}, QDir::Files);
        QCOMPARE(files.size(), 1);
        const auto embed = "![[" + files.first() + "]]";
        QVERIFY(notes.editor()->property("text").toString().contains(embed));
        QCOMPARE(QImage(folder.filePath(files.first())).size(), picture.size());
        QVERIFY(picture.save(dir.filePath("photo.png")));
        MarkdownRenderer renderer;
        const auto result = renderer.renderNote(notes.library->index(), path, embed + "\n\n![Local](photo.png)");
        QCOMPARE(result.value("images").toStringList().size(), 2);
        QVERIFY(result.value("html").toString().contains("Local"));
        QVERIFY(renderer.dropImage(dir.path(), "../escape", QUrl::fromLocalFile(dir.filePath("photo.png"))).isEmpty());
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(dir.filePath("photo.png"))});
        const auto point = notes.editor()->mapToScene(QPointF(3, 5));
        QDragEnterEvent enter(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(notes.window, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(notes.window, &drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(notes.editor()->property("text").toString().count("![["), 2);
        // A picture already in the vault is linked where it is, not copied.
        QVERIFY(notes.editor()->property("text").toString().contains("![[photo.png]]"));
        QCOMPARE(folder.entryList({"*.png"}, QDir::Files).size(), 1);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void switchesEditorModesWithoutTouchingTheSource() {
        QTemporaryDir directory;
        const auto path = directory.filePath("Modes.md");
        writeFile(path, "# Modes\n- [ ] Test\n> [!note] Info\n> Body\n"
                        "| A | B |\n| --- | ---: |\n| 1 | 2 |\n"
                        "```js\nconst foo = 1;\n```\n==mark== #tag\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(path));
        auto *editor = notes.editor();
        QVERIFY(editor);
        auto *pane = notes.pane();
        auto *model = findInWindow<BlockDecorations *>(pane, "blockDecorations");
        QVERIFY(model);
        editor->setProperty("cursorPosition", 4);
        const auto original = editor->property("text");
        const auto *doc = editor->property("textDocument").value<QQuickTextDocument *>()->textDocument();
        QTRY_VERIFY(model->rowCount() >= 9);
        const auto title = doc->firstBlock().layout()->formats().constLast().format;
        QVERIFY(title.intProperty(QTextFormat::FontPixelSize) > doc->defaultFont().pixelSize());
        QCOMPARE(pane->property("cursorLine").toInt(), 1);
        QCOMPARE(pane->property("cursorColumn").toInt(), 5);
        notes.window->setProperty("viewMode", "source");
        QTRY_COMPARE(model->rowCount(), 0);
        // Source is plain coloured Markdown: the heading's # shows and the
        // heading keeps the body size.
        QTRY_VERIFY(std::none_of(doc->firstBlock().layout()->formats().cbegin(),
                                 doc->firstBlock().layout()->formats().cend(), [](const auto &range) {
            return range.format.fontPointSize() == 1.0
                || range.format.intProperty(QTextFormat::FontPixelSize) > 0;
        }));
        notes.window->setProperty("viewMode", "read");
        QTRY_VERIFY(editor->property("readOnly").toBool());
        QTest::keyClick(notes.window, Qt::Key_B, Qt::ControlModifier);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QCOMPARE(editor->property("text"), original);
        notes.window->setProperty("viewMode", "live");
        QVERIFY(!editor->property("readOnly").toBool());
        QVERIFY(QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 2), Q_ARG(int, 7)));
        QTRY_COMPARE(pane->property("selectedWordCount").toInt(), 1);
        auto *bar = findInWindow<QQuickItem *>(pane, "selectionToolbar");
        QVERIFY(bar);
        QTRY_VERIFY(bar->isVisible());
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!bar->isVisible());
        QCOMPARE(editor->property("text"), original);
        QVERIFY(!workspaceOf(notes)->activeBackend()->modified());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Every item under root in the visual tree, Repeater delegates included.
    static QList<QQuickItem *> itemsUnder(QQuickItem *root) {
        QList<QQuickItem *> found;
        for (QQuickItem *child : root->childItems())
            found << child << itemsUnder(child);
        return found;
    }

    // Every Live rendering path (title, headings, spacing, tasks, bullets, a
    // callout, a quote, a table, code and a rule) is formatting and overlays
    // only: the bytes survive, block spacing never adds an undo step, and the
    // overlaid checkbox ticks its task.
    void rendersBlocksWithoutTouchingTheBytes() {
        QTemporaryDir directory;
        const QByteArray original =
            "# Title\n"
            "\n"
            "Intro with `code`, a [link](https://example.com), #tag and ==mark==.\n"
            "\n"
            "\n"
            "## Tasks\n"
            "\n"
            "- [ ] open\n"
            "- [x] done\n"
            "- bullet\n"
            "\n"
            "> [!warning] Careful\n"
            "> Body\n"
            "\n"
            "> plain quote\n"
            "\n"
            "| A | B |\n"
            "| --- | ---: |\n"
            "| 1 | 2 |\n"
            "\n"
            "```js\n"
            "const x = 1;\n"
            "```\n"
            "\n"
            "---\n"
            "\n"
            "End\n";
        const QString path = directory.filePath("Blocks.md");
        writeFile(path, original);
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(path));
        QQuickItem *editor = notes.editor();
        QVERIFY(editor);
        auto *model = findInWindow<BlockDecorations *>(notes.pane(), "blockDecorations");
        QVERIFY(model);
        QTextDocument *doc = editor->property("textDocument").value<QQuickTextDocument *>()->textDocument();
        const auto block = [doc](int number) { return doc->findBlockByNumber(number); };
        const auto kinds = [model] {
            QStringList found;
            for (int i = 0; i < model->rowCount(); ++i)
                found << model->data(model->index(i), Qt::UserRole + 1).toString();
            return found;
        };
        editor->setProperty("cursorPosition", doc->characterCount() - 1);

        // Overlays for each kind of block, and the callout's type and title.
        QTRY_VERIFY(kinds().contains("callout"));
        for (const char *kind : {"task", "bullet", "quote", "table", "well", "language", "rule"})
            QVERIFY2(kinds().contains(kind), kind);
        for (int i = 0; i < model->rowCount(); ++i) {
            if (model->data(model->index(i), Qt::UserRole + 1).toString() != "callout")
                continue;
            const QVariantMap detail = model->data(model->index(i), Qt::UserRole + 4).toMap();
            QCOMPARE(detail.value("type").toString(), QString("warning"));
            QCOMPARE(detail.value("title").toString(), QString("Careful"));
        }

        // The title outsizes an H2, which outsizes the body.
        const auto sizeOf = [&](int number) {
            return block(number).layout()->formats().constLast().format.intProperty(QTextFormat::FontPixelSize);
        };
        const int body = QFontInfo(doc->defaultFont()).pixelSize();
        QTRY_VERIFY(sizeOf(0) > sizeOf(5));
        QVERIFY(sizeOf(5) > body);

        // Spacing is block margins: a blank line is as tall as a written one,
        // and a heading gets room above.
        QTRY_VERIFY(block(1).blockFormat().bottomMargin() < 0);
        for (int blank : {1, 3, 4})
            QCOMPARE(block(blank).blockFormat().topMargin(), 0);
        QVERIFY(block(5).blockFormat().topMargin() > 0);
        QCOMPARE(doc->availableUndoSteps(), 0);

        // The checkbox over "- [ ] open" ticks it, and one undo takes it back.
        QQuickItem *box = nullptr;
        const auto boxes = itemsUnder(notes.pane());
        for (QQuickItem *candidate : boxes)
            if (candidate->objectName() != "taskCheckbox") continue;
            else if (!box || candidate->mapToScene({}).y() < box->mapToScene({}).y())
                box = candidate;
        QVERIFY(box);
        const QPointF centre = box->mapToScene(QPointF(box->width() / 2, box->height() / 2));
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
        QTRY_VERIFY(editor->property("text").toString().contains("- [x] open"));
        QMetaObject::invokeMethod(editor, "undo");
        QTRY_VERIFY(editor->property("text").toString().contains("- [ ] open"));

        // Typing a heading gives it heading spacing in the same undo step.
        const int endLine = doc->characterCount() - 1 - 4;
        const auto last = [&] { return doc->findBlock(endLine); };
        editor->setProperty("cursorPosition", endLine);
        typeInto(notes.window, "## ");
        QTRY_COMPARE(last().text(), QString("## End"));
        QTRY_VERIFY(last().blockFormat().topMargin() > 0);
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(last().text(), QString("End"));
        QTRY_COMPARE(last().blockFormat().topMargin(), 0.0);
        QVERIFY(doc->availableRedoSteps() > 0);
        // Redo brings the heading and its spacing back in one press.
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(last().text(), QString("## End"));
        QTRY_VERIFY(last().blockFormat().topMargin() > 0);
        QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(last().text(), QString("End"));

        // Source drops the spacing and the overlays; Live brings them back.
        notes.window->setProperty("viewMode", "source");
        QTRY_COMPARE(block(1).blockFormat().bottomMargin(), 0.0);
        QTRY_COMPARE(model->rowCount(), 0);
        notes.window->setProperty("viewMode", "live");
        QTRY_VERIFY(block(1).blockFormat().bottomMargin() < 0);

        // Walk the caret through every block, then save: the same bytes.
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
            editor->setProperty("cursorPosition", b.position());
            editor->setProperty("cursorPosition", b.position() + b.length() - 1);
        }
        QTest::keyClick(notes.window, Qt::Key_S, Qt::ControlModifier);
        QTRY_COMPARE(readFile(path), original);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // The selection toolbar shows over a settled selection and its B makes
    // the selection bold.
    void selectionToolbarMakesTheSelectionBold() {
        QTemporaryDir directory;
        const QString path = directory.filePath("Bold.md");
        writeFile(path, "Make this bold\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(path));
        QQuickItem *editor = notes.editor();
        QVERIFY(editor);
        QVERIFY(QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 10), Q_ARG(int, 14)));
        auto *bar = findInWindow<QQuickItem *>(notes.pane(), "selectionToolbar");
        QVERIFY(bar);
        QTRY_VERIFY(bar->isVisible());
        QQuickItem *bold = nullptr;
        const auto buttons = itemsUnder(bar);
        for (QQuickItem *button : buttons)
            if (button->property("iconName").toString() == "bold")
                bold = button;
        QVERIFY(bold);
        const QPointF centre = bold->mapToScene(QPointF(bold->width() / 2, bold->height() / 2));
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
        QTRY_COMPARE(editor->property("text").toString(), QString("Make this **bold**\n"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Live preview hides markers by formatting alone: whatever the caret
    // shows or hides, the saved file keeps every byte it had.
    void keepsTheFileBytesThroughLivePreview() {
        QTemporaryDir directory;
        const QByteArray original =
            "# Heading with **bold**\n"
            "\n"
            "Some *italic*, _under_, ~~gone~~, `code` and [a link](https://example.com/a_(b)).\n"
            "A [[Wiki Note]] and [[Wiki Note|an alias]], \xc2\xa0non-breaking\xc2\xa0spaces,\n"
            "a line\xe2\x80\xa8separator, tabs\tand trailing spaces   \n"
            "- [ ] open task\n"
            "- [x] done task\n"
            "> quoted **text**\n"
            "```js\n"
            "const x = `*not*`;\n"
            "```\n"
            "\xc3\x86\xc3\x98\xc3\x85 \xf0\x9f\x93\x9d\n";
        const QString path = directory.filePath("Preview.md");
        writeFile(path, original);
        writeFile(directory.filePath("Wiki Note.md"), "# Wiki Note\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QQuickWindow *window = notes.window;
        QVERIFY(notes.open(path));
        QQuickItem *editor = notes.editor();
        QVERIFY(editor);
        QTextDocument *document = editor->property("textDocument").value<QQuickTextDocument *>()->textDocument();
        const auto hiddenIn = [document](int blockNumber) {
            int hidden = 0;
            for (const auto &range : document->findBlockByNumber(blockNumber).layout()->formats())
                if (range.format.fontPointSize() == 1.0)
                    hidden += range.length;
            return hidden;
        };

        // The heading's "# " and its "**" hide away from the caret and show on it.
        editor->setProperty("cursorPosition", document->findBlockByNumber(2).position());
        QTRY_COMPARE(hiddenIn(0), 2 + 4);
        QVERIFY(hiddenIn(2) > 0);
        // On the heading's line its "#" shows; the bold's markers wait for
        // the caret to reach the bold itself.
        editor->setProperty("cursorPosition", 1);
        QTRY_COMPARE(hiddenIn(0), 4);
        editor->setProperty("cursorPosition", 18);
        QTRY_COMPARE(hiddenIn(0), 2); // The heading prefix hangs in the gutter.

        // Walk the caret over every line, then save.
        for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
            editor->setProperty("cursorPosition", block.position());
            editor->setProperty("cursorPosition", block.position() + block.length() - 1);
        }
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(!workspaceOf(notes)->activeBackend()->modified());
        QCOMPARE(readFile(path), original);

        // An edit and its undo leave the same bytes too.
        editor->setProperty("cursorPosition", 3);
        typeInto(window, "x");
        QMetaObject::invokeMethod(editor, "undo");
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        QTRY_COMPARE(readFile(path), original);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // The sidebar, its sections, the inspector and typewriter scrolling come
    // back as they were left; focus mode never does.
    void remembersTheWindowLayout() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Note.md"), "# Note\n");
        const auto cleanup = qScopeGuard([] { QSettings().remove("ui"); });
        {
            NotesWindow notes(directory.path());
            QVERIFY(notes.ok);
            notes.keepUiState = true;
            auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
            QVERIFY(sidebar);
            QCOMPARE(notes.window->property("sidebarVisible").toBool(), true);
            QCOMPARE(notes.window->property("inspectorVisible").toBool(), false);
            QCOMPARE(sidebar->property("foldersOpen").toBool(), true);
            QTest::keyClick(notes.window, Qt::Key_I, Qt::ControlModifier | Qt::ShiftModifier);
            QTRY_VERIFY(notes.window->property("inspectorVisible").toBool());
            QTest::keyClick(notes.window, Qt::Key_Backslash, Qt::ControlModifier);
            QTRY_VERIFY(!notes.window->property("sidebarVisible").toBool());
            sidebar->setProperty("foldersOpen", false);
            sidebar->setProperty("tagsOpen", false);
            notes.window->setProperty("typewriterMode", true);
            notes.window->setProperty("focusMode", true);
        }
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        QVERIFY(sidebar);
        QCOMPARE(notes.window->property("sidebarVisible").toBool(), false);
        QCOMPARE(notes.window->property("inspectorVisible").toBool(), true);
        QCOMPARE(notes.window->property("typewriterMode").toBool(), true);
        QCOMPARE(notes.window->property("focusMode").toBool(), false);
        QCOMPARE(sidebar->property("foldersOpen").toBool(), false);
        QCOMPARE(sidebar->property("tagsOpen").toBool(), false);
        QCOMPARE(sidebar->property("pinnedOpen").toBool(), true);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void danishCatalogTranslatesEveryString() {
        // Danish ships complete: every string in en.json has its translation.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        const QJsonObject danish = readCatalog(folder + "/da.json");
        QStringList missing;
        for (const QString &key : english.keys())
            if (!danish.contains(key))
                missing << key;
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join('\n')));
    }

    void workspaceScreenshot() {
        if (qEnvironmentVariableIsEmpty("CORVUS_SCREENSHOT")) QSKIP("Optional visual review capture");
        QTemporaryDir directory;
        writeFile(directory.filePath("Welcome.md"), "# Your notes, together\n\nA calm place to write, plan, and keep ideas.\n\n## Today\n\n- [ ] Capture an idea\n- [ ] Plan the next step\n\nUse **bold**, *italic*, and `code` as you write.\n");
        QDir(directory.path()).mkdir("Projects");
        writeFile(directory.filePath("Projects/Ideas.md"), "# Ideas\n");
        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine,QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window=qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        auto *workspace=qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(directory.path()));
        workspace->toggleFolder(directory.filePath("Projects"));
        workspace->openFile(QUrl::fromLocalFile(directory.filePath("Welcome.md")));
        workspace->openFile(QUrl::fromLocalFile(directory.filePath("Projects/Ideas.md")));
        workspace->setActiveIndex(1);
        window->resize(1280,820); window->show();
        QTest::qWait(400);
        QVERIFY(window->grabWindow().save(qEnvironmentVariable("CORVUS_SCREENSHOT")));
        QSettings().remove("workspace/folder");
    }

    void movingANoteRetainsItsDraftAndAutoSavesToTheNewPath() {
        QTemporaryDir directory;
        QDir(directory.path()).mkdir("Projects");
        const QString oldPath=directory.filePath("note.md");
        const QString newPath=directory.filePath("Projects/note.md");
        writeFile(oldPath,"original");
        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.open(QUrl::fromLocalFile(oldPath));
        backend.holdAutoSave(true);
        backend.replaceRange(0,8,"edited draft");
        QVERIFY(backend.editorTextChanged());
        QVERIFY(backend.modified());
        auto *workspace=qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(directory.path()));
        QVERIFY(workspace->moveFile(oldPath,directory.filePath("Projects")));
        QVERIFY(!QFileInfo::exists(oldPath));
        QCOMPARE(backend.fileUrl(),QUrl::fromLocalFile(newPath));
        QCOMPARE(editor->property("text").toString(),QString("edited draft"));
        QVERIFY(backend.modified());
        QCOMPARE(readFile(newPath),QByteArray("original"));
        backend.holdAutoSave(false);
        QTRY_COMPARE(readFile(newPath),QByteArray("edited draft"));
        QVERIFY(!QFileInfo::exists(oldPath));
        QVERIFY(workspace->moveFile(newPath,directory.path()));
        QCOMPARE(backend.fileUrl(),QUrl::fromLocalFile(oldPath));
        QSettings().remove("workspace/folder");
    }

    void movingANoteNeverOverwritesOrEscapesTheWorkspace() {
        QTemporaryDir directory;
        QTemporaryDir outside;
        QDir(directory.path()).mkdir("Projects");
        const QString original=directory.filePath("note.md");
        const QString existing=directory.filePath("Projects/note.md");
        writeFile(original,"source"); writeFile(existing,"keep this");
        Backend backend;
        auto *workspace=qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(directory.path()));
        QVERIFY(!workspace->moveFile(original,directory.filePath("Projects")));
        QCOMPARE(readFile(original),QByteArray("source"));
        QCOMPARE(readFile(existing),QByteArray("keep this"));
        QVERIFY(!workspace->moveFile(original,outside.path()));
        QVERIFY(QFile::link(outside.path(),directory.filePath("outside")));
        QVERIFY(!workspace->moveFile(original,directory.filePath("outside")));
        const QString external=outside.filePath("external.md"); writeFile(external,"outside");
        QVERIFY(!workspace->moveFile(external,directory.path()));
        QVERIFY(workspace->moveFile(original,directory.path()));
        QSettings().remove("workspace/folder");
    }

    void sidebarTabsFilterAndRenameInPlace() {
        QTemporaryDir directory;
        QVERIFY(QDir(directory.path()).mkdir("Projects"));
        const QString original = directory.filePath("Alpha.md");
        writeFile(original, "# Alpha\n\n#project\n");
        writeFile(directory.filePath("Projects/Next.md"), "Next step\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QTRY_COMPARE(notes.library->noteCount(), 2);
        QVERIFY(notes.open(original));
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        QVERIFY(sidebar);
        auto selectTab = [&](const QString &id) {
            auto *tab = findInWindow<QQuickItem *>(notes.window, "rail" + id.left(1).toUpper() + id.mid(1));
            if (!tab || !tab->isVisible()) return false;
            QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                              tab->mapToScene(tab->boundingRect().center()).toPoint());
            return sidebar->property("view").toString() == id;
        };
        QVERIFY(selectTab("tags"));
        QVERIFY(QMetaObject::invokeMethod(sidebar, "showTag", Q_ARG(QVariant, QString("project"))));
        QTRY_COMPARE(notes.library->noteList()->count(), 1);
        QCOMPARE(sidebar->property("view").toString(), QString("files"));
        QVERIFY(selectTab("search"));
        auto *field = findInWindow<QQuickItem *>(sidebar, "searchViewField");
        QVERIFY(field && field->hasActiveFocus());
        field->setProperty("text", "Next");
        auto *vaultIndex = qvariant_cast<VaultIndex *>(notes.engine.rootContext()->contextProperty("vault"));
        QVERIFY(vaultIndex);
        QTRY_COMPARE(vaultIndex->searchResults()->count(), 1);
        notes.library->setPinned(original, true);
        QVERIFY(selectTab("bookmarks"));
        QTRY_COMPARE(notes.library->pinned()->count(), 1);
        QVERIFY(selectTab("files"));
        QVERIFY(QMetaObject::invokeMethod(sidebar, "revealFolder", Q_ARG(QVariant, QString("Projects"))));
        QTRY_VERIFY(findInWindow<QQuickItem *>(sidebar, "fileRow:Next.md"));
        auto *row = findInWindow<QQuickItem *>(sidebar, "fileRow:Alpha.md");
        QVERIFY(row && row->property("current").toBool());
        notes.editor()->forceActiveFocus();
        QTest::keyClick(notes.window, Qt::Key_F2);
        QTRY_VERIFY(row->property("renaming").toBool());
        auto *rename = findInWindow<QQuickItem *>(row, "renameField");
        QVERIFY(rename && rename->hasActiveFocus());
        rename->setProperty("text", "Beta");
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!row->property("renaming").toBool());
        QVERIFY(QFile::exists(original));
        QTest::keyClick(notes.window, Qt::Key_F2);
        QTRY_VERIFY(rename->hasActiveFocus());
        rename->setProperty("text", "Beta");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_VERIFY(QFile::exists(directory.filePath("Beta.md")));
        QVERIFY(!QFile::exists(original));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W2-A: the right panel's Links tab shows a backlink's line as clean
    // text with the link marked, and clicking the card opens the note there.
    void rightPanelLinksTabShowsBacklinkContextAndOpensIt() {
        QTemporaryDir directory;
        const QString roadmap = directory.filePath("Roadmap.md");
        const QString daily = directory.filePath("Daily.md");
        const QString dailyText = "# Daily\n\n- Met about the **[[Roadmap]]** today.\n";
        writeFile(roadmap, "# Roadmap\n\nThe plan.\n");
        writeFile(daily, dailyText.toUtf8());
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QTRY_COMPARE(notes.library->noteCount(), 2);
        QVERIFY(notes.open(roadmap));
        auto *panel = findInWindow<QQuickItem *>(notes.window, "inspector");
        QVERIFY(panel);
        if (!panel->isVisible())
            QTest::keyClick(notes.window, Qt::Key_B, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(panel->isVisible());
        panel->setProperty("tab", "links");
        QQuickItem *card = nullptr;
        QTRY_VERIFY((card = findInWindow<QQuickItem *>(panel, "backlinkCard")));
        QCOMPARE(card->property("title").toString(), QString("Daily"));
        auto *context = findInWindow<QQuickItem *>(card, "linkCardContext");
        QVERIFY(context);
        const QString html = context->property("text").toString();
        QVERIFY2(html.startsWith("Met about the <font color="), qPrintable(html));
        QVERIFY2(html.contains(">Roadmap</font> today."), qPrintable(html));
        QVERIFY(!html.contains("**") && !html.contains("[[") && !html.startsWith("-"));
        auto *section = findInWindow<QQuickItem *>(panel, "linkedFromSection");
        QCOMPARE(findInWindow<QQuickItem *>(section, "sectionCount")->property("text").toString(), QString("1"));

        QTRY_COMPARE(notes.window->property("panelReveal").toReal(), 1.0);   // done sliding in
        const QPointF centre = card->mapToScene(QPointF(card->width() / 2, card->height() / 2));
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
        QTRY_COMPARE(notes.currentPath(), daily);
        QTRY_COMPARE(notes.editor()->property("cursorPosition").toInt(), int(dailyText.indexOf("[[Roadmap]]")));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W2-A: Link on an unlinked mention writes the [[link]] into the other
    // note (atomically when it is closed, through its editor when it is open),
    // and the returned edit undoes it.
    void rightPanelLinksAnUnlinkedMention() {
        QTemporaryDir directory;
        const QString roadmap = directory.filePath("Roadmap.md");
        const QString plans = directory.filePath("Plans.md");
        writeFile(roadmap, "# Roadmap\n\nThe plan.\n");
        writeFile(plans, "# Plans\n\nThe roadmap needs work.\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QTRY_COMPARE(notes.library->noteCount(), 2);
        QVERIFY(notes.open(roadmap));
        auto *index = qvariant_cast<VaultIndex *>(notes.engine.rootContext()->contextProperty("vault"));
        auto *panel = findInWindow<QQuickItem *>(notes.window, "inspector");
        QVERIFY(index && panel);
        QVERIFY(!index->unlinkedEnabled());
        notes.window->setProperty("inspectorVisible", true);
        panel->setProperty("tab", "links");
        QTRY_VERIFY(index->unlinkedEnabled());
        QQuickItem *card = nullptr;
        QTRY_VERIFY((card = findInWindow<QQuickItem *>(panel, "mentionCard")));
        auto *link = findInWindow<QQuickItem *>(card, "linkMentionButton");
        QVERIFY(link && link->isVisible());
        QVERIFY(QMetaObject::invokeMethod(link, "clicked"));
        QTRY_COMPARE(readFile(plans), QByteArray("# Plans\n\nThe [[Roadmap|roadmap]] needs work.\n"));
        // Linked now, the note moves from the mentions to LINKED FROM.
        QTRY_VERIFY(findInWindow<QQuickItem *>(panel, "backlinkCard"));
        QTRY_COMPARE(index->unlinked()->count(), 0);

        // Undo: the edit hands back what to put where.
        const int position = QString("# Plans\n\nThe ").size();
        QVariantMap back = notes.library->replaceInNote(plans, position, "[[Roadmap|roadmap]]", "roadmap");
        QVERIFY(back.value("ok").toBool());
        QCOMPARE(readFile(plans), QByteArray("# Plans\n\nThe roadmap needs work.\n"));
        // A stale edit is refused rather than written over the file.
        QVERIFY(!notes.library->replaceInNote(plans, position, "[[Roadmap|roadmap]]", "roadmap").value("ok").toBool());

        // Open in a tab, the editor takes the edit (and its undo) instead.
        QTRY_COMPARE(index->unlinked()->count(), 1);
        auto *workspace = qobject_cast<Workspace *>(notes.backend.workspace());
        workspace->newTab(QUrl::fromLocalFile(plans));
        QTRY_COMPARE(notes.currentPath(), plans);
        QVariantMap edit = notes.library->linkMention(plans, position, 7, "Roadmap");
        QVERIFY(edit.value("ok").toBool());
        QVERIFY(edit.value("inTab").toBool());
        QCOMPARE(notes.editor()->property("text").toString(), QString("# Plans\n\nThe [[Roadmap|roadmap]] needs work.\n"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W2-A: the Outline tab leaves out the title, marks the heading holding
    // the caret as it moves, jumps on click and folds sections.
    void rightPanelOutlineFollowsTheCaret() {
        QTemporaryDir directory;
        const QString path = directory.filePath("Plan.md");
        const QString text = "# Plan\n\n## One\n\nfirst\n\n### Deep\n\nunder\n\n## Two\n\nsecond\n";
        writeFile(path, text.toUtf8());
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(path));
        auto *panel = findInWindow<QQuickItem *>(notes.window, "inspector");
        QVERIFY(panel);
        notes.window->setProperty("inspectorVisible", true);
        panel->setProperty("tab", "outline");
        QTRY_COMPARE(panel->property("outlineRows").toList().size(), 3);
        QCOMPARE(panel->property("outlineRows").toList().first().toMap().value("title").toString(), QString("One"));

        notes.editor()->setProperty("cursorPosition", text.indexOf("second"));
        QTRY_COMPARE(panel->property("currentHeading").toInt(), 2);
        notes.editor()->setProperty("cursorPosition", text.indexOf("under"));
        QTRY_COMPARE(panel->property("currentHeading").toInt(), 1);
        notes.editor()->setProperty("cursorPosition", text.indexOf("first"));
        QTRY_COMPARE(panel->property("currentHeading").toInt(), 0);
        auto *row = findInWindow<QQuickItem *>(panel, "outlineRow");
        QVERIFY(row);
        QCOMPARE(row->property("title").toString(), QString("One"));
        QTRY_VERIFY(findInWindow<QQuickItem *>(row, "outlineCurrentEdge")->isVisible());

        // Clicking a row moves the caret to its heading; folding One hides Deep.
        notes.editor()->setProperty("cursorPosition", text.indexOf("second"));
        QTRY_COMPARE(panel->property("currentHeading").toInt(), 2);
        QTRY_VERIFY(row->y() > 0); // laid out below the HEADINGS label
        QTRY_COMPARE(notes.window->property("panelReveal").toReal(), 1.0);
        const QPointF centre = row->mapToScene(QPointF(row->width() / 2, row->height() / 2));
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
        QTRY_COMPARE(notes.editor()->property("cursorPosition").toInt(), int(text.indexOf("## One")));
        QVERIFY(QMetaObject::invokeMethod(panel, "setAllFolded", Q_ARG(QVariant, true)));
        QTRY_COMPARE(panel->property("visibleOutline").toList().size(), 2);
        QVERIFY(QMetaObject::invokeMethod(panel, "setAllFolded", Q_ARG(QVariant, false)));
        QTRY_COMPARE(panel->property("visibleOutline").toList().size(), 3);
        QTRY_COMPARE(panel->property("currentHeading").toInt(), 0);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W2-A: the Info tab shows a long path on one line cut in the middle
    // (never wrapped mid-word), the full path as its tooltip, and the tasks.
    void rightPanelInfoShowsThePathElided() {
        QTemporaryDir directory;
        const QString folder = "Projects/A folder with a rather long name/Another folder deeper still";
        QVERIFY(QDir(directory.path()).mkpath(folder));
        const QString path = directory.filePath(folder + "/Roadmap for the year.md");
        writeFile(path, "# Roadmap\n\n- [x] one\n- [ ] two\n- [X] three\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(path));
        auto *panel = findInWindow<QQuickItem *>(notes.window, "inspector");
        QVERIFY(panel);
        notes.window->setProperty("inspectorVisible", true);
        panel->setProperty("tab", "info");
        auto *pathRow = findInWindow<QQuickItem *>(panel, "infoPath");
        QVERIFY(pathRow);
        auto *value = findInWindow<QQuickItem *>(pathRow, "infoValue");
        QVERIFY(value);
        QTRY_VERIFY(value->isVisible() && value->width() > 0);
        QCOMPARE(value->property("text").toString(), folder + "/Roadmap for the year.md");
        QCOMPARE(value->property("elide").toInt(), int(Qt::ElideMiddle));
        QCOMPARE(value->property("lineCount").toInt(), 1);
        QVERIFY(value->property("truncated").toBool());
        QCOMPARE(pathRow->property("tip").toString(), path);
        auto *tasks = findInWindow<QQuickItem *>(panel, "infoTasks");
        QTRY_COMPARE(tasks->property("value").toString(), QString("2 of 3 done"));
        // W2-B's property editor opens from here.
        QVERIFY(findInWindow<QQuickItem *>(panel, "addPropertyButton")->isVisible());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // W2-D: the sidebar's Search view lists the vault search grouped by note,
    // marks the hits, takes operators, opens at the match and shows parse errors.
    void searchViewGroupsResultsAndOpensAtTheMatch() {
        QTemporaryDir directory;
        QVERIFY(QDir(directory.path()).mkdir("Projects"));
        const QString alpha = directory.filePath("Alpha.md");
        const QString beta = directory.filePath("Projects/Beta.md");
        const QString alphaText = "# Alpha\n\nThe launch plan is ready.\nAnother launch line.\n\n#project\n";
        writeFile(alpha, alphaText.toUtf8());
        writeFile(beta, "# Beta\n\nWe launch soon.\n\n#archive\n");
        writeFile(directory.filePath("Gamma.md"), "# Gamma\n\nNothing here.\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QTRY_COMPARE(notes.library->noteCount(), 3);
        QVERIFY(notes.open(directory.filePath("Gamma.md")));
        auto *index = qvariant_cast<VaultIndex *>(notes.engine.rootContext()->contextProperty("vault"));
        QVERIFY(index);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        QVERIFY(sidebar);

        // Ctrl+Shift+F opens the Search view with its field focused.
        QTest::keyClick(notes.window, Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(sidebar->property("view").toString(), QString("search"));
        auto *view = findInWindow<QQuickItem *>(sidebar, "searchView");
        QVERIFY(view);
        QQuickItem *field = nullptr;
        QTRY_VERIFY((field = findInWindow<QQuickItem *>(view, "searchViewField")) && field->hasActiveFocus());
        QVERIFY(findInWindow<QQuickItem *>(view, "searchHint")->isVisible());

        // Typing lists the notes, the one with more hits first, each hit marked.
        typeInto(notes.window, "launch");
        QTRY_COMPARE(view->property("groups").toList().size(), 2);
        QTRY_VERIFY(findInWindow<QQuickItem *>(view, "searchGroup:Alpha.md"));
        QVERIFY(findInWindow<QQuickItem *>(view, "searchGroup:Projects/Beta.md"));
        auto *firstHit = findInWindow<QQuickItem *>(view, "searchMatch:Alpha.md:0");
        QVERIFY(firstHit);
        auto *context = findInWindow<QQuickItem *>(firstHit, "searchContext");
        QVERIFY(context);
        const QString html = context->property("text").toString();
        QVERIFY2(html.contains("font-weight:600\">launch</span>"), qPrintable(html));
        QVERIFY(html.contains("The "));
        auto *totals = findInWindow<QQuickItem *>(view, "searchTotals");
        QTRY_COMPARE(totals->property("text").toString(), QString("3 matches in 2 notes"));

        // Operators reach the index: a tag, and a negation.
        field->setProperty("text", "launch tag:#project");
        QTRY_COMPARE(index->searchQuery(), QString("launch tag:#project"));
        QTRY_COMPARE(view->property("groups").toList().size(), 1);
        QCOMPARE(view->property("groups").toList().first().toMap().value("path").toString(), alpha);
        field->setProperty("text", "launch -archive");
        QTRY_COMPARE(index->searchQuery(), QString("launch -archive"));
        QTRY_COMPARE(view->property("groups").toList().size(), 1);
        QCOMPARE(view->property("groups").toList().first().toMap().value("path").toString(), alpha);

        // ↓↓ walks to the first hit and ↩ opens the note with it selected.
        field->setProperty("text", "launch");
        QTRY_COMPARE(view->property("groups").toList().size(), 2);
        QTRY_VERIFY(view->property("settled").toBool());
        QTest::keyClick(notes.window, Qt::Key_Down);
        QTest::keyClick(notes.window, Qt::Key_Down);
        QCOMPARE(view->property("cursor").toInt(), 1);
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(notes.currentPath(), alpha);
        QTRY_VERIFY(notes.editor() && notes.editor()->property("selectedText").toString() == "launch");
        QCOMPARE(notes.editor()->property("selectionStart").toInt(), int(alphaText.indexOf("launch")));

        // Ctrl+↩ on Beta's hit opens it in a tab of its own.
        auto *workspace = qobject_cast<Workspace *>(notes.backend.workspace());
        const int tabs = workspace->rowCount();
        QVERIFY(QMetaObject::invokeMethod(sidebar, "focusSearch"));
        QTRY_VERIFY(field->hasActiveFocus());
        for (int i = 0; i < 5; ++i) QTest::keyClick(notes.window, Qt::Key_Down);
        QCOMPARE(view->property("cursor").toInt(), 4);
        QTest::keyClick(notes.window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(notes.currentPath(), beta);
        QCOMPARE(workspace->rowCount(), tabs + 1);

        // A query that doesn't parse says why under the field.
        QVERIFY(QMetaObject::invokeMethod(sidebar, "focusSearch"));
        field->setProperty("text", "line:(launch");
        QTRY_VERIFY(!index->searchError().isEmpty());
        auto *error = findInWindow<QQuickItem *>(view, "searchError");
        QVERIFY(error);
        QTRY_VERIFY(error->isVisible());
        QCOMPARE(error->property("text").toString(), index->searchError());

        // Nothing found: the empty state offers the file-name search.
        field->setProperty("text", "zebra");
        QTRY_VERIFY(findInWindow<QQuickItem *>(view, "searchEmpty")->isVisible());

        // The operator list puts an operator at the caret.
        field->setProperty("text", "launch");
        field->setProperty("cursorPosition", 6);
        auto *help = findInWindow<QQuickItem *>(view, "searchOperatorsButton");
        QVERIFY(help);
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                          help->mapToScene(help->boundingRect().center()).toPoint());
        QQuickItem *tagOperator = nullptr;
        QTRY_VERIFY((tagOperator = findInWindow<QQuickItem *>(notes.window, "searchOperator:tag:#"))
                    && tagOperator->isVisible());
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                          tagOperator->mapToScene(tagOperator->boundingRect().center()).toPoint());
        QTRY_COMPARE(field->property("text").toString(), QString("launch tag:#"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // The open note is marked in one place only: the tree, never Recent or
    // Bookmarks as well (redesign spec §5.5).
    void sidebarMarksOneCurrentNote() {
        QTemporaryDir directory;
        QVERIFY(QDir(directory.path()).mkdir("Deep"));
        QVERIFY(QDir(directory.path()).mkpath("Deep/Er/Est"));
        writeFile(directory.filePath("Alpha.md"), "# Alpha\n");
        writeFile(directory.filePath("Beta.md"), "# Beta\n");
        writeFile(directory.filePath("Deep/Er/Est/Gamma.md"), "# Gamma\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QTRY_COMPARE(notes.library->noteCount(), 3);
        QVERIFY(notes.open(directory.filePath("Beta.md")));
        QVERIFY(notes.open(directory.filePath("Alpha.md")));
        notes.library->setPinned(directory.filePath("Alpha.md"), true);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        QVERIFY(sidebar);
        QVERIFY(QMetaObject::invokeMethod(sidebar, "revealFolder", Q_ARG(QVariant, QString("Deep/Er/Est"))));
        QTRY_VERIFY(findInWindow<QQuickItem *>(sidebar, "fileRow:Gamma.md"));
        const auto currentRows = [sidebar] {
            int marked = 0;
            std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
                if (!item->isVisible()) return;
                if (item->property("current").toBool() && item->property("label").isValid()) ++marked;
                for (auto *child : item->childItems()) walk(child);
            };
            walk(sidebar);
            return marked;
        };
        // Recent lists Beta, Bookmarks lists Alpha, and only the tree marks Alpha.
        QTRY_VERIFY(notes.library->recent()->count() >= 2 && notes.library->pinned()->count() == 1);
        QTest::qWait(50);
        QCOMPARE(currentRows(), 1);
        auto *alpha = findInWindow<QQuickItem *>(sidebar, "fileRow:Alpha.md");
        QVERIFY(alpha && alpha->property("current").toBool());
        // Deep folders indent 16 px a level with a guide at each.
        auto *gamma = findInWindow<QQuickItem *>(sidebar, "fileRow:Gamma.md");
        QCOMPARE(gamma->property("depth").toInt(), 3);
        QVERIFY(gamma->property("indentGuides").toBool());
        QVERIFY(notes.open(directory.filePath("Deep/Er/Est/Gamma.md")));
        QTRY_VERIFY(gamma->property("current").toBool());
        QCOMPARE(currentRows(), 1);
        // The Bookmarks view is the one place a bookmark is marked, and only
        // while it is the note that's open.
        auto *tab = findInWindow<QQuickItem *>(notes.window, "railBookmarks");
        QVERIFY(tab);
        QTest::mouseClick(notes.window, Qt::LeftButton, Qt::NoModifier,
                          tab->mapToScene(tab->boundingRect().center()).toPoint());
        QTRY_COMPARE(sidebar->property("view").toString(), QString("bookmarks"));
        QCOMPARE(currentRows(), 0);
        QVERIFY(notes.open(directory.filePath("Alpha.md")));
        QTRY_COMPARE(currentRows(), 1);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // An empty notes folder says so in Files and counts no notes; with no
    // folder at all only the vault header shows (redesign spec §5.4).
    void sidebarShowsEmptyVaultStates() {
        QTemporaryDir directory;
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        QVERIFY(sidebar);
        auto *empty = findInWindow<QQuickItem *>(sidebar, "emptyVaultLabel");
        auto *count = findInWindow<QQuickItem *>(sidebar, "noteCountLabel");
        auto *tab = findInWindow<QQuickItem *>(notes.window, "railFiles");
        QVERIFY(empty && count && tab);
        QTRY_VERIFY(empty->isVisible());
        QCOMPARE(count->property("text").toString(), QString("0 notes"));
        QVERIFY(tab->isVisible());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void sidebarShowsOnlyTheVaultHeaderWithoutAFolder() {
        QTemporaryDir directory;
        NotesWindow notes(directory.filePath("missing"));
        QVERIFY(notes.ok);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        QVERIFY(sidebar);
        auto *tab = findInWindow<QQuickItem *>(sidebar, "sidebarTab:files");
        auto *count = findInWindow<QQuickItem *>(sidebar, "noteCountLabel");
        auto *vault = findInWindow<QQuickItem *>(sidebar, "rootFolderButton");
        QVERIFY(tab && count && vault);
        QVERIFY(!tab->isVisible());
        QVERIFY(!count->isVisible());
        QVERIFY(vault->isVisible());
        auto *name = findInWindow<QQuickItem *>(sidebar, "vaultName");
        QVERIFY(name);
        QCOMPARE(name->property("text").toString(), QString("No vault"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // A wave 2 view mounts in place of the built-in one while its tab is open.
    void sidebarMountsAViewForItsTab() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Alpha.md"), "# Alpha\n");
        writeFile(directory.filePath("SearchView.qml"),
                  "import QtQuick\nItem { objectName: \"mountedSearch\"; property var library; property var sidebar }\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        QVERIFY(sidebar);
        sidebar->setProperty("searchViewSource", QUrl::fromLocalFile(directory.filePath("SearchView.qml")));
        QVERIFY(QMetaObject::invokeMethod(sidebar, "activate", Q_ARG(QVariant, QString("search"))));
        QQuickItem *mounted = nullptr;
        QTRY_VERIFY((mounted = findInWindow<QQuickItem *>(sidebar, "mountedSearch")));
        QCOMPARE(qvariant_cast<QObject *>(mounted->property("library")), notes.library);
        QCOMPARE(qvariant_cast<QObject *>(mounted->property("sidebar")), sidebar);
        QVERIFY(QMetaObject::invokeMethod(sidebar, "activate", Q_ARG(QVariant, QString("files"))));
        QTRY_VERIFY(!findInWindow<QQuickItem *>(sidebar, "mountedSearch"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void draggingANoteIntoAFolderMovesItOnDisk() {
        QTemporaryDir directory;
        QDir(directory.path()).mkdir("Projects");
        const QString original=directory.filePath("note.md");
        const QString moved=directory.filePath("Projects/note.md");
        writeFile(original,"a note");
        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine,QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window=qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        auto *workspace=qobject_cast<Workspace *>(backend.workspace());
        workspace->setFolder(QUrl::fromLocalFile(directory.path()));
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(100);
        auto *source=findInWindow<QQuickItem *>(window,"fileRow:note.md");
        auto *target=findInWindow<QQuickItem *>(window,"fileRow:Projects");
        QVERIFY(source && target);
        const QPoint start=source->mapToScene(QPointF(source->width()/2,source->height()/2)).toPoint();
        const QPoint end=target->mapToScene(QPointF(target->width()/2,target->height()/2)).toPoint();
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,start);
        QTest::mouseMove(window,start+QPoint(30,0),50);
        QTest::mouseMove(window,start+QPoint(40,0),50);
        QTest::mouseMove(window,end,100);
        QTest::qWait(100);
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,end);
        QTRY_VERIFY(QFileInfo::exists(moved));
        QVERIFY(!QFileInfo::exists(original));
        QTest::qWait(150);
        source=findInWindow<QQuickItem *>(window,"fileRow:note.md");
        target=findInWindow<QQuickItem *>(window,"rootFolderButton");
        QVERIFY(source && target);
        const QPoint nested=source->mapToScene(QPointF(source->width()/2,source->height()/2)).toPoint();
        const QPoint root=target->mapToScene(QPointF(target->width()/2,target->height()/2)).toPoint();
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,nested);
        QTest::mouseMove(window,nested+QPoint(30,0),50);
        QTest::mouseMove(window,nested+QPoint(40,0),50);
        QTest::mouseMove(window,root,100);
        QTest::qWait(100);
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,root);
        QTRY_VERIFY(QFileInfo::exists(original));
        QVERIFY(!QFileInfo::exists(moved));
        QSettings().remove("workspace/folder");
    }

    void countsWords() {
        QCOMPARE(Backend::countWords(QStringLiteral("one two-three don't 42")), 4);
        QCOMPARE(Backend::countWords(QStringLiteral("你好世界")), 4);
        QCOMPARE(Backend::countWords(QStringLiteral("你好 世界")), 4);
        QCOMPARE(Backend::countWords(QStringLiteral("中文 iPad AI")), 4);
        QCOMPARE(Backend::countWords(QStringLiteral("foo中bar")), 3);
        QCOMPARE(Backend::countWords(QStringLiteral("日本語テスト")), 6);
        QCOMPARE(Backend::countWords(QStringLiteral("你好，世界。")), 4);
        QCOMPARE(Backend::countWords(QStringLiteral("コーヒー")), 4);
        QCOMPARE(Backend::countWords(QStringLiteral("か\u3099")), 1); // が, decomposed
        QCOMPARE(Backend::countWords(QStringLiteral("𠀀𠀁 foo")), 3);
        QCOMPARE(Backend::countWords(QStringLiteral("안녕하세요 세계")), 2);
        QCOMPARE(Backend::countWords(QString()), 0);
    }

    void searchIgnoresDiacriticsTheQueryLeavesOut() {
        using Matches = QList<int>;
        const auto find = [](const QString &text, const QString &query) {
            return MarkdownHighlighter::findMatches(text, query);
        };

        // Plain letters find their accented forms, in either case.
        QCOMPARE(find(QStringLiteral("Țară și ŞTIRI"), QStringLiteral("tara")), Matches({0}));
        QCOMPARE(find(QStringLiteral("Țară și ŞTIRI"), QStringLiteral("si")), Matches({5}));
        QCOMPARE(find(QStringLiteral("Țară și ŞTIRI"), QStringLiteral("stiri")), Matches({8}));
        QCOMPARE(find(QStringLiteral("în câmp"), QStringLiteral("in camp")), Matches({0}));
        QCOMPARE(find(QStringLiteral("élève, Łódź, Straße"), QStringLiteral("eleve")), Matches({0}));
        QCOMPARE(find(QStringLiteral("élève, Łódź, Straße"), QStringLiteral("lodz")), Matches({7}));

        // An accented letter in the query matches only itself, though the
        // cedilla and comma-below forms of s and t are one letter.
        QCOMPARE(find(QStringLiteral("tara țară"), QStringLiteral("țară")), Matches({5}));
        QCOMPARE(find(QStringLiteral("tara Ţară"), QStringLiteral("țară")), Matches({5}));
        QCOMPARE(find(QStringLiteral("mama mamă"), QStringLiteral("mamă")), Matches({5}));

        // Scripts whose marks make different letters keep them.
        QCOMPARE(find(QStringLiteral("й и"), QStringLiteral("и")), Matches({2}));
        QCOMPARE(find(QStringLiteral("が か"), QStringLiteral("か")), Matches({2}));
        QCOMPARE(find(QStringLiteral("한 하"), QStringLiteral("하")), Matches({2}));

        // Letters beyond the Basic Multilingual Plane still ignore case.
        QCOMPARE(find(QStringLiteral("x 𐐀𐐁"), QStringLiteral("𐐨𐐩")), Matches({2}));
        QCOMPARE(find(QStringLiteral("x 𐐨𐐩"), QStringLiteral("𐐀𐐁")), Matches({2}));

        // Matches do not overlap, and a near miss does not hide the next one.
        QCOMPARE(find(QStringLiteral("aaa"), QStringLiteral("aa")), Matches({0}));
        QCOMPARE(find(QStringLiteral("tțara"), QStringLiteral("țara")), Matches({1}));
    }

    void restylesTheWholeDocumentWithItsLayoutFinished() {
        // Qt Quick's render thread lays out any block left without a layout,
        // starting the layout's timers from the wrong thread.
        QTextDocument document;
        document.setTextWidth(600);
        QStringList lines;
        for (int i = 0; i < 3000; ++i)
            lines << QStringLiteral("line %1 with **bold** and a [link](u)").arg(i);
        document.setPlainText(lines.join(QLatin1Char('\n')));
        MarkdownHighlighter highlighter(&document);
        document.documentLayout()->documentSize();

        const auto unlaidBlocks = [&document] {
            int count = 0;
            for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
                if (block.layout()->lineCount() == 0)
                    ++count;
            }
            return count;
        };
        highlighter.setSearch(QStringLiteral("line"), -1);
        QCOMPARE(unlaidBlocks(), 0);
        highlighter.setSearch(QString(), -1);
        QCOMPARE(unlaidBlocks(), 0);
        highlighter.setTheme(false, QString(), QString(), QString(), QString());
        QCOMPARE(unlaidBlocks(), 0);
    }

    void normalizesLinks() {
        QCOMPARE(Backend::normalizedLinkUrl(QStringLiteral("www.example.com/path")),
                 QStringLiteral("https://www.example.com/path"));
        QCOMPARE(Backend::normalizedLinkUrl(QStringLiteral("mailto:writer@example.com")),
                 QStringLiteral("mailto:writer@example.com"));
        QVERIFY(Backend::normalizedLinkUrl(QStringLiteral("example.com")).isEmpty());
        QVERIFY(Backend::normalizedLinkUrl(QStringLiteral("file:///tmp/private")).isEmpty());
    }

    void suggestsSafeNames() {
        QCOMPARE(Backend::suggestedFileName(QStringLiteral("My first draft\nBody")),
                 QStringLiteral("My first draft.md"));
        QCOMPARE(Backend::suggestedFileName(QStringLiteral("A/B")), QStringLiteral("A-B.md"));
        QCOMPARE(Backend::suggestedFileName(QString()), QStringLiteral("Untitled.md"));
        QCOMPARE(Backend::suggestedFileName(QStringLiteral("Already.md")),
                 QStringLiteral("Already.md"));
    }

    void answersHelpBeforeOpeningAWindow() {
        const QString usage = Cli::usage();
        QVERIFY(usage.contains(QStringLiteral("corvus [FILE]")));
        QVERIFY(usage.contains(QStringLiteral("-h, --help")));
        QVERIFY(usage.contains(QStringLiteral("-v, --version")));

        const QString version = QStringLiteral("1.2.3");
        const auto answer = [&](const QStringList &arguments) {
            return Cli::handleArguments(QStringList{QStringLiteral("corvus")} + arguments,
                                        version);
        };
        QCOMPARE(answer({QStringLiteral("--help")}), std::optional<int>(0));
        QCOMPARE(answer({QStringLiteral("-h")}), std::optional<int>(0));
        QCOMPARE(answer({QStringLiteral("--version")}), std::optional<int>(0));
        QCOMPARE(answer({QStringLiteral("-v")}), std::optional<int>(0));

        // Everything else is the app's: no arguments, a file, and Qt's own
        // options, which a leading dash must not turn into an error.
        QCOMPARE(answer({}), std::nullopt);
        QCOMPARE(answer({QStringLiteral("draft.md")}), std::nullopt);
        QCOMPARE(answer({QStringLiteral("-platform"), QStringLiteral("offscreen")}),
                 std::nullopt);
        QCOMPARE(answer({QStringLiteral("-notes.md")}), std::nullopt);
    }

    void printsInPointsNotPixels() {
        QFont editorFont;
        editorFont.setPixelSize(20);
        const QFont printed = Backend::printFont(editorFont, 96.0);
        QCOMPARE(printed.pixelSize(), -1);
        QCOMPARE(printed.pointSizeF(), 15.0);
        QCOMPARE(Backend::printFont(editorFont, 0.0).pointSizeF(), 15.0);

        QFont pointFont;
        pointFont.setPointSizeF(11.0);
        QCOMPARE(Backend::printFont(pointFont, 144.0).pointSizeF(), 11.0);
    }

    void keepsNotoFromCrowdingTheFontList() {
        const QStringList fonts = Backend::selectableFontFamilies({
            QStringLiteral("Noto Sans Devanagari"), QStringLiteral("Liberation Serif"),
            QStringLiteral("Noto Serif"), QStringLiteral("Noto Sans Tamil UI"),
            QStringLiteral("adwaita Sans"), QStringLiteral("IBM Plex Mono"),
            QStringLiteral("Noto Sans"), QStringLiteral("Noto Sans Mono"),
            QStringLiteral("Liberation Serif"), QStringLiteral("Monospace"),
            QStringLiteral("Standard Symbols PS"), QStringLiteral("D050000L"),
            QStringLiteral("Noto Color Emoji"), QStringLiteral("Nimbus Sans [UKWN]"),
            QStringLiteral("Nimbus Sans [URW ]")});
        QCOMPARE(fonts, QStringList({QStringLiteral("Inter"),
                                     QStringLiteral("adwaita Sans"),
                                     QStringLiteral("IBM Plex Mono"),
                                     QStringLiteral("Liberation Serif"),
                                     QStringLiteral("Nimbus Sans"),
                                     QStringLiteral("Noto Sans"),
                                     QStringLiteral("Noto Sans Mono"),
                                     QStringLiteral("Noto Serif")}));
    }

    void remembersEditorFont() {
        // Another test may have picked a font; start from none chosen.
        QSettings().remove(QStringLiteral("editor/font"));
        const QString installed = Backend().availableFonts().value(1);
        QVERIFY(!installed.isEmpty());

        {
            Backend backend;
            QCOMPARE(backend.editorFont(), Backend::defaultEditorFont());
            QSignalSpy fontSpy(&backend, &Backend::editorFontChanged);
            backend.setEditorFont(installed);
            QCOMPARE(fontSpy.count(), 1);
        }

        QCOMPARE(Backend().editorFont(), installed);

        // A remembered font that has since been uninstalled falls back.
        QSettings().setValue(QStringLiteral("editor/font"), QStringLiteral("No Such Font"));
        QCOMPARE(Backend().editorFont(), Backend::defaultEditorFont());
        QSettings().remove(QStringLiteral("editor/font"));
    }

    void findsStrikethroughOutsideCode() {
        const auto markup = MarkdownHighlighter::inlineMarkup(QStringLiteral("a ~~gone~~ b"));
        QCOMPARE(markup.size(), 1);
        QCOMPARE(markup.at(0).kind, MarkdownHighlighter::InlineKind::Strikethrough);
        QCOMPARE(markup.at(0).content.start, 4);
        QCOMPARE(markup.at(0).content.length, 4);

        // Tildes in code, beside space, or in longer runs stay literal.
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("`~~x~~`")).isEmpty());
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("a ~~ b ~~ c")).isEmpty());
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("~~~x~~~")).isEmpty());
    }

    void undoesAnEditInOneStep() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);

        editor->setProperty("text", QStringLiteral("hello world"));
        QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 0), Q_ARG(int, 5));
        QMetaObject::invokeMethod(editor, "wrapSelection", Q_ARG(QVariant, QStringLiteral("**")));
        QCOMPARE(editor->property("text").toString(), QStringLiteral("**hello** world"));
        QMetaObject::invokeMethod(editor, "undo");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("hello world"));
    }

    void keepsLineHeightAcrossUndoAndPaste() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        auto *quickDocument = qobject_cast<QQuickTextDocument *>(
            editor->property("textDocument").value<QObject *>());
        QVERIFY(quickDocument);
        QTextDocument *document = quickDocument->textDocument();
        const auto allLinesSpaced = [document] {
            for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
                if (block.blockFormat().lineHeight() != 150)
                    return false;
            }
            return true;
        };

        // Undoing a deleted line leaves redo working.
        editor->setProperty("text", QStringLiteral("a\nb\nc"));
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 2), Q_ARG(int, 4));
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(editor->property("text").toString(), QStringLiteral("a\nc"));
        QMetaObject::invokeMethod(editor, "undo");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("a\nb\nc"));
        QVERIFY(document->isRedoAvailable());

        // Lines written over others keep the line height, however many there are.
        editor->setProperty("text", QStringLiteral("aa\nbb\ncc"));
        QGuiApplication::clipboard()->setText(QStringLiteral("X\nY"));
        QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 0), Q_ARG(int, 5));
        QMetaObject::invokeMethod(editor, "paste");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("X\nY\ncc"));
        QVERIFY(allLinesSpaced());
    }

    void searchFollowsEditsWithoutTakingTheCaret() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QObject *searchField = findInWindow<QObject *>(&*window, QStringLiteral("searchField"));
        QVERIFY(editor);
        QVERIFY(searchField);

        editor->setProperty("text", QStringLiteral("foo bar foo"));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        searchField->setProperty("text", QStringLiteral("foo"));
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "flushSearch");
        QCOMPARE(editor->property("selectedText").toString(), QStringLiteral("foo"));

        // Back in the text, typing goes where the caret is.
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        editor->setProperty("cursorPosition", 7);
        QTest::keyClick(window, 'x');
        QTest::keyClick(window, 'y');
        QCOMPARE(editor->property("text").toString(), QStringLiteral("foo barxy foo"));
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatches").toList().size(), 2);

        // The current match's highlight leaves its old block even when text
        // above it is deleted.
        auto *quickDocument = qobject_cast<QQuickTextDocument *>(
            editor->property("textDocument").value<QObject *>());
        QVERIFY(quickDocument);
        QTextDocument *document = quickDocument->textDocument();
        const auto matchBackground = [document](int blockNumber) {
            const QTextBlock block = document->findBlockByNumber(blockNumber);
            for (const QTextLayout::FormatRange &range : block.layout()->formats()) {
                if (range.start == 0 && range.format.hasProperty(QTextFormat::BackgroundBrush))
                    return range.format.background().color();
            }
            return QColor();
        };
        editor->setProperty("text", QStringLiteral("long text\nfoo\nfoo"));
        searchField->setProperty("text", QStringLiteral("x"));
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "flushSearch");
        searchField->setProperty("text", QStringLiteral("foo"));
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "flushSearch");
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "moveSearch", Q_ARG(QVariant, 1));
        const QColor current = matchBackground(2);
        const QColor other = matchBackground(1);
        QVERIFY(current.isValid() && other.isValid() && current != other);
        QMetaObject::invokeMethod(editor, "remove", Q_ARG(int, 0), Q_ARG(int, 10));
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatches").toList().size(), 2);
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatchIndex").toInt(), 0);
        QCOMPARE(matchBackground(0), current);
        QCOMPARE(matchBackground(1), other);

        // Nor does it stay behind when another match moves into its offset.
        editor->setProperty("text", QStringLiteral("foo\nab\nfoo"));
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "moveSearch", Q_ARG(QVariant, 1));
        QCOMPARE(matchBackground(2), current);
        QMetaObject::invokeMethod(editor, "insert", Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("abcdefg")));
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatches").toList().first().toInt(), 7);
        QCOMPARE(matchBackground(2), other);

        // Matches are found where the highlighter finds them, even past a
        // character whose lowercase is longer.
        editor->setProperty("text", QString::fromUtf8("\xC4\xB0 ab"));
        searchField->setProperty("text", QStringLiteral("ab"));
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "flushSearch");
        QCOMPARE(editor->property("selectedText").toString(), QStringLiteral("ab"));
    }

    void replacesOneMatchAfterAnother() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QObject *searchField = findInWindow<QObject *>(&*window, QStringLiteral("searchField"));
        QObject *replaceField = findInWindow<QObject *>(&*window, QStringLiteral("replaceField"));
        QObject *replaceButton = findInWindow<QObject *>(&*window, QStringLiteral("replaceButton"));
        QObject *replaceAllButton = findInWindow<QObject *>(&*window, QStringLiteral("replaceAllButton"));
        QVERIFY(editor && searchField && replaceField && replaceButton && replaceAllButton);

        editor->setProperty("text", QStringLiteral("foo foo foo"));
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        searchField->setProperty("text", QStringLiteral("foo"));
        replaceField->setProperty("text", QStringLiteral("Foo"));

        // A replacement the query still matches is not found again.
        QMetaObject::invokeMethod(replaceButton, "clicked");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("Foo foo foo"));
        QMetaObject::invokeMethod(replaceButton, "clicked");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("Foo Foo foo"));
        QMetaObject::invokeMethod(replaceButton, "clicked");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("Foo Foo Foo"));

        // Replace All is one edit, so one undo takes it back.
        editor->setProperty("text", QStringLiteral("a foo b foo c"));
        replaceField->setProperty("text", QStringLiteral("x"));
        QMetaObject::invokeMethod(replaceAllButton, "clicked");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("a x b x c"));
        QMetaObject::invokeMethod(editor, "undo");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("a foo b foo c"));
    }

    void countsWordsAfterEditsWithoutBlocking() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);

        editor->setProperty("text", QStringLiteral("one two"));
        QTRY_COMPARE(backend.wordCount(), 2);

        // Hold the thread pool's only thread so a count stays in flight until
        // the gate opens, whatever the timing.
        QThreadPool *pool = QThreadPool::globalInstance();
        const int maxThreads = pool->maxThreadCount();
        pool->setMaxThreadCount(1);
        QSemaphore gate;
        QSemaphore held;
        auto hold = [&] {
            pool->start([&] {
                held.release();
                gate.acquire();
            });
            held.acquire();
        };
        const auto restore = qScopeGuard([&] {
            gate.release(2);
            pool->waitForDone();
            pool->setMaxThreadCount(maxThreads);
        });
        auto &counting = backend.m_wordCountWatcher;
        QSignalSpy counted(&counting, &QFutureWatcher<int>::finished);

        // An edit made while a count runs gets one more count after it.
        hold();
        QMetaObject::invokeMethod(editor, "insert", Q_ARG(int, 7), Q_ARG(QString, QStringLiteral(" three")));
        QTRY_VERIFY(counting.isRunning());
        QMetaObject::invokeMethod(editor, "insert", Q_ARG(int, 13), Q_ARG(QString, QStringLiteral(" four")));
        QTRY_VERIFY(!backend.m_wordCountTimer.isActive());
        QCOMPARE(backend.wordCount(), 2);
        gate.release();
        QTRY_COMPARE(counted.count(), 2);
        QCOMPARE(backend.wordCount(), 4);

        // A file loaded while a count runs keeps its own count, and the
        // outdated one is dropped when it finishes.
        hold();
        QMetaObject::invokeMethod(editor, "insert", Q_ARG(int, 18), Q_ARG(QString, QStringLiteral(" five")));
        QTRY_VERIFY(counting.isRunning());
        backend.loadDocumentText(QStringLiteral("alpha"));
        QCOMPARE(backend.wordCount(), 1);
        gate.release();
        QTRY_COMPARE(counted.count(), 3);
        QCOMPARE(backend.wordCount(), 1);
        QVERIFY(!counting.isRunning());
        QVERIFY(!backend.m_wordCountTimer.isActive());
    }

    void searchWaitsForTypingToPause() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QObject *searchField = findInWindow<QObject *>(&*window, QStringLiteral("searchField"));
        QObject *replaceField = findInWindow<QObject *>(&*window, QStringLiteral("replaceField"));
        QObject *replaceAllButton = findInWindow<QObject *>(&*window, QStringLiteral("replaceAllButton"));
        QVERIFY(editor && searchField && replaceField && replaceAllButton);

        // Typing does not search until it pauses.
        editor->setProperty("text", QStringLiteral("foo bar foo"));
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        searchField->setProperty("text", QStringLiteral("f"));
        searchField->setProperty("text", QStringLiteral("fo"));
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatches").toList().size(), 0);
        QTRY_COMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatches").toList().size(), 2);
        QCOMPARE(editor->property("selectedText").toString(), QStringLiteral("fo"));

        // Return before the pause lands on the new query's first match.
        searchField->setProperty("text", QStringLiteral("bar"));
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "moveSearch", Q_ARG(QVariant, 1));
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatchIndex").toInt(), 0);
        QCOMPARE(editor->property("selectedText").toString(), QStringLiteral("bar"));

        // Replace All before the pause replaces the new query's matches.
        searchField->setProperty("text", QStringLiteral("foo"));
        replaceField->setProperty("text", QStringLiteral("x"));
        QMetaObject::invokeMethod(replaceAllButton, "clicked");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("x bar x"));

        // Closing the bar drops a search still waiting for the pause.
        searchField->setProperty("text", QStringLiteral("bar"));
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "closeSearch");
        QTest::qWait(300);
        QCOMPARE(editor->property("selectedText").toString(), QString());
    }

    void reopeningTheFindBarSearchesForWhatItHolds() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QObject *searchField = findInWindow<QObject *>(&*window, QStringLiteral("searchField"));
        QObject *replaceField = findInWindow<QObject *>(&*window, QStringLiteral("replaceField"));
        QObject *replaceAllButton = findInWindow<QObject *>(&*window, QStringLiteral("replaceAllButton"));
        QVERIFY(editor && searchField && replaceField && replaceAllButton);

        editor->setProperty("text", QStringLiteral("foo bar foo"));
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        searchField->setProperty("text", QStringLiteral("foo"));
        QTRY_COMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatches").toList().size(), 2);

        // A query changed just before closing the bar is searched on reopening,
        // so Replace All does not cut at the old query's matches.
        searchField->setProperty("text", QStringLiteral("o"));
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "closeSearch");
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        replaceField->setProperty("text", QStringLiteral("x"));
        QMetaObject::invokeMethod(replaceAllButton, "clicked");
        QCOMPARE(editor->property("text").toString(), QStringLiteral("fxx bar fxx"));

        // Edits made while the bar was closed are searched on reopening too.
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "closeSearch");
        editor->setProperty("text", QStringLiteral("a bar"));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        searchField->setProperty("text", QStringLiteral("bar"));
        QTRY_COMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatches").toList().size(), 1);
        QMetaObject::invokeMethod(findInWindow<QObject *>(&*window, "documentPane"), "closeSearch");
        editor->setProperty("text", QStringLiteral("bar bar bar"));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("searchMatches").toList().size(), 3);
    }

    void reachesAndLeavesTheReplaceFieldFromTheKeyboard() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QObject *replaceField = findInWindow<QObject *>(&*window, QStringLiteral("replaceField"));
        QVERIFY(editor && replaceField);

        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(replaceField->property("activeFocus").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!findInWindow<QObject *>(&*window, "documentPane")->property("searchOpen").toBool());

        // Escape closes the bar from the Replace field itself too.
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QMetaObject::invokeMethod(replaceField, "forceActiveFocus");
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!findInWindow<QObject *>(&*window, "documentPane")->property("searchOpen").toBool());

        // A link inserted from the find bar puts the writer back in the text.
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier);
        QVERIFY(editor->property("activeFocus").toBool());
    }

    void keepsShortcutsBehindDialogs() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *dialog = findInWindow<QObject *>(&*window, QStringLiteral("unsavedChangesDialog"));
        QVERIFY(dialog);

        QMetaObject::invokeMethod(dialog, "open");
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QVERIFY(!findInWindow<QObject *>(&*window, "documentPane")->property("searchOpen").toBool());
        QMetaObject::invokeMethod(dialog, "close");
    }

    void opensTheFontPickerFromItsCommand() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        // The font command opens Settings at Editor, whose Choose… opens the picker.
        QObject *sheet = findInWindow<QObject *>(&*window, QStringLiteral("settingsSheet"));
        QObject *picker = findInWindow<QObject *>(&*window, QStringLiteral("fontPicker"));
        QVERIFY(sheet && picker);
        QVERIFY(QMetaObject::invokeMethod(window, "runCommand", Q_ARG(QVariant, QStringLiteral("font"))));
        QTRY_VERIFY(sheet->property("opened").toBool());
        QCOMPARE(sheet->property("page").toString(), QString("editor"));
        QVERIFY(QMetaObject::invokeMethod(sheet, "chooseFont"));
        QTRY_VERIFY(picker->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!picker->property("visible").toBool());
    }

    void breaksLinesAfterInlineBackticks() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);

        // Backticks that open no fence leave the paragraphs below as prose.
        const QString text = QStringLiteral("```x``` inline\n\npara");
        editor->setProperty("text", text);
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        editor->setProperty("cursorPosition", text.length());
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(editor->property("text").toString(), text + QStringLiteral("\n"));

        // Before a closing fence the caret is still in the code; before an
        // opening one it is not yet.
        editor->setProperty("text", QStringLiteral("```\ncode\n```"));
        editor->setProperty("cursorPosition", 9);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(editor->property("text").toString(), QStringLiteral("```\ncode\n\n```"));
        editor->setProperty("text", QStringLiteral("para\n```\ncode\n```"));
        editor->setProperty("cursorPosition", 5);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(editor->property("text").toString(),
                 QStringLiteral("para\n\n```\ncode\n```"));

        // Tilde fences hold code the same way.
        editor->setProperty("text", QStringLiteral("~~~\ncode"));
        editor->setProperty("cursorPosition", 8);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(editor->property("text").toString(), QStringLiteral("~~~\ncode\n"));
    }

    void togglesEmphasisAtTheCaret() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        QMetaObject::invokeMethod(editor, "forceActiveFocus");

        const auto type = [window](const QString &keys) {
            for (const QChar key : keys)
                QTest::keyClick(window, key.toLatin1());
        };
        const auto bold = [window] { QTest::keyClick(window, Qt::Key_B, Qt::ControlModifier); };
        const auto text = [editor] { return editor->property("text").toString(); };

        // Ctrl+B, type, Ctrl+B ends the bold instead of stacking markers.
        editor->setProperty("text", QStringLiteral("a "));
        editor->setProperty("cursorPosition", 2);
        bold();
        type(QStringLiteral("hi"));
        bold();
        type(QStringLiteral(" more"));
        QCOMPARE(text(), QStringLiteral("a **hi** more"));

        // Just past the closing marker, Ctrl+B steps back into the bold.
        editor->setProperty("text", QStringLiteral("a **hi**"));
        editor->setProperty("cursorPosition", 8);
        bold();
        type(QStringLiteral("!"));
        QCOMPARE(text(), QStringLiteral("a **hi!**"));

        // Inside the bold, Ctrl+B takes it off and keeps the caret in place.
        editor->setProperty("text", QStringLiteral("a **hello** b"));
        editor->setProperty("cursorPosition", 6);
        bold();
        QCOMPARE(text(), QStringLiteral("a hello b"));
        QCOMPARE(editor->property("cursorPosition").toInt(), 4);

        // At the end of bold italic text, Ctrl+B steps out rather than unbolding.
        editor->setProperty("text", QStringLiteral("***hello***"));
        editor->setProperty("cursorPosition", 8);
        bold();
        QCOMPARE(text(), QStringLiteral("***hello***"));
        QCOMPARE(editor->property("cursorPosition").toInt(), 11);

        // Through several layers of nesting too.
        editor->setProperty("text", QStringLiteral("**~~*hello*~~**"));
        editor->setProperty("cursorPosition", 10);
        bold();
        QCOMPARE(text(), QStringLiteral("**~~*hello*~~**"));
        QCOMPARE(editor->property("cursorPosition").toInt(), 15);

        // A literal underscore at the end is text, not a closing marker.
        editor->setProperty("text", QStringLiteral("**value_**"));
        editor->setProperty("cursorPosition", 7);
        bold();
        QCOMPARE(text(), QStringLiteral("value_"));

        // Italic works the same way.
        editor->setProperty("text", QStringLiteral("a "));
        editor->setProperty("cursorPosition", 2);
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier);
        type(QStringLiteral("hi"));
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier);
        type(QStringLiteral(" x"));
        QCOMPARE(text(), QStringLiteral("a *hi* x"));
    }

    void togglesEmphasisMarkers() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));
        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);

        // Sets the text, selects [from, to), toggles, and returns the text.
        const auto toggle = [editor](const QString &text, int from, int to,
                                     const QString &marker) {
            editor->setProperty("text", text);
            QMetaObject::invokeMethod(editor, "select", Q_ARG(int, from), Q_ARG(int, to));
            QMetaObject::invokeMethod(editor, "wrapSelection", Q_ARG(QVariant, marker));
            return editor->property("text").toString();
        };
        const QString bold = QStringLiteral("**");
        const QString italic = QStringLiteral("*");

        QCOMPARE(toggle(QStringLiteral("a word b"), 2, 6, bold), QStringLiteral("a **word** b"));
        // Off again, whether the markers sit outside the selection or in it.
        QCOMPARE(toggle(QStringLiteral("a **word** b"), 4, 8, bold), QStringLiteral("a word b"));
        QCOMPARE(toggle(QStringLiteral("a **word** b"), 2, 10, bold), QStringLiteral("a word b"));
        QCOMPARE(toggle(QStringLiteral("a ~~word~~ b"), 4, 8, QStringLiteral("~~")),
                 QStringLiteral("a word b"));
        // An empty pair goes away too.
        QCOMPARE(toggle(QStringLiteral("Hello****."), 7, 7, bold), QStringLiteral("Hello."));

        // The "*" of bold is not italic, and "***" holds both.
        QCOMPARE(toggle(QStringLiteral("**word**"), 2, 6, italic), QStringLiteral("***word***"));
        QCOMPARE(toggle(QStringLiteral("***word***"), 3, 7, italic), QStringLiteral("**word**"));
        QCOMPARE(toggle(QStringLiteral("***word***"), 3, 7, bold), QStringLiteral("*word*"));
        // Selecting part of bold's markers adds italic rather than removing bold.
        QCOMPARE(toggle(QStringLiteral("**word**"), 1, 7, italic), QStringLiteral("***word***"));

        // Separate spans are wrapped, not broken apart.
        QCOMPARE(toggle(QStringLiteral("**a** and **b**"), 0, 15, bold),
                 QStringLiteral("****a** and **b****"));
        // Other emphasis nested inside does not stop italic from coming off.
        QCOMPARE(toggle(QStringLiteral("*a **b** c*"), 1, 10, italic),
                 QStringLiteral("a **b** c"));
    }

    void findsInlineMarkdownRanges() {
        const auto markup = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("**bold** and *italic* and [site](https://example.com)"));
        QCOMPARE(markup.size(), 3);
        QCOMPARE(markup.at(0).content.start, 2);
        QCOMPARE(markup.at(0).content.length, 4);
        QCOMPARE(markup.at(2).content.length, 4);
        QCOMPARE(markup.at(2).markers[0].length, 1);
    }

    void findsLinkUrlAtPosition() {
        const QString text = QStringLiteral("Read [site](https://example.com/docs) now");
        const int linkStart = text.indexOf(QStringLiteral("site"));

        QCOMPARE(MarkdownHighlighter::linkUrlAt(text, linkStart),
                 QStringLiteral("https://example.com/docs"));
        QCOMPARE(MarkdownHighlighter::linkUrlAt(text, linkStart + 3),
                 QStringLiteral("https://example.com/docs"));
        QVERIFY(MarkdownHighlighter::linkUrlAt(text, linkStart - 1).isEmpty());
        QVERIFY(MarkdownHighlighter::linkUrlAt(text, text.indexOf(QStringLiteral("https"))).isEmpty());

        // Escaped punctuation, as the editor writes for parentheses, reads as itself.
        const QString escaped = QStringLiteral(R"([wiki](https://example.com/a\(b\)))");
        QCOMPARE(MarkdownHighlighter::linkUrlAt(escaped, 1),
                 QStringLiteral("https://example.com/a(b)"));
    }

    void showsLinkUrlOnlyOverTheLinkText() {
        // Probing a character past the end of the text warns from QTextCursor.
        QTest::failOnWarning(QRegularExpression(QStringLiteral("out of range")));
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        editor->setProperty("text", QStringLiteral("see [label](https://example.com)\nplain"));

        const auto urlUnder = [editor](qreal x, qreal y) {
            QVariant url;
            QMetaObject::invokeMethod(editor, "linkUrlUnder", Q_RETURN_ARG(QVariant, url),
                                      Q_ARG(QVariant, x), Q_ARG(QVariant, y));
            return url.toString();
        };
        const auto boxAt = [editor](int position) {
            QRectF box;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, box),
                                      Q_ARG(int, position));
            return box;
        };

        // Over the label (the hidden "[" is index 4), in the right half of a
        // character too.
        const QRectF first = boxAt(5);
        const QRectF second = boxAt(6);
        const qreal middleY = first.y() + first.height() / 2;
        QCOMPARE(urlUnder(first.x() + 1, middleY), QStringLiteral("https://example.com"));
        QCOMPARE(urlUnder(second.x() - 1, middleY), QStringLiteral("https://example.com"));
        // Over the plain word before it.
        QCOMPARE(urlUnder(boxAt(0).x() + 1, middleY), QString());
        // Past the end of the line the link ends.
        QCOMPARE(urlUnder(editor->property("width").toReal() - 2, middleY), QString());
        // The right half of the label's last character still counts, though
        // the nearest caret position is past the label.
        QCOMPARE(urlUnder(boxAt(10).x() - 1, middleY), QStringLiteral("https://example.com"));

        // Below a last line that is a link, positionAt() snaps up onto it.
        editor->setProperty("text", QStringLiteral("[label](https://example.com)"));
        const QRectF only = boxAt(1);
        QCOMPARE(urlUnder(only.x() + 1, only.y() + only.height() / 2),
                 QStringLiteral("https://example.com"));
        QCOMPARE(urlUnder(only.x() + 1, only.y() + only.height() * 3), QString());

        // A wide character counts across its whole width.
        editor->setProperty("text", QStringLiteral("[\u5bbd](https://example.com)"));
        const QRectF wide = boxAt(1);
        const qreal wideRight = boxAt(2).x();
        QVERIFY(wideRight - wide.x() > editor->property("font").value<QFont>().pixelSize() * 0.7);
        QCOMPARE(urlUnder(wideRight - 1, wide.y() + wide.height() / 2),
                 QStringLiteral("https://example.com"));

        // A right-to-left label runs the other way across the screen.
        editor->setProperty("text", QStringLiteral("[\u05e9\u05dc\u05d5\u05dd](https://example.org)"));
        const QRectF rtlFirst = boxAt(1);
        const QRectF rtlSecond = boxAt(2);
        QVERIFY(rtlSecond.x() < rtlFirst.x());
        const qreal rtlY = rtlFirst.y() + rtlFirst.height() / 2;
        QCOMPARE(urlUnder((rtlFirst.x() + rtlSecond.x()) / 2, rtlY),
                 QStringLiteral("https://example.org"));
        QCOMPARE(urlUnder(rtlFirst.x() - 1, rtlY), QStringLiteral("https://example.org"));

        // Link-like text inside fenced code is not a link.
        editor->setProperty("text", QStringLiteral("```\n[label](https://example.com)\n```"));
        QCOMPARE(backend.linkUrlAt(5), QString());
    }

    void showsLinkTooltipUrlAsPlainText() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *tooltipText =
            findInWindow<QObject *>(&*window, QStringLiteral("linkTooltipText"));
        QVERIFY(tooltipText);

        // A destination Qt would mistake for HTML must still read as itself.
        const QString destination =
            QStringLiteral("<img src=\"https://example.com/pixel\">");
        QVERIFY(Qt::mightBeRichText(destination));
        tooltipText->setProperty("text", destination);
        QCOMPARE(tooltipText->property("text").toString(), destination);
        QCOMPARE(tooltipText->property("textFormat").toInt(), int(Qt::PlainText));
    }

    void leavesInlineCodeLiteral() {
        QVERIFY(MarkdownHighlighter::inlineMarkup(
                    QStringLiteral("see `default_line_height` and `file_name`")).isEmpty());
        QVERIFY(MarkdownHighlighter::inlineMarkup(
                    QStringLiteral("a_b `c_d`")).isEmpty());
        // Word-boundary underscores inside a code span are still literal.
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("`_private_`")).isEmpty());
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("`a * b * c`")).isEmpty());
        QVERIFY(MarkdownHighlighter::inlineMarkup(
                    QStringLiteral("`[not](a link)`")).isEmpty());

        // Emphasis that merely wraps a code span still applies.
        const auto wrapping = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("**`file_name` only**"));
        QCOMPARE(wrapping.size(), 1);
        QCOMPARE(wrapping.at(0).kind, MarkdownHighlighter::InlineKind::Bold);
        QCOMPARE(wrapping.at(0).content.start, 2);
        QCOMPARE(wrapping.at(0).content.length, 16);
        QCOMPARE(wrapping.at(0).markers[0].length, 2);
        QCOMPARE(wrapping.at(0).markers[1].start, 18);
    }

    void keepsIntrawordUnderscoresLiteral() {
        QVERIFY(MarkdownHighlighter::inlineMarkup(
                    QStringLiteral("snake_case_name and default_line_height")).isEmpty());
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("a__b__c")).isEmpty());

        // Emphasis still opens at a word boundary.
        const auto underscoreBold =
            MarkdownHighlighter::inlineMarkup(QStringLiteral("say __bold__ here"));
        QCOMPARE(underscoreBold.size(), 1);
        QCOMPARE(underscoreBold.at(0).content.start, 6);
        QCOMPARE(underscoreBold.at(0).content.length, 4);

        const auto emphasis = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("_italic_, **bold** and mid*word*"));
        QCOMPARE(emphasis.size(), 3);
        QCOMPARE(emphasis.at(0).kind, MarkdownHighlighter::InlineKind::Bold);
        QCOMPARE(emphasis.at(0).content.length, 4);
        QCOMPARE(emphasis.at(1).content.start, 1);
        QCOMPARE(emphasis.at(1).content.length, 6);
        QCOMPARE(emphasis.at(2).content.length, 4);
    }

    void respectsEscapedOpeningBackticks() {
        const auto escaped = MarkdownHighlighter::inlineMarkup(
            QStringLiteral(R"(\` *italic* \`)"));
        QCOMPARE(escaped.size(), 1);
        QCOMPARE(escaped.constFirst().kind, MarkdownHighlighter::InlineKind::Italic);
        QVERIFY(MarkdownHighlighter::codeSpans(QStringLiteral(R"(\` *italic* \`)")).isEmpty());

        const QString mixed = QStringLiteral(R"(\` *italic* `*literal*`)");
        QCOMPARE(MarkdownHighlighter::inlineMarkup(mixed).size(), 1);
        const auto code = MarkdownHighlighter::codeSpans(mixed);
        QCOMPARE(code.size(), 1);
        QCOMPARE(mixed.mid(code.constFirst().start, code.constFirst().length),
                 QStringLiteral("`*literal*`"));

        // An escaped backslash leaves the opening backtick active.
        QVERIFY(MarkdownHighlighter::inlineMarkup(
            QStringLiteral(R"(\\`*literal*`)")).isEmpty());
        QCOMPARE(MarkdownHighlighter::codeSpans(
            QStringLiteral(R"(\\`*literal*`)")).size(), 1);

        // Backslashes inside code do not escape its closing delimiter.
        const auto afterCode = MarkdownHighlighter::inlineMarkup(
            QStringLiteral(R"(`code\` *italic*)"));
        QCOMPARE(afterCode.size(), 1);
        QCOMPARE(afterCode.constFirst().kind, MarkdownHighlighter::InlineKind::Italic);
    }

    void keepsEnclosedCodeStyling_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("kind");
        QTest::newRow("italic") << QStringLiteral("*a `code` b*")
                                << int(MarkdownHighlighter::InlineKind::Italic);
        QTest::newRow("bold") << QStringLiteral("**a `code` b**")
                              << int(MarkdownHighlighter::InlineKind::Bold);
        QTest::newRow("link") << QStringLiteral("[a `code` b](https://example.com)")
                              << int(MarkdownHighlighter::InlineKind::Link);
    }

    void keepsEnclosedCodeStyling() {
        QFETCH(QString, text);
        QFETCH(int, kind);
        QTextDocument document;
        document.setPlainText(text);
        MarkdownHighlighter highlighter(&document);
        highlighter.setTheme(true, "#101010", "#eeeeee", "#5584aa", "#23372b");
        highlighter.rehighlight();

        const auto formatAt = [&document](int position) {
            for (const auto &range : document.firstBlock().layout()->formats()) {
                if (position >= range.start && position < range.start + range.length)
                    return range.format;
            }
            return QTextCharFormat();
        };
        const auto markup = MarkdownHighlighter::inlineMarkup(text);
        QCOMPARE(markup.size(), 1);
        QCOMPARE(int(markup.constFirst().kind), kind);
        const auto prose = formatAt(text.indexOf(QLatin1Char('a')));
        QCOMPARE(prose.fontItalic(), kind == int(MarkdownHighlighter::InlineKind::Italic));
        QCOMPARE(prose.fontWeight() == QFont::Bold,
                 kind == int(MarkdownHighlighter::InlineKind::Bold));
        QCOMPARE(prose.fontUnderline(), kind == int(MarkdownHighlighter::InlineKind::Link));
        QCOMPARE(prose.background().style(), Qt::NoBrush);

        const int codeStart = text.indexOf(QLatin1Char('`'));
        for (int i = codeStart; i < codeStart + 6; ++i) {
            const auto code = formatAt(i);
            QCOMPARE(code.background().color(), QColor("#23372b"));
            QVERIFY(!code.fontItalic());
            QVERIFY(code.fontWeight() != QFont::Bold);
            QVERIFY(!code.fontUnderline());
        }
        for (const auto &marker : markup.constFirst().markers)
            QCOMPARE(formatAt(marker.start).fontPointSize(), 1.0);
    }

    void leavesFencedCodeLiteral() {
        QTextDocument document;
        document.setPlainText(QStringLiteral("prose _italic_\n"
                                            "```ruby\n"
                                            "snake_case_name = *value*\n"
                                            "```\n"
                                            "after _italic_\n"));
        MarkdownHighlighter highlighter(&document);
        highlighter.setTheme(true, "#101010", "#eeeeee", "#5584aa", "#23372b");
        highlighter.rehighlight();

        const auto stateOf = [&document](int blockNumber) {
            return document.findBlockByNumber(blockNumber).userState();
        };
        QCOMPARE(stateOf(0), int(MarkdownHighlighter::Prose));
        QCOMPARE(stateOf(1), int(MarkdownHighlighter::InsideFence));
        QCOMPARE(stateOf(2), int(MarkdownHighlighter::InsideFence));
        QCOMPARE(stateOf(3), int(MarkdownHighlighter::Prose));
        QCOMPARE(stateOf(4), int(MarkdownHighlighter::Prose));

        // The fenced line sits on the code panel, with nothing italic and no
        // marker hidden.
        const QList<QTextLayout::FormatRange> fenced =
            document.findBlockByNumber(2).layout()->formats();
        QCOMPARE(fenced.size(), 1);
        QCOMPARE(fenced.constFirst().length, document.findBlockByNumber(2).text().length());
        QVERIFY(fenced.constFirst().format.background().style() != Qt::NoBrush);
        for (const QTextLayout::FormatRange &range : fenced) {
            QVERIFY(!range.format.fontItalic());
            QVERIFY(range.format.foreground().color() != range.format.background().color());
        }

        const QList<QTextLayout::FormatRange> prose =
            document.findBlockByNumber(4).layout()->formats();
        QVERIFY(std::any_of(prose.cbegin(), prose.cend(),
                            [](const QTextLayout::FormatRange &range) {
                                return range.format.fontItalic();
                            }));
    }

    void opensFencesOnlyWhereMarkdownDoes() {
        QTextDocument document;
        document.setPlainText(QStringLiteral("```inline``` and _italic_\n"
                                            "````md\n"
                                            "```\n"
                                            "still code\n"
                                            "````\n"
                                            "after _italic_\n"));
        MarkdownHighlighter highlighter(&document);
        highlighter.setTheme(true, "#101010", "#eeeeee", "#5584aa", "#23372b");
        highlighter.rehighlight();

        const auto stateOf = [&document](int blockNumber) {
            return document.findBlockByNumber(blockNumber).userState();
        };
        // Backticks that close on the same line are inline code, not a fence.
        QCOMPARE(stateOf(0), int(MarkdownHighlighter::Prose));
        // A four-backtick fence is not closed by three.
        QVERIFY(stateOf(1) >= int(MarkdownHighlighter::InsideFence));
        QVERIFY(stateOf(2) >= int(MarkdownHighlighter::InsideFence));
        QVERIFY(stateOf(3) >= int(MarkdownHighlighter::InsideFence));
        QCOMPARE(stateOf(4), int(MarkdownHighlighter::Prose));
        QCOMPARE(stateOf(5), int(MarkdownHighlighter::Prose));

        QCOMPARE(MarkdownHighlighter::openingFenceLength(QStringLiteral("```ruby")), 3);
        QCOMPARE(MarkdownHighlighter::openingFenceLength(QStringLiteral("    ```")), 0);
        QVERIFY(!MarkdownHighlighter::closesFence(QStringLiteral("``` text"), 3));
    }

    void hidesNoMarkersInsideCode() {
        Backend backend;
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nTextEdit {}", QUrl());
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> editor(component.create());
        QVERIFY2(editor, qPrintable(component.errorString()));
        auto *quickDocument = editor->property("textDocument").value<QQuickTextDocument *>();
        QVERIFY(quickDocument);
        backend.attachDocument(quickDocument);
        QTextDocument &document = *quickDocument->textDocument();
        auto *highlighter = document.findChild<MarkdownHighlighter *>();
        QVERIFY(highlighter);
        editor->setProperty("text", QStringLiteral("``` **opening**\n"
                                                   "# _literal_ [link](url)\n"
                                                   "```  \n"
                                                   "*prose*\n"
                                                   "`*literal*`\n"
                                                   "```\n"
                                                   "_unterminated_"));
        highlighter->rehighlight();
        const auto hiddenIn = [&](int blockNumber) {
            int hidden = 0;
            for (const auto &range : document.findBlockByNumber(blockNumber).layout()->formats()) {
                if (range.format.fontPointSize() == 1.0)
                    hidden += range.length;
            }
            return hidden;
        };
        for (int blockNumber : {0, 1, 2, 5, 6})
            QCOMPARE(hiddenIn(blockNumber), 0);
        QCOMPARE(hiddenIn(3), 2);
        // Away from the caret a code span hides its backticks, but never the
        // asterisks inside it.
        QCOMPARE(hiddenIn(4), 2);

        // Removing a fence rehighlights the following blocks as prose.
        QTextCursor cursor(&document);
        cursor.setPosition(document.findBlockByNumber(5).position());
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        QTRY_COMPARE(document.findBlockByNumber(6).userState(), int(MarkdownHighlighter::Prose));
        QCOMPARE(hiddenIn(6), 2);
    }

    // Typing, clicking and undo leave the caret where the eye expects it.
    // A desktop theme may turn hover off; the names of the icons still show.
    void namesIconsOnHover() {
        QTemporaryDir vault;
        writeFile(vault.filePath("Lake.md"), "# Lake\n");
        NotesWindow notes(vault.path());
        QVERIFY(notes.open(vault.filePath("Lake.md")));
        const auto shots = qEnvironmentVariable("CORVUS_SHOTS");
        for (const char *name : {"newTabButton", "railShowSidebar", "railNewNote", "inspectorToggle", "railHome"}) {
            auto *item = findInWindow<QQuickItem *>(notes.window, name);
            QVERIFY2(item, name);
            QTest::mouseMove(notes.window, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
            QTRY_VERIFY2(item->property("hovered").toBool(), name);
            // By its icon, whole, inside the window.
            const auto shown = [&] {
                for (QQuickItem *child : itemsUnder(notes.window->contentItem())) {
                    if (!child->isVisible() || child == item || child->property("text").toString() != item->property("tooltip").toString()
                            || child->width() < 10) continue;
                    const QRectF box = child->mapRectToScene(child->boundingRect());
                    const QPointF icon = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
                    if (QRectF(0, 0, notes.window->width(), notes.window->height()).contains(box)
                            && qAbs(box.center().y() - icon.y()) < 90 && qAbs(box.center().x() - icon.x()) < 160) return true;
                }
                return false;
            };
            QTRY_VERIFY2(shown(), name);
        }
        if (!shots.isEmpty()) { QTest::qWait(300); notes.window->grabWindow().save(shots + "/tip.png"); }
    }

    void dragNotesIntoGroupsAndSplits() {
        QTemporaryDir vault;
        QStringList paths;
        for (const auto &name : {"Lake", "Ridge", "Valley", "Forest", "Hill", "Stream"}) {
            paths << vault.filePath(QString(name) + ".md");
            writeFile(paths.last(), "# " + QByteArray(name) + "\n");
        }
        NotesWindow notes(vault.path());
        QVERIFY(notes.ok);
        auto *ws = workspaceOf(notes);
        auto *window = notes.window;
        window->resize(1440, 900);
        for (int i = 0; i < 4; ++i) QVERIFY(notes.open(paths[i]));
        ws->removeTab(0);
        const int id = ws->groupTab(0);
        ws->editGroup(id, "Places", 2);
        const auto item = [&](const QString &name) { return findInWindow<QQuickItem *>(window, name); };
        const auto center = [](QQuickItem *it) { return it->mapToScene(it->boundingRect().center()).toPoint(); };
        const auto drag = [&](QQuickItem *source, QPoint end, QString side = {}) {
            QVERIFY(source && source->isVisible());
            const auto start = center(source);
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
            for (int i = 1; i <= 10; ++i)
                QTest::mouseMove(window, start + (end - start) * i / 10, 18);
            QTest::qWait(60);
            auto *preview = item("snapPreview0");
            const bool highlighted = preview && preview->isVisible() && preview->property("edge").toString() == side;
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, end);
            if (!side.isEmpty()) QVERIFY(highlighted);
            QTest::qWait(240);
        };
        const auto members = [&] {
            return ws->panes().first().toMap()["groups"].toList().value(0).toMap()["tabs"].toList();
        };
        QTest::qWait(250);
        auto *chip = item("groupChip0");
        QVERIFY(chip && item("tab1") && item("tab2") && item("tab3"));
        drag(item("tab1"), center(chip));
        QTRY_COMPARE(members(), (QVariantList{0, 1}));
        const auto select = [&](QQuickItem *it) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, center(it));
        };
        select(item("tab2"));
        select(item("tab3"));
        QCOMPARE(ws->activeIndex(), 1);
        drag(item("tab2"), center(chip));
        QTRY_COMPARE(members(), (QVariantList{0, 1, 2, 3}));
        auto *hill = item("fileRow:Hill.md");
        auto *stream = item("fileRow:Stream.md");
        QVERIFY(hill && stream && hill->isVisible() && stream->isVisible());
        select(hill);
        select(stream);
        QCOMPARE(ws->rowCount(), 4);
        drag(stream, center(chip));
        QTRY_COMPARE(members().size(), 6);
        QCOMPARE(ws->rowCount(), 6);
        const auto edge = [&](double x, double y) {
            // The island repeater recreates its delegates after each split.
            auto *island = item("documentIsland");
            if (!island) return QPoint();
            return island->mapToScene({island->width()*x, island->height()*y}).toPoint();
        };
        drag(item("fileRow:Hill.md"), edge(0.97, 0.5), "right");
        QTRY_COMPARE(ws->panes().size(), 2);
        QCOMPARE(ws->paneTree().toMap()["b"].toInt(), 1);
        QCOMPARE(ws->activeBackend()->fileUrl().toLocalFile(), paths[4]);
        QCOMPARE(members().size(), 6);
        ws->closePane(1);
        QTest::qWait(250);
        auto *doc = ws->documentAt(1);
        drag(item("tab1"), edge(0.03, 0.5), "left");
        QTRY_COMPARE(ws->panes().size(), 2);
        QCOMPARE(ws->paneTree().toMap()["a"].toInt(), 1);
        QCOMPARE(ws->activeBackend(), doc);
        QCOMPARE(members().size(), 5);
        ws->closePane(1);
        QTest::qWait(250);
        for (bool top : {true, false}) {
            drag(item("fileRow:Hill.md"), edge(0.5, top ? 0.08 : 0.96), top ? "top" : "bottom");
            QTRY_COMPARE(ws->panes().size(), 2);
            QVERIFY(ws->paneTree().toMap()["down"].toBool());
            QCOMPARE(ws->paneTree().toMap()[top ? "a" : "b"].toInt(), 1);
            ws->closePane(1);
            QTest::qWait(250);
        }
        ws->ungroupTab(2);
        window->setProperty("noteListVisible", true);
        QTest::qWait(300);
        auto *ridge = item("noteCard:" + paths[1]);
        auto *valley = item("noteCard:" + paths[2]);
        QVERIFY(ridge && valley && item("groupChip0"));
        select(ridge);
        select(valley);
        drag(valley, center(item("groupChip0")));
        QTRY_COMPARE(members().size(), 6);
        QCOMPARE(ws->rowCount(), 6);
        for (const auto &path : paths) QVERIFY(QFileInfo::exists(path));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void groupsTabs() {
        const auto organization = QCoreApplication::organizationName();
        const auto restore = qScopeGuard([organization] { QCoreApplication::setOrganizationName(organization); });
        QCoreApplication::setOrganizationName("CorvusTest");
        QTemporaryDir vault;
        QStringList paths;
        for (const char *name : {"Lake", "Ridge", "Valley", "Meadow", "Harbour"}) {
            paths << vault.filePath(QString(name) + ".md");
            writeFile(paths.last(), "# " + QByteArray(name) + "\n\nWords.\n");
        }
        NotesWindow notes(vault.path());
        for (const auto &path : paths) QVERIFY(notes.open(path));
        auto *ws = workspaceOf(notes);
        ws->removeTab(0);
        QCOMPARE(ws->rowCount(), 5);
        const auto pane = [&] { return ws->panes().first().toMap(); };
        const auto group = [&](int at) { return pane()["groups"].toList().value(at).toMap(); };
        const auto tab = [&](int row) { return findInWindow<QQuickItem *>(notes.window, "tab" + QString::number(row)); };

        // Tabs of a group stand together, whatever was opened between them.
        const int trips = ws->groupTab(0);
        QCOMPARE(ws->groupTab(2, trips), trips);
        QCOMPARE(pane()["tabs"].toList(), (QVariantList{0, 2, 1, 3, 4}));
        const int work = ws->groupTab(3);
        QVERIFY(group(0)["color"] != group(1)["color"]);
        ws->groupTab(4, work);

        // The editor names it and colours it as they are picked.
        auto *bar = findInWindow<QQuickItem *>(notes.window, "topBar");
        QVERIFY(QMetaObject::invokeMethod(bar, "nameGroup", Q_ARG(QVariant, trips)));
        QTRY_VERIFY(notes.window->activeFocusItem() && notes.window->activeFocusItem()->objectName() == "groupName");
        typeInto(notes.window, "Trips");
        QCOMPARE(group(0)["name"].toString(), QString("Trips"));
        auto *swatch = findInWindow<QQuickItem *>(notes.window, "groupColor2");
        QVERIFY(swatch);
        QTest::qWait(250);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, swatch->mapToScene(QPointF(8, 8)).toPoint());
        QCOMPARE(group(0)["color"].toInt(), 2);
        QCOMPARE(group(0)["name"].toString(), QString("Trips"));
        const auto shots = qEnvironmentVariable("CORVUS_SHOTS");
        ws->editGroup(work, "Work", 0);
        if (!shots.isEmpty()) { QTest::qWait(300); notes.window->grabWindow().save(shots + "/groups.png"); }
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(notes.editor()->hasActiveFocus());

        // A click on the chip folds it, all but the open note.
        ws->setActiveIndex(2);
        auto *chip = findInWindow<QQuickItem *>(notes.window, "groupChip0");
        QVERIFY(chip);
        QTest::qWait(250);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, chip->mapToScene(QPointF(10, chip->height() / 2)).toPoint());
        QVERIFY(group(0)["folded"].toBool());
        QVERIFY(!tab(0)->isVisible());
        QVERIFY(tab(2)->isVisible());
        ws->setActiveIndex(1);
        QVERIFY(!tab(2)->isVisible());
        if (!shots.isEmpty()) { QTest::qWait(300); notes.window->grabWindow().save(shots + "/folded.png"); }
        ws->toggleStacked();
        if (!shots.isEmpty()) { ws->toggleGroup(trips); QTest::qWait(300); notes.window->grabWindow().save(shots + "/stacked.png"); ws->toggleGroup(trips); }
        ws->toggleStacked();

        // Saved with the workspace, and gone with its last tab.
        QVERIFY(ws->saveWorkspace("Field", {{"sidebar", true}}));
        QVERIFY(ws->loadWorkspace("Field")["loaded"].toBool());
        QCOMPARE(group(0)["name"].toString(), QString("Trips"));
        QCOMPARE(group(0)["color"].toInt(), 2);
        QVERIFY(group(0)["folded"].toBool());
        QCOMPARE(group(0)["tabs"].toList().size(), 2);
        QCOMPARE(group(1)["name"].toString(), QString("Work"));
        ws->dissolveGroup(group(1)["id"].toInt());
        QCOMPARE(pane()["groups"].toList().size(), 1);
        for (const QVariant &row : group(0)["tabs"].toList()) ws->ungroupTab(row.toInt());
        QVERIFY(pane()["groups"].toList().isEmpty());
        QCOMPARE(pane()["tabs"].toList().size(), 5);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void savesNewNotesInTheOpenFolder() {
        QTemporaryDir vault;
        const QString root = QFileInfo(vault.path()).canonicalFilePath();
        QVERIFY(QDir(root).mkpath("Projects/Boat"));
        writeFile(root + "/Projects/Plan.md", "# Plan\n");
        writeFile(root + "/Projects/Boat/Hull.md", "# Hull\n");
        NotesWindow notes(root);
        auto *ws = workspaceOf(notes);
        const auto folder = [&] { return notes.window->property("openFolder").toString(); };
        const auto run = [&](const char *id) { QMetaObject::invokeMethod(notes.window, "runCommand", Q_ARG(QVariant, id)); };
        const auto ready = [&] { return QTest::qWaitFor([&] { return notes.editor() && notes.editor()->hasActiveFocus()
                                                                   && ws->activeBackend()->fileUrl().isEmpty(); }); };

        // With no folder open a new note saves itself at the top of the vault.
        run("new-tab");
        QVERIFY(ready());
        typeInto(notes.window, "Wild ideas");
        QTest::keyClick(notes.window, Qt::Key_Return);
        typeInto(notes.window, "and more");
        QTRY_COMPARE(notes.currentPath(), root + "/Wild ideas.md");
        QTRY_COMPARE(readFile(root + "/Wild ideas.md"), QByteArray("Wild ideas\nand more"));

        // A folder clicked in the sidebar takes the next ones, from Home too.
        run("home");
        QTest::qWait(300);
        auto *row = findInWindow<QQuickItem *>(notes.window, "fileRow:Projects");
        QVERIFY(row);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, row->mapToScene(QPointF(80, 10)).toPoint());
        QCOMPARE(folder(), QString("Projects"));
        run("home");
        run("new-tab");
        QVERIFY(ready());
        const auto shots = qEnvironmentVariable("CORVUS_SHOTS");
        if (!shots.isEmpty()) { QTest::qWait(300); notes.window->grabWindow().save(shots + "/folder.png"); }
        typeInto(notes.window, "Wild ideas");
        QTRY_COMPARE(notes.currentPath(), root + "/Projects/Wild ideas.md");
        // Its name follows its first line, once the caret leaves it.
        typeInto(notes.window, " two");
        QTest::qWait(1700);
        QCOMPARE(notes.currentPath(), root + "/Projects/Wild ideas.md");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(notes.currentPath(), root + "/Projects/Wild ideas two.md");
        QVERIFY(!QFile::exists(root + "/Projects/Wild ideas.md"));

        // The same name again takes the next free one, and closing saves too.
        run("new-tab");
        QVERIFY(ready());
        typeInto(notes.window, "Plan");
        const int tabs = ws->rowCount();
        run("close-tab");
        QTRY_COMPARE(ws->rowCount(), tabs - 1);
        QCOMPARE(readFile(root + "/Projects/Plan 2.md"), QByteArray("Plan"));
        QCOMPARE(readFile(root + "/Projects/Plan.md"), QByteArray("# Plan\n"));

        // An open note's folder counts, and the New note dialog agrees.
        QVERIFY(notes.open(root + "/Projects/Boat/Hull.md"));
        QTRY_COMPARE(folder(), QString("Projects/Boat"));
        run("new-note");
        QTRY_COMPARE(notes.window->activeFocusItem()->objectName(), QString("noteDialogField"));
        typeInto(notes.window, "Sails");
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(notes.currentPath(), root + "/Projects/Boat/Sails.md");

        // An empty tab leaves no file and asks nothing.
        const auto files = QDir(root + "/Projects/Boat").entryList(QDir::Files);
        run("new-tab");
        QVERIFY(ready());
        typeInto(notes.window, "  ");
        const int open = ws->rowCount();
        run("close-tab");
        QTRY_COMPARE(ws->rowCount(), open - 1);
        QCOMPARE(QDir(root + "/Projects/Boat").entryList(QDir::Files), files);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void renamesFromTheTitle() {
        QTemporaryDir vault;
        const QString root = QFileInfo(vault.path()).canonicalFilePath();
        writeFile(root + "/Lake.md", "---\ncover: dawn\n---\nWater.\n");
        writeFile(root + "/Ridge.md", "---\ncover: dawn\n---\n# Ridge\n\nStone.\n");
        writeFile(root + "/Map.md", "[[Lake]] and [[Ridge]]\n");
        NotesWindow notes(root);
        QTRY_COMPARE(notes.library->noteCount(), 3);
        QTRY_VERIFY(!notes.library->property("indexing").toBool());
        QVERIFY(notes.open(root + "/Lake.md"));
        // A click on the cover's title, a new name, Enter.
        const auto field = [&] { return findInWindow<QQuickItem *>(notes.pane(), "coverTitleField"); };
        QTRY_VERIFY(field() && field()->isVisible());
        QCOMPARE(field()->property("text").toString(), QString("Lake"));
        QTest::qWait(200);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, field()->mapToScene(QPointF(20, field()->height() / 2)).toPoint());
        QTRY_VERIFY(field()->hasActiveFocus());
        QTest::keyClick(notes.window, Qt::Key_End);
        typeInto(notes.window, " Como");
        const auto shots = qEnvironmentVariable("CORVUS_SHOTS");
        if (!shots.isEmpty()) { QTest::qWait(200); notes.window->grabWindow().save(shots + "/cover.png"); }
        QTest::keyClick(notes.window, Qt::Key_Return);
        QTRY_COMPARE(notes.currentPath(), root + "/Lake Como.md");
        QTRY_COMPARE(field()->property("text").toString(), QString("Lake Como"));
        QTRY_VERIFY(readFile(root + "/Map.md").contains("[[Lake Como]]"));
        // Esc leaves the name alone.
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, field()->mapToScene(QPointF(20, field()->height() / 2)).toPoint());
        typeInto(notes.window, "zzz");
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QCOMPARE(field()->property("text").toString(), QString("Lake Como"));
        QCOMPARE(notes.currentPath(), root + "/Lake Como.md");

        // A heading that is the note's name takes the name along with it.
        QTRY_VERIFY(!notes.library->property("indexing").toBool());
        auto *editor = notes.open(root + "/Ridge.md");
        QVERIFY(editor);
        QVERIFY(!field()->isVisible());
        QTest::qWait(100);
        editor->setProperty("cursorPosition", editor->property("text").toString().indexOf("# Ridge") + 7);
        typeInto(notes.window, " walk");
        QCOMPARE(notes.currentPath(), root + "/Ridge.md");
        QVERIFY(!field()->isVisible());
        QTest::keyClick(notes.window, Qt::Key_Down);
        QTRY_COMPARE(notes.currentPath(), root + "/Ridge walk.md");
        QTRY_VERIFY(readFile(root + "/Map.md").contains("[[Ridge walk]]"));
        QTRY_VERIFY(readFile(root + "/Ridge walk.md").contains("# Ridge walk\n"));
        // And the other way, when it is renamed from the sidebar.
        QTRY_VERIFY(!notes.library->property("indexing").toBool());
        notes.library->renameNote(root + "/Ridge walk.md", "Crest", true);
        QTRY_VERIFY(editor->property("text").toString().contains("# Crest\n"));
        QTRY_VERIFY(readFile(root + "/Crest.md").contains("# Crest\n"));
        // A name already taken is left alone.
        editor->setProperty("cursorPosition", editor->property("text").toString().indexOf("# Crest") + 7);
        for (int i = 0; i < 5; ++i) QTest::keyClick(notes.window, Qt::Key_Backspace);
        typeInto(notes.window, "Map");
        QTest::keyClick(notes.window, Qt::Key_Down);
        QTest::qWait(200);
        QCOMPARE(notes.currentPath(), root + "/Crest.md");
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void keepsTheCaretSteady() {
        QTemporaryDir vault;
        const QString path = vault.filePath("steady.md");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("# Title\n\nFirst words here.\n\nSome **bold words** and "
                   "[a link](https://example.com/a/rather/long/path/that/wraps/the/line/when/shown/in/full) then a tail.\n\n"
                   "- [x] task two\n\nLast words.\n" + QByteArray("\nfiller paragraph words\n").repeated(40));
        file.close();
        // The clicks below land a pixel or two into a letter, which a
        // proportional font's narrow "i" cannot hold; measure in mono.
        QSettings().setValue(QStringLiteral("editor/font"), QStringLiteral("IBM Plex Mono"));
        const auto font = qScopeGuard([] { QSettings().remove(QStringLiteral("editor/font")); });
        NotesWindow notes(vault.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(path);
        QVERIFY(editor);
        auto *flick = findInWindow<QQuickItem *>(notes.pane(), "editorScroll");
        QVERIFY(flick);
        const QString text = editor->property("text").toString();
        const auto caret = [&] { return editor->property("cursorPosition").toInt(); };
        const auto rect = [&] { return editor->property("cursorRectangle").toRectF(); };
        const auto put = [&](int position) { editor->setProperty("cursorPosition", position); QTest::qWait(60); };
        const auto pointAt = [&](int position) {
            QRectF r;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, position));
            return editor->mapToScene(QPointF(r.x() + 1, r.center().y())).toPoint();
        };
        // Sent straight in, so what is read is what the next frame would show.
        const auto press = [&](int key, const QString &typed) {
            QKeyEvent event(QEvent::KeyPress, key, {}, typed);
            QCoreApplication::sendEvent(notes.window, &event);
        };

        // A click on a line that hides its markers selects nothing, and a
        // double click takes the word under it.
        put(0);
        for (const char *word : {"words**", "link]", "two"}) {
            put(text.indexOf("filler") + 3);
            QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
            const int target = text.indexOf(word) + 1;
            const QPoint point = pointAt(target);
            QTest::mousePress(notes.window, Qt::LeftButton, {}, point);
            QTest::mouseMove(notes.window, point + QPoint(1, 0));
            QTest::mouseRelease(notes.window, Qt::LeftButton, {}, point + QPoint(1, 0));
            QCOMPARE(caret(), target);
            QCOMPARE(editor->property("selectedText").toString(), QString());
            // A drawn link opens once a double click is ruled out.
            if (QString(word) == "link]") {
                QTRY_VERIFY(!openedUrls.urls.isEmpty());
                QVERIFY(openedUrls.urls.constLast().toString().startsWith("https://example.com/a/"));
            }
            const auto opened = openedUrls.urls.size();
            put(text.indexOf("filler") + 3);
            QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
            QTest::mouseDClick(notes.window, Qt::LeftButton, {}, pointAt(target));
            QCOMPARE(editor->property("selectedText").toString(), QString(word).remove(QRegularExpression("\\W")));
            // A double click selects without opening.
            QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
            QCOMPARE(openedUrls.urls.size(), opened);
        }

        // Nor does a click near the bottom edge move the page under it, even
        // as the long link above folds up again.
        put(text.indexOf("a link") + 1);
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        flick->setProperty("contentY", 200);
        const QPoint low(editor->mapToScene(QPointF(60, 0)).toPoint().x(), notes.window->height() - 100);
        QTest::mousePress(notes.window, Qt::LeftButton, {}, low);
        const qreal shown = editor->mapToScene(rect().topLeft()).y();
        QVERIFY(qAbs(shown - low.y()) < 40);
        QTest::mouseMove(notes.window, low + QPoint(1, 0));
        QTest::mouseRelease(notes.window, Qt::LeftButton, {}, low);
        QTest::qWait(60);
        QVERIFY(qAbs(editor->mapToScene(rect().topLeft()).y() - shown) <= 1);
        QCOMPARE(editor->property("selectedText").toString(), QString());

        // The line Return opens is where the first letter lands.
        const int end = text.indexOf("here.") + 5;
        put(end);
        for (int returns : {1, 2}) {
            for (int i = 0; i < returns; ++i) press(Qt::Key_Return, "\r");
            const qreal y = rect().y();
            QTest::qWait(60);
            QCOMPARE(rect().y(), y);
            press(Qt::Key_X, "x");
            QCOMPARE(rect().y(), y);
            QTest::qWait(60);
            QCOMPARE(rect().y(), y);
        }
        // So is every other blank line, however it was reached.
        const QString lines = QStringLiteral("One.\nTwo.\n\nThree.\n\n\n\nFour.\n\n## Five\n\nSix.\n");
        for (int at : {4, 10, 18, 19, 20, 27, 36, 42}) {
            for (int returns : {0, 1, 2, 3}) {
                // At the end of a written line there is no blank one yet.
                if (!returns && lines.at(at - 1) != '\n') continue;
                editor->setProperty("text", lines);
                put(at);
                for (int i = 0; i < returns; ++i) press(Qt::Key_Return, "\r");
                const QRectF blank = rect();
                press(Qt::Key_X, "x");
                QCOMPARE(rect().y(), blank.y());
                QCOMPARE(rect().height(), blank.height());
                QTest::qWait(30);
                QCOMPARE(rect().y(), blank.y());
            }
        }
        editor->setProperty("text", text);
        put(end);

        const auto shots = qEnvironmentVariable("CORVUS_SHOTS");
        if (!shots.isEmpty()) notes.window->grabWindow().save(shots + "/caret.png");

        // A heading's caret is full height before its title has a letter.
        press(Qt::Key_Return, "\r");
        press(Qt::Key_NumberSign, "#");
        press(Qt::Key_Space, " ");
        const QRectF empty = rect();
        press(Qt::Key_H, "h");
        QCOMPARE(rect().height(), empty.height());
        QCOMPARE(rect().y(), empty.y());
        QVERIFY(empty.height() > 10);

        // Undo goes back to the edit, not to the top of the note.
        while (editor->property("text").toString() != text) {
            const QString before = editor->property("text").toString();
            QTest::keyClick(notes.window, Qt::Key_Z, Qt::ControlModifier);
            QVERIFY(editor->property("text").toString() != before);
            QVERIFY(caret() >= end);
        }
        QCOMPARE(caret(), end);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void showsMarkersAroundTheCaret() {
        const QString text = QStringLiteral("a **b** c");
        // Away from the bold, its markers stay hidden.
        for (int caret : {0, 1, 8, 9}) {
            const auto formats = highlightedFormats(text, caret);
            for (int i : {2, 3, 5, 6})
                QCOMPARE(formats.at(i).fontPointSize(), 1.0);
        }
        // In it or against either end, they show, still in the marker colour.
        for (int caret : {2, 3, 4, 5, 7}) {
            const auto formats = highlightedFormats(text, caret);
            for (int i : {2, 3, 5, 6}) {
                QVERIFY(formats.at(i).fontPointSize() != 1.0);
                QCOMPARE(formats.at(i).foreground().color(), QColor(QStringLiteral("#4f525a")));
            }
            QCOMPARE(formats.at(4).fontWeight(), int(QFont::Bold));
        }

        // Everything the caret sits in shows, and nothing beside it.
        const QString nested = QStringLiteral("*a __b__ c* _d_");
        const auto formats = highlightedFormats(nested, 5);
        for (int i : {0, 3, 4, 6, 7, 10})
            QVERIFY(formats.at(i).fontPointSize() != 1.0);
        for (int i : {12, 14})
            QCOMPARE(formats.at(i).fontPointSize(), 1.0);

        // Moving to another line hides them again there.
        QTextDocument document;
        document.setPlainText(QStringLiteral("**a**\nb"));
        MarkdownHighlighter highlighter(&document);
        highlighter.setCaret(1);
        QVERIFY(document.firstBlock().layout()->formats().constFirst().format.fontPointSize() != 1.0);
        highlighter.setCaret(7);
        QCOMPARE(document.firstBlock().layout()->formats().constFirst().format.fontPointSize(), 1.0);
    }

    void takesTheCodePanelFromTheTheme() {
        QTemporaryDir homeDirectory;
        QVERIFY(homeDirectory.isValid());

        const QByteArray originalHome = qgetenv("HOME");
        struct HomeRestorer {
            QByteArray value;
            ~HomeRestorer() { qputenv("HOME", value); }
        } restoreHome{originalHome};
        QVERIFY(qputenv("HOME", homeDirectory.path().toUtf8()));

        const QString themeDirectory = homeDirectory.path()
            + QStringLiteral("/.local/state/omarchy/current/theme");
        QVERIFY(QDir().mkpath(themeDirectory));

        Backend backend;
        const auto codePanelFor = [&themeDirectory, &backend](const QByteArray &palette) {
            QFile colorsFile(themeDirectory + QStringLiteral("/colors.toml"));
            if (!colorsFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                return QColor();
            colorsFile.write(palette);
            colorsFile.close();
            // Reload the same backend so a missing key cannot inherit the
            // previous theme's panel color.
            backend.setDarkMode(!backend.darkMode());
            return QColor(backend.themeCodeBackground());
        };

        // The shade the theme names for panels wins.
        QCOMPARE(codePanelFor("mode = \"dark\"\n"
                              "background = \"#111c18\"\n"
                              "foreground = \"#c1c497\"\n"
                              "lighter_background = \"#23372b\"\n"),
                 QColor(QStringLiteral("#23372b")));

        // Themes naming none leave code on a shade mixed from the page: a
        // little off the background, and nowhere near the text.
        const QColor mixedDark = codePanelFor("mode = \"dark\"\n"
                                              "background = \"#000000\"\n"
                                              "foreground = \"#ffffff\"\n");
        QVERIFY(mixedDark != QColor(Qt::black));
        QVERIFY(mixedDark.lightness() < 60);

        const QColor mixedLight = codePanelFor("mode = \"light\"\n"
                                               "background = \"#ffffff\"\n"
                                               "foreground = \"#000000\"\n");
        QVERIFY(mixedLight != QColor(Qt::white));
        QVERIFY(mixedLight.lightness() > 195);

        QCOMPARE(codePanelFor("mode = \"light\"\n"
                              "background = \"#ffffff\"\n"
                              "foreground = \"#000000\"\n"
                              "lighter_background = \"garbage\"\n"), mixedLight);

        // A theme whose lighter background is the page itself would leave code
        // with no panel at all, so it falls back to the mix as well.
        QVERIFY(codePanelFor("mode = \"dark\"\n"
                             "background = \"#0c0b0c\"\n"
                             "foreground = \"#fafcfb\"\n"
                             "lighter_background = \"#0c0b0c\"\n")
                != QColor(QStringLiteral("#0c0b0c")));
    }

    void rendersBoldItalicRuns() {
        const QString text = QStringLiteral("a ***word*** b");
        const auto markup = MarkdownHighlighter::inlineMarkup(text);
        QCOMPARE(markup.size(), 2);
        QCOMPARE(markup.at(0).kind, MarkdownHighlighter::InlineKind::Bold);
        QCOMPARE(markup.at(1).kind, MarkdownHighlighter::InlineKind::Italic);
        QCOMPARE(markup.at(1).content.start, 5);
        QCOMPARE(markup.at(1).content.length, 4);

        const auto formats = highlightedFormats(text);
        QVERIFY(formats.at(5).fontItalic());
        QCOMPARE(formats.at(5).fontWeight(), int(QFont::Bold));
        for (int i : {2, 3, 4, 9, 10, 11})
            QCOMPARE(formats.at(i).fontPointSize(), 1.0);
    }

    // Markers nested inside other markup stay hidden, as the caret skips them.
    void hidesMarkersInsideNestedMarkup() {
        const QString linked = QStringLiteral("[**a**](u)");
        const auto linkFormats = highlightedFormats(linked);
        for (int i : {0, 1, 2, 4, 5, 6})
            QCOMPARE(linkFormats.at(i).fontPointSize(), 1.0);
        QCOMPARE(linkFormats.at(3).fontWeight(), int(QFont::Bold));
        QVERIFY(linkFormats.at(3).fontUnderline());

        const QString nested = QStringLiteral("*a __b__ c*");
        const auto nestedFormats = highlightedFormats(nested);
        for (int i : {0, 3, 4, 6, 7, 10})
            QCOMPARE(nestedFormats.at(i).fontPointSize(), 1.0);
        QVERIFY(nestedFormats.at(5).fontItalic());
        QCOMPARE(nestedFormats.at(5).fontWeight(), int(QFont::Bold));
    }

    void honoursBackslashEscapes() {
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("\\*not\\* here")).isEmpty());
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("\\[x](y)")).isEmpty());
        QVERIFY(MarkdownHighlighter::inlineMarkup(QStringLiteral("\\~~not~~")).isEmpty());
        // An escaped backslash leaves the marker alone.
        QCOMPARE(MarkdownHighlighter::inlineMarkup(QStringLiteral("\\\\*yes*")).size(), 1);
    }

    void leavesThematicBreaksAlone() {
        for (const QString &rule : {QStringLiteral("*****"), QStringLiteral("___"),
                                    QStringLiteral("* * *")}) {
            QVERIFY2(MarkdownHighlighter::inlineMarkup(rule).isEmpty(), qPrintable(rule));
            const auto formats = highlightedFormats(rule);
            for (const QTextCharFormat &format : formats) {
                QVERIFY(format.fontWeight() != QFont::Bold);
                QVERIFY(format.fontPointSize() != 1.0);
            }
        }
    }

    void mergesInlineStylesWithTheBlock() {
        // A heading stays bold under italic, a link, or code.
        const auto heading = highlightedFormats(QStringLiteral("# head *it* [l](u) `c`"));
        QVERIFY(heading.at(8).fontItalic());
        QCOMPARE(heading.at(8).fontWeight(), int(QFont::Bold));
        QCOMPARE(heading.at(13).fontWeight(), int(QFont::Bold));
        QCOMPARE(heading.at(20).fontWeight(), int(QFont::Bold));

        // A quote keeps its colour under bold.
        const auto quote = highlightedFormats(QStringLiteral("> quote **b**"));
        QCOMPARE(quote.at(10).fontWeight(), int(QFont::Bold));
        QCOMPARE(quote.at(10).foreground().color(), quote.at(3).foreground().color());
    }

    void recognisesTildeFences() {
        QTextDocument document;
        document.setPlainText(QStringLiteral("~~~js\n"
                                            "*code*\n"
                                            "```\n"
                                            "~~~\n"
                                            "after *it*\n"));
        MarkdownHighlighter highlighter(&document);
        highlighter.rehighlight();
        const auto stateOf = [&document](int blockNumber) {
            return document.findBlockByNumber(blockNumber).userState();
        };
        QVERIFY(stateOf(0) >= int(MarkdownHighlighter::InsideFence));
        QVERIFY(stateOf(1) >= int(MarkdownHighlighter::InsideFence));
        // Backticks do not close a tilde fence.
        QVERIFY(stateOf(2) >= int(MarkdownHighlighter::InsideFence));
        QCOMPARE(stateOf(3), int(MarkdownHighlighter::Prose));
        QCOMPARE(stateOf(4), int(MarkdownHighlighter::Prose));
    }

    void readsLinkDestinationsWithParentheses() {
        QCOMPARE(MarkdownHighlighter::linkUrlAt(QStringLiteral("[a](b(c))"), 1),
                 QStringLiteral("b(c)"));
        QCOMPARE(MarkdownHighlighter::linkUrlAt(QStringLiteral("[a](b) and (c)"), 1),
                 QStringLiteral("b"));
    }

    void followsOmarchyAcrossPresetChanges() {
        ScopedTheme theme("mode = \"dark\"\nbackground = \"#112233\"\n");
        QVERIFY(theme.ok);
        const auto cleanup = qScopeGuard([] { QSettings().remove("ui/appearance"); });
        Backend backend;
        ThemeStore prefs;
        prefs.setSource(&backend);
        QCOMPARE(prefs.colors().value("background").toString(), "#112233");
        const auto file = theme.home.filePath(".local/state/omarchy/current/theme/colors.toml");
        writeFile(file, "mode = \"light\"\nbackground = \"#fafafa\"\n");
        QTRY_COMPARE(prefs.colors().value("background").toString(), "#fafafa");
        QVERIFY(!prefs.dark());
        for (const auto &preset : prefs.presets().mid(1)) {
            prefs.set("preset", preset);
            prefs.set("mode", "light");
            const auto paper = prefs.colors().value("background").toString();
            QVERIFY(paper != "#fafafa");
            prefs.set("mode", "dark");
            QVERIFY(prefs.dark());
            QVERIFY(prefs.colors().value("background").toString() != paper);
        }
        prefs.set("mode", "system");
        QVERIFY(!prefs.dark());
        writeFile(file, "mode = \"dark\"\nbackground = \"#202124\"\n");
        QTRY_VERIFY(prefs.dark());
        QVERIFY(prefs.colors().value("background").toString() != "#202124");
        prefs.set("preset", "system");
        QCOMPARE(prefs.colors().value("background").toString(), "#202124");
    }

    void remembersAppearanceWithoutZoomingTheDocument() {
        QTemporaryDir dir;
        writeFile(dir.filePath("Note.md"), "# Note\n");
        const auto cleanup = qScopeGuard([] { QSettings().remove("ui"); });
        QSettings().setValue("ui/keyOverrides", QStringLiteral(R"({"appearance":["Ctrl+9"]})"));
        {
            NotesWindow notes(dir.path());
            QVERIFY(notes.ok);
            notes.keepUiState = true;
            auto *ui = notes.window->findChild<QObject *>("uiTokens");
            auto *prefs = notes.window->findChild<ThemeStore *>();
            QVERIFY(ui && prefs && notes.pane());
            const auto fontSize = notes.pane()->property("editorFontPixelSize").toInt();
            QVERIFY(fontSize > 0);
            const auto body = ui->property("body").toInt();
            QTest::keyClick(notes.window, Qt::Key_9, Qt::ControlModifier);
            QTRY_VERIFY(findInWindow<QQuickItem *>(notes.window, "themePreset"));
            prefs->set("preset", "paper");
            prefs->set("mode", "light");
            QCOMPARE(notes.window->property("pageColor").value<QColor>(), QColor("#fbf6e9"));
            prefs->set("interfaceSize", 130);
            QVERIFY(ui->property("body").toInt() > body);
            QCOMPARE(notes.pane()->property("editorFontPixelSize").toInt(), fontSize);
            prefs->set("transparency", 100);
            QCOMPARE(notes.window->color().alpha(), 0);
            QCOMPARE(ui->property("islandFill").value<QColor>().alpha(), 255);
            QVERIFY(ui->property("sidebarFill").value<QColor>().alpha() < 255);
            prefs->set("transparency", 60);
            prefs->set("grain", true);
            prefs->set("sidebarStyle", "aurora");
            prefs->set("swatch", 2);
            prefs->set("hue", 180);
            prefs->set("saturation", 50);
            prefs->set("lightness", 90);
            QCOMPARE(notes.window->property("pageColor").value<QColor>().name(), QColor::fromHslF(.5, .5, .9).name());
            QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
        }
        NotesWindow notes(dir.path());
        QVERIFY(notes.ok);
        auto *prefs = notes.window->findChild<ThemeStore *>();
        QVERIFY(prefs);
        QCOMPARE(prefs->preset(), "paper");
        QCOMPARE(prefs->mode(), "light");
        QCOMPARE(prefs->interfaceSize(), 130);
        QCOMPARE(notes.window->color().alpha(), 102);
        QVERIFY(prefs->grain());
        QCOMPARE(prefs->sidebarStyle(), "aurora");
        QCOMPARE(prefs->swatch(), 2);
        QCOMPARE(prefs->hue(), 180);
        QCOMPARE(prefs->saturation(), 50);
        QCOMPARE(prefs->lightness(), 90);
        prefs->restoreDefaults();
        QCOMPARE(prefs->preset(), "system");
        QCOMPARE(prefs->interfaceSize(), 100);
        QCOMPARE(notes.window->color().alpha(), 255);
        QCOMPARE(notes.window->property("pageColor").value<QColor>(), QColor(notes.backend.themeBackground()));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void reportsThemeChangesOnlyWhenTheyHappen() {
        ScopedTheme theme("mode = \"dark\"\nbackground = \"#111111\"\n");
        QVERIFY(theme.ok);
        Backend backend;
        QSignalSpy colorsSpy(&backend, &Backend::themeColorsChanged);
        QSignalSpy modeSpy(&backend, &Backend::darkModeChanged);

        // The theme names its mode, so the desktop's setting changes nothing.
        backend.setDarkMode(false);
        QVERIFY(backend.darkMode());
        QCOMPARE(colorsSpy.count(), 0);
        QCOMPARE(modeSpy.count(), 0);
    }

    void ignoresInlineMarkdownInsideCodeSpans() {
        QCOMPARE(MarkdownHighlighter::inlineMarkup(
                     QStringLiteral("`The_brown_fox` jumps")).size(), 0);
        QCOMPARE(MarkdownHighlighter::inlineMarkup(
                     QStringLiteral("`a **b** [c](d)` and `e`")).size(), 0);

        const auto mixed = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("`code_span` then *real* emphasis"));
        QCOMPARE(mixed.size(), 1);
        QCOMPARE(mixed.at(0).kind, MarkdownHighlighter::InlineKind::Italic);
        QCOMPARE(mixed.at(0).content.start, 18);
    }

    // A code span makes its own contents literal; it does not stop markup that
    // merely encloses one. Only a delimiter landing inside the code span does.
    void keepsMarkupThatEnclosesACodeSpan() {
        const auto spanning = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("_a `b` c_"));
        QCOMPARE(spanning.size(), 1);
        QCOMPARE(spanning.at(0).kind, MarkdownHighlighter::InlineKind::Italic);
        QCOMPARE(spanning.at(0).content.start, 1);
        QCOMPARE(spanning.at(0).content.length, 7);

        const auto linked = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("[see `code`](url)"));
        QCOMPARE(linked.size(), 1);
        QCOMPARE(linked.at(0).kind, MarkdownHighlighter::InlineKind::Link);
        QCOMPARE(linked.at(0).content.start, 1);
        QCOMPARE(linked.at(0).content.length, 10);

        const auto wrapped = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("*`code`*"));
        QCOMPARE(wrapped.size(), 1);
        QCOMPARE(wrapped.at(0).kind, MarkdownHighlighter::InlineKind::Italic);

        const auto bold = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("**a `b` c**"));
        QCOMPARE(bold.size(), 1);
        QCOMPARE(bold.at(0).kind, MarkdownHighlighter::InlineKind::Bold);
        QCOMPARE(bold.at(0).content.start, 2);
        QCOMPARE(bold.at(0).content.length, 7);

        // The closing underscore is inside the code span, so it is not a marker.
        QCOMPARE(MarkdownHighlighter::inlineMarkup(
                     QStringLiteral("_a `b_ c` d_")).size(), 0);
    }

    // Emphasis may enclose a code span, so the code pass has to run last for the
    // code span to keep its own styling.
    void stylesAnEnclosedCodeSpanAsCode() {
        QTextDocument document;
        MarkdownHighlighter highlighter(&document);
        document.setPlainText(QStringLiteral("_a `b` c_"));
        // The code panel comes from the theme, as Backend passes it in.
        highlighter.setTheme(true, "#101010", "#eeeeee", "#5584aa", "#23372b");
        // The constructor's own rehighlight is queued, so ask for one directly.
        highlighter.rehighlight();

        const QTextBlock block = document.firstBlock();
        QVERIFY(block.isValid());
        const auto formatAt = [&block](int index) {
            QTextCharFormat found;
            for (const QTextLayout::FormatRange &range : block.layout()->formats()) {
                if (index >= range.start && index < range.start + range.length)
                    found = range.format;
            }
            return found;
        };

        // "a" is italic and carries no code background.
        QVERIFY(formatAt(1).fontItalic());
        QCOMPARE(formatAt(1).background().style(), Qt::NoBrush);

        // The code span keeps the code background and is not italicised.
        QVERIFY(formatAt(4).background().style() != Qt::NoBrush);
        QVERIFY(!formatAt(4).fontItalic());
    }

    // A stray asterisk next to whitespace is not an emphasis delimiter, so it
    // must not swallow a bullet or the operands of arithmetic.
    void keepsWhitespaceDelimitedAsterisksLiteral() {
        // Only `*important*` is markup; the bullet stays a bullet.
        const auto bullet = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("* first *important* point"));
        QCOMPARE(bullet.size(), 1);
        QCOMPARE(bullet.at(0).kind, MarkdownHighlighter::InlineKind::Italic);
        QCOMPARE(bullet.at(0).content.start, 9);
        QCOMPARE(bullet.at(0).content.length, 9);
        QCOMPARE(bullet.at(0).markers[0].start, 8);
        QCOMPARE(bullet.at(0).markers[1].start, 18);

        // Multiplication stays exactly as typed.
        QCOMPARE(MarkdownHighlighter::inlineMarkup(
                     QStringLiteral("2 * 3 * 4")).size(), 0);

        // Real emphasis is unaffected.
        const auto shortWord = MarkdownHighlighter::inlineMarkup(QStringLiteral("*a*"));
        QCOMPARE(shortWord.size(), 1);
        QCOMPARE(shortWord.at(0).kind, MarkdownHighlighter::InlineKind::Italic);
        QCOMPARE(shortWord.at(0).content.start, 1);
        QCOMPARE(shortWord.at(0).content.length, 1);

        const auto longPhrase =
            MarkdownHighlighter::inlineMarkup(QStringLiteral("*longer text*"));
        QCOMPARE(longPhrase.size(), 1);
        QCOMPARE(longPhrase.at(0).content.length, 11);

        const auto mixed = MarkdownHighlighter::inlineMarkup(
            QStringLiteral("**bold** and *italic*"));
        QCOMPARE(mixed.size(), 2);
        QCOMPARE(mixed.at(0).kind, MarkdownHighlighter::InlineKind::Bold);
        QCOMPARE(mixed.at(1).kind, MarkdownHighlighter::InlineKind::Italic);
    }

    void loadsCurrentOmarchyTheme() {
        ScopedTheme theme(
            "mode = \"light\"\n"
            "accent = \"#112233\"\n"
            "selection = \"#445566\"\n"
            "selection_foreground = \"#fafafa\"\n"
            "background = \"#fefefe\"\n"
            "foreground = \"#101010\"\n");
        QVERIFY(theme.ok);

        Backend backend;
        QCOMPARE(backend.themeBackground(), QStringLiteral("#fefefe"));
        QCOMPARE(backend.themeForeground(), QStringLiteral("#101010"));
        QCOMPARE(backend.themeAccent(), QStringLiteral("#112233"));
        QCOMPARE(backend.themeSelection(), QStringLiteral("#445566"));
        QCOMPARE(backend.themeSelectionForeground(), QStringLiteral("#fafafa"));
        QVERIFY(!backend.darkMode());

        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        QCOMPARE(editor->property("selectionColor").value<QColor>(), QColor("#445566"));
        QCOMPARE(editor->property("selectedTextColor").value<QColor>(), QColor("#fafafa"));
    }

    void fallsBackForSelectionColors_data() {
        QTest::addColumn<QByteArray>("palette");
        QTest::addColumn<QString>("selection");
        QTest::addColumn<QString>("selectionForeground");

        QTest::newRow("bright_foreground")
            << QByteArray("foreground = \"#c0c0c0\"\n"
                          "bright_foreground = \"#ffffff\"\n"
                          "selection = \"#333333\"\n")
            << QStringLiteral("#333333") << QStringLiteral("#ffffff");
        QTest::newRow("foreground")
            << QByteArray("foreground = \"#c0c0c0\"\n"
                          "selection = \"#333333\"\n")
            << QStringLiteral("#333333") << QStringLiteral("#c0c0c0");
        QTest::newRow("selection_background")
            << QByteArray("foreground = \"#c0c0c0\"\n"
                          "selection_background = \"#222222\"\n")
            << QStringLiteral("#222222") << QStringLiteral("#c0c0c0");
    }

    void fallsBackForSelectionColors() {
        QFETCH(QByteArray, palette);
        QFETCH(QString, selection);
        QFETCH(QString, selectionForeground);

        QTemporaryDir homeDirectory;
        QVERIFY(homeDirectory.isValid());

        const QByteArray originalHome = qgetenv("HOME");
        struct HomeRestorer {
            QByteArray value;
            ~HomeRestorer() { qputenv("HOME", value); }
        } restoreHome{originalHome};
        QVERIFY(qputenv("HOME", homeDirectory.path().toUtf8()));

        const QString themeDirectory = homeDirectory.path()
            + QStringLiteral("/.local/state/omarchy/current/theme");
        QVERIFY(QDir().mkpath(themeDirectory));

        QFile colorsFile(themeDirectory + QStringLiteral("/colors.toml"));
        QVERIFY(colorsFile.open(QIODevice::WriteOnly | QIODevice::Text));
        QCOMPARE(colorsFile.write(palette), qint64(palette.size()));
        colorsFile.close();

        Backend backend;
        QCOMPARE(backend.themeSelection(), selection);
        QCOMPARE(backend.themeSelectionForeground(), selectionForeground);
    }

    void readsTomlValuesPastInlineComments() {
        // Every colour in every theme is a quoted "#rrggbb": the hash inside the quotes stays.
        QCOMPARE(Backend::tomlValue(QStringLiteral(" \"#1a1b26\" ")), QStringLiteral("#1a1b26"));
        QCOMPARE(Backend::tomlValue(QStringLiteral("\"#EDE6D6\"   # unbleached cloth")),
                 QStringLiteral("#EDE6D6"));
        QCOMPARE(Backend::tomlValue(QStringLiteral("'#445566'# no space before the hash")),
                 QStringLiteral("#445566"));
        QCOMPARE(Backend::tomlValue(QStringLiteral("\"rebecca#purple\"")),
                 QStringLiteral("rebecca#purple"));
        QCOMPARE(Backend::tomlValue(QStringLiteral(" #1a1b26 ")), QStringLiteral("#1a1b26"));
        QCOMPARE(Backend::tomlValue(QStringLiteral("\"#1a1b26")), QStringLiteral("\"#1a1b26"));
        QCOMPARE(Backend::tomlValue(QStringLiteral("\"\"")), QString());
        QCOMPARE(Backend::tomlValue(QString()), QString());
    }

    void keepsDefaultsForColorsItCannotParse() {
        ScopedTheme theme(
            "mode = \"dark\"          # warmed ink\r\n"
            "accent = \"#112233\"     # shell-white pigment\r\n"
            "selection = '#445566'\r\n"
            "background = \"#1a1b17\" # ink, warmed\r\n"
            "foreground = \"unbleached cloth\"\r\n");
        QVERIFY(theme.ok);

        Backend backend;
        QCOMPARE(backend.themeBackground(), QStringLiteral("#1a1b17"));
        QCOMPARE(backend.themeAccent(), QStringLiteral("#112233"));
        QCOMPARE(backend.themeSelection(), QStringLiteral("#445566"));
        QCOMPARE(backend.themeForeground(), QStringLiteral("#eeeeee"));
        QVERIFY(backend.darkMode());
    }

    void takesItsDefaultsFromTheModeTheThemeAsksFor() {
        ScopedTheme theme(
            "mode = \"light\"\n"
            "background = \"#ffffff\"\n"
            "foreground = \"unbleached cloth\"\n");
        QVERIFY(theme.ok);

        Backend backend;
        QVERIFY(!backend.darkMode());
        QCOMPARE(backend.themeForeground(), QStringLiteral("#222324"));
    }

    void ignoresFileWatcherEventsForSavedContents() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());

        const QString path = directory.filePath(QStringLiteral("first-save.md"));
        Backend backend;
        QSignalSpy externalChangeSpy(&backend, &Backend::externalChangeDetected);

        backend.saveAs(QUrl::fromLocalFile(path));
        QVERIFY(QFileInfo::exists(path));

        QFile sameContents(path);
        QVERIFY(sameContents.open(QIODevice::WriteOnly | QIODevice::Truncate));
        sameContents.close();
        QTest::qWait(100);
        QCOMPARE(externalChangeSpy.count(), 0);

        QFile changedContents(path);
        QVERIFY(changedContents.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(changedContents.write("changed elsewhere"), qint64(17));
        changedContents.close();
        QTRY_COMPARE(externalChangeSpy.count(), 1);
    }

    void keepsCursorAndSelectionStableAcrossInsertions() {
        const QString mutationsPath = QFINDTESTDATA("../src/EditorMutations.js");
        QVERIFY(!mutationsPath.isEmpty());

        QQmlEngine engine;
        QQmlComponent component(&engine);
        const QByteArray harness = R"QML(
            import QtQuick
            import "EditorMutations.js" as EditorMutations

            TextEdit {
                function replaceText(start, end, replacement) {
                    remove(start, end);
                    insert(start, replacement);
                }

                property string insertionText
                property int insertionCursor
                property string wrappedText
                property int wrappedSelectionStart
                property int wrappedSelectionEnd

                Component.onCompleted: {
                    text = "alpha omega";
                    cursorPosition = 5;
                    EditorMutations.replaceRange(this, 5, 5, "one\r\ntwo");
                    insertionText = text;
                    insertionCursor = cursorPosition;

                    text = "alpha beta omega";
                    select(6, 10);
                    EditorMutations.replaceRange(this, selectionStart, selectionEnd,
                                                 "**beta**", 2, 6);
                    wrappedText = text;
                    wrappedSelectionStart = selectionStart;
                    wrappedSelectionEnd = selectionEnd;
                }
            }
        )QML";
        const QUrl harnessUrl = QUrl::fromLocalFile(
            QFileInfo(mutationsPath).absolutePath() + QStringLiteral("/MutationHarness.qml"));
        component.setData(harness, harnessUrl);
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> editor(component.create());
        QVERIFY2(editor, qPrintable(component.errorString()));

        QCOMPARE(editor->property("insertionText").toString(),
                 QStringLiteral("alphaone\ntwo omega"));
        QCOMPARE(editor->property("insertionCursor").toInt(), 12);
        QCOMPARE(editor->property("wrappedText").toString(),
                 QStringLiteral("alpha **beta** omega"));
        QCOMPARE(editor->property("wrappedSelectionStart").toInt(), 8);
        QCOMPARE(editor->property("wrappedSelectionEnd").toInt(), 12);
    }

    void stepsOverWholeCharactersWhenTypingAndSaving() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);

        const auto setText = [&](const QString &value) {
            editor->setProperty("text", value);
            editor->setProperty("cursorPosition", 0);
        };
        const auto move = [&](int direction) -> int {
            const bool invoked = QMetaObject::invokeMethod(
                editor, "moveCursorVisibly", Q_ARG(QVariant, direction));
            return invoked ? editor->property("cursorPosition").toInt() : -1;
        };

        // Right steps over the whole emoji, so typing keeps it in the file.
        setText(QStringLiteral("a😀b"));
        editor->setProperty("cursorPosition", 1);
        QCOMPARE(move(1), 3);
        QVERIFY(QMetaObject::invokeMethod(editor, "insert", Q_ARG(int, 3),
                                          Q_ARG(QString, QStringLiteral("x"))));
        QCOMPARE(editor->property("text").toString(), QStringLiteral("a😀xb"));

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString savedPath = directory.filePath(QStringLiteral("emoji.md"));
        backend.saveAs(QUrl::fromLocalFile(savedPath));
        QFile saved(savedPath);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(saved.readAll()), QStringLiteral("a😀xb"));

        // Left steps back over the same cluster.
        setText(QStringLiteral("a😀b"));
        editor->setProperty("cursorPosition", 3);
        QCOMPARE(move(-1), 1);

        // Markers show at the caret, so it steps through them like any text.
        setText(QStringLiteral("**bold**"));
        editor->setProperty("cursorPosition", 0);
        QCOMPARE(move(1), 1);
        editor->setProperty("cursorPosition", 8);
        QCOMPARE(move(-1), 7);

        // Markers next to an emoji still step over the whole emoji.
        setText(QStringLiteral("*😀*x"));
        editor->setProperty("cursorPosition", 0);
        QCOMPARE(move(1), 1);
        QCOMPARE(move(1), 3);
        QCOMPARE(move(1), 4);

        // Paragraph separators still move one position at a time.
        setText(QStringLiteral("ab\ncd"));
        editor->setProperty("cursorPosition", 2);
        QCOMPARE(move(1), 3);
        QCOMPARE(move(-1), 2);
    }

    void stepsCursorByWholeGraphemeClusters() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);

        const auto step = [&](const QString &text, int from, int direction) {
            editor->setProperty("text", text);
            return backend.cursorPositionStep(from, direction);
        };

        // Qt 6 treats surrogate pairs, skin tone modifiers, ZWJ sequences,
        // regional indicators and combining marks as single cursor steps.
        QCOMPARE(step(QStringLiteral("a😀b"), 1, 1), 3);
        QCOMPARE(step(QStringLiteral("a😀b"), 3, -1), 1);
        QCOMPARE(step(QStringLiteral("a👍🏽b"), 1, 1), 5);
        QCOMPARE(step(QStringLiteral("a👍🏽b"), 5, -1), 1);
        QCOMPARE(step(QStringLiteral("a👨‍👩‍👧b"), 1, 1), 9);
        QCOMPARE(step(QStringLiteral("a👨‍👩‍👧b"), 9, -1), 1);
        QCOMPARE(step(QStringLiteral("a🇺🇸b"), 1, 1), 5);
        QCOMPARE(step(QStringLiteral("a1\u20e3b"), 1, 1), 3);
        QCOMPARE(step(QStringLiteral("ae\u0301b"), 1, 1), 3);

        // Document limits and paragraph separators are handled explicitly.
        QCOMPARE(step(QStringLiteral("a😀b"), 0, -1), 0);
        QCOMPARE(step(QStringLiteral("a😀b"), 4, 1), 4);
        QCOMPARE(step(QStringLiteral("ab\ncd"), 2, 1), 3);
        QCOMPARE(step(QStringLiteral("ab\ncd"), 3, -1), 2);
        QCOMPARE(step(QStringLiteral("ab\ncd"), 5, 1), 5);
        QCOMPARE(step(QStringLiteral("😀\nb"), 2, 1), 3);
        QCOMPARE(step(QStringLiteral("😀\nb"), 3, -1), 2);
    }

    void savesAndOpensFromNoteCommands() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QVERIFY(findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor")));
        QVERIFY(!findInWindow<QObject *>(&*window, QStringLiteral("renderedPreview")));
        QSignalSpy saveDialogSpy(&backend, &Backend::saveDialogRequested);
        QVERIFY(QMetaObject::invokeMethod(window.data(), "runCommand", Q_ARG(QVariant, QStringLiteral("save"))));
        QCOMPARE(saveDialogSpy.count(), 1);

        QSignalSpy openDialogSpy(&backend, &Backend::openDialogRequested);
        QVERIFY(QMetaObject::invokeMethod(window.data(), "runCommand", Q_ARG(QVariant, QStringLiteral("open"))));
        QCOMPARE(openDialogSpy.count(), 1);
    }

    void copiesRenderedHtml() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        editor->setProperty("text", QStringLiteral("# Title\n\nFirst **bold**.\n\nSecond."));
        backend.copyAsHtml();

        const QMimeData *mimeData = QGuiApplication::clipboard()->mimeData();
        QVERIFY(mimeData);
        QVERIFY(mimeData->hasHtml());
        const QString html = mimeData->html();
        QVERIFY(html.contains(QStringLiteral("<h1>")));
        QVERIFY(html.contains(QStringLiteral("<p>First ")));
        QVERIFY(html.contains(QStringLiteral("<body>")));
        QVERIFY(html.contains(QStringLiteral("font-weight:700;\">bold</span>")));
        QVERIFY(!html.contains(QStringLiteral("font-family")));
        QVERIFY(!html.contains(QStringLiteral("margin")));
        QCOMPARE(mimeData->text(), QStringLiteral("Title\nFirst bold.\nSecond."));
    }

    void flashesScrollBarOnlyWhenPaging() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QObject *linger = findInWindow<QObject *>(&*window, QStringLiteral("scrollLinger"));
        QVERIFY(editor);
        QVERIFY(linger);

        QStringList lines;
        for (int i = 0; i < 300; ++i)
            lines << QStringLiteral("line %1").arg(i);
        editor->setProperty("text", lines.join(QLatin1Char('\n')));
        QVERIFY(QMetaObject::invokeMethod(editor, "forceActiveFocus"));
        QTRY_VERIFY(editor->property("activeFocus").toBool());

        // Writing past the bottom edge scrolls along, but leaves the bar hidden.
        editor->setProperty("cursorPosition", editor->property("length").toInt());
        QVERIFY(!linger->property("running").toBool());

        QTest::keyClick(window, Qt::Key_PageUp);
        QVERIFY(linger->property("running").toBool());

        QMetaObject::invokeMethod(linger, "stop");
        QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
        QVERIFY(linger->property("running").toBool());
        QCOMPARE(editor->property("cursorPosition").toInt(), 0);
    }

    void breaksLinesOnReturn() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));

        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        QVERIFY(editor->property("activeFocus").toBool());

        auto text = [&] { return editor->property("text").toString(); };
        auto load = [&](const QString &content, int position) {
            editor->setProperty("text", content);
            editor->setProperty("cursorPosition", position);
        };
        auto returnKey = [&] { QTest::keyClick(window, Qt::Key_Return); };

        // One Return is one line.
        load(QStringLiteral("one\n\ntwo"), 8);
        returnKey();
        QCOMPARE(text(), QStringLiteral("one\n\ntwo\n"));
        load(QStringLiteral("one\ntwo"), 3);
        returnKey();
        QCOMPARE(text(), QStringLiteral("one\n\ntwo"));

        // Under a table a blank line keeps what follows out of its rows.
        load(QStringLiteral("| a |\n| - |\n| b |"), 17);
        returnKey();
        QCOMPARE(text(), QStringLiteral("| a |\n| - |\n| b |\n\n"));

        // On a line that is already blank it is worth the same.
        load(QStringLiteral("one\n\ntwo"), 4);
        returnKey();
        QCOMPARE(text(), QStringLiteral("one\n\n\ntwo"));
        returnKey();
        QCOMPARE(text(), QStringLiteral("one\n\n\n\ntwo"));

        // An empty document is a blank line too.
        load(QString(), 0);
        returnKey();
        QCOMPARE(text(), QStringLiteral("\n"));

        // Whitespace left behind on a line still reads as blank.
        load(QStringLiteral("one\n  \ntwo"), 5);
        returnKey();
        QCOMPARE(text(), QStringLiteral("one\n \n \ntwo"));

        // A selection gives way to the break, whichever way it was dragged.
        load(QStringLiteral("one\n\ntwo"), 7);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 4));
        returnKey();
        QCOMPARE(text(), QStringLiteral("one\n\no"));

        // A list carries its marker down, and an item left empty drops the
        // marker to end the list.
        load(QStringLiteral("- item"), 6);
        returnKey();
        QCOMPARE(text(), QStringLiteral("- item\n- "));
        returnKey();
        QCOMPARE(text(), QStringLiteral("- item\n\n"));

        // Inside a code fence every line is its own, blank ones included.
        load(QStringLiteral("```\ncode\n```"), 8);
        returnKey();
        QCOMPARE(text(), QStringLiteral("```\ncode\n\n```"));
        returnKey();
        QCOMPARE(text(), QStringLiteral("```\ncode\n\n\n```"));
    }

    void nestsListItemsOnTab() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));

        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        QVERIFY(editor->property("activeFocus").toBool());

        auto text = [&] { return editor->property("text").toString(); };
        auto caret = [&] { return editor->property("cursorPosition").toInt(); };
        auto load = [&](const QString &content, int position) {
            editor->setProperty("text", content);
            editor->setProperty("cursorPosition", position);
        };
        auto tabKey = [&] { QTest::keyClick(window, Qt::Key_Tab); };
        auto backtabKey = [&] { QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier); };

        auto selection = [&] {
            return QStringLiteral("%1-%2@%3").arg(editor->property("selectionStart").toInt())
                                             .arg(editor->property("selectionEnd").toInt())
                                             .arg(caret());
        };

        // An item nests four spaces under the item above, the caret rides
        // along, and Shift+Tab puts it back.
        load(QStringLiteral("- one\n- two"), 11);
        tabKey();
        QCOMPARE(text(), QStringLiteral("- one\n    - two"));
        QCOMPARE(caret(), 15);
        backtabKey();
        QCOMPARE(text(), QStringLiteral("- one\n- two"));
        QCOMPARE(caret(), 11);

        // One undo takes a nesting back.
        tabKey();
        QMetaObject::invokeMethod(editor, "undo");
        QCOMPARE(text(), QStringLiteral("- one\n- two"));

        // The same step nests under ordered markers, the empty one Return
        // leaves included, and Shift+Tab steps back out one level.
        load(QStringLiteral("1. one"), 6);
        QTest::keyClick(window, Qt::Key_Return);
        tabKey();
        QCOMPARE(text(), QStringLiteral("1. one\n    2. "));
        load(QStringLiteral("10. a\n- b"), 9);
        tabKey();
        QCOMPARE(text(), QStringLiteral("10. a\n    - b"));
        load(QStringLiteral("1. a\n    - b\n        - c"), 24);
        backtabKey();
        QCOMPARE(text(), QStringLiteral("1. a\n    - b\n    - c"));

        // The first item nests all the same, an outermost one has nowhere to
        // go, and a tab-indented one comes out like a spaced one.
        load(QStringLiteral("- a"), 3);
        tabKey();
        QCOMPARE(text(), QStringLiteral("    - a"));
        backtabKey();
        backtabKey();
        QCOMPARE(text(), QStringLiteral("- a"));
        load(QStringLiteral("- a\n\t- b"), 8);
        backtabKey();
        QCOMPARE(text(), QStringLiteral("- a\n- b"));

        // A selection moves the items it touches together, keeping their
        // depth and its own direction, but not a line it only reaches the
        // start of.
        load(QStringLiteral("- a\n- b\n    - c\n- d"), 16);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 4));
        tabKey();
        QCOMPARE(text(), QStringLiteral("- a\n    - b\n        - c\n- d"));
        QCOMPARE(selection(), QStringLiteral("8-24@8"));

        // Shift+Tab lifts every line by one step, no further than the
        // shallowest line goes, so the nesting within the selection is kept.
        load(QStringLiteral("- a\n  - b\n    - c"), 6);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 17));
        backtabKey();
        QCOMPARE(text(), QStringLiteral("- a\n- b\n  - c"));
        load(QStringLiteral("- a\n    - b\n  - c"), 6);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 17));
        backtabKey();
        QCOMPARE(text(), QStringLiteral("- a\n  - b\n- c"));
        load(QStringLiteral("    - a\n    - b"), 0);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 10));
        backtabKey();
        QCOMPARE(text(), QStringLiteral("- a\n- b"));
        QCOMPARE(selection(), QStringLiteral("0-4@4"));
        load(QStringLiteral("- a\n \t- b\n    - c"), 4);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 15));
        backtabKey();
        QCOMPARE(text(), QStringLiteral("- a\n- b\n- c"));

        // Indented continuation lines move with their item, but a paragraph
        // at the margin is no item, so Tab leaves the list alone.
        load(QStringLiteral("- a\n- b\n  more"), 4);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 14));
        tabKey();
        QCOMPARE(text(), QStringLiteral("- a\n    - b\n      more"));
        load(QStringLiteral("- a\n- b\n\nParagraph"), 4);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 18));
        tabKey();
        QVERIFY(!text().contains(QStringLiteral("    ")));

        // A fence indented under an item moves with it, but one that starts
        // the selection, or a selection running from a list into a code
        // fence, is left alone.
        load(QStringLiteral("- a\n- b\n  ```\n  code\n  ```"), 4);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 26));
        tabKey();
        QCOMPARE(text(), QStringLiteral("- a\n    - b\n      ```\n      code\n      ```"));
        load(QStringLiteral("  ```\n  - x\n  ```"), 0);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 17));
        tabKey();
        QVERIFY(!text().contains(QStringLiteral("    ")));
        load(QStringLiteral("- a\n  ```\n  - x\n  ```"), 0);
        QMetaObject::invokeMethod(editor, "moveCursorSelection", Q_ARG(int, 14));
        tabKey();
        QVERIFY(!text().contains(QStringLiteral("    ")));

        // Outside a list, on a rule, and inside a code fence, Tab types a tab.
        load(QStringLiteral("plain"), 5);
        tabKey();
        QCOMPARE(text(), QStringLiteral("plain\t"));
        load(QStringLiteral("\n- a"), 0);
        tabKey();
        QCOMPARE(text(), QStringLiteral("\t\n- a"));
        load(QStringLiteral("- a\n* * *"), 9);
        tabKey();
        QCOMPARE(text(), QStringLiteral("- a\n* * *\t"));
        load(QStringLiteral("```\n- a\n```"), 7);
        tabKey();
        QCOMPARE(text(), QStringLiteral("```\n- a\t\n```"));
    }

    void takesBackAReturnOnBackspace() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));

        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        QVERIFY(editor->property("activeFocus").toBool());

        auto text = [&] { return editor->property("text").toString(); };
        auto caret = [&] { return editor->property("cursorPosition").toInt(); };
        auto load = [&](const QString &content, int position) {
            editor->setProperty("text", content);
            editor->setProperty("cursorPosition", position);
        };
        auto returnKey = [&] { QTest::keyClick(window, Qt::Key_Return); };
        auto backspaceKey = [&] { QTest::keyClick(window, Qt::Key_Backspace); };

        // One Backspace takes back one Return, wherever it was pressed.
        struct Case { const char *text; int position; };
        for (const Case &c : {Case{"one\n\ntwo", 3}, {"one\n\ntwo", 4}, {"one\n\ntwo", 5}, {"one\n\ntwo", 8},
                              {"one\ntwo", 3}, {"one\n  \ntwo", 4}, {"one\n", 4}, {"two", 0}, {"two", 1},
                              {"", 0}, {"   ", 3}}) {
            const QString content = QString::fromUtf8(c.text);
            for (int presses : {1, 2, 3}) {
                load(content, c.position);
                for (int i = 0; i < presses; ++i) returnKey();
                QCOMPARE(text(), QString(content).insert(c.position, QString(presses, '\n')));
                for (int i = 0; i < presses; ++i) backspaceKey();
                QCOMPARE(text(), content);
                QCOMPARE(caret(), c.position);
            }
        }
    }

    void unsavedChangesDialogSupportsAltMnemonics() {
        const QString dialogQmlPath = QFINDTESTDATA("../src/UnsavedChangesDialog.qml");
        QVERIFY(!dialogQmlPath.isEmpty());

        QQmlEngine engine;
        engine.addImportPath(QFileInfo(dialogQmlPath).absolutePath());
        QQmlComponent component(&engine);
        const QByteArray harness = R"QML(
            import QtQuick
            import QtQuick.Controls

            ApplicationWindow {
                width: 640
                height: 420
                visible: true

                UnsavedChangesDialog {
                    id: dialog
                    objectName: "unsavedChangesDialog"
                    containerWidth: parent.width
                    containerHeight: parent.height
                }
            }
        )QML";
        component.setData(harness, QUrl::fromLocalFile(
            QFileInfo(dialogQmlPath).absolutePath() + QStringLiteral("/ShortcutHarness.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));

        auto *window = qobject_cast<QQuickWindow *>(root.data());
        QVERIFY(window);
        QObject *dialog = root->findChild<QObject *>(QStringLiteral("unsavedChangesDialog"));
        QVERIFY(dialog);

        QSignalSpy cancelSpy(dialog, SIGNAL(cancelRequested()));
        QSignalSpy discardSpy(dialog, SIGNAL(discardRequested()));
        QSignalSpy saveSpy(dialog, SIGNAL(saveRequested()));

        // Bare letters and Ctrl chords do nothing, so a stray keypress
        // while typing can never discard work.
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_C);
        QTest::keyClick(window, Qt::Key_D);
        QTest::keyClick(window, Qt::Key_S);
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(cancelSpy.count(), 0);
        QCOMPARE(discardSpy.count(), 0);
        QCOMPARE(saveSpy.count(), 0);
        QVERIFY(dialog->property("opened").toBool());

        QTest::keyClick(window, Qt::Key_C, Qt::AltModifier);
        QTRY_COMPARE(cancelSpy.count(), 1);
        QVERIFY(!dialog->property("opened").toBool());

        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_D, Qt::AltModifier);
        QTRY_COMPARE(discardSpy.count(), 1);
        QVERIFY(!dialog->property("opened").toBool());

        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_S, Qt::AltModifier);
        QTRY_COMPARE(saveSpy.count(), 1);
        QVERIFY(!dialog->property("opened").toBool());

        // With the dialog closed, the mnemonics are inert.
        QTest::keyClick(window, Qt::Key_C, Qt::AltModifier);
        QTest::keyClick(window, Qt::Key_D, Qt::AltModifier);
        QTest::keyClick(window, Qt::Key_S, Qt::AltModifier);
        QCOMPARE(cancelSpy.count(), 1);
        QCOMPARE(discardSpy.count(), 1);
        QCOMPARE(saveSpy.count(), 1);
    }

    void scalesTextWithDesktopTextSize() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        QCOMPARE(editor->property("font").value<QFont>().pixelSize(), 14);

        // `omarchy display text size 16` sets the GNOME factor to 16/12.
        backend.setDesktopTextScale(16.0 / 12.0);
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("editorFontPixelSize").toInt(), 19);
        QCOMPARE(editor->property("font").value<QFont>().pixelSize(), 19);

        backend.setDesktopTextScale(9.0 / 12.0);
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("editorFontPixelSize").toInt(), 11);
        QCOMPARE(editor->property("font").value<QFont>().pixelSize(), 11);
    }

    void stepsTextSizeOnTopOfTheDesktopScale() {
        Backend backend;
        QSignalSpy textScaleSpy(&backend, &Backend::textScaleChanged);
        backend.setDesktopTextScale(1.5);
        QCOMPARE(backend.textScale(), 1.5);

        backend.increaseTextSize();
        QCOMPARE(backend.textScale(), 1.5 * 1.1);
        backend.decreaseTextSize();
        backend.decreaseTextSize();
        QCOMPARE(backend.textScale(), 1.5 * 0.9);
        QCOMPARE(backend.status(), QStringLiteral("Text size 90%"));

        // The ends of the ladder hold instead of running away.
        for (int step = 0; step < 8; ++step)
            backend.decreaseTextSize();
        QCOMPARE(backend.textScale(), 1.5 * 0.5);
        const int settledCount = textScaleSpy.count();
        backend.decreaseTextSize();
        QCOMPARE(textScaleSpy.count(), settledCount);

        // A new window picks the size back up.
        Backend reopened;
        QCOMPARE(reopened.textScale(), 0.5);

        for (int step = 0; step < 20; ++step)
            backend.increaseTextSize();
        QCOMPARE(backend.textScale(), 1.5 * 3.0);
        QCOMPARE(Backend().textScale(), 3.0);
        const int maximumCount = textScaleSpy.count();
        backend.increaseTextSize();
        QCOMPARE(textScaleSpy.count(), maximumCount);

        backend.resetTextSize();
        QCOMPARE(backend.textScale(), 1.5);
        QCOMPARE(Backend().textScale(), 1.0);
    }

    void banksTouchpadScrollBeforeChangingTextSize() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *scroll = findInWindow<QObject *>(&*window, QStringLiteral("editorScroll"));
        QVERIFY(scroll);

        const auto scrollBy = [scroll](int angle, int pixels) {
            const QVariant wheel = QVariantMap{
                {QStringLiteral("angleDelta"), QVariantMap{{QStringLiteral("y"), angle}}},
                {QStringLiteral("pixelDelta"), QVariantMap{{QStringLiteral("y"), pixels}}}};
            QVERIFY(QMetaObject::invokeMethod(scroll, "zoomByWheel", Q_ARG(QVariant, wheel)));
        };

        // A touchpad trickles in pixels: a nudge is not a whole step yet. Its
        // events carry a synthesized angleDelta as well, as Wayland sends them.
        scrollBy(240, 20);
        scrollBy(240, 20);
        QCOMPARE(backend.textScale(), 1.0);
        scrollBy(240, 20);
        QCOMPARE(backend.textScale(), 1.1);

        // A wheel notch is one step, and reversing drops the banked remainder.
        scrollBy(-120, 0);
        QCOMPARE(backend.textScale(), 1.0);

        backend.resetTextSize();
    }

    void growsTextFromEitherPlusKey() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QQuickWindow *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        // Qt resolves a shifted = to Ctrl++ rather than to Ctrl+=, and a layout
        // that puts + on its own key never produces Ctrl+= at all.
        QTest::keyClick(window, Qt::Key_Plus, Qt::ControlModifier);
        QCOMPARE(backend.textScale(), 1.1);
        QTest::keyClick(window, Qt::Key_Equal, Qt::ControlModifier);
        QCOMPARE(backend.textScale(), 1.25);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(backend.textScale(), 1.1);

        // Exercise the actual reset binding as well as zooming out below 100%.
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(backend.textScale(), 1.0);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(backend.textScale(), 0.9);
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(backend.textScale(), 1.0);
    }

    void keepsTextColumnInsideNarrowWindows() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *editor = findInWindow<QObject *>(&*window, QStringLiteral("sourceEditor"));
        QVERIFY(editor);
        QObject *viewport = editor->parent();
        QVERIFY(viewport);

        // A resize reaches the window through its platform window, so the
        // bindings only see the new width once the events are delivered.
        const int minimumWidth = window->property("minimumWidth").toInt();
        window->setProperty("width", minimumWidth);
        QCoreApplication::processEvents();
        QCOMPARE(window->property("width").toInt(), minimumWidth);
        QVERIFY(editor->property("x").toInt() > 0);

        // A tiling compositor resizes below the minimum the window asks for.
        window->setProperty("width", 394);
        QCoreApplication::processEvents();
        QCOMPARE(window->property("width").toInt(), 394);
        QVERIFY(editor->property("width").toInt()
                <= viewport->property("width").toInt());
        QVERIFY(editor->property("x").toInt() >= 0);
    }

    // W1-E: one sheet for notes and commands. Typing filters notes, Enter
    // opens one; ">" lists commands with their own icons and runs one; "#" and
    // "@" list tags and headings; the chosen row takes the theme's selection
    // fill with a foreground outline; the list ends on a whole row.
    void paletteSwitchesNotesAndRunsCommands() {
        QTemporaryDir directory;
        const QString alpha = directory.filePath("Alpha.md");
        const QString beta = directory.filePath("Beta.md");
        writeFile(alpha, "# Alpha\n\n## One\n\nA #garden note.\n");
        writeFile(beta, "# Beta\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        auto *window = notes.window;
        QVERIFY(notes.open(alpha));
        QTRY_VERIFY(notes.library->tags()->count() > 0);
        auto *sheet = findInWindow<QObject *>(window, "commandPalette");
        auto *input = findInWindow<QObject *>(sheet, "paletteInput");
        auto *list = findInWindow<QQuickItem *>(sheet, "paletteList");
        QVERIFY(sheet && input && list);
        const auto rows = [sheet] { return sheet->property("rows").toList(); };
        const auto top = [&rows] { return rows().value(0).toMap(); };

        // Notes: filter, Enter opens.
        QVERIFY(QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, QStringLiteral("notes"))));
        QTRY_VERIFY(sheet->property("opened").toBool());
        input->setProperty("text", "bet");
        QTRY_COMPARE(top().value("title").toString(), QString("Beta"));
        QCOMPARE(list->property("currentIndex").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!sheet->property("opened").toBool());
        QTRY_COMPARE(notes.currentPath(), beta);

        // ">" lists commands, grouped, each with an icon of its own.
        QVERIFY(QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, QStringLiteral("notes"))));
        QTRY_VERIFY(sheet->property("opened").toBool());
        input->setProperty("text", ">");
        QTRY_COMPARE(sheet->property("mode").toString(), QString("commands"));
        QVERIFY(findInWindow<QQuickItem *>(sheet, "paletteModeChip")->isVisible());
        QVERIFY(!top().value("section").toString().isEmpty());
        QSet<QString> icons;
        for (const QVariant &row : rows()) {
            const QString icon = row.toMap().value("icon").toString();
            QVERIFY(!icon.isEmpty());
            icons.insert(icon);
        }
        QVERIFY(icons.size() > 20);

        // The chosen row: selection fill, 1 px foreground outline.
        QTRY_VERIFY(list->property("currentItem").value<QQuickItem *>());
        auto *current = list->property("currentItem").value<QQuickItem *>();
        auto *background = findInWindow<QQuickItem *>(current, "rowBackground");
        QVERIFY(background);
        auto *ui = sheet->property("ui").value<QObject *>();
        QVERIFY(ui);
        QCOMPARE(background->property("color").value<QColor>(), ui->property("selection").value<QColor>());
        auto *border = background->property("border").value<QObject *>();
        QCOMPARE(border->property("width").toInt(), 1);
        QCOMPARE(border->property("color").value<QColor>(), ui->property("selectionOutline").value<QColor>());

        // The list's height is a whole number of rows.
        QTRY_COMPARE(qRound(list->height()), sheet->property("listHeight").toInt());
        int sum = 0;
        bool boundary = false;
        for (const QVariant &row : rows()) {
            QVariant height;
            QMetaObject::invokeMethod(sheet, "rowHeightOf", Q_RETURN_ARG(QVariant, height), Q_ARG(QVariant, row));
            sum += height.toInt();
            if (sum == qRound(list->height())) { boundary = true; break; }
            if (sum > list->height()) break;
        }
        QVERIFY2(boundary, qPrintable(QString("list %1 listHeight %2 sheet %3").arg(list->height()).arg(sheet->property("listHeight").toInt()).arg(sheet->property("height").toReal())));

        // PgDn moves a page, Backspace past ">" returns to notes.
        QTest::keyClick(window, Qt::Key_PageDown);
        QVERIFY(list->property("currentIndex").toInt() > 1);
        QTest::keyClick(window, Qt::Key_Backspace);
        QTRY_COMPARE(sheet->property("mode").toString(), QString("notes"));

        // Run a command from the palette.
        input->setProperty("text", ">show inspector");
        QTRY_COMPARE(top().value("id").toString(), QString("inspector"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!sheet->property("opened").toBool());
        QTRY_VERIFY(window->property("inspectorVisible").toBool());

        // "#" tags, "@" headings in this note.
        QVERIFY(notes.open(alpha));
        QVERIFY(QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, QStringLiteral("notes"))));
        QTRY_VERIFY(sheet->property("opened").toBool());
        input->setProperty("text", "#gar");
        QTRY_COMPARE(top().value("title").toString(), QString("garden"));
        input->setProperty("text", "@one");
        QTRY_COMPARE(top().value("title").toString(), QString("One"));
        QCOMPARE(top().value("icon").toString(), QString("heading2"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!sheet->property("opened").toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // The shortcuts sheet lists the registry's commands and filters them.
    void shortcutsSheetReadsTheRegistry() {
        QTemporaryDir directory;
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        auto *dialog = findInWindow<QObject *>(notes.window, "shortcutsDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        const auto titles = [dialog] {
            QStringList out;
            for (const QVariant &row : dialog->property("shortcuts").toList())
                if (!row.toMap().value("header").toBool()) out << row.toMap().value("title").toString();
            return out;
        };
        QVERIFY(titles().contains("Command palette"));
        QVERIFY(titles().contains("Go to note"));
        QVERIFY(titles().size() > 25);
        auto *search = dialog->findChild<QObject *>("shortcutSearch");
        QVERIFY(search);
        search->setProperty("text", "palette");
        QTRY_COMPARE(titles(), QStringList({"Command palette"}));
        search->setProperty("text", "Ctrl+Alt+O");
        QTRY_COMPARE(titles(), QStringList({"Open file…"}));

        // In a narrow window every row, title and key caps stay inside.
        search->setProperty("text", "");
        notes.window->setMinimumWidth(0);
        notes.window->setWidth(394);
        QTRY_VERIFY(dialog->property("width").toReal() <= 394);
        QCoreApplication::processEvents();
        auto *grid = dialog->findChild<QQuickItem *>(QStringLiteral("shortcutsGrid"));
        QVERIFY(grid);
        int checked = 0;
        for (auto *row : grid->childItems()) {
            if (row->objectName() != "shortcutRow") continue;
            QVERIFY(row->x() + row->width() <= grid->width() + 1);
            for (auto *child : row->childItems())
                if (child->isVisible()) QVERIFY(child->x() >= 0 && child->x() + child->width() <= row->width() + 1);
            ++checked;
        }
        QVERIFY(checked > 25);
        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    void shortcutsDialogHasNoBindingLoop() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        // Material's Dialog derives implicitWidth from its content item; a bare
        // Label assigned as contentItem feeds back into that binding and QML
        // reports a binding loop for the dialog on every launch.
        BindingLoopCounter bindingLoops;

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        QObject *dialog = findInWindow<QObject *>(&*window, QStringLiteral("shortcutsDialog"));
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(dialog->property("implicitWidth").toReal() > 0, true);

        QCOMPARE(bindingLoops.count(), 0);
    }

    void shortcutReferenceFitsTheWindow_data() {
        QTest::addColumn<int>("windowWidth");
        QTest::addColumn<qreal>("scale");
        QTest::newRow("standard") << 1280 << qreal(1);
        QTest::newRow("narrow") << 394 << qreal(1);
        QTest::newRow("small-text") << 720 << qreal(0.5);
        QTest::newRow("large-text") << 720 << qreal(3);
        QTest::newRow("narrow-large-text") << 394 << qreal(3);
    }

    void shortcutReferenceFitsTheWindow() {
        QFETCH(int, windowWidth);
        QFETCH(qreal, scale);
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        Backend backend;
        backend.setDesktopTextScale(scale);
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(object.data());
        QVERIFY(window);
        window->setMinimumWidth(0);
        window->setWidth(windowWidth);
        window->setHeight(520);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QTRY_VERIFY(window->isActive());
        QObject *dialog = findInWindow<QObject *>(&*window, QStringLiteral("shortcutsDialog"));
        QVERIFY(dialog);

        // All aliases open the dialog, and Escape closes it without changing text size.
        for (auto key : {Qt::Key_Slash, Qt::Key_Question, Qt::Key_F1}) {
            QTest::keyClick(window, key, key == Qt::Key_F1 ? Qt::NoModifier : Qt::ControlModifier);
            QTRY_VERIFY(dialog->property("opened").toBool());
            QObject *versionLabel = dialog->findChild<QObject *>(QStringLiteral("versionLabel"));
            QVERIFY(versionLabel);
            QVERIFY(versionLabel->property("visible").toBool());
            QCOMPARE(versionLabel->property("text").toString(),
                     QStringLiteral("Corvus ") + QCoreApplication::applicationVersion());
            QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
            QCOMPARE(backend.textScale(), scale);
            QVERIFY(dialog->property("x").toReal() >= 0);
            QVERIFY(dialog->property("y").toReal() >= 0);
            QVERIFY(dialog->property("x").toReal() + dialog->property("width").toReal()
                    <= window->width());
            QVERIFY(dialog->property("y").toReal() + dialog->property("height").toReal()
                    <= window->height());
            auto *grid = dialog->findChild<QQuickItem *>(QStringLiteral("shortcutsGrid"));
            QVERIFY(grid);
            QCoreApplication::processEvents();
            for (auto *row : grid->childItems()) {
                if (!row->inherits("QQuickRowLayout")) continue;
                QVERIFY(row->x() + row->width() <= grid->width() + 1);
                for (auto *label : row->childItems())
                    QVERIFY(label->x() + label->width() <= row->width() + 1);
            }
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!dialog->property("visible").toBool());
        }
    }

    void remembersLastSaveDirectory() {
        QTemporaryDir saveDirectory;
        QVERIFY(saveDirectory.isValid());

        const QString savedPath = saveDirectory.filePath(QStringLiteral("first.md"));
        Backend savedDocument;
        savedDocument.saveAs(QUrl::fromLocalFile(savedPath));

        Backend nextDocument;
        QSignalSpy saveDialogSpy(&nextDocument, &Backend::saveDialogRequested);
        nextDocument.saveAsDialog();
        QCOMPARE(saveDialogSpy.count(), 1);

        const QUrl suggestedUrl = saveDialogSpy.takeFirst().constFirst().toUrl();
        QCOMPARE(QFileInfo(suggestedUrl.toLocalFile()).absolutePath(),
                 saveDirectory.path());
        QCOMPARE(QFileInfo(suggestedUrl.toLocalFile()).fileName(),
                 QStringLiteral("Untitled.md"));

        QSettings().setValue(QStringLiteral("file/lastSaveDirectory"),
                             saveDirectory.filePath(QStringLiteral("missing")));
        Backend fallbackDocument;
        QSignalSpy fallbackDialogSpy(&fallbackDocument, &Backend::saveDialogRequested);
        fallbackDocument.saveAsDialog();
        const QUrl fallbackUrl = fallbackDialogSpy.takeFirst().constFirst().toUrl();
        QCOMPARE(QFileInfo(fallbackUrl.toLocalFile()).absolutePath(), QDir::homePath());
    }

    void autoSavesTitledDocumentsAfterEdits() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("draft.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);

        // Give the document a home on disk, then edit it without saving again.
        backend.saveAs(QUrl::fromLocalFile(path));
        QSignalSpy savedSpy(&backend, &Backend::saveSucceeded);
        editor->setProperty("text", QStringLiteral("auto-saved body"));
        QVERIFY(backend.editorTextChanged());

        // The debounced timer should flush to disk with no manual save.
        QTRY_VERIFY(savedSpy.count() >= 1);
        QVERIFY(!backend.modified());

        QFile written(path);
        QVERIFY(written.open(QIODevice::ReadOnly | QIODevice::Text));
        QCOMPARE(QString::fromUtf8(written.readAll()),
                 QStringLiteral("auto-saved body"));
    }

    void doesNotAutoSaveUntitledDocuments() {
        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);

        QSignalSpy savedSpy(&backend, &Backend::saveSucceeded);
        QSignalSpy saveDialogSpy(&backend, &Backend::saveDialogRequested);
        editor->setProperty("text", QStringLiteral("nameless draft"));
        QVERIFY(backend.editorTextChanged());

        // Wait past the auto-save debounce: an untitled draft must never auto-save
        // or silently raise the save picker. Crash recovery still covers it.
        QTest::qWait(1800);
        QCOMPARE(savedSpy.count(), 0);
        QCOMPARE(saveDialogSpy.count(), 0);
        QVERIFY(backend.modified());
        // Leave no draft behind for the next test's backend to recover.
        backend.discardRecovery();
    }

    void holdsAutoSaveWhenTheFileChangesElsewhere() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("shared.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.saveAs(QUrl::fromLocalFile(path));
        QSignalSpy externalChangeSpy(&backend, &Backend::externalChangeDetected);

        // Another program writes while our auto-save is pending.
        editor->setProperty("text", QStringLiteral("mine"));
        QVERIFY(backend.editorTextChanged());
        writeFile(path, "theirs");

        // Their version survives the debounce, and further typing.
        QTRY_VERIFY(externalChangeSpy.count() >= 1);
        editor->setProperty("text", QStringLiteral("mine, still typing"));
        QVERIFY(backend.editorTextChanged());
        QTest::qWait(1200);
        QCOMPARE(readFile(path), QByteArray("theirs"));
        QVERIFY(backend.modified());

        // Keeping our version is a choice to overwrite, so auto-save resumes.
        backend.keepExternalVersion();
        QTRY_COMPARE(readFile(path), QByteArray("mine, still typing"));
        QVERIFY(!backend.modified());
    }

    void checksTheFileBeforeEachAutoSave() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("unwatched.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.saveAs(QUrl::fromLocalFile(path));
        QSignalSpy externalChangeSpy(&backend, &Backend::externalChangeDetected);

        // Change the file without the watcher seeing it, then let auto-save run.
        writeFileUnwatched(backend, path, "theirs");
        editor->setProperty("text", QStringLiteral("mine"));
        QVERIFY(backend.editorTextChanged());

        QTRY_VERIFY(externalChangeSpy.count() >= 1);
        QTest::qWait(700);
        QCOMPARE(readFile(path), QByteArray("theirs"));
        QVERIFY(backend.modified());
        backend.discardRecovery();
    }

    void resumesAutoSaveOnlyAfterAnExplicitSave() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("dismissed.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.saveAs(QUrl::fromLocalFile(path));
        QSignalSpy externalChangeSpy(&backend, &Backend::externalChangeDetected);

        writeFile(path, "theirs");
        QTRY_VERIFY(externalChangeSpy.count() >= 1);

        // The prompt is dismissed (Escape): neither reload nor keep is chosen.
        editor->setProperty("text", QStringLiteral("mine"));
        QVERIFY(backend.editorTextChanged());
        QTest::qWait(1200);
        QCOMPARE(readFile(path), QByteArray("theirs"));

        backend.save();
        QCOMPARE(readFile(path), QByteArray("mine"));

        editor->setProperty("text", QStringLiteral("mine, auto-saved again"));
        QVERIFY(backend.editorTextChanged());
        QTRY_COMPARE(readFile(path), QByteArray("mine, auto-saved again"));
    }

    void resumesAutoSaveAfterReloading() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("reloaded.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.saveAs(QUrl::fromLocalFile(path));
        QSignalSpy externalChangeSpy(&backend, &Backend::externalChangeDetected);

        writeFile(path, "theirs");
        QTRY_VERIFY(externalChangeSpy.count() >= 1);
        backend.reloadFromDisk();
        QCOMPARE(editor->property("text").toString(), QStringLiteral("theirs"));

        editor->setProperty("text", QStringLiteral("theirs, edited"));
        QVERIFY(backend.editorTextChanged());
        QTRY_COMPARE(readFile(path), QByteArray("theirs, edited"));
    }

    // Saving writes UTF-8 with plain line endings, so a file holding anything
    // else is only rewritten by an explicit save, never by typing.
    void keepsOtherEncodingsAndLineEndingsOutOfAutoSave() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QList<QByteArray> originals{QByteArray("one\r\ntwo\r\n"),
                                          QByteArray("caf\xe9\n")};
        for (const QByteArray &original : originals) {
            const QString path = directory.filePath(QStringLiteral("kept.md"));
            writeFile(path, original);

            Backend backend;
            QScopedPointer<QObject> editor(makeEditor(backend));
            QVERIFY(editor);
            backend.open(QUrl::fromLocalFile(path));
            QVERIFY(backend.status().contains(QStringLiteral("Auto-save is off")));

            editor->setProperty("text", QStringLiteral("changed\n"));
            QVERIFY(backend.editorTextChanged());
            QVERIFY(!backend.m_autoSaveTimer.isActive());
            QTest::qWait(700);
            QCOMPARE(readFile(path), original);

            // Keeping our version over an outside edit does not lift it either.
            backend.keepExternalVersion();
            QVERIFY(!backend.m_autoSaveTimer.isActive());

            // An explicit save still writes.
            backend.save();
            QCOMPARE(readFile(path), QByteArray("changed\n"));
        }
    }

    void holdsAutoSaveWhileTheWriterDecides() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("deciding.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.saveAs(QUrl::fromLocalFile(path));
        QSignalSpy savedSpy(&backend, &Backend::saveSucceeded);

        // Closing right after typing opens the unsaved-changes prompt.
        editor->setProperty("text", QStringLiteral("undecided"));
        QVERIFY(backend.editorTextChanged());
        backend.holdAutoSave(true);
        QTest::qWait(1200);
        QCOMPARE(savedSpy.count(), 0);
        QCOMPARE(readFile(path), QByteArray());

        // Cancel lets auto-save carry on.
        backend.holdAutoSave(false);
        QTRY_COMPARE(readFile(path), QByteArray("undecided"));
    }

    void startsANamedFileThatIsNotThereYet() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("new.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        QSignalSpy externalSpy(&backend, &Backend::externalChangeDetected);

        backend.openOrStartFile(QUrl::fromLocalFile(path));
        QCOMPARE(backend.fileName(), QStringLiteral("new.md"));
        QCOMPARE(backend.status(), QStringLiteral("New file new.md"));
        QVERIFY(!backend.modified());
        QVERIFY(!QFileInfo::exists(path));

        // Typing does not auto-save the file into existence.
        editor->setProperty("text", QStringLiteral("first words"));
        QVERIFY(backend.editorTextChanged());
        QVERIFY(backend.modified());
        QTest::qWait(800);
        QVERIFY(!QFileInfo::exists(path));

        // The first save lands on the name given, without asking for one.
        QSignalSpy saveAsSpy(&backend, &Backend::saveDialogRequested);
        backend.save();
        QCOMPARE(saveAsSpy.count(), 0);
        QCOMPARE(readFile(path), QByteArray("first words"));
        QVERIFY(!backend.modified());

        // From then on it is an ordinary file, auto-saved like any other.
        editor->setProperty("text", QStringLiteral("more words"));
        QVERIFY(backend.editorTextChanged());
        QTRY_COMPARE(readFile(path), QByteArray("more words"));
        QCOMPARE(externalSpy.count(), 0);
    }

    void refusesANewFileInAMissingFolder() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("missing/new.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.openOrStartFile(QUrl::fromLocalFile(path));
        QCOMPARE(backend.status(), QStringLiteral("Could not open new.md."));
        QVERIFY(backend.fileName() != QStringLiteral("new.md"));
    }

    void namesARelativeFileByItsFullPath() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString previous = QDir::currentPath();
        QVERIFY(QDir::setCurrent(directory.path()));

        Backend backend;
        backend.openOrStartFile(QUrl::fromLocalFile(QStringLiteral("relative.md")));
        QDir::setCurrent(previous);

        // A recovery draft written later must not depend on the directory.
        QCOMPARE(backend.fileUrl().toLocalFile(),
                 QDir(directory.path()).absoluteFilePath(QStringLiteral("relative.md")));
    }

    void saysWhenARecoveredDraftKeepsAFileFromOpening() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("asked.md"));
        writeFile(path, "on disk");

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        // As after restoring a draft: the window holds unsaved text.
        editor->setProperty("text", QStringLiteral("recovered"));
        QVERIFY(backend.editorTextChanged());

        backend.openOrStartFile(QUrl::fromLocalFile(path));
        QCOMPARE(backend.status(),
                 QStringLiteral("Recovered unsaved changes; asked.md was not opened."));
        QCOMPARE(editor->property("text").toString(), QStringLiteral("recovered"));
        backend.discardRecovery();
    }

    void dropsAPendingCloseWhenItsSaveFails() {
        const QString mainQmlPath = QFINDTESTDATA("../src/Main.qml");
        QVERIFY(!mainQmlPath.isEmpty());

        Backend backend;
        QQmlEngine engine;
        exposeContext(engine, backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(mainQmlPath));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));

        // The writer chose Save in the close prompt, and the save failed.
        findInWindow<QObject *>(&*window, "documentPane")->setProperty("pendingAction", QStringLiteral("close"));
        findInWindow<QObject *>(&*window, "documentPane")->setProperty("awaitingPendingSave", true);
        QSignalSpy failedSpy(&backend, &Backend::saveFailed);
        backend.saveAs(QUrl::fromLocalFile(QStringLiteral("/nonexistent-dir/x.md")));
        QCOMPARE(failedSpy.count(), 1);

        // A later save, such as an auto-save, must not close the window.
        QCOMPARE(findInWindow<QObject *>(&*window, "documentPane")->property("pendingAction").toString(), QString());
        QVERIFY(!findInWindow<QObject *>(&*window, "documentPane")->property("awaitingPendingSave").toBool());
    }

    void savesInAFolderItCannotWriteNewFilesIn() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("shared.md"));
        writeFile(path, "before");
        QFile::setPermissions(directory.path(), QFile::ReadOwner | QFile::ExeOwner);

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.open(QUrl::fromLocalFile(path));
        editor->setProperty("text", QStringLiteral("after"));
        QVERIFY(backend.editorTextChanged());
        backend.save();
        QFile::setPermissions(directory.path(),
                              QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        QVERIFY(!backend.modified());
        QCOMPARE(readFile(path), QByteArray("after"));
    }

    void removesARecoveryDraftItCannotRead() {
        Backend backend;
        const QString draft = backend.m_recoveryPath;
        QVERIFY(!draft.isEmpty());
        writeFile(draft, "not json");

        // Attaching the document is when a draft is restored.
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        QVERIFY(!QFileInfo::exists(draft));
        QVERIFY(!backend.modified());
    }

    void keepsWatchingAFileReplacedFromOutside() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("watched.md"));
        writeFile(path, "first");

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.open(QUrl::fromLocalFile(path));
        QSignalSpy externalSpy(&backend, &Backend::externalChangeDetected);

        // Editors and sync tools often replace a file rather than write into it.
        const QString replacement = directory.filePath(QStringLiteral("replacement"));
        writeFile(replacement, "second");
        QVERIFY(QFile::remove(path));
        QVERIFY(QFile::rename(replacement, path));
        QTRY_VERIFY(externalSpy.count() >= 1);
        QTRY_VERIFY(backend.m_fileWatcher.files().contains(path));
    }

    void keepsTheWritersTextWhenTheChangeDialogIsDismissed() {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nimport QtQuick.Controls\nApplicationWindow {"
                          " property alias dialog: dialog\n"
                          " ExternalChangeDialog { id: dialog } }",
                          QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> window(component.create());
        QVERIFY(window);
        QObject *dialog = window->property("dialog").value<QObject *>();
        QVERIFY(dialog);
        QSignalSpy keepSpy(dialog, SIGNAL(keepRequested()));
        QSignalSpy reloadSpy(dialog, SIGNAL(reloadRequested()));

        // Escape closes it without a choice.
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_COMPARE(keepSpy.count(), 1);
        QCOMPARE(reloadSpy.count(), 0);
    }

    void opensAnExistingFileFromTheCommandLine() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("notes.md"));
        writeFile(path, "already here");

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.openOrStartFile(QUrl::fromLocalFile(path));
        QCOMPARE(editor->property("text").toString(), QStringLiteral("already here"));
        QCOMPARE(backend.status(), QStringLiteral("Opened notes.md"));
    }

    void keepsDiscardedChangesOutOfTheFile() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("draft.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        editor->setProperty("text", QStringLiteral("original"));
        QVERIFY(backend.editorTextChanged());
        backend.saveAs(QUrl::fromLocalFile(path));

        // The writer edits, then picks Discard to open a file that fails.
        backend.holdAutoSave(true);
        editor->setProperty("text", QStringLiteral("changes to throw away"));
        QVERIFY(backend.editorTextChanged());
        backend.discardRecovery();
        backend.open(QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.md"))));
        backend.holdAutoSave(false);

        QTest::qWait(800);
        QCOMPARE(readFile(path), QByteArray("original"));
    }

    void forgetsTheSavedTextWhenTheFileChangedUnseen() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("draft.md"));

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        editor->setProperty("text", QStringLiteral("original"));
        QVERIFY(backend.editorTextChanged());
        backend.saveAs(QUrl::fromLocalFile(path));

        // The file changes without the watcher noticing; the pre-save check
        // catches it.
        QSignalSpy externalSpy(&backend, &Backend::externalChangeDetected);
        writeFileUnwatched(backend, path, "theirs");
        editor->setProperty("text", QStringLiteral("mine"));
        QVERIFY(backend.editorTextChanged());
        QTRY_VERIFY(externalSpy.count() >= 1);

        // Undoing back to the old text is not a return to what is on disk.
        editor->setProperty("text", QStringLiteral("original"));
        QVERIFY(backend.editorTextChanged());
        QVERIFY(backend.modified());
        backend.discardRecovery();
    }

    void doesNotAutoSaveARecoveredDraftOverItsFile() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("recovered.md"));
        const QUrl url = QUrl::fromLocalFile(path);

        {
            // A session that ends without saving leaves a recovery draft.
            Backend crashed;
            QScopedPointer<QObject> editor(makeEditor(crashed));
            QVERIFY(editor);
            crashed.saveAs(url);
            editor->setProperty("text", QStringLiteral("draft"));
            crashed.m_autoSaveSuspended = true; // stand in for a crash before auto-save
            QVERIFY(crashed.editorTextChanged());
            QTest::qWait(1000);
        }
        QCOMPARE(readFile(path), QByteArray());

        // The file moves on before Corvus comes back.
        writeFile(path, "newer on disk");

        // Earlier tests may have left drafts of their own; claim until ours.
        for (int attempt = 0; attempt < 100; ++attempt) {
            Backend restored;
            QScopedPointer<QObject> editor(makeEditor(restored));
            QVERIFY(editor);
            if (restored.fileUrl() != url) {
                restored.discardRecovery();
                continue;
            }

            QCOMPARE(editor->property("text").toString(), QStringLiteral("draft"));
            editor->setProperty("text", QStringLiteral("draft, edited"));
            QVERIFY(restored.editorTextChanged());
            QTest::qWait(1200);
            QCOMPARE(readFile(path), QByteArray("newer on disk"));
            QVERIFY(restored.modified());

            restored.save();
            QCOMPARE(readFile(path), QByteArray("draft, edited"));
            return;
        }
        QFAIL("The recovery draft was not restored.");
    }

    void revertsEmptyDocumentToCleanState() {
        Backend backend;
        QQuickTextDocument *quickDocument = attachTextEdit(&backend);
        QVERIFY(quickDocument);

        QVERIFY(!backend.modified());

        quickDocument->textDocument()->setPlainText(QStringLiteral("hello"));
        QVERIFY(backend.editorTextChanged());
        QVERIFY(backend.modified());

        quickDocument->textDocument()->setPlainText(QString());
        QVERIFY(backend.editorTextChanged());
        QVERIFY(!backend.modified());
    }

    void revertsSavedDocumentToCleanState() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());

        const QString path = directory.filePath(QStringLiteral("doc.md"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        QCOMPARE(file.write("hello"), qint64(5));
        file.close();

        Backend backend;
        QQuickTextDocument *quickDocument = attachTextEdit(&backend);
        QVERIFY(quickDocument);

        backend.open(QUrl::fromLocalFile(path));
        QVERIFY(!backend.modified());

        quickDocument->textDocument()->setPlainText(QStringLiteral("hello world"));
        QVERIFY(backend.editorTextChanged());
        QVERIFY(backend.modified());

        quickDocument->textDocument()->setPlainText(QStringLiteral("hello"));
        QVERIFY(backend.editorTextChanged());
        QVERIFY(!backend.modified());
    }

    void keepsADocumentUnsavedAfterItsFileDisappears() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());

        const QString path = directory.filePath(QStringLiteral("gone.md"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        QCOMPARE(file.write("hello"), qint64(5));
        file.close();

        Backend backend;
        QQuickTextDocument *quickDocument = attachTextEdit(&backend);
        QVERIFY(quickDocument);

        QSignalSpy externalChangeSpy(&backend, &Backend::externalChangeDetected);
        backend.open(QUrl::fromLocalFile(path));
        QVERIFY(!backend.modified());

        QVERIFY(QFile::remove(path));
        QTRY_COMPARE(externalChangeSpy.count(), 1);

        // The writer can dismiss the dialog without picking a version, so the
        // text the deleted file used to hold is not a saved state to return to.
        quickDocument->textDocument()->setPlainText(QStringLiteral("hello world"));
        QVERIFY(backend.editorTextChanged());
        quickDocument->textDocument()->setPlainText(QStringLiteral("hello"));
        QVERIFY(backend.editorTextChanged());
        QVERIFY(backend.modified());

        // Nor is emptying it: an empty document only reads as clean while there
        // is no file behind it.
        quickDocument->textDocument()->setPlainText(QString());
        QVERIFY(backend.editorTextChanged());
        QVERIFY(backend.modified());
    }

    void treatsAFileRemovedAndWrittenAgainAsChanged() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("replaced.md"));
        writeFile(path, "hello");

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.open(QUrl::fromLocalFile(path));
        QSignalSpy externalChangeSpy(&backend, &Backend::externalChangeDetected);

        // The watcher sees the file gone before it is written again.
        QVERIFY(QFile::remove(path));
        QTest::qWait(30);
        writeFile(path, "theirs");
        QTRY_COMPARE(externalChangeSpy.count(), 1);
        QCOMPARE(externalChangeSpy.first().at(0).toBool(), false);

        // The new file is watched, so later edits are noticed too.
        writeFile(path, "theirs, again");
        QTRY_COMPARE(externalChangeSpy.count(), 2);
        backend.reloadFromDisk();
        QCOMPARE(editor->property("text").toString(), QStringLiteral("theirs, again"));
    }

    void noticesARemovedFileComingBack() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("back.md"));
        writeFile(path, "hello");

        Backend backend;
        QScopedPointer<QObject> editor(makeEditor(backend));
        QVERIFY(editor);
        backend.open(QUrl::fromLocalFile(path));
        QSignalSpy externalChangeSpy(&backend, &Backend::externalChangeDetected);

        QVERIFY(QFile::remove(path));
        QTRY_COMPARE(externalChangeSpy.count(), 1);
        QCOMPARE(externalChangeSpy.last().at(0).toBool(), true);

        writeFile(path, "theirs");
        QTRY_COMPARE(externalChangeSpy.count(), 2);
        QCOMPARE(externalChangeSpy.last().at(0).toBool(), false);

        // And removed again before the writer answers.
        QVERIFY(QFile::remove(path));
        QTRY_COMPARE(externalChangeSpy.count(), 3);
        QCOMPARE(externalChangeSpy.last().at(0).toBool(), true);
    }

    void hidesReloadWhileTheFileIsRemoved() {
        const QString dialogPath = QFINDTESTDATA("../src/ExternalChangeDialog.qml");
        QVERIFY(!dialogPath.isEmpty());
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "Window {\n"
                          "    width: 600; height: 400; visible: true\n"
                          "    property alias dialog: dialog\n"
                          "    ExternalChangeDialog { id: dialog; deleted: true }\n"
                          "}\n",
                          QUrl::fromLocalFile(QFileInfo(dialogPath).dir().filePath(
                              QStringLiteral("Harness.qml"))));
        QScopedPointer<QObject> window(component.create());
        QVERIFY2(window, qPrintable(component.errorString()));
        QObject *dialog = window->property("dialog").value<QObject *>();
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QObject *reload = dialog->findChild<QObject *>(QStringLiteral("reloadButton"));
        QVERIFY(reload);

        QVERIFY(!reload->property("visible").toBool());
        dialog->setProperty("deleted", false);
        QVERIFY(reload->property("visible").toBool());

        // Removed while Reload has the focus: Enter keeps the text instead.
        QVERIFY(QMetaObject::invokeMethod(reload, "forceActiveFocus"));
        QTRY_VERIFY(reload->property("activeFocus").toBool());
        dialog->setProperty("deleted", true);
        QObject *keep = dialog->findChild<QObject *>(QStringLiteral("keepButton"));
        QVERIFY(keep);
        QTRY_VERIFY(keep->property("activeFocus").toBool());
    }

    // W2-G. Focus mode fades out the sidebar, top bar, right panel and
    // status bar, shows the HUD, and Esc brings the chrome back.
    void focusModeHidesChromeAndEscRestoresIt() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Focus.md"), "# Focus\n\nOne paragraph here.\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Focus.md")));
        notes.window->setProperty("inspectorVisible", true);
        auto *sidebar = findInWindow<QQuickItem *>(notes.window, "notesSidebar");
        auto *statusBar = findInWindow<QQuickItem *>(notes.window, "statusBar");
        auto *topBar = findInWindow<QQuickItem *>(notes.window, "topBar");
        auto *inspector = findInWindow<QQuickItem *>(notes.window, "inspector");
        auto *hud = findInWindow<QQuickItem *>(notes.pane(), "focusHud");
        QVERIFY(sidebar && statusBar && topBar && inspector && hud);
        QTRY_VERIFY(inspector->isVisible());
        QVERIFY(!hud->isVisible());

        QTest::keyClick(notes.window, Qt::Key_Return, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(notes.window->property("focusMode").toBool());
        QTRY_VERIFY(!sidebar->isVisible());
        QVERIFY(!statusBar->isVisible());
        QVERIFY(!topBar->isVisible());
        QTRY_VERIFY(!inspector->isVisible());
        QCOMPARE(notes.window->property("chromeOpacity").toReal(), 0.0);
        QTRY_VERIFY(hud->isVisible());
        // Focus mode scrolls like a typewriter.
        QVERIFY(notes.pane()->property("typewriter").toBool());

        QTest::keyClick(notes.window, Qt::Key_Escape);
        QVERIFY(!notes.window->property("focusMode").toBool());
        QTRY_VERIFY(sidebar->isVisible());
        QVERIFY(statusBar->isVisible());
        QVERIFY(topBar->isVisible());
        QTRY_VERIFY(inspector->isVisible());
        QTRY_COMPARE(notes.window->property("chromeOpacity").toReal(), 1.0);
        QTRY_VERIFY(!hud->isVisible());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Dimming is an overlay: the lit span follows the caret by paragraph or
    // sentence, and the text, the undo stack and the file never change.
    void focusDimmingLeavesTextAndUndoAlone() {
        QTemporaryDir directory;
        const QByteArray contents = "# Dim\n\nFirst paragraph. It has two sentences.\n\n"
                                    "Second one starts here. Then it goes on\nover a second line. The end.\n\n- item\n";
        writeFile(directory.filePath("Dim.md"), contents);
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QQuickItem *editor = notes.open(directory.filePath("Dim.md"));
        QVERIFY(editor);
        auto *document = editor->property("textDocument").value<QQuickTextDocument *>()->textDocument();
        const QString text = editor->property("text").toString();
        const int undoSteps = document->availableUndoSteps();
        auto *overlay = findInWindow<QQuickItem *>(notes.pane(), "focusOverlay");
        auto *above = findInWindow<QQuickItem *>(notes.pane(), "focusDimAbove");
        auto *below = findInWindow<QQuickItem *>(notes.pane(), "focusDimBelow");
        QVERIFY(overlay && above && below);

        notes.window->setProperty("focusDimming", "paragraph");
        notes.window->setProperty("focusMode", true);
        QTRY_VERIFY(overlay->property("dimmed").toBool());
        const int second = text.indexOf("Second");
        editor->setProperty("cursorPosition", text.indexOf("goes on"));
        QTRY_COMPARE(overlay->property("span").toMap().value("start").toInt(), second);
        QCOMPARE(overlay->property("span").toMap().value("end").toInt(), text.indexOf("The end.") + 8);
        QTRY_VERIFY(above->height() > 0);
        QTRY_VERIFY(below->y() > above->height());

        notes.window->setProperty("focusDimming", "sentence");
        QTRY_COMPARE(overlay->property("span").toMap().value("start").toInt(), text.indexOf("Then it"));
        QCOMPARE(overlay->property("span").toMap().value("end").toInt(), text.indexOf("line.") + 5);
        editor->setProperty("cursorPosition", text.indexOf("two sentences"));
        QTRY_COMPARE(overlay->property("span").toMap().value("start").toInt(), text.indexOf("It has"));

        // A selection shows everything.
        QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 0), Q_ARG(int, 4));
        QTRY_VERIFY(!overlay->property("dimmed").toBool());
        editor->setProperty("cursorPosition", 0);

        notes.window->setProperty("focusMode", false);
        QTRY_VERIFY(!overlay->property("dimmed").toBool());
        QCOMPARE(editor->property("text").toString(), text);
        QCOMPARE(document->availableUndoSteps(), undoSteps);
        QVERIFY(!notes.backend.workspace()->property("activeBackend").value<Backend *>()->modified());
        QFile file(directory.filePath("Dim.md"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), contents);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // A note's `goal` property sets its word goal: the status bar's ring and
    // the stats popover show the progress. Without one, a session goal set
    // in the popover counts the words written, and reaching it says so.
    void goalFromFrontMatterShowsProgress() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Goal.md"), "---\ngoal: 40\n---\n# Goal\n\none two three four five six\n");
        writeFile(directory.filePath("Free.md"), "# Free\n\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Goal.md")));
        auto *goals = findInWindow<QObject *>(notes.window, "statsPopover");
        auto *ring = findInWindow<QQuickItem *>(notes.window, "statusGoalRing");
        QVERIFY(goals && ring);
        QTRY_COMPARE(goals->property("goalTarget").toInt(), 40);
        QCOMPARE(goals->property("goalKind").toString(), QString("note"));
        auto *backend = qobject_cast<Workspace *>(notes.backend.workspace())->activeBackend();
        QTRY_COMPARE(goals->property("goalValue").toInt(), backend->wordCount());
        QCOMPARE(goals->property("progress").toReal(), backend->wordCount() / 40.0);
        QVERIFY(ring->isVisible());
        QCOMPARE(ring->property("progress").toReal(), backend->wordCount() / 40.0);

        // No goal property: the session goal.
        QQuickItem *editor = notes.open(directory.filePath("Free.md"));
        QVERIFY(editor);
        QTRY_COMPARE(goals->property("goalTarget").toInt(), 0);
        QVERIFY(!ring->isVisible());
        const int written = notes.backend.wordsWrittenSession();
        goals->setProperty("sessionGoal", written + 3);
        QCOMPARE(goals->property("goalKind").toString(), QString("session"));
        editor->setProperty("cursorPosition", editor->property("length").toInt());
        typeInto(notes.window, "alpha beta gamma delta ");
        QTRY_VERIFY(notes.backend.wordsWrittenSession() >= written + 3);
        QTRY_VERIFY(goals->property("reached").toBool());
        auto *toast = findInWindow<QObject *>(notes.window, "toast");
        QVERIFY(toast);
        QTRY_VERIFY(toast->property("text").toString().contains(QString::number(written + 3)));
        QVERIFY(notes.backend.wordsWrittenToday() >= 4);
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // Clicking the word count opens the stats popover, which counts a known
    // text and its selection.
    void statsPopoverCountsAKnownText() {
        QTemporaryDir directory;
        const QString text = "---\ngoal: 10\n---\n# Title\n\nOne two three. Four five!\nSix?\n\n- item one\n- item two\n";
        writeFile(directory.filePath("Stats.md"), text.toUtf8());
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QQuickItem *editor = notes.open(directory.filePath("Stats.md"));
        QVERIFY(editor);
        auto *label = findInWindow<QQuickItem *>(notes.window, "wordCountLabel");
        auto *popover = findInWindow<QObject *>(notes.window, "statsPopover");
        QVERIFY(label && popover);
        QTest::mouseClick(notes.window, Qt::LeftButton, {}, label->mapToScene(label->boundingRect().center()).toPoint());
        QTRY_VERIFY(popover->property("opened").toBool());
        const auto stat = [&](const char *name) {
            auto *row = popover->findChild<QObject *>(name);
            return row ? row->property("value").toString() : QStringLiteral("missing");
        };
        int nonSpace = 0;
        for (QChar c : text)
            nonSpace += !c.isSpace();
        QTRY_COMPARE(stat("words"), QString("13"));
        QCOMPARE(stat("characters"), QLocale().toString(text.size()));
        QCOMPARE(stat("charactersNoSpaces"), QLocale().toString(nonSpace));
        QCOMPARE(stat("sentences"), QString("6"));
        QCOMPARE(stat("paragraphs"), QString("4"));
        QCOMPARE(popover->property("stats").toMap().value("readingMinutes").toInt(), 1);
        QCOMPARE(popover->property("stats").toMap().value("speakingMinutes").toInt(), 1);

        const int start = text.indexOf("One");
        QMetaObject::invokeMethod(editor, "select", Q_ARG(int, start), Q_ARG(int, start + 13));
        QTRY_COMPARE(stat("selectionWords"), QString("3"));
        QCOMPARE(stat("selectionCharacters"), QString("13"));

        QTest::keyClick(notes.window, Qt::Key_Escape);
        QTRY_VERIFY(!popover->property("opened").toBool());
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // ---- W2-F: the Settings sheet -------------------------------------------

    static void clickItem(QQuickWindow *window, QQuickItem *item) {
        QTest::mouseClick(window, Qt::LeftButton, {},
                          item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }
    // Items inside the sheet's pages, found through its content's item tree.
    static QQuickItem *sheetItem(QObject *sheet, const QString &name) {
        return findInWindow<QQuickItem *>(qvariant_cast<QQuickItem *>(sheet->property("contentItem")), name);
    }
    static QStringList commandKeys(QQuickWindow *window, const QString &id) {
        for (const QVariant &entry : window->property("commands").toList())
            if (entry.toMap().value("id").toString() == id)
                return entry.toMap().value("keys").toStringList();
        return {};
    }

    // Ctrl+, and the sidebar foot's gear open one sheet; Esc closes it.
    void opensSettingsFromItsKeyAndTheSidebar() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Note.md"), "# Note\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Note.md")));
        auto *sheet = findInWindow<QObject *>(notes.window, "settingsSheet");
        QVERIFY(sheet);
        // The sheet takes the keyboard a moment after it reports opened.
        const auto closeWithEscape = [&] {
            for (int i = 0; i < 40 && sheet->property("visible").toBool(); ++i) {
                QTest::keyClick(notes.window, Qt::Key_Escape);
                QTest::qWait(50);
            }
            QVERIFY(!sheet->property("visible").toBool());
        };
        QTest::keyClick(notes.window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_VERIFY(sheet->property("opened").toBool());
        // ↓ walks the page list.
        const QString first = sheet->property("page").toString();
        QTest::keyClick(notes.window, Qt::Key_Down);
        QTRY_VERIFY(sheet->property("page").toString() != first);
        closeWithEscape();

        auto *gear = findInWindow<QQuickItem *>(notes.window, "railSettings");
        QVERIFY(gear);
        clickItem(notes.window, gear);
        QTRY_VERIFY(sheet->property("opened").toBool());
        closeWithEscape();
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // The font presets and the line width change the open note at once.
    void settingsChangeTheDocumentFontAndMeasure() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Note.md"), "# Note\n\nSome words.\n");
        const auto cleanup = qScopeGuard([] { QSettings().remove("editor/font"); });
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        auto *editor = notes.open(directory.filePath("Note.md"));
        QVERIFY(editor);
        auto *pane = notes.pane();
        auto *sheet = findInWindow<QObject *>(notes.window, "settingsSheet");
        QVERIFY(sheet);
        QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, QStringLiteral("editor")));
        QTRY_VERIFY(sheet->property("opened").toBool());

        auto *serif = sheetItem(sheet, "segment:serif");
        QVERIFY(serif);
        clickItem(notes.window, serif);
        QTRY_COMPARE(editor->property("font").value<QFont>().family(), QString("serif"));
        auto *mono = sheetItem(sheet, "segment:mono");
        clickItem(notes.window, mono);
        QTRY_COMPARE(editor->property("font").value<QFont>().family(), QString("IBM Plex Mono"));

        const int normal = pane->property("editorWidth").toInt();
        clickItem(notes.window, sheetItem(sheet, "segment:60"));
        QTRY_VERIFY(pane->property("editorWidth").toInt() < normal);
        const int narrow = pane->property("editorWidth").toInt();
        QCOMPARE(qRound(narrow * 72.0 / 60), normal);
        clickItem(notes.window, sheetItem(sheet, "segment:0"));
        QTRY_VERIFY(pane->property("editorWidth").toInt() > normal);

        // Focus mode's dimming (W2-G's window.focusDimming) is set here too,
        // further down the page.
        auto *sentence = sheetItem(sheet, "segment:sentence");
        for (QQuickItem *up = sentence->parentItem(); up; up = up->parentItem()) {
            if (!up->inherits("QQuickFlickable")) continue;
            auto *content = up->property("contentItem").value<QQuickItem *>();
            const qreal y = sentence->mapToItem(content, QPointF(0, 0)).y();
            up->setProperty("contentY", qMax(0.0, y - up->height() / 2));
            break;
        }
        QTest::qWait(50);
        clickItem(notes.window, sentence);
        QTRY_COMPARE(notes.window->property("focusDimming").toString(), QString("sentence"));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // A recorded key replaces the command's own and works at once; a key
    // another command has asks first, and ↩ moves it over.
    void rebindsAHotkeyAndWarnsAboutAConflict() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Note.md"), "# Note\n");
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        QVERIFY(notes.open(directory.filePath("Note.md")));
        auto *window = notes.window;
        auto *sheet = findInWindow<QObject *>(window, "settingsSheet");
        QVERIFY(sheet);
        QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, QStringLiteral("hotkeys")));
        QTRY_VERIFY(sheet->property("opened").toBool());
        // The search narrows the list as you type.
        QTRY_VERIFY(sheetItem(sheet, "hotkeySearchInput"));
        sheetItem(sheet, "hotkeySearchInput")->setProperty("text", "sidebar");
        QTRY_VERIFY(sheetItem(sheet, "keycap:sidebar:0"));
        clickItem(window, sheetItem(sheet, "keycap:sidebar:0"));
        QTRY_COMPARE(sheet->property("recordingId").toString(), QString("sidebar"));
        QTest::keyClick(window, Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        QTRY_COMPARE(commandKeys(window, "sidebar"), QStringList({"Ctrl+Alt+J"}));
        QCOMPARE(sheet->property("recordingId").toString(), QString());

        // Ctrl+O belongs to Go to note: recording it warns and changes nothing yet.
        QMetaObject::invokeMethod(sheet, "beginRecording", Q_ARG(QVariant, QStringLiteral("sidebar")), Q_ARG(QVariant, 0));
        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier);
        QTRY_COMPARE(sheet->property("conflictId").toString(), QString("switch"));
        auto *hint = sheetItem(sheet, "hotkeyHint");
        QVERIFY(hint && hint->property("text").toString().contains("Go to note"));
        QCOMPARE(commandKeys(window, "sidebar"), QStringList({"Ctrl+Alt+J"}));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(sheet->property("recordingId").toString(), QString());
        QVERIFY(sheet->property("opened").toBool());
        QCOMPARE(commandKeys(window, "switch"), QStringList({"Ctrl+O"}));

        // The new key works once the sheet is closed.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!sheet->property("visible").toBool());
        const bool shown = window->property("sidebarVisible").toBool();
        QTest::keyClick(window, Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        QTRY_COMPARE(window->property("sidebarVisible").toBool(), !shown);

        // ↩ on a conflict takes the key over from the other command.
        QMetaObject::invokeMethod(sheet, "show", Q_ARG(QVariant, QStringLiteral("hotkeys")));
        QTRY_VERIFY(sheet->property("opened").toBool());
        QMetaObject::invokeMethod(sheet, "beginRecording", Q_ARG(QVariant, QStringLiteral("sidebar")), Q_ARG(QVariant, 0));
        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier);
        QTRY_COMPARE(sheet->property("conflictId").toString(), QString("switch"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(commandKeys(window, "sidebar"), QStringList({"Ctrl+O"}));
        QCOMPARE(commandKeys(window, "switch"), QStringList());

        clickItem(window, sheetItem(sheet, "resetAllKeys"));
        QTRY_COMPARE(commandKeys(window, "switch"), QStringList({"Ctrl+O"}));
        QCOMPARE(commandKeys(window, "sidebar"), QStringList({"Ctrl+\\"}));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

    // What the sheet sets is there after a restart.
    void settingsSurviveARestart() {
        QTemporaryDir directory;
        writeFile(directory.filePath("Note.md"), "# Note\n");
        const auto cleanup = qScopeGuard([] { QSettings().remove("ui"); });
        {
            NotesWindow notes(directory.path());
            QVERIFY(notes.ok);
            notes.keepUiState = true;
            auto *store = qvariant_cast<QObject *>(notes.window->property("settings"));
            QVERIFY(store);
            QMetaObject::invokeMethod(store, "set", Q_ARG(QVariant, QStringLiteral("measure")), Q_ARG(QVariant, 88));
            QMetaObject::invokeMethod(store, "set", Q_ARG(QVariant, QStringLiteral("linkStyle")), Q_ARG(QVariant, QStringLiteral("markdown")));
            QMetaObject::invokeMethod(store, "set", Q_ARG(QVariant, QStringLiteral("confirmTrash")), Q_ARG(QVariant, false));
            QMetaObject::invokeMethod(store, "setKeys", Q_ARG(QVariant, QStringLiteral("sidebar")),
                                      Q_ARG(QVariant, QVariant(QStringList({"Ctrl+Alt+K"}))));
            QCOMPARE(commandKeys(notes.window, "sidebar"), QStringList({"Ctrl+Alt+K"}));
        }
        NotesWindow notes(directory.path());
        QVERIFY(notes.ok);
        auto *store = qvariant_cast<QObject *>(notes.window->property("settings"));
        QVERIFY(store);
        QCOMPARE(store->property("measure").toInt(), 88);
        QCOMPARE(store->property("linkStyle").toString(), QString("markdown"));
        QCOMPARE(store->property("confirmTrash").toBool(), false);
        QCOMPARE(commandKeys(notes.window, "sidebar"), QStringList({"Ctrl+Alt+K"}));
        QVERIFY2(notes.warnings.messages().isEmpty(), qPrintable(notes.warnings.messages().join('\n')));
    }

private:
    // The character formats the highlighter gives a single line of text.
    static QList<QTextCharFormat> highlightedFormats(const QString &text, int caret = -1) {
        QTextDocument document;
        document.setPlainText(text);
        MarkdownHighlighter highlighter(&document);
        highlighter.setTheme(true, "#101010", "#eeeeee", "#5584aa", "#23372b");
        highlighter.rehighlight();
        if (caret >= 0)
            highlighter.setCaret(caret);
        QList<QTextCharFormat> formats(text.length());
        for (const auto &range : document.firstBlock().layout()->formats()) {
            for (int i = range.start; i < range.start + range.length; ++i)
                formats[i] = range.format;
        }
        return formats;
    }

    // Points HOME at a scratch tree holding one colors.toml, and puts it back on the way out.
    struct ScopedTheme {
        explicit ScopedTheme(const QByteArray &palette) {
            const QString themeDirectory = home.path()
                + QStringLiteral("/.local/state/omarchy/current/theme");
            QFile colorsFile(themeDirectory + QStringLiteral("/colors.toml"));
            ok = home.isValid() && QDir().mkpath(themeDirectory)
                && qputenv("HOME", home.path().toUtf8())
                && colorsFile.open(QIODevice::WriteOnly | QIODevice::Text)
                && colorsFile.write(palette) == qint64(palette.size());
        }
        ~ScopedTheme() { qputenv("HOME", originalHome); }

        QTemporaryDir home;
        QByteArray originalHome = qgetenv("HOME");
        bool ok = false;
    };

    // Builds a minimal TextEdit and attaches its document to the backend, so
    // editorTextChanged() sees real edits. The engine outlives the returned
    // editor because it is a data member.
    QObject *makeEditor(Backend &backend) {
        QQmlComponent component(&m_engine);
        component.setData(
            "import QtQuick\nTextEdit { property var doc: textDocument }", QUrl());
        if (!component.isReady()) {
            qWarning() << component.errorString();
            return nullptr;
        }
        QObject *editor = component.create();
        if (editor)
            backend.attachDocument(editor->property("doc").value<QObject *>());
        return editor;
    }

    void exposeContext(QQmlEngine &engine, Backend &backend) {
        engine.rootContext()->setContextProperty("backend", &backend);
        auto *workspace = qobject_cast<Workspace *>(backend.workspace());
        auto *library = new NotesLibrary(workspace);
        engine.rootContext()->setContextProperty("notes", library);
        engine.rootContext()->setContextProperty("vault", new VaultIndex(library));
        engine.rootContext()->setContextProperty("translator",
            new Translator(m_settingsDirectory.filePath("language"), ":/i18n", &engine));
    }

    // The real window over a throwaway notes folder, with the test's own
    // settings, collecting every warning QML prints.
    struct NotesWindow {
        explicit NotesWindow(const QString &folder) {
            qputenv("CORVUS_NOTES_FOLDER", folder.toUtf8());
            engine.rootContext()->setContextProperty("backend", &backend);
            auto *workspace = qobject_cast<Workspace *>(backend.workspace());
            library = new NotesLibrary(workspace);
            engine.rootContext()->setContextProperty("notes", library);
            engine.rootContext()->setContextProperty("vault", new VaultIndex(library));
            engine.rootContext()->setContextProperty("translator",
                new Translator(languageFile.filePath("language"), ":/i18n", &engine));
            QQmlComponent component(&engine, QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));
            if (!component.isReady()) {
                qWarning() << component.errorString();
                return;
            }
            object.reset(component.create());
            window = qobject_cast<QQuickWindow *>(object.data());
            if (!window)
                return;
            window->resize(1280, 820);
            window->show();
            ok = QTest::qWaitForWindowExposed(window);
        }
        ~NotesWindow() {
            auto *workspace = qobject_cast<Workspace *>(backend.workspace());
            for (int i = 0; i < workspace->rowCount(); ++i)
                workspace->documentAt(i)->discardRecovery();
            object.reset();
            qunsetenv("CORVUS_NOTES_FOLDER");
            QSettings().remove("workspace/folder");
            if (!keepUiState)
                QSettings().remove("ui");
        }
        QString currentPath() const {
            auto *workspace = qobject_cast<Workspace *>(const_cast<Backend &>(backend).workspace());
            return workspace->activeBackend()->fileUrl().toLocalFile();
        }
        QQuickItem *pane() const { return qvariant_cast<QQuickItem *>(window->property("activePane")); }
        QQuickItem *editor() const { return pane() ? findInWindow<QQuickItem *>(pane(), "sourceEditor") : nullptr; }
        // Opens a note and waits until its text is in the editor and focused.
        QQuickItem *open(const QString &path) {
            auto *workspace = qobject_cast<Workspace *>(backend.workspace());
            workspace->openFile(QUrl::fromLocalFile(path));
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                return nullptr;
            const QString contents = QString::fromUtf8(file.readAll());
            if (!QTest::qWaitFor([&] { return currentPath() == path && editor()
                                     && editor()->property("text").toString().length() == contents.length(); }))
                return nullptr;
            QMetaObject::invokeMethod(editor(), "forceActiveFocus");
            return QTest::qWaitFor([&] { return editor()->hasActiveFocus(); }) ? editor() : nullptr;
        }

        WarningCollector warnings;
        QTemporaryDir languageFile;
        Backend backend;
        QQmlEngine engine;
        NotesLibrary *library = nullptr;
        QScopedPointer<QObject> object;
        QQuickWindow *window = nullptr;
        bool ok = false;
        bool keepUiState = false;
    };
    static Workspace *workspaceOf(NotesWindow &notes) {
        return qobject_cast<Workspace *>(notes.backend.workspace());
    }

    // QTest::keyClicks takes only widgets.
    static void typeInto(QWindow *window, const QString &text) {
        for (const QChar character : text)
            QTest::keyClick(window, character.toLatin1());
    }

    static void writeFile(const QString &path, const QByteArray &contents) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(contents), qint64(contents.size()));
    }

    // Writes while the backend is not watching, as when an event is missed.
    static void writeFileUnwatched(Backend &backend, const QString &path,
                                   const QByteArray &contents) {
        backend.m_fileWatcher.removePath(path);
        writeFile(path, contents);
    }

    static QByteArray readFile(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return file.readAll();
    }

    // Loads a bare TextEdit, attaches its document to the backend, and returns
    // the QQuickTextDocument. The engine and TextEdit are parented to the
    // backend so they outlive the helper call.
    QQuickTextDocument *attachTextEdit(Backend *backend) {
        auto *engine = new QQmlEngine(backend);
        auto *component = new QQmlComponent(engine);
        component->setData(R"QML(
            import QtQuick
            TextEdit { }
        )QML", QUrl::fromLocalFile(QStringLiteral("Harness.qml")));
        if (!component->isReady())
            return nullptr;

        QObject *editor = component->create();
        if (!editor)
            return nullptr;
        editor->setParent(backend);

        auto *quickDocument = qobject_cast<QQuickTextDocument *>(
            editor->property("textDocument").value<QObject *>());
        if (!quickDocument)
            return nullptr;

        backend->attachDocument(quickDocument);
        return quickDocument;
    }

    QQmlEngine m_engine;
    QTemporaryDir m_settingsDirectory;
};

QTEST_MAIN(CorvusTest)
#include "tst_corvus.moc"
