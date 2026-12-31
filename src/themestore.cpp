#include "themestore.h"
#include "markdownhighlighter.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QImage>
#include <QRandomGenerator>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QSaveFile>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QTextDocument>

namespace {
void registerThemeStore() {
    qmlRegisterType<ThemeStore>("Corvus.Editor", 1, 0, "ThemeStore");
}
Q_COREAPP_STARTUP_FUNCTION(registerThemeStore)

const QString settingsKey = QStringLiteral("appearance");
const QStringList styles{"classic", "nightly", "daylight", "aurora", "liftoff"};
const QStringList modes{"system", "dark", "light"};

QString mix(const QColor &base, const QColor &ink, double strength) {
    return QColor::fromRgbF(base.redF() + (ink.redF() - base.redF()) * strength,
                            base.greenF() + (ink.greenF() - base.greenF()) * strength,
                            base.blueF() + (ink.blueF() - base.blueF()) * strength).name();
}

QVariantMap builtIn(const QString &name, bool dark) {
    static QHash<QString, QJsonObject> pairs;
    if (!pairs.contains(name)) {
        QFile file(":/themes/" + name + ".json");
        if (!file.open(QIODevice::ReadOnly)) return {};
        pairs.insert(name, QJsonDocument::fromJson(file.readAll()).object());
    }
    return pairs.value(name).value(dark ? "dark" : "light").toObject().toVariantMap();
}
}

namespace {
bool exportIcon = false;

// Keep the launcher and window icon in the colours of the theme in use.
// Each window holds a ThemeStore, so only write when the picture changes.
// Launchers cache icons by path, so each colouring also gets a file of its
// own and a user's local launcher entry is pointed at it.
void exportDesktopIcon(const QByteArray &svg) {
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString dir = data + "/icons/hicolor/scalable/apps";
    const QString path = dir + "/corvus.svg";
    const QString name = "corvus-" + QCryptographicHash::hash(svg, QCryptographicHash::Sha1).toHex().left(10) + ".svg";
    const QString themed = dir + "/" + name;
    auto write = [&svg](const QString &target) {
        QFile current(target);
        if (current.open(QIODevice::ReadOnly) && current.readAll() == svg) return true;
        current.close();
        QSaveFile file(target);
        return file.open(QIODevice::WriteOnly) && file.write(svg) == svg.size() && file.commit();
    };
    QDir().mkpath(dir);
    if (!write(path) || !write(themed)) return;
    QGuiApplication::setWindowIcon(QIcon(path));

    // Only a local entry whose icon already lives beside ours is ours to edit.
    QFile entry(data + "/applications/corvus.desktop");
    if (!entry.open(QIODevice::ReadOnly)) return;
    QList<QByteArray> lines = entry.readAll().split('\n');
    entry.close();
    bool changed = false;
    for (auto &line : lines) {
        if (!line.startsWith("Icon=" + (dir + "/corvus").toUtf8()) || line == "Icon=" + themed.toUtf8()) continue;
        line = "Icon=" + themed.toUtf8();
        changed = true;
    }
    if (changed) {
        QSaveFile file(entry.fileName());
        if (!file.open(QIODevice::WriteOnly)) return;
        file.write(lines.join('\n'));
        if (!file.commit()) return;
    }
    for (const auto &old : QDir(dir).entryList({"corvus-*.svg"}, QDir::Files))
        if (old != name) QFile::remove(dir + "/" + old);
}
} // namespace

void ThemeStore::setExportsDesktopIcon(bool on) { exportIcon = on; }

QByteArray ThemeStore::iconSvg(const QVariantMap &colors, bool dark) {
    static const QByteArray art = [] {
        QFile file(":/icons/corvus-template.svg");
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }();
    const QColor page(colors.value("background").toString());
    const QColor ink(colors.value("foreground").toString());
    const QColor accent(colors.value("accent").toString());
    if (!page.isValid() || !ink.isValid() || !accent.isValid()) return art;
    // On a dark tile the scroll takes the accent and its seal the tile; on a
    // light one the scroll is near-white paper sealed in the accent.
    const QString paper = dark ? accent.name() : mix(page, Qt::white, .82);
    const QString seal = dark ? page.name() : accent.name();
    // Swap through markers so a new colour never matches a later token.
    const std::pair<const char *, QString> roles[] = {
        {"#ffd400", page.name()}, {"#0c0b09", ink.name()}, {"#fffaf0", paper}, {"#e8711a", seal}};
    QByteArray svg = art;
    for (int i = 0; i < 4; ++i) svg.replace(roles[i].first, "@role" + QByteArray::number(i) + "@");
    for (int i = 0; i < 4; ++i) svg.replace("@role" + QByteArray::number(i) + "@", roles[i].second.toLatin1());
    return svg;
}

QUrl ThemeStore::icon() const {
    return QUrl::fromEncoded("data:image/svg+xml;base64," + iconSvg(m_colors, dark()).toBase64());
}

ThemeStore::ThemeStore(QObject *parent) : QObject(parent) {
    setObjectName("appearance");
}

void ThemeStore::setSource(Backend *source) {
    if (m_source == source) return;
    if (m_source) disconnect(m_source, nullptr, this, nullptr);
    m_source = source;
    m_values.clear();
    if (source) {
        const auto saved = QJsonDocument::fromJson(source->uiState(settingsKey, "{}").toByteArray()).object();
        for (auto it = saved.begin(); it != saved.end(); ++it) {
            const auto value = normalized(it.key(), it.value().toVariant());
            if (value.isValid()) m_values.insert(it.key(), value);
        }
        connect(source, &Backend::themeColorsChanged, this, &ThemeStore::refresh);
        connect(source, &Backend::darkModeChanged, this, &ThemeStore::refresh);
        refresh();
    }
    emit sourceChanged();
}

QStringList ThemeStore::presets() const {
    return {"system", "corvus", "ink", "paper", "dusk", "moss", "ember", "glacier", "graphite", "bloom", "saffron"};
}

QVariant ThemeStore::normalized(const QString &key, const QVariant &value) const {
    const auto name = value.toString();
    if (key == "preset" && presets().contains(name)) return name;
    if (key == "mode" && modes.contains(name)) return name;
    if (key == "sidebarStyle" && styles.contains(name)) return name;
    if (key == "grain" || key == "contrast" || key == "reduceMotion") return value.toBool();
    bool ok;
    const int n = value.toInt(&ok);
    if (!ok) return {};
    if (key == "texture") return qBound(0, n, 2);
    if (key == "swatch") return qBound(0, n, 6);
    if (key == "interfaceSize") return qBound(85, n, 140);
    if (key == "iconSize") return qBound(100, n, 140);
    if (key == "hue") return qBound(0, n, 360);
    if (key == "transparency" || key == "saturation") return qBound(0, n, 100);
    if (key == "darkLightness") return qBound(0, n, 22);
    if (key == "lightLightness") return qBound(80, n, 100);
    return {};
}

void ThemeStore::set(const QString &key, const QVariant &value) {
    const auto name = key == "lightness" ? (dark() ? "darkLightness" : "lightLightness") : key;
    const auto clean = normalized(name, value);
    if (!clean.isValid() || m_values.value(name) == clean) return;
    if (name == "preset") {
        // Start a new preset at its original tint. Keep independent chrome
        // settings, accent overrides and the user's preferred mode.
        for (auto k : {"hue", "saturation", "darkLightness", "lightLightness"}) m_values.remove(k);
    }
    m_values.insert(name, clean);
    save();
}

void ThemeStore::restoreDefaults() {
    m_values.clear();
    save();
}

void ThemeStore::save() {
    if (m_source)
        m_source->setUiState(settingsKey, QString::fromUtf8(
            QJsonDocument::fromVariant(m_values).toJson(QJsonDocument::Compact)));
    refresh();
}

bool ThemeStore::dark() const {
    if (preset() == "system" || mode() == "system") return !m_source || m_source->darkMode();
    return mode() == "dark";
}

int ThemeStore::hue() const {
    return m_values.value("hue", m_background.hslHue() < 0 ? 220 : m_background.hslHue()).toInt();
}

int ThemeStore::saturation() const {
    return m_values.value("saturation", qRound(m_background.hslSaturationF() * 100)).toInt();
}

int ThemeStore::lightness() const {
    return m_values.value(dark() ? "darkLightness" : "lightLightness",
                          qRound(m_background.lightnessF() * 100)).toInt();
}

QStringList ThemeStore::accents() const {
    // Light papers need deeper inks for the very same swatches.
    if (dark()) return {m_themeAccent, "#74b6ff", "#bf9bfe", "#f68ec3", "#ff8279", "#ffc064", "#59d6ac"};
    return {m_themeAccent, "#195fc2", "#7434c0", "#b22771", "#b83232", "#955600", "#007557"};
}

void ThemeStore::refresh() {
    if (!m_source) return;
    auto next = preset() == "system" ? QVariantMap{} : builtIn(preset(), dark());
    if (next.isEmpty()) {
        next = m_source->themeColors();
        next["background"] = m_source->themeBackground();
        next["foreground"] = m_source->themeForeground();
        next["accent"] = m_source->themeAccent();
        next["selection"] = m_source->themeSelection();
        next["selection_foreground"] = m_source->themeSelectionForeground();
        next["code"] = m_source->themeCodeBackground();
    }
    m_background = QColor(next.value("background").toString());
    m_themeAccent = next.value("accent").toString();
    const bool tinted = m_values.contains("hue") || m_values.contains("saturation")
                        || m_values.contains(dark() ? "darkLightness" : "lightLightness");
    if (tinted)
        next["background"] = QColor::fromHslF(hue() / 360., saturation() / 100., lightness() / 100.).name();
    const QColor page(next.value("background").toString());
    const QColor ink(next.value("foreground").toString());
    if (tinted || !next.contains("code")) next["code"] = mix(page, ink, 0.06);
    if (swatch()) {
        next["accent"] = accents().at(swatch());
        next["selection"] = mix(page, QColor(next.value("accent").toString()), dark() ? .30 : .21);
    }
    if (swatch() || preset() != "system") next["selection_foreground"] = ink.name();
    const bool differs = next != m_colors;
    m_colors = next;
    emit changed();
    if (differs) {
        emit colorsChanged();
        if (exportIcon) exportDesktopIcon(iconSvg(m_colors, dark()));
    }
}

// Each tab has its own highlighter. A desktop reload also reinitializes it,
// even while this window is showing a built-in theme.
void ThemeStore::attach(Backend *document, QObject *quickDocument) {
    auto *quick = qobject_cast<QQuickTextDocument *>(quickDocument);
    if (!document || !quick || !quick->textDocument()) return;
    auto *highlighter = quick->textDocument()->findChild<MarkdownHighlighter *>();
    if (!highlighter) return;
    auto apply = [this, highlighter] {
        highlighter->setTheme(dark(), m_colors.value("background").toString(),
                              m_colors.value("foreground").toString(), m_colors.value("accent").toString(),
                              m_colors.value("code").toString(), preset() == "bloom");
    };
    connect(this, &ThemeStore::colorsChanged, highlighter, apply);
    connect(document, &Backend::themeColorsChanged, highlighter, [guard = QPointer(this), apply] {
        if (guard) apply();
    });
    apply();
}

// A single stationary tile, repeated by the scene graph. No frame callback
// or window-sized noise buffer when resizing.
QUrl ThemeStore::grainTile() const {
    QRandomGenerator noise(4127);
    QImage image(128, 128, QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const int value = noise.bounded(2) * 255;
            row[x] = qRgba(value, value, value, noise.bounded(16));
        }
    }
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    image.save(&bytes, "PNG");
    return QUrl::fromEncoded("data:image/png;base64," + bytes.data().toBase64());
}
