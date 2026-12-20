#include "sysfacts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QObject>

#include <functional>

namespace ferrix
{
QString readLine(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readLine(4096)).trimmed();
}

bool rootIsEncrypted()
{
    // Find what "/" is mounted from, then walk down device-mapper layers
    // looking for a dm-crypt one.
    QFile mounts("/proc/self/mountinfo");
    if (!mounts.open(QIODevice::ReadOnly)) return false;
    QString source;
    // readAll, not atEnd(): /proc files report size 0, so QFile::atEnd() is true before anything is read
    for (const QByteArray &row : mounts.readAll().split('\n')) {
        const QStringList f = QString::fromUtf8(row).split(' ');
        if (f.size() < 10 || f.at(4) != "/") continue;
        const int dash = f.indexOf("-");
        if (dash > 0 && dash + 2 < f.size()) source = f.at(dash + 2);
    }
    if (!source.startsWith("/dev/")) return false;
    const QString dev = QFileInfo(QFileInfo(source).canonicalFilePath()).fileName();
    std::function<bool(const QString &, int)> crypt = [&](const QString &name, int depth) -> bool {
        if (depth > 6 || name.isEmpty()) return false;
        QFile uuid("/sys/class/block/" + name + "/dm/uuid");
        if (uuid.open(QIODevice::ReadOnly) && uuid.readAll().startsWith("CRYPT-")) return true;
        for (const QString &slave : QDir("/sys/class/block/" + name + "/slaves").entryList(QDir::NoDotAndDotDot | QDir::AllEntries))
            if (crypt(slave, depth + 1)) return true;
        return false;
    };
    return crypt(dev, 0);
}

int secureBootState()
{
    // The SecureBoot EFI variable: 4 bytes of attributes, then the value.
    QFile f("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c");
    if (!f.open(QIODevice::ReadOnly)) return -1;
    const QByteArray data = f.readAll();
    if (data.size() < 5) return -1;
    return data.at(4) == 1 ? 1 : 0;
}

QString tpmVersion()
{
    if (!QFileInfo::exists("/sys/class/tpm/tpm0")) return {};
    const QString major = readLine("/sys/class/tpm/tpm0/tpm_version_major");
    return major == "2" ? QStringLiteral("2.0") : (major == "1" ? QStringLiteral("1.2") : QStringLiteral("2.0"));
}

static QString osRelease(const QString &key)
{
    QFile f("/etc/os-release");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    for (const QString &line : QString::fromUtf8(f.readAll()).split('\n')) {
        if (!line.startsWith(key + "=")) continue;
        QString v = line.mid(key.size() + 1).trimmed();
        if (v.size() >= 2 && (v.startsWith('"') || v.startsWith('\''))) v = v.mid(1, v.size() - 2);
        return v;
    }
    return {};
}

QString osPrettyName()
{
    const QString n = osRelease("PRETTY_NAME");
    return n.isEmpty() ? QStringLiteral("Ferrix") : n;
}

QString osVersion() { return osRelease("VERSION_ID"); }

QString osStage() { return osRelease("FERRIX_STAGE"); }

QDate osBuilt() { return QDate::fromString(osRelease("FERRIX_BUILT"), Qt::ISODate); }

QString plural(qint64 n, const QString &one, const QString &many)
{
    return (n == 1 ? one : many).arg(QLocale().toString(n));
}

QString humanSize(qint64 bytes)
{
    if (bytes < 1000) return QObject::tr("%1 bytes").arg(bytes);
    static const char *units[] = {"kB", "MB", "GB", "TB", "PB"};
    double v = bytes;
    int u = -1;
    while (v >= 1000 && u < 4) { v /= 1000; ++u; }
    return QLocale().toString(v, 'f', v < 10 ? 1 : 0) + " " + units[u];
}
}
