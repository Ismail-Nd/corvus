#pragma once
#include <QString>
#include <QVariantList>
#include <optional>

// A note's immutable revisions live outside the vault. History IDs are decimal
// milliseconds since epoch, never caller-provided file names.
class Snapshots {
public:
    Snapshots(const QString &vault, const QString &path);
    bool capture(const QString &text, bool force = false, qint64 now = -1) const;
    void prune(qint64 now) const;
    void moveTo(const Snapshots &target) const;
    std::optional<QString> read(const QString &id) const;
    QVariantList history() const;
    static QVariantList diff(const QString &before, const QString &after);

private:
    QStringList ids() const;
    QString m_directory;
};
