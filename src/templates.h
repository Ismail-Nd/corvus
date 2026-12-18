#pragma once

#include <QDateTime>
#include <QString>

namespace Templates {
struct Expansion {
    QString text;
    int cursor = -1;
};

QString format(const QDateTime &when, const QString &pattern);
QDate parseDate(const QString &text, const QString &pattern);
Expansion expand(const QString &source, const QString &title, const QDateTime &when);
bool contains(const QString &folder, const QString &relativePath);
QString dailySource(const QString &root, const QString &folder, QString name);
}
