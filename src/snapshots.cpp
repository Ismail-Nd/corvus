#include "snapshots.h"
#include "backend.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

namespace {
constexpr qint64 minute = 60000, hour = 60 * minute, day = 24 * hour;
QString digest(const QString &value) {
    return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256).toHex());
}
}

Snapshots::Snapshots(const QString &vault, const QString &path) {
    if (path.isEmpty())
        return;
    const QString root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!root.isEmpty())
        m_directory = root + "/snapshots/" + digest(vault) + "/" + digest(QFileInfo(path).absoluteFilePath());
}

QStringList Snapshots::ids() const {
    QStringList result;
    if (!m_directory.isEmpty()) {
        for (const auto &name : QDir(m_directory).entryList({"*.md"}, QDir::Files | QDir::NoSymLinks)) {
            const auto id = name.chopped(3);
            if (id.toLongLong() > 0 && QString::number(id.toLongLong()) == id)
                result.append(id);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
        return a.toLongLong() > b.toLongLong();
    });
    return result;
}

std::optional<QString> Snapshots::read(const QString &id) const {
    if (m_directory.isEmpty() || id.toLongLong() <= 0 || QString::number(id.toLongLong()) != id)
        return {};
    QFile file(m_directory + "/" + id + ".md");
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly))
        return {};
    const auto bytes = file.readAll();
    if (file.error() != QFile::NoError)
        return {};
    return QString::fromUtf8(bytes);
}

bool Snapshots::capture(const QString &text, bool force, qint64 now) const {
    if (m_directory.isEmpty() || !QDir().mkpath(m_directory))
        return false;
    if (now < 0)
        now = QDateTime::currentMSecsSinceEpoch();
    const auto previous = ids().value(0);
    const auto elapsed = now - previous.toLongLong();
    if (!previous.isEmpty() && !force && elapsed >= 0 && elapsed < 5 * minute)
        return false;
    if (!previous.isEmpty() && read(previous) == text)
        return false;
    while (QFileInfo::exists(m_directory + "/" + QString::number(now) + ".md"))
        ++now;
    QSaveFile file(m_directory + "/" + QString::number(now) + ".md");
    const auto data = text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(data) != data.size() || !file.commit())
        return false;
    prune(now);
    return true;
}

void Snapshots::prune(qint64 now) const {
    QSet<qint64> hours, days;
    for (const auto &id : ids()) {
        const auto stamp = id.toLongLong(), age = now - stamp;
        if (age < day)
            continue;
        auto &seen = age < 7 * day ? hours : days;
        const auto bucket = stamp / (age < 7 * day ? hour : day);
        if (age >= 90 * day || seen.contains(bucket))
            QFile::remove(m_directory + "/" + id + ".md");
        seen.insert(bucket);
    }
}

void Snapshots::moveTo(const Snapshots &target) const {
    if (m_directory == target.m_directory || target.m_directory.isEmpty() || m_directory.isEmpty())
        return;
    if (QDir().rename(m_directory, target.m_directory))
        return;
    // A previous note may already have occupied the new name.
    if (QDir().mkpath(target.m_directory)) {
        for (const auto &id : ids())
            QFile::rename(m_directory + "/" + id + ".md", target.m_directory + "/" + id + ".md");
    }
}

QVariantList Snapshots::history() const {
    QVariantList entries;
    int previous = 0;
    const auto revisions = ids();
    for (auto it = revisions.crbegin(); it != revisions.crend(); ++it) {
        const auto text = read(*it);
        if (!text)
            continue;
        const int words = Backend::countWords(*text);
        entries.prepend(QVariantMap{{"id", *it}, {"time", QDateTime::fromMSecsSinceEpoch(it->toLongLong())},
                                    {"delta", words - previous}, {"words", words}});
        previous = words;
    }
    return entries;
}

// Longest common subsequence of lines. Trim identical edges first. Bound the
// matrix to 8 MiB even for a whole novel replaced in a single edit. Beyond
// that budget show the changed middle as a single deletion and insertion.
QVariantList Snapshots::diff(const QString &before, const QString &after) {
    const auto a = before.split('\n'), b = after.split('\n');
    QVariantList rows;
    const auto add = [&](int kind, const QString &line) {
        rows.append(QVariantMap{{"kind", kind}, {"line", line}});
    };
    int start = 0, endA = a.size(), endB = b.size();
    while (start < endA && start < endB && a[start] == b[start]) {
        add(0, a[start]);
        ++start;
    }
    while (endA > start && endB > start && a[endA - 1] == b[endB - 1]) {
        --endA;
        --endB;
    }
    const qint64 cols = endB - start + 1, size = (endA - start + 1) * cols;
    int i = start, j = start;
    if (size <= 2 * 1024 * 1024) {
        QVector<int> matrix(size);
        auto length = [&](int x, int y) -> int & { return matrix[(x - start) * cols + y - start]; };
        for (int x = endA - 1; x >= start; --x)
            for (int y = endB - 1; y >= start; --y)
                length(x, y) = a[x] == b[y] ? 1 + length(x + 1, y + 1)
                                             : qMax(length(x + 1, y), length(x, y + 1));
        while (i < endA && j < endB) {
            if (a[i] == b[j]) {
                add(0, a[i++]);
                ++j;
            } else if (length(i + 1, j) >= length(i, j + 1))
                add(-1, a[i++]);
            else
                add(1, b[j++]);
        }
    }
    while (i < endA)
        add(-1, a[i++]);
    while (j < endB)
        add(1, b[j++]);
    while (i < a.size())
        add(0, a[i++]);
    return rows;
}
