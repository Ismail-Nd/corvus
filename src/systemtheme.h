#pragma once

#include <QObject>
#include <QLocalSocket>
#include <QProcess>
#include <QTimer>

class QDBusVariant;

class SystemTheme : public QObject {
    Q_OBJECT

public:
    explicit SystemTheme(QObject *parent = nullptr);

    ~SystemTheme() override;
    bool darkMode() const { return m_darkMode; }
    qreal textScale() const { return m_textScale; }

signals:
    void radiusChanged(int radius);
    void darkModeChanged(bool darkMode);
    void textScaleChanged(qreal textScale);

public slots:
    void refresh();

private slots:
    void handlePortalSettingChanged(const QString &nameSpace, const QString &key,
                                    const QDBusVariant &value);

private:
    void refreshRounding();
    int m_radius = 0;
    QString m_hyprctl;
    QProcess m_roundingProcess;
    QTimer m_roundingTimeout;
    bool m_roundingAgain = false;
    QLocalSocket m_events;
    QTimer m_reconnect;
    bool detectDarkMode() const;
    bool portalDarkMode(bool *known) const;
    bool qtDarkMode(bool *known) const;
    void setDarkMode(bool darkMode);
    qreal detectTextScale() const;
    void setTextScale(qreal textScale);

    bool m_darkMode = true;
    qreal m_textScale = 1.0;
};
