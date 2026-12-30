// SPDX-License-Identifier: GPL-3.0-or-later
#include "thiscomputer.h"

#include "audiocontrol.h"
#include "backlight.h"
#include "btcontrol.h"
#include "checkid.h"
#include "clockswire.h"
#include "doctorapp.h"
#include "netcontrol.h"
#include "onstick.h"
#include "radioswitch.h"
#include "sysfacts.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QLocale>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTime>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

namespace {

const QString kDoctorHelper = QStringLiteral("/usr/libexec/zirah/zirah-doctor-helper");
const QString kInstallHelper = QStringLiteral("/usr/libexec/zirah/zirah-install-helper");
const QString kChecks = QStringLiteral("/var/lib/zirah/checks");
const QString kAvahi = QStringLiteral("org.freedesktop.Avahi");
const QString kAvahiBrowser = QStringLiteral("org.freedesktop.Avahi.ServiceBrowser");
const QString kUpdates = QStringLiteral("org.zirah.Updates"), kUpdatesPath = QStringLiteral("/org/zirah/Updates"),
              kUpdatesIface = QStringLiteral("org.zirah.Updates1");
const QStringList kTries{QStringLiteral("speakers"), QStringLiteral("mic"), QStringLiteral("camera"),
                         QStringLiteral("touchpad"), QStringLiteral("keys"), QStringLiteral("sleep")};

QString arch()
{
    const QString a = QSysInfo::currentCpuArchitecture();
    return a == QLatin1String("x86_64") ? QStringLiteral("x86-64") : a;
}

int readInt(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return -1;
    bool ok = false;
    const int v = QString::fromLatin1(f.read(64)).trimmed().toInt(&ok);
    return ok ? v : -1;
}

int kbdLight()
{
    const QDir leds(QStringLiteral("/sys/class/leds"));
    for (const QString &l : leds.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System))
        if (l.contains(QLatin1String("kbd_backlight"))) return readInt(leds.filePath(l) + QStringLiteral("/brightness"));
    return -1;
}

bool wifiBlocked()
{
    const radioswitch::State s = radioswitch::read(radioswitch::Kind::Wifi);
    return s.soft || s.hard;
}

int realOnes(const QVariantList &devices)
{
    int n = 0;
    for (const QVariant &v : devices) {
        const QVariantMap d = v.toMap();
        const QString name = d.value(QStringLiteral("name")).toString() + d.value(QStringLiteral("description")).toString();
        if (!name.contains(QLatin1String("Dummy"), Qt::CaseInsensitive)) ++n;
    }
    return n;
}

}   // namespace

ThisComputer *ThisComputer::instance()
{
    static ThisComputer *one = nullptr;
    if (!one) one = new ThisComputer(QCoreApplication::instance());
    return one;
}

ThisComputer::ThisComputer(QObject *parent) : QObject(parent)
{
    m_stick = zirah::tryingFromStick() || qEnvironmentVariableIsSet("ZIRAH_PC_CHECK_STICK");
    m_lookFor.setSingleShot(true);
    m_lookFor.setInterval(60 * 1000);
    connect(&m_lookFor, &QTimer::timeout, this, [this] {
        // The minute is up: what didn't answer stays "looking…"
        for (const QString &w : QStringList(m_waiting.begin(), m_waiting.end())) answered(w);
    });
    m_keepSoon.setSingleShot(true);
    m_keepSoon.setInterval(2500);
    connect(&m_keepSoon, &QTimer::timeout, this, [this] { writeKept(true); });
    m_keysTick.setInterval(200);
    connect(&m_keysTick, &QTimer::timeout, this, &ThisComputer::keysTick);
    m_longTick.setInterval(5000);
    connect(&m_longTick, &QTimer::timeout, this, &ThisComputer::longTick);
    m_addonPoll.setInterval(2000);
    connect(&m_addonPoll, &QTimer::timeout, this, &ThisComputer::askAddons);
    QDBusConnection::systemBus().connect(kUpdates, kUpdatesPath, kUpdatesIface, QStringLiteral("Changed"), this, SLOT(onUpdatesChanged()));
    // On the stick a report is found by this computer's id, which only the helper reads:
    // asked for only when the stick holds a report at all
    if (m_stick && !QDir(kChecks).entryList({QStringLiteral("c-*.json")}, QDir::Files).isEmpty()) withId([] {});
    else readEarlier();
}

ThisComputer::~ThisComputer()
{
    if (m_bt && m_bt->discovering()) m_bt->stopDiscovery();
}

double ThisComputer::progress() const
{
    if (m_state != QLatin1String("looking")) return m_state == QLatin1String("idle") ? 0 : 1;
    return m_asked > 0 ? 1.0 - double(m_waiting.size()) / double(m_asked + 1) : 0.05;
}

QVariantMap ThisComputer::computer() const
{
    const QJsonObject c = pc::computerOf(m_facts);
    QStringList gpus;
    for (const QJsonValue &v : c.value(QStringLiteral("gpu")).toArray()) gpus << v.toString();
    const QString name = (c.value(QStringLiteral("maker")).toString() + QLatin1Char(' ') + c.value(QStringLiteral("model")).toString()).simplified();
    return {{QStringLiteral("name"), name.isEmpty() ? tr("This computer") : name}, {QStringLiteral("cpu"), c.value(QStringLiteral("cpu")).toString()},
            {QStringLiteral("memory"), c.value(QStringLiteral("memory")).toString()}, {QStringLiteral("gpu"), gpus.join(QStringLiteral(" + "))},
            {QStringLiteral("wifi"), c.value(QStringLiteral("wifi")).toString()}, {QStringLiteral("chassis"), m_facts.chassis},
            {QStringLiteral("vm"), m_facts.virtualMachine}, {QStringLiteral("version"), zirah::osVersion()}};
}

QVariantMap ThisComputer::tried() const
{
    QVariantMap m;
    for (auto it = m_live.tried.begin(); it != m_live.tried.end(); ++it) m.insert(it.key(), it.value());
    return m;
}

QString ThisComputer::checkedWords() const
{
    if (m_made <= 0) return {};
    int tries = 0, done = 0;
    for (const QVariant &v : m_parts) {
        const QVariantMap p = v.toMap();
        if (!p.value(QStringLiteral("needsTry")).toBool()) continue;
        ++tries;
        if (!m_live.tried.value(p.value(QStringLiteral("key")).toString()).isEmpty()) ++done;
    }
    const int took = tookNow();
    const QString when = QLocale().toString(QDateTime::fromSecsSinceEpoch(m_made).time(), QLocale::ShortFormat);
    QString words = tr("Checked %1 · %2 min %3 s").arg(when).arg(took / 60).arg(took % 60);
    if (tries > 0) words += QStringLiteral(" · ") + tr("tries done: %1 of %2").arg(done).arg(tries);
    return words;
}

QString ThisComputer::reportText() const
{
    const int took = tookNow();
    return pc::reportText(m_facts, m_parts, zirah::osVersion(), arch(), m_made, took, m_stick);
}

QVariantMap ThisComputer::longRun() const
{
    const bool running = m_longTick.isActive();
    const int left = running ? qMax(0, int(m_longMinutes * 60 - m_longFor.elapsed() / 1000)) : 0;
    return {{QStringLiteral("running"), running},
            {QStringLiteral("minutes"), m_longMinutes},
            {QStringLiteral("secondsLeft"), left},
            {QStringLiteral("watched"), m_live.watchedMinutes},
            {QStringLiteral("drops"), m_longDrops},
            {QStringLiteral("longest"), m_longest},
            {QStringLiteral("missed"), m_missed},
            {QStringLiteral("batteryFrom"), m_batteryFrom},
            {QStringLiteral("batteryTo"), m_live.batteryPercent},
            {QStringLiteral("btOn"), m_btWasOn},
            {QStringLiteral("events"), m_events}};
}

QString ThisComputer::partName(const QString &key) const
{
    static const QHash<QString, const char *> names{
        {QStringLiteral("wifi"), QT_TR_NOOP("Wi-Fi")},          {QStringLiteral("bluetooth"), QT_TR_NOOP("Bluetooth")},
        {QStringLiteral("speakers"), QT_TR_NOOP("Speakers")},   {QStringLiteral("mic"), QT_TR_NOOP("Microphone")},
        {QStringLiteral("camera"), QT_TR_NOOP("Camera")},       {QStringLiteral("graphics"), QT_TR_NOOP("Graphics")},
        {QStringLiteral("touchpad"), QT_TR_NOOP("Touchpad")},   {QStringLiteral("keys"), QT_TR_NOOP("Keyboard keys")},
        {QStringLiteral("sleep"), QT_TR_NOOP("Sleep and wake")}, {QStringLiteral("battery"), QT_TR_NOOP("Battery")},
        {QStringLiteral("fingerprint"), QT_TR_NOOP("Fingerprint")}, {QStringLiteral("disk"), QT_TR_NOOP("Disk")},
        {QStringLiteral("secureboot"), QT_TR_NOOP("Secure Boot")}, {QStringLiteral("printers"), QT_TR_NOOP("Printers and scanners")},
    };
    const char *n = names.value(key);
    return n ? tr(n) : key;
}

int ThisComputer::tookNow() const
{
    if (m_tookSecs > 0) return m_tookSecs;
    return m_tookBefore + int(m_took.isValid() ? m_took.elapsed() / 1000 : 0);
}

// ---- the minute by itself ----

void ThisComputer::start(bool resume)
{
    if (m_state == QLatin1String("looking")) return;
    m_resumed = resume;
    m_state = QStringLiteral("looking");
    m_progressWords = tr("Looking at each part…");
    m_waiting.clear();
    m_asked = 0;
    if (!resume) {
        m_live = pc::Live();
        m_tookSecs = m_tookBefore = 0;
        m_made = QDateTime::currentSecsSinceEpoch();
        m_took.start();
        m_events.clear();
        m_longDrops = m_longest = m_missed = 0;
        m_batteryFrom = -1;
        m_sleepState.clear();
        m_wifiBack = -1;
    }
    m_live.stick = m_stick;
    emit changed();

    auto go = [this, resume] {
        if (resume) {
            // After the stick's restart (an add-on tried): what was answered before
            QFile f(keptPath());
            if (f.open(QIODevice::ReadOnly) && f.size() < 256 * 1024) {
                const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
                const QJsonObject t = o.value(QStringLiteral("tried")).toObject();
                for (auto it = t.begin(); it != t.end(); ++it)
                    if (kTries.contains(it.key())) m_live.tried.insert(it.key(), it.value().toString().left(16));
                m_made = QDateTime::fromString(o.value(QStringLiteral("made")).toString(), Qt::ISODate).toSecsSinceEpoch();
                m_tookBefore = o.value(QStringLiteral("took")).toInt();
                m_tookSecs = 0;
                const QJsonObject lr = o.value(QStringLiteral("longRun")).toObject();
                m_live.watchedMinutes = lr.value(QStringLiteral("minutes")).toInt();
                m_live.drops = m_longDrops = lr.value(QStringLiteral("drops")).toInt();
                m_live.longestDrop = m_longest = lr.value(QStringLiteral("longest")).toInt();
            }
            if (m_made <= 0) m_made = QDateTime::currentSecsSinceEpoch();
            m_took.start();
        }
        auto *w = new QFutureWatcher<pc::Facts>(this);
        connect(w, &QFutureWatcher<pc::Facts>::finished, this, [this, w] {
            w->deleteLater();
            m_facts = w->result();
            decide();
            ask();
        });
        w->setFuture(QtConcurrent::run([] { return pc::read(); }));
    };
    if (resume) withId(go);
    else go();
}

void ThisComputer::ask()
{
    m_waiting = {QStringLiteral("wifi"), QStringLiteral("bluetooth"), QStringLiteral("sound"), QStringLiteral("addons"),
                 QStringLiteral("fingerprint"), QStringLiteral("printers")};
    if (m_stick) m_waiting << QStringLiteral("disks");
    if (m_facts.secureBoot == 1) m_waiting << QStringLiteral("mok");
    m_asked = int(m_waiting.size());
    m_lookFor.start();
    readBattery();
    readFreeDrivers();

    // Wi-Fi: iwd looks for networks (only lists them: joining is the person's)
    if (!m_net) {
        m_net = new NetControl(this);
        connect(m_net, &NetControl::changed, this, [this] {
            m_live.iwd = m_net->wifiPresent();
            m_live.joined = !m_net->current().isEmpty();
            m_live.wired = m_net->wired().value(QStringLiteral("connected")).toBool();
            m_live.online = m_live.joined || m_live.wired;
            if (!m_net->scanning() && m_waiting.contains(QStringLiteral("wifi")) && (m_net->networks().size() > 0 || !m_net->wifiPresent())) {
                m_live.networks = int(m_net->networks().size());
                answered(QStringLiteral("wifi"));
            } else if (!m_waiting.contains(QStringLiteral("wifi"))) {
                m_live.networks = int(m_net->networks().size());
                decide();
            }
        });
    }
    QTimer::singleShot(600, this, [this] { if (m_net && m_net->wifiPresent() && m_net->powered()) m_net->scan(); });
    QTimer::singleShot(15000, this, [this] {
        if (!m_waiting.contains(QStringLiteral("wifi"))) return;
        m_live.networks = m_net && m_net->wifiPresent() ? int(m_net->networks().size()) : -1;
        answered(QStringLiteral("wifi"));
    });

    // Bluetooth: 20 seconds of looking for devices, then it stops
    if (!m_bt) {
        m_bt = new BtControl(this);
        connect(m_bt, &BtControl::changed, this, [this] {
            m_live.btPresent = m_bt->present();
            m_live.btPowered = m_bt->powered();
            if (m_bt->discovering()) m_live.btNearby = int(m_bt->nearby().size() + m_bt->devices().size());
        });
    }
    QTimer::singleShot(1500, this, [this] {
        if (m_bt && m_bt->present() && m_bt->powered()) m_bt->startDiscovery();
        else if (m_waiting.contains(QStringLiteral("bluetooth"))) {
            if (m_bt) { m_live.btPresent = m_bt->present(); m_live.btPowered = m_bt->powered(); }
            answered(QStringLiteral("bluetooth"));
        }
    });
    QTimer::singleShot(21500, this, [this] {
        if (!m_bt) return;
        m_live.btNearby = m_bt->present() && m_bt->powered() ? int(m_bt->nearby().size() + m_bt->devices().size()) : -1;
        if (m_bt->discovering()) m_bt->stopDiscovery();
        answered(QStringLiteral("bluetooth"));
    });

    // Sound: PipeWire's outputs and inputs (pw-dump)
    if (!m_audio) {
        m_audio = new AudioControl(this);
        connect(m_audio, &AudioControl::changed, this, [this] {
            m_live.outputs = realOnes(m_audio->outputs());
            m_live.inputs = realOnes(m_audio->inputs());
            answered(QStringLiteral("sound"));
        });
    }
    m_audio->refresh();
    QTimer::singleShot(5000, this, [this] {
        if (!m_waiting.contains(QStringLiteral("sound")) || !m_audio) return;
        m_live.outputs = realOnes(m_audio->outputs());
        m_live.inputs = realOnes(m_audio->inputs());
        answered(QStringLiteral("sound"));
    });

    askAddons();
    askDisks();
    askFingerprint();
    askMok();
    askPrinters();
}

void ThisComputer::answered(const QString &what)
{
    if (!m_waiting.remove(what)) return;
    static const QHash<QString, const char *> words{
        {QStringLiteral("wifi"), QT_TR_NOOP("Wi-Fi looked for networks")},
        {QStringLiteral("bluetooth"), QT_TR_NOOP("Bluetooth looked for devices")},
        {QStringLiteral("sound"), QT_TR_NOOP("Sound found its speakers and microphones")},
        {QStringLiteral("addons"), QT_TR_NOOP("Graphics looked for an add-on")},
        {QStringLiteral("disks"), QT_TR_NOOP("The disks were looked at")},
        {QStringLiteral("fingerprint"), QT_TR_NOOP("The fingerprint reader was looked for")},
        {QStringLiteral("printers"), QT_TR_NOOP("Printers and scanners were looked for nearby")},
        {QStringLiteral("mok"), QT_TR_NOOP("Secure Boot was asked about Zirah’s key")},
    };
    if (const char *w = words.value(what)) m_progressWords = tr(w);
    decide();
    if (!m_waiting.isEmpty()) return;
    m_lookFor.stop();
    bool open = false;
    for (const QVariant &v : m_parts)
        if (v.toMap().value(QStringLiteral("needsTry")).toBool() && v.toMap().value(QStringLiteral("verdict")).toString() == QLatin1String("untried")) open = true;
    m_state = open ? QStringLiteral("tries") : QStringLiteral("done");
    if (!open && m_tookSecs <= 0) m_tookSecs = tookNow();
    emit changed();
    keepSoon();
}

void ThisComputer::decide()
{
    QVariantList parts = pc::decide(m_facts, m_live);
    for (QVariant &v : parts) {
        QVariantMap p = v.toMap();
        p.insert(QStringLiteral("name"), partName(p.value(QStringLiteral("key")).toString()));
        // Still being asked: a part the services haven't answered for yet
        const QString k = p.value(QStringLiteral("key")).toString();
        const bool asking = (k == QLatin1String("wifi") && m_waiting.contains(QStringLiteral("wifi")))
                            || (k == QLatin1String("bluetooth") && m_waiting.contains(QStringLiteral("bluetooth")))
                            || ((k == QLatin1String("speakers") || k == QLatin1String("mic")) && m_waiting.contains(QStringLiteral("sound")))
                            || (k == QLatin1String("graphics") && m_waiting.contains(QStringLiteral("addons")))
                            || (k == QLatin1String("disk") && m_waiting.contains(QStringLiteral("disks")))
                            || (k == QLatin1String("fingerprint") && m_waiting.contains(QStringLiteral("fingerprint")))
                            || (k == QLatin1String("printers") && m_waiting.contains(QStringLiteral("printers")));
        p.insert(QStringLiteral("asking"), asking);
        v = p;
    }
    m_parts = parts;
    emit changed();
}

void ThisComputer::readBattery()
{
    const QDir ps(QStringLiteral("/sys/class/power_supply"));
    for (const QString &s : ps.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System)) {
        const QString at = ps.filePath(s);
        QFile t(at + QStringLiteral("/type"));
        if (!t.open(QIODevice::ReadOnly) || t.readAll().trimmed() != "Battery") continue;
        m_live.batteryPercent = readInt(at + QStringLiteral("/capacity"));
        int full = readInt(at + QStringLiteral("/energy_full")), design = readInt(at + QStringLiteral("/energy_full_design"));
        if (full <= 0 || design <= 0) { full = readInt(at + QStringLiteral("/charge_full")); design = readInt(at + QStringLiteral("/charge_full_design")); }
        if (full > 0 && design > 0) m_live.batteryHealth = qBound(1, qRound(100.0 * full / design), 100);
        return;
    }
}

void ThisComputer::readFreeDrivers()
{
    if (!m_live.freeDriverModels.isEmpty()) return;
    // The Printer drivers add-on's list: "maker|model<TAB>ppd<TAB>kind"
    QFile f(QStringLiteral("/usr/share/zirah/printers/free-drivers.tsv"));
    if (!f.open(QIODevice::ReadOnly)) return;
    QStringList models;
    while (!f.atEnd()) {
        const QByteArray l = f.readLine();
        const int tab = l.indexOf('\t');
        if (tab <= 0) continue;
        models << QString::fromUtf8(l.left(tab)).replace(QLatin1Char('|'), QLatin1Char(' ')).toLower().simplified();
    }
    m_live.freeDriverModels = models;
}

void ThisComputer::askAddons()
{
    QDBusMessage m = QDBusMessage::createMethodCall(kUpdates, kUpdatesPath, kUpdatesIface, QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        QByteArray json = r.isError() ? QByteArray() : r.value().toUtf8();
        if (json.isEmpty()) {
            QFile f(QStringLiteral("/run/zirah/addons.json"));
            if (f.open(QIODevice::ReadOnly) && f.size() < 1024 * 1024) json = f.readAll();
        }
        QJsonObject pick;
        bool unsupported = false;
        for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
            const QJsonObject a = v.toObject();
            if (!a.value(QStringLiteral("name")).toString().startsWith(QLatin1String("nvidia")) || !a.value(QStringLiteral("deviceFound")).toBool()) continue;
            if (a.value(QStringLiteral("cardUnsupported")).toBool()) unsupported = true;
            if (a.value(QStringLiteral("suits")).toString() == QLatin1String("no")) continue;
            if (pick.isEmpty() || a.value(QStringLiteral("suits")).toString() == QLatin1String("yes")) pick = a;
        }
        m_live.gpuAddon = pick.value(QStringLiteral("name")).toString();
        // What lands on the stick is the unpacked image (installedSize; the download is smaller)
        m_live.gpuAddonBytes = qint64(pick.value(QStringLiteral("installedSize")).toDouble(
            pick.value(QStringLiteral("downloadSize")).toDouble(pick.value(QStringLiteral("size")).toDouble())));
        const QString st = pick.value(QStringLiteral("state")).toString();
        m_live.gpuAddonState = pick.isEmpty() ? (unsupported ? QStringLiteral("unsupported") : QString())
                             : st == QLatin1String("bad") ? QStringLiteral("failed")
                             : st == QLatin1String("on") ? QStringLiteral("in-use")
                             : pick.value(QStringLiteral("installed")).toBool() ? QStringLiteral("installed") : QString();
        m_live.gpuAddonError = (pick.value(QStringLiteral("reason")).toString() + QLatin1Char(' ') + pick.value(QStringLiteral("detail")).toString()).trimmed();
        // The step's own add-on, while it comes onto the stick
        if (!m_addon.isEmpty() && m_addon.value(QStringLiteral("state")).toString() != QLatin1String("restarting")) {
            for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
                const QJsonObject a = v.toObject();
                if (a.value(QStringLiteral("name")).toString() != m_addon.value(QStringLiteral("name")).toString()) continue;
                const QString s = a.value(QStringLiteral("state")).toString();
                m_addon.insert(QStringLiteral("progress"), a.value(QStringLiteral("progress")).toInt());
                if (s == QLatin1String("installing") || (s == QLatin1String("none") && m_addon.value(QStringLiteral("state")) == QLatin1String("asking")))
                    m_addon.insert(QStringLiteral("state"), QStringLiteral("installing"));
                else if (s == QLatin1String("ready") || s == QLatin1String("waiting")) {
                    m_addon.insert(QStringLiteral("state"), QStringLiteral("ready"));
                    m_addonPoll.stop();
                } else if (s == QLatin1String("on")) {
                    m_addon.insert(QStringLiteral("state"), QStringLiteral("on"));
                    m_addonPoll.stop();
                } else if (s == QLatin1String("bad") || a.contains(QStringLiteral("error"))) {
                    m_addon.insert(QStringLiteral("state"), QStringLiteral("bad"));
                    m_addon.insert(QStringLiteral("error"), a.value(QStringLiteral("error")).toString(a.value(QStringLiteral("reason")).toString()));
                    m_addonPoll.stop();
                }
            }
        }
        answered(QStringLiteral("addons"));
        decide();
    });
}

void ThisComputer::onUpdatesChanged()
{
    if (!m_addon.isEmpty()) askAddons();
}

void ThisComputer::askDisks()
{
    if (!m_stick) return;
    // Install Zirah's own list (no password on the stick: 50-zirah-install-stick.rules)
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        if (st == QProcess::NormalExit && code == 0) {
            const QJsonDocument d = QJsonDocument::fromJson(p->readAllStandardOutput());
            if (d.isArray()) {
                m_live.disks = d.array();
                m_live.disksRead = true;
            }
        }
        answered(QStringLiteral("disks"));
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) { p->deleteLater(); answered(QStringLiteral("disks")); }
    });
    p->start(QStringLiteral("pkexec"), {kInstallHelper, QStringLiteral("list-disks")});
    QTimer::singleShot(45000, p, [p] { p->kill(); });
}

void ThisComputer::askFingerprint()
{
    // libfprint's own list of readers it knows it can't drive ("Known unsupported devices")
    QFile hw(QStringLiteral("/usr/lib/udev/hwdb.d/60-autosuspend-libfprint-2.hwdb"));
    if (hw.open(QIODevice::ReadOnly)) {
        bool unsupported = false;
        QStringList ids;
        while (!hw.atEnd()) {
            const QByteArray l = hw.readLine().trimmed();
            if (l.startsWith('#')) {
                if (l.toLower().contains("unsupported")) unsupported = true;
                else if (l.contains("Supported by")) unsupported = false;
                continue;
            }
            // usb:v27C6p538C*
            if (unsupported && l.startsWith("usb:v") && l.size() >= 14 && l.at(9) == 'p')
                ids << QString::fromLatin1(l.mid(5, 4) + ':' + l.mid(10, 4)).toLower();
        }
        m_live.fpUnsupportedIds = ids;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security/Fingers"),
                                                    QStringLiteral("org.zirah.Security.Fingers1"), QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        const QJsonObject reader = r.isError() ? QJsonObject() : QJsonDocument::fromJson(r.value().toUtf8()).object().value(QStringLiteral("reader")).toObject();
        m_live.fpPresent = reader.value(QStringLiteral("present")).toBool();
        m_live.fpName = reader.value(QStringLiteral("name")).toString().left(60);
        answered(QStringLiteral("fingerprint"));
    });
}

void ThisComputer::askMok()
{
    if (m_facts.secureBoot != 1) return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int, QProcess::ExitStatus) {
        p->deleteLater();
        const QByteArray out = p->readAllStandardOutput() + p->readAllStandardError();
        m_live.mokEnrolled = out.contains("is already enrolled") ? 1 : out.contains("is not enrolled") ? 0 : -1;
        answered(QStringLiteral("mok"));
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) { p->deleteLater(); answered(QStringLiteral("mok")); }
    });
    p->start(QStringLiteral("mokutil"), {QStringLiteral("--test-key"), QStringLiteral("/usr/share/zirah/secureboot/zirah-mok.der")});
}

void ThisComputer::askPrinters()
{
    m_printers.clear();
    m_scanners.clear();
    QDBusConnection bus = QDBusConnection::systemBus();
    // Every browser's items, from before its path is known (Avahi can answer first)
    bus.connect(kAvahi, QString(), kAvahiBrowser, QStringLiteral("ItemNew"), this, SLOT(onAvahiItem(int,int,QString,QString,QString,uint)));
    for (const QString &type : {QStringLiteral("_ipp._tcp"), QStringLiteral("_ipps._tcp"), QStringLiteral("_uscan._tcp"), QStringLiteral("_uscans._tcp")}) {
        QDBusMessage m = QDBusMessage::createMethodCall(kAvahi, QStringLiteral("/"), QStringLiteral("org.freedesktop.Avahi.Server"), QStringLiteral("ServiceBrowserNew"));
        m << -1 << -1 << type << QStringLiteral("local") << 0u;
        auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m, 5000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> r = *w;
            if (!r.isError()) m_browsers << r.value().path();
        });
    }
    QTimer::singleShot(9000, this, [this] {
        QDBusConnection bus = QDBusConnection::systemBus();
        for (const QString &path : std::as_const(m_browsers))
            bus.asyncCall(QDBusMessage::createMethodCall(kAvahi, path, kAvahiBrowser, QStringLiteral("Free")));
        m_browsers.clear();
        bus.disconnect(kAvahi, QString(), kAvahiBrowser, QStringLiteral("ItemNew"), this, SLOT(onAvahiItem(int,int,QString,QString,QString,uint)));
        m_live.netPrinters = int(m_printers.size());
        m_live.netScanners = int(m_scanners.size());
        answered(QStringLiteral("printers"));
    });
}

void ThisComputer::onAvahiItem(int, int, const QString &name, const QString &type, const QString &, uint flags)
{
    if (flags & (8 | 16)) return;   // this computer's own
    if (type.startsWith(QLatin1String("_ipp"))) m_printers.insert(name);
    else m_scanners.insert(name);
}

// ---- the tries ----

void ThisComputer::answer(const QString &key, const QString &value)
{
    if (!kTries.contains(key) || value.size() > 16) return;
    if (value.isEmpty()) m_live.tried.remove(key);
    else m_live.tried.insert(key, value);
    decide();
    keepSoon();
}

void ThisComputer::finishTries()
{
    if (m_state == QLatin1String("looking")) return;
    if (m_keysTick.isActive()) finishKeys();
    m_state = QStringLiteral("done");
    if (m_tookSecs <= 0) m_tookSecs = tookNow();
    emit changed();
    writeKept(true);
}

void ThisComputer::openCamera()
{
    DoctorApp::instance()->openApp(QStringLiteral("org.zirah.Camera"));
}

void ThisComputer::startKeys()
{
    m_keys.clear();
    auto tile = [this](const QString &id, const QString &icon, const QString &label) {
        m_keys << QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("icon"), icon}, {QStringLiteral("label"), label}, {QStringLiteral("done"), false}};
    };
    const zirah::backlight::Lamp lamp = zirah::backlight::read();
    if (lamp.present()) {
        tile(QStringLiteral("darker"), QStringLiteral("sunlow"), tr("Darker"));
        tile(QStringLiteral("brighter"), QStringLiteral("sun"), tr("Brighter"));
        m_light = lamp.now;
    }
    if (m_audio && !m_audio->outputs().isEmpty()) {
        tile(QStringLiteral("quieter"), QStringLiteral("voldown"), tr("Quieter"));
        tile(QStringLiteral("louder"), QStringLiteral("volup"), tr("Louder"));
        tile(QStringLiteral("mute"), QStringLiteral("mute"), tr("Mute"));
        m_volume = m_audio->output().value(QStringLiteral("volume")).toInt();
        m_muted = m_audio->output().value(QStringLiteral("muted")).toBool();
        m_audio->setWatching(true);
    }
    if (m_audio && !m_audio->inputs().isEmpty()) {
        tile(QStringLiteral("micoff"), QStringLiteral("micoff"), tr("Mic off"));
        m_micMuted = m_audio->input().value(QStringLiteral("muted")).toBool();
    }
    if (!m_facts.wifiInterfaces.isEmpty()) {
        tile(QStringLiteral("radio"), QStringLiteral("wifi"), tr("Wi-Fi"));
        m_wifiOff = wifiBlocked();
    }
    if (m_facts.keyboardLight) {
        tile(QStringLiteral("kbdlight"), QStringLiteral("kblight"), tr("Key light"));
        m_kbdLight = kbdLight();
    }
    m_keysTick.start();
    emit changed();
}

void ThisComputer::keysTick()
{
    auto mark = [this](const QString &id) {
        for (QVariant &v : m_keys) {
            QVariantMap k = v.toMap();
            if (k.value(QStringLiteral("id")).toString() == id && !k.value(QStringLiteral("done")).toBool()) {
                k.insert(QStringLiteral("done"), true);
                v = k;
                emit changed();
            }
        }
    };
    const zirah::backlight::Lamp lamp = zirah::backlight::read();
    if (lamp.present() && m_light >= 0 && lamp.now != m_light) {
        mark(lamp.now < m_light ? QStringLiteral("darker") : QStringLiteral("brighter"));
        m_light = lamp.now;
    }
    if (m_audio) {
        const QVariantMap out = m_audio->output(), in = m_audio->input();
        const int vol = out.value(QStringLiteral("volume")).toInt();
        if (!out.isEmpty() && m_volume >= 0 && vol != m_volume) { mark(vol < m_volume ? QStringLiteral("quieter") : QStringLiteral("louder")); m_volume = vol; }
        if (!out.isEmpty() && out.value(QStringLiteral("muted")).toBool() != m_muted) { mark(QStringLiteral("mute")); m_muted = !m_muted; }
        if (!in.isEmpty() && in.value(QStringLiteral("muted")).toBool() != m_micMuted) { mark(QStringLiteral("micoff")); m_micMuted = !m_micMuted; }
    }
    if (!m_facts.wifiInterfaces.isEmpty() && wifiBlocked() != m_wifiOff) { mark(QStringLiteral("radio")); m_wifiOff = !m_wifiOff; }
    if (m_facts.keyboardLight) {
        const int k = kbdLight();
        if (k != m_kbdLight) { mark(QStringLiteral("kbdlight")); m_kbdLight = k; }
    }
}

void ThisComputer::finishKeys()
{
    m_keysTick.stop();
    if (m_audio) m_audio->setWatching(false);
    int done = 0;
    for (const QVariant &v : std::as_const(m_keys)) done += v.toMap().value(QStringLiteral("done")).toBool();
    answer(QStringLiteral("keys"), QStringLiteral("%1/%2").arg(done).arg(m_keys.size()));
    emit changed();
}

void ThisComputer::testSleep()
{
    if (m_wake) return;
    m_sleepState = QStringLiteral("sleeping");
    m_sleepWords.clear();
    m_wifiBack = -1;
    m_wakeLine.clear();
    emit changed();
    keep();   // in case it never wakes: what was found so far is on the stick
    m_wake = new QLocalSocket(this);
    auto failed = [this](const QString &words) {
        m_sleepState = QStringLiteral("error");
        m_sleepWords = words;
        if (m_wake) m_wake->deleteLater();
        emit changed();
    };
    connect(m_wake, &QLocalSocket::connected, this, [this] {
        m_wake->write(QJsonDocument(QJsonObject{{"op", "test"}, {"seconds", 20}}).toJson(QJsonDocument::Compact) + '\n');
    });
    connect(m_wake, &QLocalSocket::readyRead, this, [this, failed] {
        m_wakeLine += m_wake->readAll();
        if (!m_wakeLine.contains('\n')) return;
        const QJsonObject o = QJsonDocument::fromJson(m_wakeLine.left(m_wakeLine.indexOf('\n'))).object();
        m_wake->deleteLater();
        if (!o.value(QStringLiteral("ok")).toBool()) {
            const QString e = o.value(QStringLiteral("error")).toString();
            failed(e.contains(QLatin1String("moment ago")) ? tr("It slept a moment ago. Try again in two minutes.")
                   : e.contains(QLatin1String("at the computer")) ? tr("Only the person at the computer can try sleep.")
                                                                    : tr("Sleep couldn’t be tried just now."));
            return;
        }
        const QJsonObject t = o.value(QStringLiteral("test")).toObject();
        const QString result = !t.value(QStringLiteral("didSleep")).toBool() ? QStringLiteral("nosleep")
                             : t.value(QStringLiteral("onTime")).toBool()   ? QStringLiteral("woke")
                                                                            : QStringLiteral("late");
        m_sleepState = result;
        answer(QStringLiteral("sleep"), result);
        // Does Wi-Fi come back? Counted from now, for a minute
        m_since.start();
        if (m_net && !m_live.joined) {
            auto *tick = new QTimer(this);
            tick->setInterval(500);
            connect(tick, &QTimer::timeout, this, [this, tick] {
                if (m_net && !m_net->current().isEmpty()) {
                    m_wifiBack = int(m_since.elapsed() / 1000);
                    emit changed();
                    tick->deleteLater();
                } else if (m_since.elapsed() > 60000) tick->deleteLater();
            });
            tick->start();
        } else if (m_net && !m_net->current().isEmpty()) {
            // Joined before: watch it drop and come back
            auto *tick = new QTimer(this);
            tick->setInterval(500);
            connect(tick, &QTimer::timeout, this, [this, tick] {
                if (m_net && m_net->state() == QLatin1String("connected")) {
                    m_wifiBack = int(m_since.elapsed() / 1000);
                    emit changed();
                    tick->deleteLater();
                } else if (m_since.elapsed() > 60000) tick->deleteLater();
            });
            QTimer::singleShot(1500, tick, [tick] { tick->start(); });
        }
        emit changed();
    });
    connect(m_wake, &QLocalSocket::errorOccurred, this, [this, failed](QLocalSocket::LocalSocketError) {
        if (m_sleepState == QLatin1String("sleeping")) failed(tr("Sleep couldn’t be tried just now."));
    });
    m_wake->connectToServer(clocks::wakeSocketPath());
    QTimer::singleShot(180000, m_wake, [this, failed] { if (m_sleepState == QLatin1String("sleeping")) failed(tr("It didn’t answer after sleeping.")); });
}

// ---- leaving it running ----

QString ThisComputer::gateway() const
{
    // The router: the default route's gateway (/proc/net/route, little-endian hex)
    QFile f(QStringLiteral("/proc/net/route"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    for (const QByteArray &l : f.readAll().split('\n')) {
        const QList<QByteArray> c = l.simplified().split(' ');
        if (c.size() < 3 || c.at(1) != "00000000") continue;
        bool ok = false;
        const quint32 g = c.at(2).toUInt(&ok, 16);
        if (!ok || g == 0) continue;
        return QStringLiteral("%1.%2.%3.%4").arg(g & 0xff).arg((g >> 8) & 0xff).arg((g >> 16) & 0xff).arg((g >> 24) & 0xff);
    }
    return {};
}

void ThisComputer::startLongRun(int minutes)
{
    if (m_longTick.isActive()) return;
    m_longMinutes = qBound(1, minutes, 60);
    m_longDrops = m_longest = m_missed = 0;
    m_events.clear();
    readBattery();
    m_batteryFrom = m_live.batteryPercent;
    m_longWasUp = m_net && m_net->state() == QLatin1String("connected");
    m_btWasOn = m_bt && m_bt->present() && m_bt->powered();
    m_longFor.start();
    m_longTick.start();
    const QString at = QLocale().toString(QTime::currentTime(), QLocale::ShortFormat);
    m_events << QVariantMap{{QStringLiteral("at"), at}, {QStringLiteral("tone"), QStringLiteral("info")},
                            {QStringLiteral("words"), m_longWasUp ? tr("Started, with Wi-Fi joined") : tr("Started; Wi-Fi isn’t joined, so only the card is watched")}};
    emit changed();
}

void ThisComputer::longTick()
{
    const QString at = QLocale().toString(QTime::currentTime(), QLocale::ShortFormat);
    const bool up = m_net && m_net->state() == QLatin1String("connected");
    if (m_longWasUp && !up) {
        m_downFor.start();
        m_events << QVariantMap{{QStringLiteral("at"), at}, {QStringLiteral("tone"), QStringLiteral("warn")}, {QStringLiteral("words"), tr("The Wi-Fi card fell over")}};
    } else if (!m_longWasUp && up && m_downFor.isValid()) {
        const int secs = qMax(1, int(m_downFor.elapsed() / 1000));
        ++m_longDrops;
        m_longest = qMax(m_longest, secs);
        m_downFor.invalidate();
        m_events << QVariantMap{{QStringLiteral("at"), at}, {QStringLiteral("tone"), QStringLiteral("ok")},
                                {QStringLiteral("words"), tr("Back by itself in %n second(s)", nullptr, secs)}};
    }
    m_longWasUp = up;
    const bool btOn = m_bt && m_bt->present() && m_bt->powered();
    if (m_btWasOn && !btOn) m_events << QVariantMap{{QStringLiteral("at"), at}, {QStringLiteral("tone"), QStringLiteral("warn")}, {QStringLiteral("words"), tr("Bluetooth went off")}};
    m_btWasOn = btOn;
    // Kept busy with the router only: one ping, never the internet
    const QString gw = up ? gateway() : QString();
    if (!gw.isEmpty() && !m_ping) {
        m_ping = new QProcess(this);
        connect(m_ping, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
            if (code != 0) ++m_missed;
            m_ping->deleteLater();
        });
        m_ping->start(QStringLiteral("ping"), {QStringLiteral("-n"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("3"), QStringLiteral("-W"), QStringLiteral("2"), gw});
    }
    if (m_longFor.elapsed() >= qint64(m_longMinutes) * 60 * 1000) stopLongRun();
    else emit changed();
}

void ThisComputer::stopLongRun()
{
    if (!m_longTick.isActive()) return;
    m_longTick.stop();
    readBattery();
    m_live.watchedMinutes = qMax(1, int(m_longFor.elapsed() / 60000));
    m_live.drops = m_longDrops;
    m_live.longestDrop = m_longest;
    const QString at = QLocale().toString(QTime::currentTime(), QLocale::ShortFormat);
    m_events << QVariantMap{{QStringLiteral("at"), at}, {QStringLiteral("tone"), QStringLiteral("info")},
                            {QStringLiteral("words"), tr("Stopped after %n minute(s)", nullptr, m_live.watchedMinutes)}};
    decide();
    keepSoon();
}

// ---- steps ----

void ThisComputer::doStep(const QString &id)
{
    if (id.startsWith(QLatin1String("addon:"))) {
        const QString name = id.mid(6);
        // From a DVD or Ventoy: the add-on needs a restart, which forgets it (ComputerPage says so)
        if (m_stick && !zirah::readOnlyStart().isEmpty()) return;
        if (!m_stick) {
            DoctorApp::instance()->openSettings(name == QLatin1String("printer-drivers") ? QStringLiteral("printers") : QStringLiteral("drivers"));
            return;
        }
        m_addon = {{QStringLiteral("name"), name}, {QStringLiteral("state"), QStringLiteral("asking")}, {QStringLiteral("progress"), 0},
                   {QStringLiteral("mb"), qRound(double(m_live.gpuAddonBytes) / 1e6)}};
        emit changed();
        QDBusMessage m = QDBusMessage::createMethodCall(kUpdates, kUpdatesPath, kUpdatesIface, QStringLiteral("InstallAddon"));
        m << name;
        m.setInteractiveAuthorizationAllowed(true);
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 60000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            const QDBusPendingReply<> r = *w;
            if (r.isError()) {
                m_addon.insert(QStringLiteral("state"), QStringLiteral("bad"));
                m_addon.insert(QStringLiteral("error"), r.error().type() == QDBusError::AccessDenied ? tr("The stick didn’t allow it.")
                                                                                                    : tr("Zirah’s updates service didn’t answer."));
                emit changed();
                return;
            }
            m_addonPoll.start();
            askAddons();
        });
    } else if (id == QLatin1String("radio-wifi")) {
        if (m_net) m_net->setPowered(true);
        QTimer::singleShot(2500, this, [this] { start(true); });
    } else if (id == QLatin1String("radio-bluetooth")) {
        if (m_bt) m_bt->setPowered(true);
        QTimer::singleShot(2500, this, [this] { start(true); });
    }
}

void ThisComputer::restartForAddon()
{
    if (m_addon.value(QStringLiteral("state")).toString() != QLatin1String("ready")) return;
    const QString name = m_addon.value(QStringLiteral("name")).toString();
    m_addon.insert(QStringLiteral("state"), QStringLiteral("restarting"));
    emit changed();
    writeKept(true);
    withId([this, name] {
        auto *p = new QProcess(this);
        connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
            p->deleteLater();
            if (code != 0) {
                m_addon.insert(QStringLiteral("state"), QStringLiteral("ready"));
                m_addon.insert(QStringLiteral("error"), tr("The stick couldn’t note where the check was."));
                emit changed();
                return;
            }
            // The stick starts again; the check opens where it was (welcome-helper: the resume note)
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                            QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Reboot"));
            m << true;
            m.setInteractiveAuthorizationAllowed(true);
            QDBusConnection::systemBus().asyncCall(m);
        });
        p->start(QStringLiteral("pkexec"), {kDoctorHelper, QStringLiteral("check-restart"), name});
    });
}

// ---- the report ----

QString ThisComputer::keptPath() const
{
    if (m_stick) return m_id.isEmpty() ? QString() : kChecks + QLatin1Char('/') + m_id + QStringLiteral(".json");
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/doctor/check.json");
}

void ThisComputer::withId(const std::function<void()> &then)
{
    if (!m_id.isEmpty()) { then(); return; }
    if (!m_stick) {
        // Off the stick nobody needs it to be secret: the numbers a person can read
        m_id = QString::fromStdString(zirah::checkid::thisComputer());
        then();
        return;
    }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, then](int code, QProcess::ExitStatus) {
        p->deleteLater();
        const QByteArray out = p->readAllStandardOutput().trimmed();
        if (code == 0 && zirah::checkid::valid(out.toStdString())) m_id = QString::fromLatin1(out);
        readEarlier();
        then();
    });
    p->start(QStringLiteral("pkexec"), {kDoctorHelper, QStringLiteral("check-id")});
}

void ThisComputer::keepSoon()
{
    if (m_state != QLatin1String("looking")) m_keepSoon.start();
}

void ThisComputer::keep()
{
    m_keepSoon.stop();
    writeKept(false);
}

void ThisComputer::writeKept(bool quiet)
{
    if (m_made <= 0 || m_parts.isEmpty()) return;
    withId([this, quiet] {
        if (m_id.isEmpty()) {
            m_kept = QStringLiteral("failed");
            emit changed();
            return;
        }
        const int took = tookNow();
        QJsonObject o = pc::report(m_id, m_facts, m_parts, zirah::osVersion(), arch(), m_stick, m_made, took, reportText());
        QJsonObject t;
        for (auto it = m_live.tried.begin(); it != m_live.tried.end(); ++it) t.insert(it.key(), it.value());
        o.insert(QStringLiteral("tried"), t);
        if (m_live.watchedMinutes > 0)
            o.insert(QStringLiteral("longRun"), QJsonObject{{"minutes", m_live.watchedMinutes}, {"drops", m_live.drops}, {"longest", m_live.longestDrop}});
        // On the public list already (the problem report window wrote its number and the
        // key that takes the row off again into the kept copy): it stays with the report
        {
            QFile was(keptPath());
            if (was.open(QIODevice::ReadOnly) && was.size() <= 256 * 1024) {
                const QJsonObject w = QJsonDocument::fromJson(was.readAll()).object();
                if (w.value(QStringLiteral("listed")).isObject()) o.insert(QStringLiteral("listed"), w.value(QStringLiteral("listed")));
            }
        }
        const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
        if (!m_stick) {
            const QString path = keptPath();
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path + QStringLiteral(".new"));
            const bool ok = f.open(QIODevice::WriteOnly) && f.write(json) == json.size() && f.flush();
            f.close();
            m_kept = ok && (QFile::remove(path) || !QFile::exists(path)) && QFile::rename(path + QStringLiteral(".new"), path) ? QStringLiteral("home") : QStringLiteral("failed");
            emit changed();
            return;
        }
        auto *p = new QProcess(this);
        connect(p, &QProcess::finished, this, [this, p, quiet](int code, QProcess::ExitStatus) {
            p->deleteLater();
            m_kept = code == 0 ? QStringLiteral("stick") : QStringLiteral("failed");
            if (code != 0 && !quiet) DoctorApp::instance()->say(tr("The report couldn’t be kept on the stick."));
            emit changed();
        });
        p->start(QStringLiteral("pkexec"), {kDoctorHelper, QStringLiteral("check-keep")});
        p->write(json);
        p->closeWriteChannel();
    });
}

void ThisComputer::forget()
{
    auto done = [this] {
        m_kept.clear();
        m_earlier.clear();
        DoctorApp::instance()->say(tr("The report is gone from the stick."));
        emit changed();
    };
    if (!m_stick) {
        QFile::remove(keptPath());
        m_kept.clear();
        m_earlier.clear();
        emit changed();
        return;
    }
    withId([this, done] {
        auto *p = new QProcess(this);
        connect(p, &QProcess::finished, this, [p, done](int, QProcess::ExitStatus) { p->deleteLater(); done(); });
        p->start(QStringLiteral("pkexec"), {kDoctorHelper, QStringLiteral("check-forget")});
    });
}

void ThisComputer::saveCopy()
{
    // The desktop's own file chooser (Zirah's portal): the stick's guest has its home
    // in memory, so the copy goes wherever the person picks (another stick, a drive)
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString token = QStringLiteral("zirahcheck%1").arg(QRandomGenerator::global()->bounded(1000000));
    const QString sender = bus.baseService().mid(1).replace(u'.', u'_');
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token),
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"), this, SLOT(onPortalSaved(uint,QVariantMap)));
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), QStringLiteral("SaveFile"));
    QString name = computer().value(QStringLiteral("name")).toString();
    name.replace(QLatin1Char('/'), QLatin1Char('-'));
    m << QString() << tr("Save a copy of the report")
      << QVariantMap{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true},
                     {QStringLiteral("current_name"), tr("Zirah check – %1.txt").arg(name)}};
    bus.asyncCall(m);
}

void ThisComputer::onPortalSaved(uint response, const QVariantMap &results)
{
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (response != 0 || uris.isEmpty()) return;
    QFile f(QUrl(uris.first()).toLocalFile());
    const QByteArray text = reportText().toUtf8() + '\n';
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text) == text.size()) DoctorApp::instance()->say(tr("A copy of the report was saved."));
    else DoctorApp::instance()->say(tr("The copy couldn’t be saved there."));
}

void ThisComputer::send()
{
    // Kept first: the problem report window reads the kept file, and sends nothing until Send there
    m_keepSoon.stop();
    withId([this] {
        writeKept(false);
        QTimer::singleShot(1500, this, [this] {
            const QString path = keptPath();
            if (path.isEmpty() || !QFile::exists(path)) {
                DoctorApp::instance()->say(tr("Keep the report first: it couldn’t be written."));
                return;
            }
            if (!QProcess::startDetached(QStringLiteral("zirah-problems"), {QStringLiteral("--check"), path}))
                DoctorApp::instance()->say(tr("The problem report window couldn’t open."));
        });
    });
}

void ThisComputer::readEarlier()
{
    // A check from before: on the stick, this computer's from an earlier start; once
    // installed, the one Install Zirah took along (/var/lib/zirah/checks), or the person's own
    QStringList paths;
    if (m_stick) {
        if (!m_id.isEmpty()) paths << kChecks + QLatin1Char('/') + m_id + QStringLiteral(".json");
    } else {
        paths << keptPath();
        const QDir d(kChecks);
        for (const QFileInfo &fi : d.entryInfoList({QStringLiteral("c-*.json")}, QDir::Files, QDir::Time)) paths << fi.filePath();
    }
    for (const QString &path : std::as_const(paths)) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (o.value(QStringLiteral("format")).toInt() != 1) continue;
        QVariantList parts;
        for (const QJsonValue &v : o.value(QStringLiteral("parts")).toArray()) parts << v.toObject().toVariantMap();
        const QDateTime made = QDateTime::fromString(o.value(QStringLiteral("made")).toString(), Qt::ISODate);
        m_earlier = {{QStringLiteral("path"), path}, {QStringLiteral("made"), QLocale().toString(made.toLocalTime(), QLocale::ShortFormat)},
                     {QStringLiteral("fromStick"), o.value(QStringLiteral("fromStick")).toBool()}, {QStringLiteral("zirah"), o.value(QStringLiteral("zirah")).toString()},
                     {QStringLiteral("counts"), pc::counts(parts)}, {QStringLiteral("text"), o.value(QStringLiteral("text")).toString()},
                     {QStringLiteral("listed"), o.value(QStringLiteral("listed")).toObject().value(QStringLiteral("number")).toString()}};
        if (m_stick || path == keptPath()) m_kept = m_stick ? QStringLiteral("stick") : QStringLiteral("home");
        emit changed();
        return;
    }
}
