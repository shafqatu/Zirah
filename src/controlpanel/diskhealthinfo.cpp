#include "diskhealthinfo.h"
#include "../diskhealth/healthwords.h"

#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QTimer>

namespace
{
// Tests and pictures: ZIRAH_DISK_HEALTH_DIR (the histories) and ZIRAH_DISK_HEALTH_RUN (the findings)
const QString kStateDir = qEnvironmentVariableIsSet("ZIRAH_DISK_HEALTH_DIR") ? qEnvironmentVariable("ZIRAH_DISK_HEALTH_DIR")
                                                                              : QStringLiteral("/var/lib/zirah/disk-health");
}

DiskHealthInfo::DiskHealthInfo(QObject *parent) : QObject(parent)
{
    m_watch = new QFileSystemWatcher(this);
    const QString dir = QFileInfo(diskhealth::runFile()).path();
    m_watch->addPath(dir);
    if (QFile::exists(diskhealth::runFile())) m_watch->addPath(diskhealth::runFile());
    connect(m_watch, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (QFile::exists(diskhealth::runFile()) && !m_watch->files().contains(diskhealth::runFile())) m_watch->addPath(diskhealth::runFile());
        reload();
    });
    // The watcher replaces the file whole (a new inode): watched again each time
    connect(m_watch, &QFileSystemWatcher::fileChanged, this, [this] {
        if (QFile::exists(diskhealth::runFile())) m_watch->addPath(diskhealth::runFile());
        reload();
    });
    // A self-test under way: its progress straight from udisks2 (anyone may
    // read it), every few seconds; the clock runs only while one is (followTests)
    m_testPoll = new QTimer(this);
    m_testPoll->setInterval(4000);
    connect(m_testPoll, &QTimer::timeout, this, &DiskHealthInfo::pollTests);
    reload();
}

void DiskHealthInfo::followTests()
{
    bool testing = false;
    for (const QVariant &v : std::as_const(m_drives)) {
        const QVariantMap d = v.toMap();
        testing = testing || d.value(QStringLiteral("selftest")).toString() == QLatin1String("inprogress")
                  || m_asked.contains(d.value(QStringLiteral("key")).toString());
    }
    if (!testing) m_testPoll->stop();
    else if (!m_testPoll->isActive()) m_testPoll->start();
}

void DiskHealthInfo::reload()
{
    const QJsonObject o = diskhealth::read();
    m_checked = qlonglong(o.value(QLatin1String("checked")).toDouble());
    m_drives.clear();
    for (const QJsonValue &v : o.value(QLatin1String("drives")).toArray()) m_drives << diskhealth::describe(v.toObject());
    followTests();
    emit changed();
}

QString DiskHealthInfo::worst() const
{
    if (m_drives.isEmpty()) return {};
    static const QStringList order{QStringLiteral("bad"), QStringLiteral("warn"), QStringLiteral("ok"), QStringLiteral("unknown")};
    int best = order.size() - 1;
    for (const QVariant &v : m_drives) best = qMin(best, int(order.indexOf(v.toMap().value(QStringLiteral("level")).toString())));
    return order.value(qMax(0, best));
}

QVariantMap DiskHealthInfo::byKey(const QString &key) const
{
    for (const QVariant &v : m_drives)
        if (v.toMap().value(QStringLiteral("key")).toString() == key) return v.toMap();
    return {};
}

QVariantMap DiskHealthInfo::history(const QString &key) const
{
    if (key.contains(QLatin1Char('/')) || key.isEmpty()) return {};
    QFile f(kStateDir + QLatin1Char('/') + key + QStringLiteral(".json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
}

void DiskHealthInfo::call(const QString &key, const QString &method, const QVariantList &args)
{
    if (method == QLatin1String("SmartSelftestStart")) { m_asked.insert(key); followTests(); }
    const QVariantMap d = byKey(key);
    const QString path = d.value(QStringLiteral("path")).toString();
    if (path.isEmpty()) return;
    const QString iface = d.value(QStringLiteral("kind")).toString() == QLatin1String("nvme") ? QStringLiteral("org.freedesktop.UDisks2.NVMe.Controller")
                                                                                             : QStringLiteral("org.freedesktop.UDisks2.Drive.Ata");
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UDisks2"), path, iface, method);
    m.setArguments(args);
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 120000), this);
    m_testError.clear();
    emit changed();
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        const QDBusMessage r = w->reply();
        w->deleteLater();
        if (r.type() == QDBusMessage::ErrorMessage && !r.errorName().endsWith(QLatin1String("NotAuthorizedDismissed")))
            m_testError = r.errorMessage();
        pollTests();
    });
}

// The self-test's state as udisks2 has it now, over the watcher's (which is up to 10 minutes old)
void DiskHealthInfo::pollTests()
{
    bool any = false;
    for (QVariant &v : m_drives) {
        QVariantMap d = v.toMap();
        const bool testing = d.value(QStringLiteral("selftest")).toString() == QLatin1String("inprogress") || m_asked.contains(d.value(QStringLiteral("key")).toString());
        if (!testing) continue;
        const QString iface = d.value(QStringLiteral("kind")).toString() == QLatin1String("nvme") ? QStringLiteral("org.freedesktop.UDisks2.NVMe.Controller")
                                                                                                 : QStringLiteral("org.freedesktop.UDisks2.Drive.Ata");
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UDisks2"), d.value(QStringLiteral("path")).toString(),
                                                        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
        m.setArguments({iface});
        const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) continue;
        const QVariantMap p = qdbus_cast<QVariantMap>(r.arguments().at(0));
        const QString st = p.value(QStringLiteral("SmartSelftestStatus")).toString();
        d.insert(QStringLiteral("selftest"), st);
        d.insert(QStringLiteral("selftestLeft"), p.value(QStringLiteral("SmartSelftestPercentRemaining")).toInt());
        if (st != QLatin1String("inprogress")) m_asked.remove(d.value(QStringLiteral("key")).toString());
        v = d;
        any = true;
    }
    followTests();
    if (any) emit changed();
}

void DiskHealthInfo::selftest(const QString &key, const QString &type)
{
    call(key, QStringLiteral("SmartSelftestStart"), {type == QLatin1String("extended") ? QStringLiteral("extended") : QStringLiteral("short"), QVariantMap{}});
}

void DiskHealthInfo::stopSelftest(const QString &key)
{
    call(key, QStringLiteral("SmartSelftestAbort"), {QVariantMap{}});
}

QString DiskHealthInfo::reportText(const QString &key) const
{
    const QVariantMap d = byKey(key);
    QStringList lines;
    lines << tr("Disk health report (Zirah), %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate)) << QString();
    lines << tr("Disk: %1 (%2 %3)").arg(d.value(QStringLiteral("name")).toString(), d.value(QStringLiteral("vendor")).toString(), d.value(QStringLiteral("model")).toString());
    lines << tr("Verdict: %1. %2").arg(d.value(QStringLiteral("pill")).toString(), d.value(QStringLiteral("text")).toString()) << QString();
    static const char *keys[] = {"warnings", "failing", "spare", "spareFloor", "used", "media", "mediaWeek", "bad", "badWeek", "temp", "warnTemp",
                                 "hours", "written", "unsafeShutdowns", "powerCycles", "errorLog", "selftest"};
    for (const char *k : keys) {
        const QVariant v = d.value(QLatin1String(k));
        if (!v.isValid()) continue;
        lines << QStringLiteral("%1: %2").arg(QLatin1String(k), v.typeId() == QMetaType::QVariantList ? v.toStringList().join(QStringLiteral(", ")) : v.toString());
    }
    lines << QString() << tr("Readings by udisks2, looked at by Zirah every 10 minutes.");
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}
