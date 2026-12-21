#include "captionsmodels.h"
#include "passwordwait.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDBusObjectPath>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace {

const char *kList = "/usr/share/zirah/captions/models.json";
const char *kModels = "/var/lib/zirah-captions";
const char *kSystemd = "org.freedesktop.systemd1";
const char *kSystemdPath = "/org/freedesktop/systemd1";
const char *kManager = "org.freedesktop.systemd1.Manager";

QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/captions.json");
}

QString unitFor(const char *kind, const QString &id)
{
    return QStringLiteral("zirah-captions-%1@%2.service").arg(QLatin1String(kind), id);
}

QVariant unitProperty(const QString &path, const char *iface, const char *name)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                    QStringLiteral("Get"));
    m.setArguments({QString::fromLatin1(iface), QString::fromLatin1(name)});
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 2000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return r.arguments().first().value<QDBusVariant>().variant();
}

// The computer's memory in GB (/proc/meminfo, read whole: see the /proc note in the brief)
double memGB()
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (!line.startsWith("MemTotal:")) continue;
        return line.mid(9).trimmed().split(' ').value(0).toDouble() / 1048576.0;
    }
    return 0;
}

}   // namespace

CaptionsModels::CaptionsModels(QObject *parent) : QObject(parent)
{
    QFile f(QString::fromLatin1(kList));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        m_license = o.value(QLatin1String("license")).toString();
        for (const QJsonValue &v : o.value(QLatin1String("models")).toArray()) m_list << v.toObject().toVariantMap();
    }
    readSettings();
    m_poll.setInterval(700);
    connect(&m_poll, &QTimer::timeout, this, &CaptionsModels::poll);
    // A download that was going before Control Panel opened
    for (const QVariant &v : std::as_const(m_list)) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        const QString path = [&] {
            QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath),
                                                            QString::fromLatin1(kManager), QStringLiteral("GetUnit"));
            m.setArguments({unitFor("fetch", id)});
            const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 1000);
            return r.type() == QDBusMessage::ReplyMessage ? r.arguments().value(0).value<QDBusObjectPath>().path() : QString();
        }();
        if (!path.isEmpty() && unitProperty(path, "org.freedesktop.systemd1.Unit", "ActiveState").toString() == QLatin1String("activating"))
            m_fetching.insert(id);
    }
    if (!m_fetching.isEmpty()) m_poll.start();
}

QVariantList CaptionsModels::models() const
{
    QVariantList out;
    for (const QVariant &v : m_list) {
        QVariantMap m = v.toMap();
        const QString id = m.value(QStringLiteral("id")).toString();
        const qint64 bytes = qint64(m.value(QStringLiteral("bytes")).toDouble());
        m[QStringLiteral("mb")] = int((bytes + 999999) / 1000000);
        m[QStringLiteral("present")] = QFileInfo(QStringLiteral("%1/%2").arg(QString::fromLatin1(kModels), m.value(QStringLiteral("file")).toString())).size() == bytes;
        m[QStringLiteral("fetching")] = m_fetching.contains(id);
        m[QStringLiteral("progress")] = m_progress.value(id, 0);
        m[QStringLiteral("waiting")] = m_waiting.contains(id);
        // Used only when it needs at most half the memory and 1 GB, as the AI's models
        m[QStringLiteral("fits")] = m.value(QStringLiteral("needGB"), 0.5).toDouble() <= memGB() / 2 + 1;
        m[QStringLiteral("error")] = m_errors.value(id);
        out << m;
    }
    return out;
}

void CaptionsModels::refresh()
{
    readSettings();
    emit changed();
}

void CaptionsModels::readSettings()
{
    QFile f(settingsPath());
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.readAll()).object();
    m_source = o.value(QLatin1String("source")).toString() == QLatin1String("mic") ? QStringLiteral("mic") : QStringLiteral("output");
    m_chosen = o.value(QLatin1String("model")).toString();
}

void CaptionsModels::writeSetting(const QString &key, const QString &value)
{
    QFile in(settingsPath());
    QJsonObject o;
    if (in.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(in.readAll()).object();
    in.close();
    if (value.isEmpty()) o.remove(key); else o.insert(key, value);
    QDir().mkpath(QFileInfo(settingsPath()).absolutePath());
    QSaveFile f(settingsPath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.commit();
}

void CaptionsModels::setSource(const QString &source)
{
    m_source = source == QLatin1String("mic") ? QStringLiteral("mic") : QStringLiteral("output");
    writeSetting(QStringLiteral("source"), m_source);
    emit changed();
}

void CaptionsModels::choose(const QString &id)
{
    m_chosen = id;
    writeSetting(QStringLiteral("model"), id);
    emit changed();
}

void CaptionsModels::fetch(const QString &id)
{
    if (m_fetching.contains(id)) return;
    m_errors.remove(id);
    m_progress[id] = 0;
    m_fetching.insert(id);
    emit changed();
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath), QString::fromLatin1(kManager),
                                                    QStringLiteral("StartUnit"));
    m.setArguments({unitFor("fetch", id), QStringLiteral("replace")});
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, id] {
        w->deleteLater();
        QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            m_fetching.remove(id);
            m_errors[id] = r.error().name() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied")
                               ? tr("Downloading the model needs someone at this computer.") : r.error().message();
            emit changed();
            return;
        }
        m_poll.start();
    });
}

void CaptionsModels::cancel(const QString &id)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath), QString::fromLatin1(kManager),
                                                    QStringLiteral("StopUnit"));
    m.setArguments({unitFor("fetch", id), QStringLiteral("replace")});
    m.setInteractiveAuthorizationAllowed(true);
    QDBusConnection::systemBus().asyncCall(m);
}

void CaptionsModels::remove(const QString &id)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath), QString::fromLatin1(kManager),
                                                    QStringLiteral("StartUnit"));
    m.setArguments({unitFor("remove", id), QStringLiteral("replace")});
    m.setInteractiveAuthorizationAllowed(true);
    // An administrator's password first (polkit, through the shell's agent)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            emit message(r.error().name() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") || r.error().message().contains(QLatin1String("uthoriz"))
                             ? tr("Removing a speech model needs an administrator’s password.") : r.error().message());
            return;
        }
        QTimer::singleShot(800, this, [this] { emit changed(); });
    });
}

// How each download is going: the unit's status while it runs; once it has
// gone (a finished one-shot unit isn't kept) the file says whether it worked
void CaptionsModels::poll()
{
    const QSet<QString> fetching = m_fetching;
    for (const QString &id : fetching) {
        QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath), QString::fromLatin1(kManager),
                                                        QStringLiteral("GetUnit"));
        m.setArguments({unitFor("fetch", id)});
        const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 1000);
        QString state, status;
        if (r.type() == QDBusMessage::ReplyMessage) {
            const QString path = r.arguments().value(0).value<QDBusObjectPath>().path();
            state = unitProperty(path, "org.freedesktop.systemd1.Unit", "ActiveState").toString();
            status = unitProperty(path, "org.freedesktop.systemd1.Service", "StatusText").toString();
        }
        bool ok = false;
        const int pct = status.toInt(&ok);
        if (ok) m_progress[id] = pct;
        if (status == QLatin1String("waiting")) m_waiting.insert(id); else m_waiting.remove(id);
        if (state == QLatin1String("activating") || state == QLatin1String("deactivating")) continue;
        m_fetching.remove(id);
        m_waiting.remove(id);
        bool present = false;
        for (const QVariant &v : models())
            if (v.toMap().value(QStringLiteral("id")).toString() == id) present = v.toMap().value(QStringLiteral("present")).toBool();
        if (!present)
            m_errors[id] = status.startsWith(QLatin1String("failed: ")) ? tr("The download didn’t finish: %1.").arg(status.mid(8))
                                                                      : tr("The download didn’t finish. Check the network and try again.");
    }
    if (m_fetching.isEmpty()) m_poll.stop();
    emit changed();
}
