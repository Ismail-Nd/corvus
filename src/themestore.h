#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QVariantMap>

#include "backend.h"

// One per window. Backend keeps watching the desktop even while an override
// is in use, so returning to System always picks up the latest colors.
class ThemeStore : public QObject {
    Q_OBJECT
    Q_PROPERTY(Backend *source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QStringList presets READ presets CONSTANT)
    Q_PROPERTY(QString preset READ preset NOTIFY changed)
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(QString sidebarStyle READ sidebarStyle NOTIFY changed)
    Q_PROPERTY(int interfaceSize READ interfaceSize NOTIFY changed)
    Q_PROPERTY(int transparency READ transparency NOTIFY changed)
    Q_PROPERTY(int iconSize READ iconSize NOTIFY changed)
    Q_PROPERTY(bool contrast READ contrast NOTIFY changed)
    Q_PROPERTY(bool reduceMotion READ reduceMotion NOTIFY changed)
    Q_PROPERTY(int texture READ texture NOTIFY changed)
    Q_PROPERTY(bool grain READ grain NOTIFY changed)
    Q_PROPERTY(int hue READ hue NOTIFY changed)
    Q_PROPERTY(int saturation READ saturation NOTIFY changed)
    Q_PROPERTY(int lightness READ lightness NOTIFY changed)
    Q_PROPERTY(int swatch READ swatch NOTIFY changed)
    Q_PROPERTY(QStringList accents READ accents NOTIFY changed)
    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY colorsChanged)
    // The Corvus icon in this theme's colours, as an SVG data URL.
    Q_PROPERTY(QUrl icon READ icon NOTIFY colorsChanged)

public:
    explicit ThemeStore(QObject *parent = nullptr);
    Backend *source() const { return m_source; }
    void setSource(Backend *source);
    QStringList presets() const;
    QString preset() const { return m_values.value("preset", "system").toString(); }
    QString mode() const { return m_values.value("mode", "system").toString(); }
    QString sidebarStyle() const { return m_values.value("sidebarStyle", "classic").toString(); }
    int interfaceSize() const { return m_values.value("interfaceSize", 100).toInt(); }
    int transparency() const { return m_values.value("transparency").toInt(); }
    int iconSize() const { return m_values.value("iconSize", 100).toInt(); }
    bool contrast() const { return m_values.value("contrast").toBool(); }
    bool reduceMotion() const { return m_values.value("reduceMotion").toBool(); }
    int texture() const { return m_values.value("texture", 1).toInt(); }
    bool grain() const { return m_values.value("grain").toBool(); }
    int swatch() const { return m_values.value("swatch").toInt(); }
    int hue() const;
    int saturation() const;
    int lightness() const;
    QStringList accents() const;
    bool dark() const;
    QVariantMap colors() const { return m_colors; }
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE void restoreDefaults();
    Q_INVOKABLE QUrl grainTile() const;
    QUrl icon() const;
    // The icon's SVG for a set of theme colours: tile, crow, paper and seal
    // take the background, foreground, a paper tone and the accent.
    static QByteArray iconSvg(const QVariantMap &colors, bool dark);
    // Only the real app writes the themed icon where the desktop finds it.
    static void setExportsDesktopIcon(bool on);
    Q_INVOKABLE void attach(Backend *document, QObject *quickDocument);

signals:
    void sourceChanged();
    void changed();
    void colorsChanged();

private:
    void refresh();
    void save();
    QVariant normalized(const QString &key, const QVariant &value) const;
    QPointer<Backend> m_source;
    QVariantMap m_values;
    QVariantMap m_colors;
    QColor m_background;
    QString m_themeAccent;
};
