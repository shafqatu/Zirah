#include "store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace earbuds
{
QString Store::path() { return QDir::homePath() + QStringLiteral("/.config/zirah/earbuds.json"); }

Store::Store()
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly)) return;
    m_last = f.read(1 << 20);
    const QJsonObject pairs = QJsonDocument::fromJson(m_last).object().value(QLatin1String("pairs")).toObject();
    for (auto it = pairs.begin(); it != pairs.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        const auto text = [&o](const char *k) { return o.value(QLatin1String(k)).toString().left(300); };
        const auto number = [&o](const char *k) { return o.value(QLatin1String(k)).toInt(-1); };
        Known k;
        k.brand = text("brand"); k.key = text("key"); k.name = text("name"); k.model = text("model"); k.number = text("number"); k.firmware = text("firmware");
        k.identity = text("identity"); k.advert = text("advert");
        k.bySelf = o.value(QLatin1String("bySelf")).toBool();
        k.pause = o.value(QLatin1String("pause")).toBool(true);
        k.headsetMode = o.value(QLatin1String("headsetMode")).toBool();
        k.hintedCase = o.value(QLatin1String("hintedCase")).toBool();
        k.micSide = number("micSide"); k.cycle = number("cycle"); k.holdLeft = number("holdLeft"); k.holdRight = number("holdRight");
        k.box = number("box");
        k.boxAt = qint64(o.value(QLatin1String("boxAt")).toDouble());
        k.lastHere = qint64(o.value(QLatin1String("lastHere")).toDouble());
        m_pairs.insert(it.key().toUpper(), k);
    }
}

void Store::forget(const QString &address)
{
    if (m_pairs.remove(address)) save();
}

void Store::save()
{
    QJsonObject pairs;
    for (auto it = m_pairs.cbegin(); it != m_pairs.cend(); ++it) {
        const Known &k = it.value();
        pairs.insert(it.key(), QJsonObject{{"brand", k.brand}, {"key", k.key}, {"name", k.name}, {"model", k.model}, {"number", k.number}, {"firmware", k.firmware},
                                           {"identity", k.identity}, {"advert", k.advert}, {"bySelf", k.bySelf}, {"pause", k.pause}, {"headsetMode", k.headsetMode},
                                           {"hintedCase", k.hintedCase}, {"micSide", k.micSide}, {"cycle", k.cycle}, {"holdLeft", k.holdLeft},
                                           {"holdRight", k.holdRight}, {"box", k.box}, {"boxAt", double(k.boxAt)}, {"lastHere", double(k.lastHere)}});
    }
    const QByteArray now = QJsonDocument(QJsonObject{{"pairs", pairs}}).toJson();
    if (now == m_last) return;
    QDir().mkpath(QFileInfo(path()).absolutePath());
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly)) { qWarning("zirah-earbuds: can't keep the settings: %s", qPrintable(f.errorString())); return; }
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(now);
    if (f.commit()) m_last = now;
}
}
