#include "store.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSysInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <pwd.h>
#include <unistd.h>

namespace
{
QString settingsPath() { return QDir::homePath() + QStringLiteral("/.config/zirah/nearby.json"); }
QString historyPath() { return QDir::homePath() + QStringLiteral("/.local/share/zirah/nearby/history.json"); }

QJsonObject readObject(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(8 << 20)).object();
}

void writeJson(const QString &path, const QJsonDocument &doc)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(doc.toJson(QJsonDocument::Indented));
    f.commit();
}

// "Alex’s computer", from the person's own name (the account's full name),
// else the computer's name
QString defaultName()
{
    if (const passwd *pw = ::getpwuid(::getuid())) {
        QString full = QString::fromUtf8(pw->pw_gecos).section(u',', 0, 0).trimmed();
        if (full.isEmpty()) full = QString::fromUtf8(pw->pw_name);
        const QString first = full.section(u' ', 0, 0);
        if (!first.isEmpty()) return QStringLiteral("%1’s computer").arg(first.left(1).toUpper() + first.mid(1));
    }
    return QSysInfo::machineHostName();
}
}

Store::Store(QObject *parent) : QObject(parent) {}

qint64 Store::now() { return QDateTime::currentSecsSinceEpoch(); }

void Store::load()
{
    m_s = readObject(settingsPath());
    const QJsonObject h = readObject(historyPath());
    m_history = h.value(QLatin1String("entries")).toArray();
    // Devices sent with the code and not kept: forgotten after 30 days
    QJsonArray notKept;
    for (const QJsonValue &v : m_s.value(QLatin1String("notKept")).toArray())
        if (now() - v.toObject().value(QLatin1String("lastSeen")).toInteger() < 30 * 86400) notKept.append(v);
    m_s.insert(QStringLiteral("notKept"), notKept);
    // History: 30 days, at most 500 entries
    QJsonArray kept;
    for (const QJsonValue &v : std::as_const(m_history))
        if (now() - v.toObject().value(QLatin1String("time")).toInteger() < 30 * 86400) kept.append(v);
    while (kept.size() > 500) kept.removeFirst();
    m_history = kept;
}

void Store::save()
{
    writeJson(settingsPath(), QJsonDocument(m_s));
    emit changed();
}

void Store::saveHistory()
{
    writeJson(historyPath(), QJsonDocument(QJsonObject{{"entries", m_history}}));
    emit historyChanged();
}

QString Store::mode() const
{
    const QString m = m_s.value(QLatin1String("mode")).toString(QStringLiteral("known"));
    if (m == QLatin1String("everyone") && everyoneUntil() > 0 && everyoneUntil() <= now()) return QStringLiteral("known");
    return m == QLatin1String("off") || m == QLatin1String("everyone") ? m : QStringLiteral("known");
}

void Store::setMode(const QString &mode, qint64 everyoneUntil)
{
    m_s.insert(QStringLiteral("mode"), mode);
    m_s.insert(QStringLiteral("everyoneUntil"), mode == QLatin1String("everyone") ? everyoneUntil : 0);
    save();
}

QString Store::name() const
{
    const QString n = m_s.value(QLatin1String("name")).toString().trimmed();
    return n.isEmpty() ? defaultName() : n;
}

void Store::setName(const QString &name)
{
    m_s.insert(QStringLiteral("name"), name.trimmed().left(48));
    save();
}

QString Store::saveDir() const
{
    QString d = m_s.value(QLatin1String("saveDir")).toString();
    if (d.isEmpty()) {
        QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (downloads.isEmpty()) downloads = QDir::homePath() + QStringLiteral("/Downloads");
        d = downloads + QStringLiteral("/Nearby");
    }
    if (d.startsWith(QLatin1String("~/"))) d = QDir::homePath() + d.mid(1);
    return QDir::cleanPath(d);
}

void Store::setSaveDir(const QString &dir)
{
    m_s.insert(QStringLiteral("saveDir"), dir);
    save();
}

QJsonObject Store::knownDevice(const QString &fingerprint) const
{
    if (fingerprint.isEmpty()) return {};
    for (const QJsonValue &v : known()) {
        const QJsonObject d = v.toObject();
        if (d.value(QLatin1String("fingerprint")).toString().compare(fingerprint, Qt::CaseInsensitive) == 0) return d;
    }
    return {};
}

void Store::keep(const QJsonObject &device)
{
    const QString fp = device.value(QLatin1String("fingerprint")).toString();
    if (fp.isEmpty()) return;
    QJsonArray list = known();
    for (int i = 0; i < list.size(); ++i)
        if (list.at(i).toObject().value(QLatin1String("fingerprint")).toString().compare(fp, Qt::CaseInsensitive) == 0) { list.removeAt(i); break; }
    QJsonObject d = device;
    if (!d.contains(QLatin1String("autoAccept"))) d.insert(QStringLiteral("autoAccept"), false);
    d.insert(QStringLiteral("kept"), now());
    list.append(d);
    m_s.insert(QStringLiteral("known"), list);
    QJsonArray nk = notKept();
    for (int i = nk.size() - 1; i >= 0; --i)
        if (nk.at(i).toObject().value(QLatin1String("fingerprint")).toString().compare(fp, Qt::CaseInsensitive) == 0) nk.removeAt(i);
    m_s.insert(QStringLiteral("notKept"), nk);
    save();
}

void Store::forget(const QString &fingerprint)
{
    for (const char *key : {"known", "notKept"}) {
        QJsonArray list = m_s.value(QLatin1String(key)).toArray();
        for (int i = list.size() - 1; i >= 0; --i)
            if (list.at(i).toObject().value(QLatin1String("fingerprint")).toString().compare(fingerprint, Qt::CaseInsensitive) == 0) list.removeAt(i);
        m_s.insert(QLatin1String(key), list);
    }
    save();
}

void Store::setAutoAccept(const QString &fingerprint, bool on)
{
    QJsonArray list = known();
    for (int i = 0; i < list.size(); ++i) {
        QJsonObject d = list.at(i).toObject();
        if (d.value(QLatin1String("fingerprint")).toString().compare(fingerprint, Qt::CaseInsensitive) != 0) continue;
        d.insert(QStringLiteral("autoAccept"), on);
        list.replace(i, d);
    }
    m_s.insert(QStringLiteral("known"), list);
    save();
}

void Store::rename(const QString &fingerprint, const QString &alias)
{
    QJsonArray list = known();
    for (int i = 0; i < list.size(); ++i) {
        QJsonObject d = list.at(i).toObject();
        if (d.value(QLatin1String("fingerprint")).toString().compare(fingerprint, Qt::CaseInsensitive) != 0) continue;
        d.insert(QStringLiteral("myName"), alias.trimmed().left(48));
        list.replace(i, d);
    }
    m_s.insert(QStringLiteral("known"), list);
    save();
}

void Store::seen(const QJsonObject &device, const QString &network, qint64 sentBytes, qint64 receivedBytes)
{
    const QString fp = device.value(QLatin1String("fingerprint")).toString();
    if (fp.isEmpty()) return;
    const char *key = isKnown(fp) ? "known" : "notKept";
    QJsonArray list = m_s.value(QLatin1String(key)).toArray();
    int at = -1;
    for (int i = 0; i < list.size(); ++i)
        if (list.at(i).toObject().value(QLatin1String("fingerprint")).toString().compare(fp, Qt::CaseInsensitive) == 0) at = i;
    QJsonObject d = at >= 0 ? list.at(at).toObject() : QJsonObject{{"fingerprint", fp}};
    for (const char *f : {"alias", "model", "type"})
        if (!device.value(QLatin1String(f)).toString().isEmpty()) d.insert(QLatin1String(f), device.value(QLatin1String(f)));
    d.insert(QStringLiteral("lastSeen"), now());
    if (!network.isEmpty()) d.insert(QStringLiteral("network"), network);
    // Bytes per day for the little bars (last 12 days)
    QJsonObject days = d.value(QLatin1String("days")).toObject();
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    days.insert(today, days.value(today).toDouble() + double(sentBytes + receivedBytes));
    for (const QString &k : days.keys())
        if (QDate::fromString(k, Qt::ISODate).daysTo(QDate::currentDate()) > 12) days.remove(k);
    d.insert(QStringLiteral("days"), days);
    d.insert(QStringLiteral("sent"), d.value(QLatin1String("sent")).toDouble() + double(sentBytes));
    d.insert(QStringLiteral("received"), d.value(QLatin1String("received")).toDouble() + double(receivedBytes));
    if (at >= 0) list.replace(at, d); else list.append(d);
    m_s.insert(QLatin1String(key), list);
    save();
}

void Store::addHistory(const QJsonObject &entry)
{
    m_history.append(entry);
    while (m_history.size() > 500) m_history.removeFirst();
    saveHistory();
}

void Store::updateHistory(const QString &id, const QJsonObject &changes)
{
    for (int i = m_history.size() - 1; i >= 0; --i) {
        QJsonObject e = m_history.at(i).toObject();
        if (e.value(QLatin1String("id")).toString() != id) continue;
        for (auto it = changes.begin(); it != changes.end(); ++it) e.insert(it.key(), it.value());
        m_history.replace(i, e);
        saveHistory();
        return;
    }
}
