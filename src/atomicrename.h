#pragma once

#include <QFile>
#ifdef Q_OS_LINUX
#include <cstdio>
#include <fcntl.h>
#endif

// A check followed by rename(2) leaves a race when two windows choose the
// same name. On Linux ask the filesystem to enforce both in one operation.
inline bool renameWithoutReplacing(const QString &from, const QString &to) {
#ifdef Q_OS_LINUX
    return ::renameat2(AT_FDCWD, QFile::encodeName(from).constData(),
                       AT_FDCWD, QFile::encodeName(to).constData(), RENAME_NOREPLACE) == 0;
#else
    return QFile::rename(from, to);
#endif
}
