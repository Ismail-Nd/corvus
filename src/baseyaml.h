#pragma once

#include <QString>
#include <QVariant>

// Reads the YAML a .base file is written in: block maps and lists, flow
// [lists] and {maps}, plain and quoted scalars, and comments. Scalars stay
// strings except true/false, null and numbers. Anchors, tags and block
// scalars (| and >) are outside it: a line it cannot read sets `error`.
namespace BaseYaml {
QVariant parse(const QString &text, QString *error = nullptr);
// Writes a value back in block style. Comments are not kept; keys follow the
// order a base is usually written in (type, name, filters, ..., views).
QString write(const QVariant &value);
}
