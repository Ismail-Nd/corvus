#pragma once

#include <QObject>
#include <QWindow>
#include <QPointer>
#include <QByteArray>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <functional>
#include <memory>

class MarkdownHighlighter;
class QFont;
class QTextDocument;
class QWindow;
class QLockFile;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QUrl fileUrl READ fileUrl NOTIFY fileUrlChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY fileUrlChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(int wordCount READ wordCount NOTIFY wordCountChanged)
    Q_PROPERTY(int characterCount READ characterCount NOTIFY statisticsChanged)
    Q_PROPERTY(int readingMinutes READ readingMinutes NOTIFY wordCountChanged)
    Q_PROPERTY(QVariantList outline READ outline NOTIFY statisticsChanged)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
    Q_PROPERTY(qreal desktopTextScale READ desktopTextScale NOTIFY textScaleChanged)
    Q_PROPERTY(qreal textScale READ textScale NOTIFY textScaleChanged)
    Q_PROPERTY(QString themeBackground READ themeBackground NOTIFY themeColorsChanged)
    Q_PROPERTY(QString themeForeground READ themeForeground NOTIFY themeColorsChanged)
    Q_PROPERTY(QVariantMap themeColors READ themeColors NOTIFY themeColorsChanged)
    Q_PROPERTY(int themeRadius READ themeRadius NOTIFY themeRadiusChanged)
    Q_PROPERTY(QString themeAccent READ themeAccent NOTIFY themeColorsChanged)
    Q_PROPERTY(QString themeSelection READ themeSelection NOTIFY themeColorsChanged)
    Q_PROPERTY(QString themeSelectionForeground READ themeSelectionForeground NOTIFY themeColorsChanged)
    Q_PROPERTY(QString editorFont READ editorFont WRITE setEditorFont NOTIFY editorFontChanged)
    Q_PROPERTY(QStringList availableFonts READ availableFonts CONSTANT)
    // Words added by typing (net, never by opening a note), in this run of the
    // app and today, across every open note. Today's count is kept in the
    // settings per day.
    Q_PROPERTY(int wordsWrittenSession READ wordsWrittenSession NOTIFY wordsWrittenChanged)
    Q_PROPERTY(int wordsWrittenToday READ wordsWrittenToday NOTIFY wordsWrittenChanged)

public:
    explicit Backend(QObject *parent = nullptr);
    ~Backend() override;

    void setParentWindow(QWindow *window);
    QWindow *parentWindow() const { return m_parentWindow.data(); }
    Q_INVOKABLE QObject *workspace();

    QUrl fileUrl() const { return m_fileUrl; }
    QString fileName() const;

    bool modified() const { return m_modified; }
    QString status() const { return m_status; }
    int wordCount() const { return m_wordCount; }
    int characterCount() const { return m_characterCount; }
    int readingMinutes() const { return (m_wordCount + 199) / 200; }
    QVariantList outline() const { return m_outline; }
    bool darkMode() const { return m_darkMode; }
    void setDarkMode(bool darkMode);
    // What the desktop asks for, times what the user asked for on top of it.
    qreal desktopTextScale() const { return m_desktopTextScale; }
    qreal textScale() const { return m_desktopTextScale * m_textZoom; }
    void setDesktopTextScale(qreal textScale);
    QString themeBackground() const { return m_themeBackground; }
    QString themeForeground() const { return m_themeForeground; }
    QVariantMap themeColors() const { return m_themeColors; }
    int themeRadius() const { return m_themeRadius; }
    void setThemeRadius(int radius);
    QString themeAccent() const { return m_themeAccent; }
    QString themeSelection() const { return m_themeSelection; }
    QString themeCodeBackground() const { return m_themeCodeBackground; }
    QString themeSelectionForeground() const { return m_themeSelectionForeground; }
    QString editorFont() const { return m_editorFont; }
    void setEditorFont(const QString &family);
    QStringList availableFonts() const;
    static QString defaultEditorFont();
    static QStringList selectableFontFamilies(const QStringList &families);
    static int countWords(const QString &text);
    static QString normalizedLinkUrl(const QString &clipboardText);
    static QString suggestedFileName(const QString &text);
    // The note's first line of text, below any properties: `title` as a file
    // can be called, whether it is a top heading, and where the line is.
    Q_INVOKABLE QVariantMap titleLine() const;
    static QString tomlValue(const QString &text);
    static QFont printFont(const QFont &editorFont, qreal screenDpi);
    // IBM Plex Mono, Inter and Poppins, which ship inside Corvus.
    static void loadBundledFonts();

    Q_INVOKABLE void attachDocument(QObject *textDocument);
    Q_INVOKABLE void openDialog();
    Q_INVOKABLE void open(const QUrl &url);
    void openOrStartFile(const QUrl &url);
    Q_INVOKABLE void save();
    Q_INVOKABLE void saveAsDialog();
    Q_INVOKABLE void saveAs(const QUrl &url);
    Q_INVOKABLE void discardRecovery();
    Q_INVOKABLE void reloadFromDisk();
    Q_INVOKABLE void keepExternalVersion();
    Q_INVOKABLE void increaseTextSize();
    Q_INVOKABLE void decreaseTextSize();
    Q_INVOKABLE void resetTextSize();
    Q_INVOKABLE void holdAutoSave(bool held);
    Q_INVOKABLE void printDocument();
    Q_INVOKABLE void copyAsHtml();
    Q_INVOKABLE void newWindow();
    Q_INVOKABLE QString clipboardUrl() const;
    Q_INVOKABLE QString clipboardText() const;
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE bool editorTextChanged();
    Q_INVOKABLE void setCaretPosition(int position);
    Q_INVOKABLE QString linkUrlAt(int position) const;
    Q_INVOKABLE QString wikiLinkAt(int position) const;
    // The #tag (without its #) under `position`, outside code, or "".
    Q_INVOKABLE QString tagAt(int position) const;
    // Ticks or clears the task box on position's line, as one undoable edit.
    // With onBoxOnly, only a position on the "- [ ]" itself counts.
    Q_INVOKABLE bool toggleTask(int position, bool onBoxOnly = false);
    // Window state remembered across restarts (sidebar, inspector, typewriter),
    // kept apart from the notes. The fallback's type decides the value's.
    Q_INVOKABLE QVariant uiState(const QString &key, const QVariant &fallback) const;
    Q_INVOKABLE void setUiState(const QString &key, const QVariant &value);
    // Settings › Editor › Line spacing, in percent, for every open note.
    Q_INVOKABLE void setLineSpacing(int percent);
    void setWikiResolver(std::function<bool(const QString &)> resolver);
    Q_INVOKABLE QVariantMap emphasisSpanAt(int position, const QString &marker) const;
    Q_INVOKABLE int cursorPositionStep(int position, int direction) const;
    Q_INVOKABLE void setSearchHighlight(const QString &query, int currentMatchStart);
    Q_INVOKABLE QVariantList searchMatches(const QString &query) const;
    Q_INVOKABLE void replaceRange(int start, int end, const QString &text, const QVariantMap &headerEdit = {});
    Q_INVOKABLE bool insideFence(int position) const;
    Q_INVOKABLE QVariantMap windowGeometry() const;
    Q_INVOKABLE void saveWindowGeometry(int x, int y, int width, int height, bool maximized);
    Q_INVOKABLE void documentFontChanged();
    // The stats popover's counts for a text: words (as wordCount counts
    // them), characters, charactersNoSpaces, sentences, paragraphs,
    // readingMinutes (200 wpm) and speakingMinutes (130 wpm).
    Q_INVOKABLE static QVariantMap textStatistics(const QString &text);
    // Focus mode's lit span around a position: {start, end} of its paragraph
    // (a run of non-blank lines; a heading, list item or quote line stands
    // alone), or of its sentence when `sentence` is true.
    Q_INVOKABLE QVariantMap focusSpan(int position, bool sentence) const;
    int wordsWrittenSession() const;
    int wordsWrittenToday() const;

signals:
    void fileUrlChanged();
    void modifiedChanged();
    void statusChanged();
    void wordCountChanged();
    void statisticsChanged();
    void darkModeChanged();
    void textScaleChanged();
    void themeColorsChanged();
    void themeRadiusChanged();
    void editorFontChanged();
    void saveFailed();
    void openDialogRequested();
    void saveDialogRequested(const QUrl &suggestedUrl);
    void saveSucceeded();
    void externalChangeDetected(bool deleted, bool locallyModified);
    void wordsWrittenChanged();

private:
    friend class CorvusTest;
    friend class Workspace;
    friend class NotesLibrary;
    friend class BaseView;

    void loadDocumentText(const QString &text);
    qreal steppedTextZoom(int direction) const;
    void setTextZoom(qreal zoom);
    void setFileUrl(const QUrl &url);
    void setModified(bool modified);
    void setStatus(const QString &status);
    void saveTo(const QUrl &url);
    QUrl suggestedSaveUrl() const;
    QString currentDocumentText() const;
    struct Statistics {
        int words;
        int characters;
        QVariantList outline;
    };
    static Statistics statistics(const QString &text);
    void setStatistics(const Statistics &stats);
    void refreshWordCount();
    void scheduleWordCount();
    void applyDocumentTypography();
    void reapplyTypographyToChange();
    void scheduleRecovery();
    void writeRecovery();
    void scheduleAutoSave();
    void autoSave();
    void suspendAutoSave();
    void restoreRecovery();
    void clearRecovery();
    bool diskMatchesKnownContents() const;
    void reportExternalChange(bool deleted);
    static bool savesUnchanged(const QByteArray &raw);
    void setKnownFileContents(const QByteArray &contents, bool known);
    void unwatchFiles();
    void watchCurrentFile();
    void checkWatchedFile();
    void loadOmarchyTheme();
    void watchOmarchyTheme();

    QObject *m_workspace = nullptr;
    QUrl m_fileUrl;
    bool m_modified = false;
    QString m_status;
    int m_wordCount = 0;
    bool m_darkMode = true;
    // The desktop's light/dark setting, used when the Omarchy theme names none.
    bool m_systemDarkMode = true;
    qreal m_desktopTextScale = 1.0;
    qreal m_textZoom = 1.0;
    bool m_loading = false;
    bool m_formattingTypography = false;
    int m_lastChangePos = 0;
    int m_lastChangeAdded = 0;
    QTimer m_wordCountTimer;
    // Counting a large document stalls typing, so counts run on a worker
    // thread. A load outdates the count in flight, and its result is dropped.
    int m_characterCount = 0;
    QVariantList m_outline;
    QFutureWatcher<Statistics> m_wordCountWatcher;
    bool m_wordCountStale = false;
    bool m_wordCountAgain = false;
    // Whether the count in flight follows an edit (and so may add to the
    // words written), and whether m_wordCount is a real count to compare with.
    bool m_wordsFromEdit = false;
    bool m_wordCountKnown = true;
    static void recordWordsWritten(int delta);
    QTimer m_recoveryTimer;
    QTimer m_autoSaveTimer;
    QFileSystemWatcher m_fileWatcher;
    QTimer m_fileCheckTimer;
    bool m_fileMissing = false;
    QPointer<QTextDocument> m_document;
    QPointer<QWindow> m_parentWindow;
    QPointer<MarkdownHighlighter> m_highlighter;
    std::function<bool(const QString &)> m_wikiResolver;
    int m_caretPosition = 0;
    QString m_lastDocumentText;
    QByteArray m_lastKnownFileContents;
    QString m_lastKnownFileText;
    bool m_hasKnownFileContents = false;
    bool m_autoSaveSuspended = false;
    bool m_autoSaveHeld = false;
    QString m_recoveryPath;
    std::unique_ptr<QLockFile> m_recoveryLock;

    int m_themeRadius = 0;
    QVariantMap m_themeColors;
    QString m_themeBackground;
    QString m_themeForeground;
    QString m_themeAccent;
    QString m_themeSelection;
    QString m_themeCodeBackground;
    QString m_themeSelectionForeground;
    QString m_editorFont;
    QFileSystemWatcher m_themeWatcher;
    QTimer m_themeReloadTimer;
};
