#include "legacy.h"
#include <QCursor>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickStyle>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QWindow>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>

#include "backend.h"
#include "blockdecorations.h"
#include "tableeditor.h"
#include "embedlayout.h"
#include "boarditem.h"
#include "notecomposer.h"
#include "markdownrenderer.h"
#include "linkpreview.h"
#include "vaultsync.h"
#include "frontmatterwriter.h"
#include "baseview.h"
#include "coverrenderer.h"
#include "graphitem.h"
#include "referenceimage.h"
#ifdef CORVUS_PDF
#include "pdftext.h"
#endif
#include "cli.h"
#include "systemtheme.h"
#include "themestore.h"
#include "translator.h"
#include "noteslibrary.h"
#include "vaultindex.h"
#include "workspace.h"

#define CORVUS_VERSION "0.1.0"

// Every Shortcut in the window, including those in Repeater delegates, which
// sit in the visual tree rather than under the window's QObject children.
static QList<QObject *> lookShortcuts(QObject *root) {
    QList<QObject *> found;
    QSet<QObject *> seen;
    QList<QObject *> pending{root};
    if (auto *window = qobject_cast<QQuickWindow *>(root))
        pending.append(window->contentItem());
    while (!pending.isEmpty()) {
        QObject *object = pending.takeLast();
        if (!object || seen.contains(object))
            continue;
        seen.insert(object);
        if (qstrcmp(object->metaObject()->className(), "QQuickShortcut") == 0)
            found.append(object);
        pending.append(object->children());
        if (auto *item = qobject_cast<QQuickItem *>(object))
            for (QQuickItem *child : item->childItems())
                pending.append(child);
    }
    return found;
}

// One Corvus per user and notes folder: a second launch hands its file (and
// the launcher's activation token) to the window already open, and quits.
static QString instanceName() {
    const QByteArray key = (QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
        + QLatin1Char('|') + qEnvironmentVariable("CORVUS_NOTES_FOLDER")).toUtf8();
    return QStringLiteral("corvus-")
        + QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex().left(16));
}

static QByteArray instanceMessage(const QStringList &args) {
    const QString path = args.size() > 1 ? QFileInfo(args.at(1)).absoluteFilePath() : QString();
    return (qEnvironmentVariable("XDG_ACTIVATION_TOKEN") + QLatin1Char('\n') + path).toUtf8();
}

static bool passToRunningInstance(const QString &name, const QByteArray &message) {
    QLocalSocket socket;
    socket.connectToServer(name);
    if (!socket.waitForConnected(500))
        return false;
    socket.write(message);
    socket.flush();
    socket.waitForBytesWritten(1000);
    socket.disconnectFromServer();
    return true;
}

int main(int argc, char *argv[]) {
    // Answered before the application exists, so they need no display.
    if (const std::optional<int> exitCode =
            Cli::handleArguments(argc, argv, QStringLiteral(CORVUS_VERSION)))
        return *exitCode;

    // Omarchy asks Qt for GTK 3 dialogs, which run inside this process, and a
    // long-standing GTK 3 file chooser assertion aborts the whole app, unsaved
    // text and all. The desktop portal shows the same chooser from a process
    // of its own.
    if (qgetenv("QT_QPA_PLATFORMTHEME") == "gtk3")
        qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");

    // A desktop theme can switch hover off for every Qt app, and the names of
    // the icons with it. Corvus needs both.
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_HOVER_ENABLED"))
        qputenv("QT_QUICK_CONTROLS_HOVER_ENABLED", "1");

    const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT");
    if (!shot.isEmpty() && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setDefaultAlphaBuffer(true);
    QApplication app(argc, argv);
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
    if (!shot.isEmpty() && app.platformName() == "offscreen")
        QCursor::setPos(-100, -100);
    app.setApplicationName(QStringLiteral("corvus"));
    app.setApplicationVersion(QStringLiteral(CORVUS_VERSION));
    app.setDesktopFileName(QStringLiteral("corvus"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("corvus")));

    Backend::loadBundledFonts();
    app.setOrganizationName(QStringLiteral("Corvus"));
    app.setOrganizationDomain(QStringLiteral("corvus.app"));

    // The offscreen captures and tests always get a window of their own.
    const bool single = shot.isEmpty() && app.platformName() != QLatin1String("offscreen");
    const QString name = instanceName();
    if (single && passToRunningInstance(name, instanceMessage(app.arguments())))
        return 0;
    // The running app keeps the launcher icon in its theme's colours.
    ThemeStore::setExportsDesktopIcon(single);

    Legacy::migrateUserData();

    QQuickStyle::setStyle(QStringLiteral("Material"));

    Translator translator;
    app.installTranslator(&translator);
    Backend backend(&app);
    SystemTheme systemTheme(&app);
    QObject::connect(&systemTheme, &SystemTheme::radiusChanged, &backend, &Backend::setThemeRadius);
    backend.setDarkMode(systemTheme.darkMode());
    QObject::connect(&systemTheme, &SystemTheme::darkModeChanged, &backend,
                     &Backend::setDarkMode);

    // Carry the text scale into the default font, so the chrome that inherits
    // it (dialog titles, buttons) grows along with the writing area.
    const QFont interfaceFont(QStringLiteral("IBM Plex Mono"));
    const qreal basePointSize = interfaceFont.pointSizeF() > 0
        ? interfaceFont.pointSizeF()
        : app.font().pointSizeF();
    const auto applyInterfaceFont = [&app, interfaceFont, basePointSize](qreal textScale) {
        QFont scaled = interfaceFont;
        scaled.setPointSizeF(basePointSize * textScale);
        app.setFont(scaled);
    };

    // The desktop sets the baseline; the backend folds the user's own text
    // size into it and reports the total.
    backend.setDesktopTextScale(systemTheme.textScale());
    applyInterfaceFont(backend.textScale());
    QObject::connect(&systemTheme, &SystemTheme::textScaleChanged, &backend,
                     &Backend::setDesktopTextScale);
    QObject::connect(&backend, &Backend::textScaleChanged, &app,
                     [&backend, applyInterfaceFont]() {
        applyInterfaceFont(backend.textScale());
    });

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &app,
                     [](const QList<QQmlError> &warnings) {
        for (const QQmlError &warning : warnings)
            qWarning().noquote() << warning.toString();
    });
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    // The chrome speaks in the desktop's monospace font, as fontconfig names it.
    engine.rootContext()->setContextProperty("sansFamily", QFontInfo(QFont("sans-serif")).family());
    engine.rootContext()->setContextProperty("serifFamily", QFontInfo(QFont("serif")).family());
    engine.rootContext()->setContextProperty(QStringLiteral("systemFontFamily"), QFontInfo(QFont(QStringLiteral("monospace"))).family());
    auto *workspace = qobject_cast<Workspace *>(backend.workspace());
    auto *library = new NotesLibrary(workspace);
    engine.rootContext()->setContextProperty("notes", library);
    engine.rootContext()->setContextProperty("vault", new VaultIndex(library));

    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        qCritical() << "Could not load the Corvus interface; resource available:"
                    << QFile::exists(QStringLiteral(":/Main.qml"));
        return -1;
    }

    backend.setParentWindow(qobject_cast<QWindow *>(engine.rootObjects().constFirst()));

    const auto openPath = [workspace, &backend](const QString &path) {
        const auto url = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath());
        const int existing = workspace->tabForPath(url.toLocalFile());
        if (existing >= 0)
            workspace->setActiveIndex(existing);
        else if (workspace->activeBackend() == &backend && Workspace::referenceKind(url).isEmpty())
            backend.openOrStartFile(url);
        else
            workspace->openFile(url);
    };

    workspace->openStartupHome();
    const QStringList args = app.arguments();
    if (args.size() > 1)
        openPath(args.at(1));

    QLocalServer instanceServer;
    if (single) {
        instanceServer.setSocketOptions(QLocalServer::UserAccessOption);
        if (!instanceServer.listen(name)) {
            QLocalServer::removeServer(name);
            instanceServer.listen(name);
        }
        QObject::connect(&instanceServer, &QLocalServer::newConnection, &app, [&instanceServer, &engine, openPath] {
            while (QLocalSocket *client = instanceServer.nextPendingConnection()) {
                QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
                QObject::connect(client, &QLocalSocket::readChannelFinished, client, [client, &engine, openPath] {
                    const QString message = QString::fromUtf8(client->readAll());
                    const QString token = message.section(QLatin1Char('\n'), 0, 0);
                    const QString path = message.section(QLatin1Char('\n'), 1);
                    if (!path.isEmpty())
                        openPath(path);
                    auto *window = qobject_cast<QWindow *>(engine.rootObjects().constFirst());
                    if (!window)
                        return;
                    if (window->visibility() == QWindow::Minimized || !window->isVisible())
                        window->showNormal();
                    if (!token.isEmpty())
                        qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
                    window->raise();
                    window->requestActivate();
                    // Hyprland only marks an activation request urgent by
                    // default, so ask it directly to focus the window.
                    if (!qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
                        QProcess::startDetached(QStringLiteral("hyprctl"),
                            {QStringLiteral("dispatch"), QStringLiteral("focuswindow"),
                             QStringLiteral("pid:%1").arg(QCoreApplication::applicationPid())});
                });
            }
        });
    }

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (!shot.isEmpty()) {
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : lookShortcuts(engine.rootObjects().constFirst())) {
                    if (!shortcut->property("enabled").toBool())
                        continue;
                    // A Shortcut names its keys in `sequence` or in `sequences`.
                    QVariantList sequences = shortcut->property("sequences").toList();
                    sequences.prepend(shortcut->property("sequence"));
                    const bool matches = std::any_of(sequences.cbegin(), sequences.cend(),
                        [&key](const QVariant &sequence) {
                            return QKeySequence(sequence.toString()) == key;
                        });
                    if (matches) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        // OMARCHY_LOOK_TYPE is typed into the editor at the end of the note,
        // after the keys, so a capture can show what typing opens (the [[
        // link picker, the / menu), which no Shortcut reaches.
        const QString typed = qEnvironmentVariable("OMARCHY_LOOK_TYPE");
        if (!typed.isEmpty()) {
            QTimer::singleShot(800 + keys.size() * 300, &app, [&engine, typed] {
                auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
                if (!window)
                    return;
                const auto press = [window](int key, Qt::KeyboardModifiers modifiers, const QString &text) {
                    QKeyEvent down(QEvent::KeyPress, key, modifiers, text);
                    QCoreApplication::sendEvent(window, &down);
                    QKeyEvent up(QEvent::KeyRelease, key, modifiers, text);
                    QCoreApplication::sendEvent(window, &up);
                };
                press(Qt::Key_End, Qt::ControlModifier, {});
                for (const QChar c : typed) {
                    if (c == QLatin1Char('\n'))
                        press(Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
                    else
                        press(c.isLetter() ? int(c.toUpper().unicode()) : int(c.unicode()), Qt::NoModifier, QString(c));
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
