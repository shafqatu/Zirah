#pragma once
// The name of the account's empty Windows drive, the one every Windows app's C: drive
// sits on (src/windows/CONTRACT.md, bases/): the runtime's version, as its package says
// it ("11.16-0zirah6").
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QString>

/** "" when this copy of Zirah has no runtime. */
inline QString windowsDriveName()
{
    if (!QFileInfo(QStringLiteral("/usr/lib/zirah/windows/bin/wine")).isExecutable()) return {};
    QFile f(QStringLiteral("/usr/lib/zirah/windows/VERSION"));
    if (f.open(QIODevice::ReadOnly)) {
        const QString v = QString::fromUtf8(f.read(200)).trimmed();
        static const QRegularExpression plain(QStringLiteral("^[0-9][0-9A-Za-z.+~-]{0,30}$"));
#if defined(__x86_64__)
        // The empty drives made before Zirah 0.9.3 miss their 32-bit half (the walls
        // stopped what makes it, src/windows/wall.cpp's seccompFilter): "+2" has them
        // made again, and each app moves onto the new one at its next start
        if (plain.match(v).hasMatch()) return v + QStringLiteral("+2");
#else
        if (plain.match(v).hasMatch()) return v;
#endif
    }
    return QStringLiteral("0");
}
