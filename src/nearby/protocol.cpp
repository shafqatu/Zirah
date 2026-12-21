#include "protocol.h"

#include <QJsonValue>
#include <cmath>

namespace localsend
{
QJsonObject DeviceInfo::toJson(bool multicast) const
{
    QJsonObject o{{"alias", alias}, {"version", version.isEmpty() ? QString::fromLatin1(kVersion) : version},
                  {"deviceModel", deviceModel}, {"deviceType", deviceType}, {"fingerprint", fingerprint},
                  {"port", int(port)}, {"protocol", protocol}, {"download", download}};
    if (multicast) o.insert(QStringLiteral("announce"), announce);
    return o;
}

DeviceInfo DeviceInfo::fromJson(const QJsonObject &o)
{
    DeviceInfo d;
    d.alias = o.value(QLatin1String("alias")).toString().left(64).trimmed();
    d.version = o.value(QLatin1String("version")).toString().left(16);
    d.deviceModel = o.value(QLatin1String("deviceModel")).toString().left(64);
    d.deviceType = o.value(QLatin1String("deviceType")).toString().left(16);
    d.fingerprint = o.value(QLatin1String("fingerprint")).toString().left(129);
    const int port = o.value(QLatin1String("port")).toInt(kPort);
    d.port = port > 0 && port < 65536 ? quint16(port) : kPort;
    d.protocol = o.value(QLatin1String("protocol")).toString(QStringLiteral("https"));
    d.download = o.value(QLatin1String("download")).toBool();
    // Older apps said "announcement"
    d.announce = o.value(QLatin1String("announce")).toBool(o.value(QLatin1String("announcement")).toBool());
    for (QChar &c : d.alias) if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format) c = u' ';
    return d;
}

QJsonObject FileOffer::toJson() const
{
    QJsonObject o{{"id", id}, {"fileName", fileName}, {"size", size}, {"fileType", fileType}};
    if (!sha256.isEmpty()) o.insert(QStringLiteral("sha256"), sha256);
    if (!preview.isEmpty()) o.insert(QStringLiteral("preview"), preview);
    if (!modified.isEmpty()) o.insert(QStringLiteral("metadata"), QJsonObject{{"modified", modified}});
    return o;
}

FileOffer FileOffer::fromJson(const QJsonObject &o)
{
    FileOffer f;
    f.id = o.value(QLatin1String("id")).toString().left(128);
    f.fileName = o.value(QLatin1String("fileName")).toString().left(1024);
    // A size as the other device says it: whole bytes, up to 1 PB. Anything
    // else (1e300, NaN) would overflow qint64, and the sum of a session's sizes
    // checked against the free space with it.
    const double size = o.value(QLatin1String("size")).toDouble(-1);
    f.size = std::isfinite(size) && size >= 0 && size <= 1e15 ? qint64(size) : -1;
    f.fileType = o.value(QLatin1String("fileType")).toString().left(128);
    f.sha256 = o.value(QLatin1String("sha256")).toString().left(128).toLower();
    f.preview = o.value(QLatin1String("preview")).toString().left(64 * 1024);
    f.modified = o.value(QLatin1String("metadata")).toObject().value(QLatin1String("modified")).toString().left(64);
    return f;
}

QString platformOf(const QString &deviceType, const QString &deviceModel)
{
    const QString m = deviceModel.toLower();
    if (m.contains(QLatin1String("iphone")) || m.contains(QLatin1String("ipad")) || m == QLatin1String("ios")) return QStringLiteral("iOS");
    if (m.contains(QLatin1String("mac"))) return QStringLiteral("macOS");
    if (m.contains(QLatin1String("windows"))) return QStringLiteral("Windows");
    if (m.contains(QLatin1String("linux")) || m.contains(QLatin1String("zirah"))) return QStringLiteral("Linux");
    if (deviceType == QLatin1String("mobile") && !m.isEmpty()) return QStringLiteral("Android");
    if (deviceType == QLatin1String("web")) return QStringLiteral("a browser");
    return {};
}

QString kindWord(const QString &deviceType, const QString &deviceModel)
{
    const QString m = deviceModel.toLower();
    if (m.contains(QLatin1String("ipad")) || m.contains(QLatin1String("tablet"))) return QStringLiteral("tablet");
    if (deviceType == QLatin1String("mobile")) return QStringLiteral("phone");
    if (deviceType == QLatin1String("web")) return QStringLiteral("browser");
    if (deviceType == QLatin1String("server") || deviceType == QLatin1String("headless")) return QStringLiteral("server");
    return QStringLiteral("computer");
}
}
