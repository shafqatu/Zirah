// fuzz-nearby-protocol: what another device on the network says about itself
// and its files in LocalSend's JSON (src/nearby/protocol.cpp), read the way
// Nearby Share's engine reads it:
//   a multicast announcement or a /register body   DeviceInfo::fromJson(the object)
//   a prepare-upload body                           {"info": DeviceInfo, "files": {id: FileOffer…}}
// and what the engine does next with what came out (valid(), the platform
// and kind words for cards, the JSON sent back).
#include "protocol.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <cstdint>
#include <cstdlib>

namespace
{
void check(const localsend::DeviceInfo &d)
{
    // What fromJson promises the rest of the engine
    if (d.alias.size() > 64 || d.version.size() > 16 || d.deviceModel.size() > 64 || d.deviceType.size() > 16 || d.fingerprint.size() > 129
        || d.port == 0)
        std::abort();
    (void)d.valid();
    (void)localsend::platformOf(d.deviceType, d.deviceModel);
    (void)localsend::kindWord(d.deviceType, d.deviceModel);
    (void)QJsonDocument(d.toJson(true)).toJson(QJsonDocument::Compact);
    // Read again, it's the same device
    const localsend::DeviceInfo again = localsend::DeviceInfo::fromJson(d.toJson(false));
    if (again.fingerprint != d.fingerprint || again.port != d.port) std::abort();
}
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    // UDP datagrams are taken up to 16 KB, a prepare-upload body up to 4 MB
    if (size > (1 << 20)) return 0;
    const QByteArray bytes = QByteArray::fromRawData(reinterpret_cast<const char *>(data), qsizetype(size));
    const QJsonObject o = QJsonDocument::fromJson(bytes).object();

    // An announcement, a /register body
    check(localsend::DeviceInfo::fromJson(o));

    // A prepare-upload body
    check(localsend::DeviceInfo::fromJson(o.value(QLatin1String("info")).toObject()));
    const QJsonObject files = o.value(QLatin1String("files")).toObject();
    int n = 0;
    for (auto it = files.begin(); it != files.end() && n < 2000; ++it, ++n) {
        const localsend::FileOffer f = localsend::FileOffer::fromJson(it.value().toObject());
        if (f.size < -1 || f.size > qint64(1e15) || f.id.size() > 128 || f.fileName.size() > 1024 || f.preview.size() > 64 * 1024) std::abort();
        (void)f.isMessage();
        (void)QJsonDocument(f.toJson()).toJson(QJsonDocument::Compact);
    }
    return 0;
}
