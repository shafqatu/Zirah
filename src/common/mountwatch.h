#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Told by the kernel when a drive is mounted or goes, instead of looking
// every few seconds: poll() on /proc/self/mountinfo wakes with POLLPRI at
// each change of the mount table. Returns nullptr where that can't be
// watched (then look now and then).
#include <QFile>
#include <QObject>
#include <QSocketNotifier>

#include <fcntl.h>
#include <unistd.h>

#include <functional>

namespace zirah
{
inline QSocketNotifier *watchMounts(QObject *parent, const std::function<void()> &changed)
{
    const int fd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return nullptr;
    auto *n = new QSocketNotifier(fd, QSocketNotifier::Exception, parent);
    QObject::connect(n, &QSocketNotifier::activated, parent, [changed] { changed(); });
    QObject::connect(n, &QObject::destroyed, [fd] { ::close(fd); });
    return n;
}
}
