#include "addons.h"
#include "addontexts.h"
#include "passwordwait.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>

namespace {
const QString kService = QStringLiteral("org.zirah.Updates");
const QString kPath = QStringLiteral("/org/zirah/Updates");
const QString kInterface = QStringLiteral("org.zirah.Updates1");
const QString kSmi = QStringLiteral("/usr/bin/nvidia-smi");

QString plainError(const QDBusMessage &r)
{
    const QString name = r.errorName();
    if (name == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") || name.startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error")))
        return AddonsInfo::tr("That needs an administrator’s password.");
    if (name == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown") || name == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner"))
        return AddonsInfo::tr("Zirah’s update service isn’t running.");
    if (name == QLatin1String("org.freedesktop.DBus.Error.NoReply") || name == QLatin1String("org.freedesktop.DBus.Error.Timeout"))
        return AddonsInfo::tr("The update service didn’t answer.");
    const QString msg = r.errorMessage().trimmed();
    return msg.isEmpty() ? AddonsInfo::tr("That didn’t work.") : msg;
}

// The list as zirah-updated hands it on, with the catalog's English names and
// variants in the person's language (addontexts.h); "short" is the name for
// lines that say "add-on" themselves ("NVIDIA add-on: here")
QVariantList inLanguage(const QJsonArray &list)
{
    QVariantList out;
    for (const QJsonValue &v : list) {
        QVariantMap m = v.toObject().toVariantMap();
        if (const QString title = m.value(QStringLiteral("title")).toString(); !title.isEmpty()) {
            m.insert(QStringLiteral("title"), zirah::addontexts::inLanguage(title));
            m.insert(QStringLiteral("short"), zirah::addontexts::shortTitle(title));
        }
        if (const QString variant = m.value(QStringLiteral("variant")).toString(); !variant.isEmpty())
            m.insert(QStringLiteral("variant"), zirah::addontexts::inLanguage(variant));
        out << m;
    }
    return out;
}
}   // namespace

AddonsInfo::AddonsInfo(QObject *parent) : QObject(parent)
{
    const QString samplePath = qEnvironmentVariable("ZIRAH_DRIVERS_SAMPLE");
    if (!samplePath.isEmpty() && QFileInfo::exists(samplePath)) {
        m_sample = true;
        readSample();
        return;
    }
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, &AddonsInfo::read);
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(serviceChanged()));
    auto *watcher = new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] { m_soon.start(); });
    m_loadTimer.setInterval(2000);
    connect(&m_loadTimer, &QTimer::timeout, this, &AddonsInfo::sampleLoad);
    read();
}

void AddonsInfo::serviceChanged() { m_soon.start(); }
void AddonsInfo::refresh() { m_sample ? readSample() : read(); }

void AddonsInfo::readSample()
{
    QFile f(qEnvironmentVariable("ZIRAH_DRIVERS_SAMPLE"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_service = m_loaded = true;
    m_list = inLanguage(o.value(QLatin1String("list")).toArray());
    m_held = o.value(QLatin1String("held")).toObject().toVariantMap();
    m_current = o.value(QLatin1String("current")).toString();
    m_load = o.value(QLatin1String("load")).toArray().toVariantList();
    m_loadNow = o.value(QLatin1String("loadNow")).toString();
    m_memory = o.value(QLatin1String("memory")).toString();
    emit changed();
    emit loadChanged();
}

// Addons() and Status() (for the held update), one after the other
void AddonsInfo::read()
{
    if (m_reading) { m_readAgain = true; return; }
    m_reading = true;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        const bool ok = r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty();
        if (ok) m_list = inLanguage(QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).array());
        else m_list.clear();
        m_service = ok;
        QDBusMessage s = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Status"));
        auto *w2 = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(s, 15000), this);
        connect(w2, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w2) {
            w2->deleteLater();
            const QDBusMessage r2 = w2->reply();
            if (r2.type() == QDBusMessage::ReplyMessage && !r2.arguments().isEmpty()) {
                const QJsonObject st = QJsonDocument::fromJson(r2.arguments().first().toString().toUtf8()).object();
                m_held = st.value(QLatin1String("Held")).toObject().toVariantMap();
                m_current = st.value(QLatin1String("Current")).toString();
            } else {
                m_held.clear();
            }
            m_loaded = true;
            m_reading = false;
            emit changed();
            if (m_readAgain) {
                m_readAgain = false;
                read();
            }
        });
    });
}

QVariantMap AddonsInfo::get(const QString &name) const
{
    for (const QVariant &v : m_list)
        if (v.toMap().value(QStringLiteral("name")).toString() == name) return v.toMap();
    return {};
}

QVariantMap AddonsInfo::graphics() const
{
    auto graphicsOnly = [](const QVariantMap &m) { return m.value(QStringLiteral("kind")) == QLatin1String("graphics"); };
    // One that's on this computer comes first (installed, or still merged)
    for (const QVariant &v : m_list) {
        const QVariantMap m = v.toMap();
        if (graphicsOnly(m) && m.value(QStringLiteral("installed")).toBool()) return m;
    }
    for (const QVariant &v : m_list) {
        const QVariantMap m = v.toMap();
        if (graphicsOnly(m) && m.value(QStringLiteral("merged")).toBool()) return m;
    }
    // Then the one for the card in this computer (NVIDIA: open or closed
    // modules, by NVIDIA's list), then any for it while the list isn't known
    for (const QString &want : {QStringLiteral("yes"), QStringLiteral("unknown"), QStringLiteral("no")}) {
        for (const QVariant &v : m_list) {
            const QVariantMap m = v.toMap();
            if (graphicsOnly(m) && m.value(QStringLiteral("deviceFound")).toBool() && m.value(QStringLiteral("suits"), QStringLiteral("yes")).toString() == want)
                return m;
        }
    }
    return {};
}

void AddonsInfo::call(const QString &method, const QString &arg, const QString &what)
{
    if (m_sample) {
        emit done(what);
        return;
    }
    if (!m_pending.isEmpty()) return;
    m_pending = what;
    m_error.clear();
    emit changed();
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments({arg});
    m.setInteractiveAuthorizationAllowed(true);
    // The administrator's password may take a while (passwordwait.h)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, what](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        m_pending.clear();
        if (r.type() == QDBusMessage::ErrorMessage) {
            // The computer going down (a restart into the update) isn't a failure
            if (!what.startsWith(QLatin1String("without:")) || r.errorName() != QLatin1String("org.freedesktop.DBus.Error.NoReply"))
                m_error = plainError(r);
        } else {
            emit done(what);
        }
        emit changed();
        read();
    });
}

void AddonsInfo::install(const QString &name) { call(QStringLiteral("InstallAddon"), name, QStringLiteral("install:") + name); }
void AddonsInfo::remove(const QString &name) { call(QStringLiteral("RemoveAddon"), name, QStringLiteral("remove:") + name); }
void AddonsInfo::retry(const QString &name) { call(QStringLiteral("RetryAddon"), name, QStringLiteral("retry:") + name); }
void AddonsInfo::updateWithout(const QString &version) { call(QStringLiteral("UpdateWithoutAddons"), version, QStringLiteral("without:") + version); }

void AddonsInfo::clearError()
{
    if (m_error.isEmpty()) return;
    m_error.clear();
    emit changed();
}

QString AddonsInfo::bytes(double n) const
{
    return QLocale().formattedDataSize(qint64(n), n >= 1e9 ? 1 : 0, QLocale::DataSizeSIFormat);
}

// The card, while the page shows it: nvidia-smi (from the add-on) every 2 s
void AddonsInfo::setWatching(bool on)
{
    if (on == m_watching) return;
    m_watching = on;
    if (!m_sample) {
        if (on && QFileInfo::exists(kSmi)) {
            sampleLoad();
            m_loadTimer.start();
        } else {
            m_loadTimer.stop();
        }
    }
    emit loadChanged();
}

void AddonsInfo::sampleLoad()
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        if (st != QProcess::NormalExit || code != 0) return;
        // "38, 61, 12282" (busy %, °C, MiB)
        const QStringList f = QString::fromUtf8(p->readAllStandardOutput()).section(QLatin1Char('\n'), 0, 0).split(QLatin1Char(','));
        if (f.size() < 3) return;
        const int busy = f[0].trimmed().toInt();
        const int temp = f[1].trimmed().toInt();
        const double mib = f[2].trimmed().toDouble();
        m_load.append(busy);
        while (m_load.size() > 30) m_load.removeFirst();
        m_loadNow = tr("%1% busy · %2 °C").arg(busy).arg(temp);
        m_memory = mib > 0 ? QLocale().formattedDataSize(qint64(mib * 1048576.0), 0, QLocale::DataSizeTraditionalFormat) : QString();
        emit loadChanged();
    });
    p->start(kSmi, {QStringLiteral("--query-gpu=utilization.gpu,temperature.gpu,memory.total"), QStringLiteral("--format=csv,noheader,nounits")});
}
