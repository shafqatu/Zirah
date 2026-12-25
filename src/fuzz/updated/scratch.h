// A folder for a fuzz-updated-* program's files, in memory when it can be
// (/dev/shm): NAME-<pid>. A run that stops at a fault, or under libFuzzer,
// which leaves without the program's own cleaning up, leaves its folder
// behind; the next one removes those whose program is gone.
#pragma once

#include <QDir>
#include <QString>

#include <cerrno>
#include <csignal>
#include <unistd.h>

namespace fuzzscratch {

inline QString make(const QString &name)
{
    const QString base = QDir(QStringLiteral("/dev/shm")).exists() ? QStringLiteral("/dev/shm") : QDir::tempPath();
    for (const QString &d : QDir(base).entryList({name + QStringLiteral("-*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const int pid = d.mid(name.size() + 1).toInt(&ok);
        if (ok && pid > 0 && ::kill(pid, 0) != 0 && errno == ESRCH) QDir(base + QLatin1Char('/') + d).removeRecursively();
    }
    const QString dir = base + QLatin1Char('/') + name + QLatin1Char('-') + QString::number(::getpid());
    QDir(dir).removeRecursively();
    return QDir().mkpath(dir) ? dir : QString();
}

}   // namespace fuzzscratch
