// The running Zirah's version: IMAGE_VERSION in /usr/lib/os-release (a
// sealed Zirah's version, like 0.22.1), or an empty string.
//
// Read at run time, never compiled in: a program with the version compiled
// into it differs in every version even when nothing else in it changed, and
// every update downloads it again (reproducible builds, docs/design.md
// "Smaller updates").
#pragma once

#include <QByteArray>
#include <QFile>
#include <QRegularExpression>
#include <QString>

inline QString zirahImageVersion()
{
    static const QString version = [] {
        QFile f(QStringLiteral("/usr/lib/os-release"));
        if (!f.open(QIODevice::ReadOnly)) return QString();
        for (const QByteArray &line : f.readAll().split('\n')) {
            if (!line.startsWith("IMAGE_VERSION=")) continue;
            const QString v = QString::fromUtf8(line.mid(14)).remove(u'"').remove(u'\'').trimmed();
            static const QRegularExpression plain(QStringLiteral("^[0-9A-Za-z.~+-]{1,24}$"));
            return plain.match(v).hasMatch() ? v : QString();
        }
        return QString();
    }();
    return version;
}
