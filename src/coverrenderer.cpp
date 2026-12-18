#include "coverrenderer.h"
#include "frontmatterwriter.h"
#include "markdownrenderer.h"
#include "noteslibrary.h"

#include <QCache>
#include <QClipboard>
#include <QDir>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonDocument>
#include <QMimeData>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QRegularExpression>
#include <QtConcurrent/QtConcurrentRun>
#include <QtMath>
#include <cmath>

namespace {
const QStringList keys{"cover", "cover-grain", "cover-blur", "cover-y"};

// YAML considers a space followed by # a comment. Recover hand-written,
// unquoted gradient expressions before reading or updating those lines.
QString quoteGradients(QString header) {
    static const QRegularExpression bare(
        R"((^cover:[ \t]*)(gradient\([^\r\n)'"]+\)))", QRegularExpression::MultilineOption);
    return header.replace(bare, "\\1'\\2'");
}

QVariantMap fromMetadata(const MarkdownMetadata &meta) {
    QVariantMap result;
    for (const auto &key : keys)
        if (auto property = meta.property(key))
            result.insert(key, property->value);
    return result;
}

QVariantMap indexedCover(const NoteIndex &index, const QString &path) {
    const auto it = index.notes.constFind(path);
    if (it == index.notes.cend()) return {};
    auto value = fromMetadata(it->metadata);
    const auto spec = value.value("cover").toString();
    if (spec.startsWith("gradient(") && !spec.endsWith(')'))
        value = fromMetadata(MarkdownMetadata::parse(quoteGradients(it->text.left(it->metadata.body))));
    return value;
}

QString localImage(const QString &root, const QString &path) {
    if (root.isEmpty() || path.isEmpty() || QDir::isAbsolutePath(path)) return {};
    const QDir dir(root);
    const auto base = dir.canonicalPath();
    const QFileInfo file(dir.filePath(path));
    const auto canonical = file.canonicalFilePath();
    return !base.isEmpty() && file.isFile() && NoteIndex::inside(base, canonical) ? canonical : QString();
}

struct Gradient {
    QString type;
    double angle = 0;
    QList<QColor> stops;
};

Gradient gradient(const QString &spec, QColor accent, QColor hue) {
    static const QHash<QString, QString> presets{
        {"corvus", "mesh, -8, #ffe9a7, #9984f6, #2a2250, #0c0c12"},
        {"aurora", "mesh, -22, #182456, #38d5bf, #965ce0, #152451"},
        {"dusk", "mesh, 18, #36285a, #a073b9, #e07e80, #ffd599"},
        {"paper", "mesh, -35, #cfbda5, #fff5d5, #f6e8d8, #d6b18c"},
        {"liftoff", "radial, 230, #fff4c1, #ff9666, #863e69, #202242"},
        {"nightly", "mesh, 32, #0d162c, #5949ad, #173266, #131329"},
        {"ember", "mesh, -25, #471d3a, #e64632, #a23737, #ffbb59"},
        {"glacier", "mesh, 24, #275fa2, #aaeaf0, #66b6d3, #eeeaff"},
        {"moss", "mesh, -15, #183e3d, #559175, #93ac64, #f1d993"}
    };
    QString description;
    if (spec.startsWith("preset:")) description = presets.value(spec.mid(7));
    else if (spec.startsWith("gradient(") && spec.endsWith(')')) description = spec.mid(9, spec.size() - 10);
    auto parts = description.split(',');
    if (parts.size() < 4 || parts.size() > 6) return {};
    Gradient g;
    g.type = parts.takeFirst().trimmed();
    if (g.type != "mesh" && g.type != "linear" && g.type != "radial") return {};
    bool ok = false;
    g.angle = qDegreesToRadians(std::fmod(parts.takeFirst().trimmed().toDouble(&ok), 360.0));
    if (!ok || !std::isfinite(g.angle)) return {};
    for (const auto &part : parts) {
        const auto name = part.trimmed();
        const auto color = name == "accent" ? accent : name == "hue" ? hue : QColor::fromString(name);
        if (!color.isValid()) return {};
        g.stops << color;
    }
    return g;
}

QRgb mix(QRgb a, QRgb b, double t) {
    return qRgb(qRound(qRed(a) + (qRed(b) - qRed(a)) * t),
                qRound(qGreen(a) + (qGreen(b) - qGreen(a)) * t),
                qRound(qBlue(a) + (qBlue(b) - qBlue(a)) * t));
}

void paintGradient(QImage &image, const Gradient &g, double position) {
    const double dx = std::sin(g.angle), dy = -std::cos(g.angle);
    const auto a = g.stops[0].rgb(), b = g.stops[1].rgb();
    const auto c = g.stops.value(2, g.stops[1]).rgb(), d = g.stops.value(3, g.stops[0]).rgb();
    const bool mesh = g.type == "mesh", radial = g.type == "radial";
    const auto smooth = [](double t) { t = qBound(0., t, 1.); return t*t*(3 - 2*t); };
    for (int y = 0; y < image.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
        const double v = (y + .5) / image.height() - .5 + (position - .5) * .7;
        for (int x = 0; x < image.width(); ++x) {
            const double u = (x + .5) / image.width() - .5;
            if (mesh) {
                // Warp the two axes independently so the four pools of
                // colour overlap in sweeping bands instead of a cross.
                const auto s = smooth(.5 - dy*u + dx*v + .18*std::sin(5*v + 3*u));
                const auto t = smooth(.5 + dx*u - dy*v + .25*std::sin(6*u - 2*v));
                row[x] = mix(mix(a, b, s), mix(c, d, s), t);
            } else {
                const auto t = radial ? std::hypot(u - .25*dx, v - .25*dy) * 1.42
                                      : .5 + (dx*u + dy*v) / (std::abs(dx) + std::abs(dy));
                const auto stop = qBound(0., t, 1.) * (g.stops.size() - 1);
                const int i = qMin(int(stop), int(g.stops.size()) - 2);
                row[x] = mix(g.stops[i].rgb(), g.stops[i+1].rgb(), stop - i);
            }
        }
    }
}

// Running sums with clamped edges keep each pass linear in pixel count.
void boxBlur(const QImage &input, QImage &output, int radius, bool vertical) {
    const int length = vertical ? input.height() : input.width();
    const int lines = vertical ? input.width() : input.height();
    const int stride = vertical ? input.width() : 1;
    const int count = 2 * radius + 1;
    for (int line = 0; line < lines; ++line) {
        int r = 0, g = 0, b = 0;
        const int offset = vertical ? line : line * input.width();
        const auto *in = reinterpret_cast<const QRgb *>(input.constBits()) + offset;
        auto *out = reinterpret_cast<QRgb *>(output.bits()) + offset;
        const auto add = [&](int i, int weight) {
            const auto pixel = in[qBound(0, i, length - 1) * stride];
            r += weight * qRed(pixel); g += weight * qGreen(pixel); b += weight * qBlue(pixel);
        };
        for (int i = -radius; i <= radius; ++i) add(i, 1);
        for (int i = 0; i < length; ++i) {
            out[i * stride] = qRgb((r + radius)/count, (g + radius)/count, (b + radius)/count);
            add(i - radius, -1);
            add(i + radius + 1, 1);
        }
    }
}

class Provider : public QQuickImageProvider {
public:
    Provider() : QQuickImageProvider(Image, ForceAsynchronousImageLoading) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override {
        const auto target = requested.isValid() ? requested : QSize(960, 180);
        const auto key = id + ":" + QString::number(target.width()) + "x" + QString::number(target.height());
        QMutexLocker lock(&mutex);
        if (auto cached = cache.object(key)) {
            *size = cached->size();
            return *cached;
        }
        lock.unlock();
        const auto data = QByteArray::fromBase64(id.toLatin1(), QByteArray::Base64UrlEncoding);
        const auto cover = QJsonDocument::fromJson(data).toVariant().toMap();
        auto result = CoverRenderer::render(cover, target);
        *size = result.size();
        lock.relock();
        cache.insert(key, new QImage(result), result.sizeInBytes());
        return result;
    }
private:
    QMutex mutex;
    QCache<QString, QImage> cache{32 * 1024 * 1024};
};
}

QImage CoverRenderer::render(const QVariantMap &cover, QSize size, quint32 seed) {
    if (size.isEmpty()) return {};
    if (size.width() > 4096 || size.height() > 2048) size.scale(4096, 2048, Qt::KeepAspectRatio);
    QImage image(size, QImage::Format_RGB32);
    if (image.isNull()) return {};
    const auto spec = cover.value("cover").toString();
    const auto pos = qBound(0., cover.value("cover-y", .5).toDouble(), 1.);
    const auto g = gradient(spec, QColor(cover.value("accent", "#7893de").toString()),
                            QColor::fromHsl((cover.value("hue").toInt() % 360 + 360) % 360, 165, 147));
    if (g.stops.size() >= 2) {
        paintGradient(image, g, pos);
    } else {
        image.fill(QColor("#45475e"));
        const auto path = localImage(cover.value("root").toString(), spec);
        if (!path.isEmpty()) {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const auto original = reader.size();
            if (original.isValid()) {
                auto scaled = original.scaled(size, Qt::KeepAspectRatioByExpanding);
                if (scaled.width() < original.width() && scaled.width() < 8192 && scaled.height() < 8192)
                    reader.setScaledSize(scaled);
            }
            const auto photo = reader.read();
            if (!photo.isNull()) {
                QPainter painter(&image);
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                const auto scaled = QSizeF(photo.size()).scaled(size, Qt::KeepAspectRatioByExpanding);
                painter.drawImage(QRectF((size.width()-scaled.width())/2, (size.height()-scaled.height())*pos,
                                         scaled.width(), scaled.height()), photo);
            }
        }
    }
    const int blur = qBound(0, qRound(cover.value("cover-blur").toDouble()), 40);
    if (blur) {
        QImage temp(size, image.format());
        for (int pass = 0; pass < 3; ++pass) {
            boxBlur(image, temp, blur, false);
            boxBlur(temp, image, blur, true);
        }
    }
    const double grain = qBound(0., cover.value("cover-grain").toDouble(), 1.);
    if (grain) {
        const auto noise = [&]() { seed = 1664525u * seed + 1013904223u; return int(seed >> 24); };
        for (int y = 0; y < image.height(); ++y) {
            auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                const int n = qRound((noise() + noise() - 255) * grain * .30);
                const auto pixel = row[x];
                row[x] = qRgb(qBound(0, qRed(pixel)+n, 255), qBound(0, qGreen(pixel)+n, 255),
                              qBound(0, qBlue(pixel)+n, 255));
            }
        }
    }
    const int radius = cover.value("radius").toInt();
    if (!radius) return image;
    QImage rounded(size, QImage::Format_ARGB32_Premultiplied);
    rounded.fill(Qt::transparent);
    QPainter painter(&rounded);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath mask;
    if (radius < 0) mask.addEllipse(QRectF(image.rect()));
    else {
        mask.addRoundedRect(QRectF(image.rect()), radius, radius);
        if (!cover.value("roundBottom").toBool())
            mask.addRect(0, radius, size.width(), size.height() - radius);
        mask.setFillRule(Qt::WindingFill);
    }
    painter.setClipPath(mask);
    painter.drawImage(0, 0, image);
    return rounded;
}

void CoverRenderer::registerTypes() {
    qmlRegisterSingletonType<CoverRenderer>("Corvus.Editor", 1, 0, "Covers",
        [](QQmlEngine *engine, QJSEngine *) -> QObject * {
            engine->addImageProvider("covers", new Provider);
            return new CoverRenderer;
        });
    qmlRegisterType<NoteConnections>("Corvus.Editor", 1, 0, "NoteConnections");
}

QString CoverRenderer::source(QVariantMap cover, const QString &root, QColor accent, int hueDegrees, int radius) const {
    const auto spec = cover.value("cover").toString();
    if (spec.isEmpty()) return {};
    if (!spec.startsWith("gradient(") && !spec.startsWith("preset:")) cover["root"] = root;
    if (spec.contains("accent")) cover["accent"] = accent.name();
    if (spec.contains("hue")) cover["hue"] = hueDegrees;
    cover["radius"] = radius;
    const auto json = QJsonDocument::fromVariant(cover).toJson(QJsonDocument::Compact);
    return "image://covers/" + QString::fromLatin1(json.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString CoverRenderer::swatchUrl(const NoteIndex &index, const QString &path, QColor accent, int hueDegrees) {
    return CoverRenderer().source(indexedCover(index, path), index.root, accent, hueDegrees, -1);
}

QString CoverRenderer::swatch(QObject *library, const QString &path, QColor accent, int hueDegrees) const {
    const auto *notes = qobject_cast<NotesLibrary *>(library);
    return notes ? swatchUrl(notes->index(), path, accent, hueDegrees) : QString();
}

QVariantMap CoverRenderer::indexed(QObject *library, const QUrl &url) const {
    const auto *notes = qobject_cast<NotesLibrary *>(library);
    return notes ? indexedCover(notes->index(), url.toLocalFile()) : QVariantMap();
}

QVariantMap CoverRenderer::parse(const QString &header) const {
    return fromMetadata(MarkdownMetadata::parse(quoteGradients(header)));
}

QVariantMap CoverRenderer::change(const QString &header, const QVariantMap &cover) const {
    // Accumulate proposals in memory. Only the resulting prefix replacement
    // reaches the document, preserving unrelated YAML and making one undo.
    FrontmatterWriter writer;
    auto updated = quoteGradients(header);
    const auto meta = MarkdownMetadata::parse(updated);
    const bool remove = cover.value("cover").toString().isEmpty();
    for (const auto &key : keys) {
        const auto prop = meta.property(key);
        if (!prop && (remove || !cover.contains(key))) continue;
        if (!remove && !cover.contains(key)) continue;
        const auto edit = writer.change(updated, prop ? prop->key : QString(), remove ? QString() : key,
                                        key == "cover" ? "text" : "number", cover.value(key));
        if (edit.contains("error")) return edit;
        const auto start = edit.value("start").toInt();
        updated.replace(start, edit.value("end").toInt() - start, edit.value("replacement").toString());
    }
    if (remove && (updated == "---\n---\n" || updated == "---\r\n---\r\n")) updated.clear();
    return {{"start", 0}, {"end", header.size()}, {"replacement", updated}};
}

QUrl CoverRenderer::folderUrl(const QString &root) const {
    return QUrl::fromLocalFile(root);
}

QString CoverRenderer::importImage(const QString &root, const QString &folder, const QUrl &file) const {
    MarkdownRenderer attachments;
    QString embed;
    if (file.isEmpty()) {
        const auto *mime = QGuiApplication::clipboard()->mimeData();
        if (!mime || !mime->hasImage()) return {};
        embed = attachments.pasteImage(root, folder);
    } else {
        const QDir dir(root);
        const auto path = localImage(root, dir.relativeFilePath(file.toLocalFile()));
        if (path.isEmpty()) return {};
        embed = attachments.dropImage(root, folder, QUrl::fromLocalFile(path));
    }
    if (embed.isEmpty()) return {};
    return QDir::cleanPath(QDir(folder).filePath(embed.mid(3, embed.size() - 5)));
}

void NoteConnections::refresh(QObject *library, const QUrl &url) {
    const int revision = ++m_revision;
    const auto path = url.toLocalFile();
    if (m_path != path) {
        m_path = path;
        m_rows.clear();
        emit rowsChanged();
    }
    const auto *notes = qobject_cast<NotesLibrary *>(library);
    if (!notes || path.isEmpty()) return;
    auto *watcher = new QFutureWatcher<QVariantList>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, revision] {
        watcher->deleteLater();
        if (revision != m_revision) return;
        m_rows = watcher->result();
        emit rowsChanged();
    });
    watcher->setFuture(QtConcurrent::run([index = notes->index(), path] {
        QVariantList rows;
        const auto append = [&](const NoteIndex::Rows &matches, const QString &kind) {
            for (const auto &hit : matches) {
                const auto target = hit.value("path").toString();
                const auto note = index.notes.constFind(target);
                if (target == path || note == index.notes.cend()) continue;
                int position = hit.value("matches").toList().value(0).toMap().value("position").toInt();
                const auto anchor = hit.value("anchor").toString();
                if (!anchor.isEmpty())
                    position = index.resolveAnchor("#" + anchor, target).value("position").toInt();
                rows.append(QVariantMap{{"kind", kind}, {"path", target}, {"url", hit.value("url")},
                                        {"title", note->title}, {"folder", note->folder}, {"position", position}});
            }
        };
        append(index.inbound(path), "linked");
        append(index.mentions(path), "mention");
        append(index.outgoing(path), "out");
        return rows;
    }));
}
