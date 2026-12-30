#include "typography.h"
#include "renderservice.h"
#include "markdownmetadata.h"

#include <QFontMetricsF>
#include <QAbstractTextDocumentLayout>
#include <QApplicationStatic>
#include <QTextDocument>
#include <QCache>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextLayout>
#include <QThread>
#include <QtQml/qqml.h>

namespace {
void registerRenderer() {
    qmlRegisterType<RenderService>("Corvus.Editor", 1, 0, "RenderService");
}
Q_COREAPP_STARTUP_FUNCTION(registerRenderer)

QString workerPath() {
    return QCoreApplication::applicationDirPath() + "/corvus-render";
}

struct Result {
    QUrl image;
    QSize size;
    QString error;
};

// All file access and blocking IPC are confined to this thread. Only one
// snippet is in flight, even when several panes are opening the same note.
class WorkerClient : public QObject {
    QProcess process{this};
    QTimer idle{this};
public:
    WorkerClient() {
        idle.setSingleShot(true);
        connect(&idle, &QTimer::timeout, this, &WorkerClient::stop);
        process.setStandardErrorFile(QProcess::nullDevice());
    }
    void stop() {
        if (process.state() == QProcess::NotRunning) return;
        process.kill();
        process.waitForFinished();
    }
    Result run(const QByteArray &key, const QByteArray &request) {
        const auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/render";
        const auto path = root + "/" + key + ".svg";
        if (QFile::exists(path)) {
            QImageReader reader(path);
            const auto size = reader.size();
            if (!size.isEmpty()) return {QUrl::fromLocalFile(path), size, {}};
        }
        if (!RenderService::available()) return {};
        if (process.state() == QProcess::NotRunning) {
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("QT_QPA_PLATFORM", "offscreen");
            process.setProcessEnvironment(env);
            process.start(workerPath(), QStringList());
            if (!process.waitForStarted()) return {};
        }
        idle.start(60000);
        process.write(request + '\n');
        QDeadlineTimer deadline(15000);
        while (!process.canReadLine()) {
            if (thread()->isInterruptionRequested() || deadline.hasExpired()
                || process.state() == QProcess::NotRunning) {
                stop();
                return {};
            }
            process.waitForReadyRead(100);
        }
        auto response = QJsonDocument::fromJson(process.readLine()).object();
        auto svg = response["svg"].toString().toUtf8();
        if (svg.isEmpty()) return {{}, {}, response["error"].toString()};
        QDir().mkpath(root);
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(svg) != svg.size() || !file.commit()) return {};
        const auto size = QImageReader(path).size();
        if (size.isEmpty()) return {};
        return {QUrl::fromLocalFile(path), size, {}};
    }
};

class Queue : public QObject {
    Q_OBJECT
    QThread thread;
    WorkerClient *client = new WorkerClient;
    QSet<QByteArray> pending;
    QCache<QByteArray, Result> cache{256};
public:
    Queue() {
        client->moveToThread(&thread);
        connect(&thread, &QThread::finished, client, &QObject::deleteLater);
        thread.start();
    }
    ~Queue() {
        thread.requestInterruption();
        QMetaObject::invokeMethod(client, &WorkerClient::stop, Qt::BlockingQueuedConnection);
        thread.quit();
        thread.wait();
    }

    const Result *lookup(const QByteArray &key, const QByteArray &job) {
        if (auto hit = cache.object(key)) return hit;
        if (pending.contains(key)) return nullptr;
        pending.insert(key);
        QMetaObject::invokeMethod(client, [this, key, job] {
            if (thread.isInterruptionRequested()) return;
            const auto result = client->run(key, job);
            QMetaObject::invokeMethod(this, [this, key, result] {
                cache.insert(key, new Result(result));
                pending.remove(key);
                emit finished(key);
            });
        });
        return nullptr;
    }
signals:
    void finished(QByteArray key);
};
Q_APPLICATION_STATIC(Queue, queue)
}

bool RenderService::available() {
#ifdef CORVUS_RENDER_WORKER
    return !qEnvironmentVariableIsSet("CORVUS_DISABLE_RENDER")
        && QFileInfo(workerPath()).isExecutable()
        && !QStandardPaths::findExecutable("pdftocairo").isEmpty();
#else
    return false;
#endif
}

RenderService::RenderService(QObject *parent) : QObject(parent) {
    m_debounce.setSingleShot(true);
    m_refresh.setSingleShot(true);
    connect(&m_debounce, &QTimer::timeout, this, &RenderService::request);
    connect(&m_refresh, &QTimer::timeout, this, &RenderService::refresh);
}

void RenderService::theme(QColor ink, QColor accent, QColor paper) {
    if (ink == m_ink && accent == m_accent && paper == m_paper) return;
    m_ink = ink;
    m_accent = accent;
    m_paper = paper;
    if (!m_items.isEmpty()) m_debounce.start(100);
}

void RenderService::setSource(const QString &text) {
    if (m_source == text) return;
    m_source = text;
    m_debounce.stop();
    // The reader needs offsets immediately. Live waits until typing settles.
    if (!m_doc) parse();
    else if (text.isEmpty() && !m_items.isEmpty()) m_debounce.start(0);
    else if (!m_items.isEmpty() || text.contains('$') || text.contains("mermaid", Qt::CaseInsensitive))
        m_debounce.start(160);
    emit sourceChanged();
}

void RenderService::parse() {
    m_masked = m_source;
    m_items.clear();
    if (!m_source.contains('$') && !m_source.contains("mermaid", Qt::CaseInsensitive)) return;
    const auto meta = MarkdownMetadata::parse(m_source);
    auto add = [&](int start, int end, QString kind, QString text) {
        if (text.trimmed().isEmpty() || text.size() > 50000) return;
        // Keep the exact UTF-16 length so task and heading offsets survive
        // md4c. Never interpolate formula text into HTML.
        const auto marker = u'\ue100' + QString::number(m_items.size(), 36) + u'\ue102';
        if (marker.size() > end - start) return;
        m_masked.replace(start, end - start, marker.leftJustified(end - start, u'\ue101'));
        m_items.append({start, end, kind, text, marker, {}, {}, {}, {}});
    };
    static const QRegularExpression fence(R"(^ {0,3}(`{3,}|~{3,})[ \t]*mermaid[ \t]*\r?\n([\s\S]*?)\n {0,3}(`{3,}|~{3,})\s*$)",
                                           QRegularExpression::CaseInsensitiveOption);
    for (const auto &range : meta.code) {
        auto match = fence.matchView(QStringView(m_source).mid(range.start, range.length));
        if (match.hasMatch())
            add(range.start, range.start + range.length, "mermaid", match.captured(2));
    }
    static const QRegularExpression formula(
        R"((?<![\\$])(?:\$\$((?:\\.|[^$\\])+)\$\$|\$(?!\s)((?:\\.|[^$\\\n])+?)(?<!\s)\$(?!\d))(?!\$))");
    for (const auto &m : formula.globalMatch(m_source, meta.body)) {
        const int start = m.capturedStart(), end = m.capturedEnd();
        if (std::any_of(meta.code.cbegin(), meta.code.cend(), [&](const auto &r) {
                return start < r.start + r.length && end > r.start;
            })) continue;
        const bool display = m.capturedStart(1) >= 0;
        add(start, end, display ? "display" : "inline", m.captured(display ? 1 : 2).trimmed());
    }
    if (!m_doc && !m_items.isEmpty()) m_debounce.start(0);
}

void RenderService::request() {
    if (m_doc) parse();
    m_unavailable = !m_items.isEmpty() && !available();
    if (queue.exists()) disconnect(queue, nullptr, this, nullptr);
    if (!m_items.isEmpty() && !m_unavailable) {
        connect(queue, &Queue::finished, this, [this](const QByteArray &key) {
            bool matched = false;
            for (auto &item : m_items) {
                if (item.key != key) continue;
                matched = true;
                const auto *result = queue->lookup(key, {});
                item.image = result->image;
                item.size = result->size;
                item.error = result->error;
                if (item.image.isEmpty() && item.error.isEmpty()) m_unavailable = true;
            }
            if (!matched) return;
            ++m_revision;
            emit ready();
            m_refresh.start();
        });
        for (auto &item : m_items) {
            QJsonObject job{{"source", item.text}, {"kind", item.kind}, {"ink", m_ink.name()},
                            {"accent", m_accent.name()}, {"paper", m_paper.name()}, {"version", 1}};
            const auto bytes = QJsonDocument(job).toJson(QJsonDocument::Compact);
            item.key = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
            if (const auto *result = queue->lookup(item.key, bytes)) {
                item.image = result->image;
                item.size = result->size;
                item.error = result->error;
                if (item.image.isEmpty() && item.error.isEmpty()) m_unavailable = true;
            }
        }
    }
    ++m_revision;
    emit ready();
    m_refresh.start();
}

QSizeF RenderService::Snippet::scaled(int base, int width, int limit) const {
    if (size.isEmpty()) return {};
    const double scale = base / (kind == "mermaid" ? 13. : kind == "display" ? 14. : 14.5);
    const double bound = kind == "inline" ? base * 1.55 : limit;
    return QSizeF(size) * std::min({scale, double(width) / size.width(), bound / size.height()});
}

QVariantMap RenderService::expand(QVariantMap page, int base, int width, int limit, int) const {
    if (m_items.isEmpty()) return page;
    QString html = page.value("html").toString();
    for (const auto &item : m_items) {
        QString tag;
        const bool block = item.kind != "inline";
        if (item.image.isEmpty()) {
            const auto code = m_source.mid(item.start, item.end - item.start).toHtmlEscaped().replace("\n", "<br>");
            tag = "<code>" + code + "</code>";
            if (block && m_unavailable && item.error.isEmpty())
                tag += "<br><small>" + tr("Install qt6-webengine and poppler to render").toHtmlEscaped() + "</small>";
            if (!item.error.isEmpty())
                tag += "<br><span style=\"color:" + m_accent.name() + "\">" + item.error.toHtmlEscaped() + "</span>";
        } else {
            const auto size = item.scaled(base, width, limit).toSize();
            tag = QString("<img src=\"%1\" width=\"%2\" height=\"%3\" style=\"vertical-align:middle\">")
                      .arg(item.image.toString(QUrl::FullyEncoded).toHtmlEscaped()).arg(size.width()).arg(size.height());
        }
        const auto marker = item.marker.leftJustified(item.end - item.start, u'\ue101');
        if (block && html.contains("<p>" + marker + "</p>")) {
            html.replace("<p>" + marker + "</p>", "<p align=\"center\" style=\"line-height:normal\">" + tag + "</p>");
        } else html.replace(marker, block ? "<br>" + tag + "<br>" : tag);
    }
    page.insert("html", html);
    return page;
}

void RenderService::layout(QQuickTextDocument *quick, int caret, int base, int width) {
    if (!quick) return;
    if (m_doc != quick->textDocument()) {
        m_doc = quick->textDocument();
        m_formatted.clear();
        connect(m_doc->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
                this, [this] { if (!m_items.isEmpty()) m_refresh.start(); });
        connect(m_doc, &QTextDocument::contentsChanged, this, [this] {
            if (!m_items.isEmpty()) m_refresh.start();
        });
    }
    m_caret = caret;
    m_base = base;
    m_width = width;
    if (!m_items.isEmpty() || !m_formatted.isEmpty()) m_refresh.start();
}

void RenderService::refresh() {
    if (!m_doc || m_width < 1 || m_debounce.isActive()) return;
    constexpr int key = QTextFormat::UserProperty + 375;
    auto *layout = m_doc->documentLayout();
    QMap<int, QList<QTextLayout::FormatRange>> ranges;
    for (const auto &block : std::as_const(m_formatted))
        if (block.isValid()) ranges[block.position()] = {};
    m_formatted.clear();

    QFont measure = m_doc->defaultFont();
    measure.setPixelSize(100);
    const qreal lineRatio = Typography::lineRatio() * QFontMetricsF(measure).height() / 100;
    struct Overlay { const Snippet *item; QSizeF size; bool preview; bool inlineMath; QString error; };
    QList<Overlay> overlays;
    // Reserve a virtual trailing line in the layout only. Leave actual IME
    // composition alone. No block-format edits, undo commands or text changes.
    const QString spacer = QStringLiteral("\u2028\u200b");
    QSet<int> previews;
    for (const auto &item : std::as_const(m_items)) {
        auto first = m_doc->findBlock(item.start);
        auto last = m_doc->findBlock(item.end - 1);
        if (!first.isValid() || !last.isValid()) continue;
        bool inText = item.kind == "inline" || item.start != first.position()
            || item.end != last.position() + last.length() - 1;
        const bool active = m_caret >= item.start && (m_caret < item.end || (!inText && m_caret == item.end));
        const auto error = m_unavailable && !inText && item.image.isEmpty() && item.error.isEmpty()
            ? tr("Install qt6-webengine and poppler to render") : item.error;
        const bool preview = active || !error.isEmpty();
        const bool rendered = !item.image.isEmpty();
        auto size = item.scaled(m_base, m_width, preview ? m_base * 8 : m_base * 28);
        if (!error.isEmpty()) size = QSizeF(m_width, m_base * 1.6);
        if (preview && !size.isEmpty()) {
            auto *line = last.layout();
            if (previews.contains(last.position())
                || (!line->preeditAreaText().isEmpty() && line->preeditAreaText() != spacer)) continue;
            previews.insert(last.position());
            QTextCharFormat format;
            format.setProperty(key, true);
            format.setProperty(QTextFormat::FontPixelSize, qCeil((size.height() + m_base) / lineRatio));
            ranges[last.position()].append({last.length(), 1, format});
        }
        if (rendered || !error.isEmpty())
            overlays.append({&item, size, preview, inText, error});
        if (preview && rendered) continue;
        if (!rendered && item.kind == "mermaid") continue;

        for (auto block = first; block.isValid() && block.position() < item.end; block = block.next()) {
            const int from = qMax(0, item.start - block.position());
            const int to = qMin(block.length() - 1, item.end - block.position());
            if (to <= from) continue;
            QTextCharFormat format;
            format.setProperty(key, true);
            if (!rendered) {
                format.setFontFamilies({"monospace"});
                format.setBackground(QColor::fromRgbF(m_ink.redF(), m_ink.greenF(), m_ink.blueF(), .08));
            } else {
                format.setForeground(Qt::transparent);
                format.setBackground(Qt::transparent);
                format.setFontStretch(1);
                format.setProperty(QTextFormat::FontPixelSize, 1);
                if (inText) {
                    format.setFontLetterSpacingType(QFont::AbsoluteSpacing);
                    format.setFontLetterSpacing(size.width() / (to - from));
                }
            }
            ranges[block.position()].append({from, to - from, format});
            if (rendered && block == first && !inText) {
                format.setProperty(QTextFormat::FontPixelSize, qCeil((size.height() + m_base) / lineRatio));
                ranges[block.position()].append({from, 1, format});
            }
        }
    }
    // Extra layout formats reserve the rendered width and height without
    // inserting objects in the plain-text editor or modifying its undo stack.
    for (auto it = ranges.cbegin(); it != ranges.cend(); ++it) {
        auto block = m_doc->findBlock(it.key());
        if (!block.isValid()) continue;
        auto *line = block.layout();
        auto formats = line->formats();
        formats.removeIf([&](const auto &range) { return range.format.hasProperty(key); });
        formats += it.value();
        if (!it.value().isEmpty()) m_formatted.append(block);
        const bool reserved = line->preeditAreaText() == spacer;
        const bool needed = previews.contains(it.key());
        const bool changed = reserved != needed || (needed && line->preeditAreaPosition() != block.length() - 1);
        if (changed) line->setPreeditArea(needed ? block.length() - 1 : -1, needed ? spacer : QString());
        if (!changed && line->formats() == formats) continue;
        line->setFormats(formats);
        m_doc->markContentsDirty(block.position(), block.length());
    }
    QVariantList rows;
    for (const auto &overlay : std::as_const(overlays)) {
        const auto &item = *overlay.item;
        auto first = m_doc->findBlock(item.start);
        auto last = m_doc->findBlock(item.end - 1);
        auto box = layout->blockBoundingRect(first);
        auto end = layout->blockBoundingRect(last);
        QRectF image(QPointF(), overlay.size);
        if (overlay.preview) {
            auto *line = last.layout();
            if (!line->lineCount()) continue;
            if (!overlay.inlineMath) image.moveLeft((m_width - image.width()) / 2.);
            image.moveTop(end.top() + line->lineAt(line->lineCount() - 1).y() + m_base * .5);
        } else if (overlay.inlineMath) {
            const int pos = item.start - first.position();
            const auto line = first.layout()->lineForTextPosition(pos);
            if (!line.isValid()) continue;
            image.moveLeft(box.left() + line.cursorToX(pos));
            image.moveTop(box.top() + line.y() + (line.height() - image.height()) * .5);
        } else {
            box.setBottom(end.bottom());
            image.moveCenter({m_width / 2., box.center().y()});
        }
        rows << QVariantMap{{"image", item.image}, {"error", overlay.error}, {"bounds", image},
                            {"start", item.start}, {"end", item.end}, {"sourceBounds", box},
                            {"block", !overlay.inlineMath}, {"preview", overlay.preview}};
    }
    if (m_overlays != rows) {
        m_overlays.swap(rows);
        emit overlaysChanged();
    }
}

#include "renderservice.moc"
