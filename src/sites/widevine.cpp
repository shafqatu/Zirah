#include "widevine.h"

#include "net.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QXmlStreamReader>

#include <archive.h>
#include <archive_entry.h>

#include <cstdio>
#include <unistd.h>

namespace zirah::sites::widevine
{
namespace
{
constexpr qint64 kMaxDownload = 64 * 1024 * 1024;
constexpr qint64 kMaxFile = 64 * 1024 * 1024;

QString chip()
{
    // Tests only: fetch another chip's module, to check the download, the
    // checksum and the unpacking on a computer that gets none of its own
    const QByteArray test = qgetenv("ZIRAH_SITES_TEST_CHIP");
    if (test == "x86_64" || test == "aarch64") return QString::fromLatin1(test);
    const QString cpu = QSysInfo::currentCpuArchitecture();
    if (cpu == QLatin1String("x86_64")) return QStringLiteral("x86_64");
    if (cpu == QLatin1String("arm64")) return QStringLiteral("aarch64");
    return cpu;
}

QString cacheFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/widevine.json");
}

void remember(bool offered, const QString &version)
{
    QDir().mkpath(QFileInfo(cacheFile()).absolutePath());
    QFile f(cacheFile());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("checked"), QDateTime::currentSecsSinceEpoch()},
                                      {QStringLiteral("chip"), chip()},
                                      {QStringLiteral("offered"), offered},
                                      {QStringLiteral("version"), version}}).toJson(QJsonDocument::Compact));
}

// Firefox's update-service address for GMP plugins, filled in as Firefox does
QString serviceUrl()
{
    const QSettings ini(QStringLiteral("/usr/lib/firefox-esr/application.ini"), QSettings::IniFormat);
    const QString version = ini.value(QStringLiteral("App/Version")).toString();
    const QString build = ini.value(QStringLiteral("App/BuildID")).toString();
    return QStringLiteral("https://aus5.mozilla.org/update/3/GMP/%1/%2/Linux_%3-gcc3/en-US/release/Linux/default/default/update.xml")
        .arg(version.isEmpty() ? QStringLiteral("153.0") : version, build.isEmpty() ? QStringLiteral("20260101000000") : build, chip());
}

// A CRX3 file is a small header ("Cr24", version 3, header length) in front of a zip
QByteArray zipOfCrx(const QByteArray &crx)
{
    if (crx.size() < 12 || !crx.startsWith("Cr24")) return {};
    auto le32 = [&crx](int at) { return quint32(quint8(crx[at])) | quint32(quint8(crx[at + 1])) << 8 | quint32(quint8(crx[at + 2])) << 16 | quint32(quint8(crx[at + 3])) << 24; };
    if (le32(4) != 3) return {};
    const qint64 start = 12 + qint64(le32(8));
    if (start >= crx.size()) return {};
    return crx.mid(start);
}

QString platformDir()
{
    return chip() == QLatin1String("aarch64") ? QStringLiteral("_platform_specific/linux_arm64/") : QStringLiteral("_platform_specific/linux_x64/");
}
}

QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/widevine/gmp-widevinecdm");
}

QString installedVersion()
{
    const QFileInfo link(folder() + QStringLiteral("/system-installed"));
    if (!link.isSymLink()) return {};
    const QString target = QFileInfo(link.symLinkTarget()).fileName();
    if (!QFileInfo::exists(folder() + QLatin1Char('/') + target + QStringLiteral("/libwidevinecdm.so"))) return {};
    return target;
}

QString gmpPath()
{
    return installedVersion().isEmpty() ? QString() : folder() + QStringLiteral("/system-installed");
}

bool knownAvailable(bool *known)
{
    QFile f(cacheFile());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (o.value(QLatin1String("chip")).toString() == chip()
            && QDateTime::currentSecsSinceEpoch() - qint64(o.value(QLatin1String("checked")).toDouble()) < 24 * 3600) {
            *known = true;
            return o.value(QLatin1String("offered")).toBool();
        }
    }
    *known = false;
    // Until the service has been asked: Firefox uses Widevine on Linux only on x86-64
    return chip() == QLatin1String("x86_64");
}

Offer ask()
{
    Offer o;
    const Fetched f = fetch(QUrl(serviceUrl()), 256 * 1024, 20000);
    if (!f.error.isEmpty()) {
        o.error = f.error;
        return o;
    }
    QXmlStreamReader xml(f.body);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("addon")) continue;
        const auto a = xml.attributes();
        if (a.value(QLatin1String("id")) != QLatin1String("gmp-widevinecdm")) continue;
        o.url = a.value(QLatin1String("URL")).toString();
        o.version = a.value(QLatin1String("version")).toString();
        o.size = a.value(QLatin1String("size")).toLongLong();
        if (a.value(QLatin1String("hashFunction")) == QLatin1String("sha512")) o.sha512 = a.value(QLatin1String("hashValue")).toString().toLower();
        o.offered = QUrl(o.url).scheme() == QLatin1String("https") && o.sha512.size() == 128 && o.size > 0 && o.size <= kMaxDownload
            && !o.version.isEmpty() && !o.version.contains(QLatin1Char('/')) && !o.version.startsWith(QLatin1Char('.'));
        break;
    }
    if (xml.hasError() && !o.offered) o.error = xml.errorString();
    if (o.error.isEmpty()) remember(o.offered, o.version);
    return o;
}

bool install(const Offer &offer, const std::function<void(qint64, qint64)> &progress, QString *error)
{
    auto fail = [error](const QString &why) { if (error) *error = why; return false; };
    if (!offer.offered) return fail(QStringLiteral("No video module is offered for this computer"));
    if (installedVersion() == offer.version) return true;

    const Fetched f = fetch(QUrl(offer.url), qMin(offer.size, kMaxDownload), 600000, progress);
    if (!f.error.isEmpty()) return fail(QStringLiteral("Download failed: ") + f.error);
    if (f.body.size() != offer.size) return fail(QStringLiteral("The download has the wrong size"));
    if (QCryptographicHash::hash(f.body, QCryptographicHash::Sha512).toHex() != offer.sha512.toLatin1())
        return fail(QStringLiteral("The download doesn't match Mozilla's checksum"));
    const QByteArray zip = zipOfCrx(f.body);
    if (zip.isEmpty()) return fail(QStringLiteral("The download isn't the expected kind of file"));

    // Unpack the two files Firefox needs: manifest.json and the library
    const QString part = folder() + QLatin1Char('/') + offer.version + QStringLiteral(".part");
    QDir(part).removeRecursively();
    QDir().mkpath(part);
    const QString wantLib = platformDir() + QStringLiteral("libwidevinecdm.so");
    int got = 0;
    struct archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    if (archive_read_open_memory(a, zip.constData(), size_t(zip.size())) != ARCHIVE_OK) {
        archive_read_free(a);
        return fail(QStringLiteral("The download can't be opened"));
    }
    struct archive_entry *entry = nullptr;
    while (archive_read_next_header(a, &entry) == ARCHIVE_OK) {
        const QString path = QString::fromUtf8(archive_entry_pathname(entry));
        QString out;
        if (path == QLatin1String("manifest.json")) out = QStringLiteral("manifest.json");
        else if (path == wantLib) out = QStringLiteral("libwidevinecdm.so");
        if (out.isEmpty() || archive_entry_size(entry) > kMaxFile) {
            archive_read_data_skip(a);
            continue;
        }
        QFile file(part + QLatin1Char('/') + out);
        if (!file.open(QIODevice::WriteOnly)) break;
        char buf[65536];
        la_ssize_t n;
        while ((n = archive_read_data(a, buf, sizeof buf)) > 0) file.write(buf, n);
        file.close();
        if (n < 0) break;
        file.setPermissions(out.endsWith(QLatin1String(".so")) ? QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther
                                                                 : QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
        ++got;
    }
    archive_read_free(a);
    if (got != 2) {
        QDir(part).removeRecursively();
        return fail(QStringLiteral("The download doesn't hold the module for this computer"));
    }

    // Swap it in: the new folder, then the link, then the old ones go
    const QString target = folder() + QLatin1Char('/') + offer.version;
    QDir(target).removeRecursively();
    if (!QDir().rename(part, target)) return fail(QStringLiteral("Couldn't put the module in place"));
    const QString link = folder() + QStringLiteral("/system-installed");
    const QString tmp = link + QStringLiteral(".new");
    QFile::remove(tmp);
    if (::symlink(offer.version.toLocal8Bit().constData(), tmp.toLocal8Bit().constData()) != 0 || ::rename(tmp.toLocal8Bit().constData(), link.toLocal8Bit().constData()) != 0)
        return fail(QStringLiteral("Couldn't switch to the new module"));
    // Older versions go; not the link itself (removing "through" a link would empty
    // the version it points to: found in testing, 3 Dec)
    for (const QString &d : QDir(folder()).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
        if (d != offer.version) QDir(folder() + QLatin1Char('/') + d).removeRecursively();
    return true;
}

void remove()
{
    QDir(QFileInfo(folder()).absolutePath()).removeRecursively();
}
}
