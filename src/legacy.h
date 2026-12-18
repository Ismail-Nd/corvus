#pragma once

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

// Corvus grew out of Omawrite. The first time it runs, it copies what
// Omawrite kept (settings, history, snapshots, a vault's own folder) so
// nothing is lost; the old copies are left where they were.
namespace Legacy {

inline void copyTree(const QString &from, const QString &to)
{
    if (!QFileInfo(from).isDir() || QFileInfo::exists(to))
        return;
    QDir().mkpath(to);
    QDirIterator it(from, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QString target = to + QLatin1Char('/') + QDir(from).relativeFilePath(it.filePath());
        if (it.fileInfo().isDir())
            QDir().mkpath(target);
        else
            QFile::copy(it.filePath(), target);
    }
}

// Call after the organization and application names are set.
inline void migrateUserData()
{
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QString newConfig = config + QStringLiteral("/Corvus/corvus.conf");
    const QString oldConfig = config + QStringLiteral("/Omacom/omawrite.conf");
    if (!QFileInfo::exists(newConfig) && QFileInfo::exists(oldConfig)) {
        QDir().mkpath(QFileInfo(newConfig).path());
        QFile::copy(oldConfig, newConfig);
    }
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    copyTree(data + QStringLiteral("/Omacom/omawrite"), data + QStringLiteral("/Corvus/corvus"));
}

// A vault's own folder: .corvus, carried over from .omawrite once.
inline QString vaultDir(const QString &root)
{
    if (root.isEmpty())
        return QString();
    const QString dir = QDir(root).filePath(QStringLiteral(".corvus"));
    copyTree(QDir(root).filePath(QStringLiteral(".omawrite")), dir);
    return dir;
}

}
