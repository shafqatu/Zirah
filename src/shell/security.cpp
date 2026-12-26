#include "security.h"
#include "devboard.h"
#include "lendinfo.h"
#include "notifications.h"
#include "remotedesktop.h"
#include "shell.h"
#include "travelguard.h"
#include "trust.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <unistd.h>

namespace {
const QString kService = QStringLiteral("org.zirah.Security");
const QString kPath = QStringLiteral("/org/zirah/Security");
const QString kInterface = QStringLiteral("org.zirah.Security1");
SecurityAgent *s_instance = nullptr;

QDBusMessage method(const QString &name) { return QDBusMessage::createMethodCall(kService, kPath, kInterface, name); }

// What a USB device can do, from its interfaces (class:subclass:protocol)
QString usbKind(const QString &rule, const QMap<QString, QString> &attributes)
{
    QString ifaces = attributes.value(QStringLiteral("with-interface"));
    if (ifaces.isEmpty()) ifaces = rule.section(QStringLiteral("with-interface"), 1);
    static const QRegularExpression triple(QStringLiteral("\\b([0-9a-f]{2}):([0-9a-f]{2}):([0-9a-f]{2})\\b"));
    bool types = false, network = false, unknown = false, any = false;
    for (auto m = triple.globalMatch(ifaces.toLower()); m.hasNext();) {
        const auto x = m.next();
        const QString cls = x.captured(1), sub = x.captured(2), proto = x.captured(3);
        any = true;
        if (cls == QLatin1String("03")) types |= !(sub == QLatin1String("01") && proto == QLatin1String("02"));   // only a plain mouse can't type
        else if (cls == QLatin1String("02") || cls == QLatin1String("0a")) network = true;                       // modems, network adapters
        else if (cls == QLatin1String("e0")) network |= !(sub == QLatin1String("01") && proto == QLatin1String("01"));   // RNDIS; Bluetooth adapters are fine
        else if (cls == QLatin1String("ef") && sub == QLatin1String("04")) network = true;                       // RNDIS
        else if (cls == QLatin1String("ff")) unknown = true;                                                    // vendor's own: can't tell
    }
    if (types) return QStringLiteral("keyboard");
    if (network) return QStringLiteral("network");
    if (unknown || !any) return QStringLiteral("unknown");
    return QStringLiteral("other");
}

QString usbName(const QString &rule, const QMap<QString, QString> &attributes)
{
    QString name = attributes.value(QStringLiteral("name")).trimmed();
    if (name.isEmpty()) {
        const int at = rule.indexOf(QLatin1String("name \""));
        if (at >= 0) name = rule.mid(at + 6).section(u'"', 0, 0).trimmed();
    }
    return name;
}
}   // namespace

SecurityAgent::SecurityAgent(QObject *parent) : QObject(parent)
{
    s_instance = this;
    qDBusRegisterMetaType<QMap<QString, QString>>();
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kService, kPath, kInterface, QStringLiteral("Ask"), this, SLOT(onAsk(QString,QString)));
    bus.connect(kService, kPath, kInterface, QStringLiteral("AskDone"), this, SLOT(onAskDone(QString)));
    bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    // Giving a USB device to a virtual machine asks here first (src/lockers/
    // vmusb.cpp). Only from the helper's own bus name, which only root may own;
    // the helper takes the answer only from this shell (kernel-protected)
    bus.connect(QStringLiteral("org.zirah.VmUsb"), QStringLiteral("/org/zirah/VmUsb"), QStringLiteral("org.zirah.VmUsb1"),
                QStringLiteral("Asked"), this, SLOT(onGiveAsked(QString,uint)));
    bus.connect(QStringLiteral("org.zirah.VmUsb"), QStringLiteral("/org/zirah/VmUsb"), QStringLiteral("org.zirah.VmUsb1"),
                QStringLiteral("Closed"), this, SLOT(onGiveClosed(QString)));
    bus.connect(QStringLiteral("org.usbguard1"), QStringLiteral("/org/usbguard1/Devices"), QStringLiteral("org.usbguard.Devices1"),
                QStringLiteral("DevicePresenceChanged"), this, SLOT(onUsbPresence(uint,uint,uint,QString,QMap<QString,QString>)));

    // For pictures: made-up questions from a file (a JSON list, as Questions() gives)
    if (const QString sample = qEnvironmentVariable("ZIRAH_SECURITY_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            m_sample = true;
            const qint64 now = QDateTime::currentSecsSinceEpoch();
            for (const QVariant &v : QJsonDocument::fromJson(f.readAll()).toVariant().toList()) {
                QVariantMap q = v.toMap();
                if (!q.contains(QStringLiteral("source"))) q.insert(QStringLiteral("source"), QStringLiteral("net"));
                if (q.contains(QStringLiteral("deadlineIn"))) q.insert(QStringLiteral("deadline"), now + q.take(QStringLiteral("deadlineIn")).toLongLong());
                addQuestion(q);
            }
        }
    }
    // Questions asked before the shell started
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(method(QStringLiteral("Questions"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        for (const QVariant &v : QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).toVariant().toList()) {
            QVariantMap q = v.toMap();
            q.insert(QStringLiteral("source"), QStringLiteral("net"));
            addQuestion(q);
        }
    });
    refreshStatus();

    // Devices plugged in while locked ask once the screen is unlocked; those
    // plugged in while this session wasn't in front, once it is
    m_unlockPoll.setInterval(2000);
    connect(&m_unlockPoll, &QTimer::timeout, this, [this] {
        if (!sessionActive() || locked()) return;
        m_unlockPoll.stop();
        const QList<Usb> waiting = m_waitingUnlock;
        m_waitingUnlock.clear();
        for (const Usb &d : waiting) askUsb(d);
        askWaitingUsb();
    });
    // Devices plugged in at the sign-in screen, before this shell was here
    if (!m_sample) {
        if (sessionActive() && !locked()) askWaitingUsb();
        else m_unlockPoll.start();
    }
}

void SecurityAgent::askWaitingUsb()
{
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(method(QStringLiteral("UsbWaiting"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        for (const QVariant &v : QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).toVariant().toList()) {
            const QVariantMap o = v.toMap();
            const uint id = o.value(QStringLiteral("id")).toUInt();
            const QString rule = o.value(QStringLiteral("rule")).toString();
            QMap<QString, QString> attributes;
            const QVariantMap a = o.value(QStringLiteral("attributes")).toMap();
            for (auto it = a.cbegin(); it != a.cend(); ++it) attributes.insert(it.key(), it.value().toString());
            if (id == 0 || rule.isEmpty()) continue;
            // Asked as after unlocking (whatever its kind: nobody was here when it
            // went in), with its own title. A card already up for it stays the
            // one card: addQuestion keeps ids apart
            askUsb(Usb{id, usbName(rule, attributes), usbKind(rule, attributes), true,
                        zirah::devboard::attribute(rule, attributes, QStringLiteral("id")), true, o.value(QStringLiteral("typing")).toBool()});
        }
    });
}

SecurityAgent *SecurityAgent::instance() { return s_instance; }

void SecurityAgent::onGiveAsked(const QString &id, uint uid)
{
    // Every session hears the helper; each shows only its own person's
    if (uid != uint(::getuid()) || id.isEmpty() || id.size() > 64) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.VmUsb"), QStringLiteral("/org/zirah/VmUsb"),
                                                    QStringLiteral("org.zirah.VmUsb1"), QStringLiteral("Details"));
    m << id;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, id](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
        QVariantMap q = qdbus_cast<QVariantMap>(r.arguments().first());
        q.insert(QStringLiteral("id"), QStringLiteral("give-") + id);
        q.insert(QStringLiteral("source"), QStringLiteral("give"));
        q.insert(QStringLiteral("deadline"), QDateTime::currentSecsSinceEpoch() + qBound(5, q.value(QStringLiteral("seconds")).toInt(), 300));
        addQuestion(q);
    });
}

void SecurityAgent::onGiveClosed(const QString &id)
{
    removeQuestion(QStringLiteral("give-") + id);
}

void SecurityAgent::refreshStatus()
{
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(method(QStringLiteral("Status"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        QVariantMap status;
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty())
            status = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).toVariant().toMap();
        const QString level = status.value(QStringLiteral("level")).toString();
        // The screen locks sooner at Strict (the service rewrote swayidle's settings)
        // and while travelling (src/travel)
        const bool soon = TravelGuard::holds(status, QStringLiteral("idle"));
        if (!m_level.isEmpty() && !level.isEmpty() && (level != m_level || soon != m_soon)) restartIdle();
        if (!level.isEmpty()) m_soon = soon;
        if (TravelGuard *g = TravelGuard::instance()) g->apply(status);
        if (!level.isEmpty()) m_level = level;
        // Remote desktop's door opens and closes with the service's switch
        if (RemoteDesktop *rd = RemoteDesktop::instance()) rd->apply(status.value(QStringLiteral("remote")).toMap());
        if (status != m_status) {
            m_status = status;
            emit statusChanged();
        }
    });
}

void SecurityAgent::addQuestion(const QVariantMap &q)
{
    const QString id = q.value(QStringLiteral("id")).toString();
    if (id.isEmpty()) return;
    for (const QVariant &v : std::as_const(m_questions))
        if (v.toMap().value(QStringLiteral("id")).toString() == id) return;
    m_questions.append(q);
    emit questionsChanged();
    if (ShellController *s = ShellController::instance()) s->requestRepaint();
}

void SecurityAgent::removeQuestion(const QString &id)
{
    for (int i = 0; i < m_questions.size(); ++i) {
        if (m_questions.at(i).toMap().value(QStringLiteral("id")).toString() == id) {
            m_questions.removeAt(i);
            emit questionsChanged();
            if (ShellController *s = ShellController::instance()) s->requestRepaint();
            return;
        }
    }
}

void SecurityAgent::onAsk(const QString &id, const QString &json)
{
    QVariantMap q = QJsonDocument::fromJson(json.toUtf8()).toVariant().toMap();
    if (q.value(QStringLiteral("uid")).toUInt() != getuid()) return;   // someone else's question
    q.insert(QStringLiteral("id"), id);
    q.insert(QStringLiteral("source"), QStringLiteral("net"));
    addQuestion(q);
}

void SecurityAgent::onAskDone(const QString &id) { removeQuestion(id); }

void SecurityAgent::onChanged() { refreshStatus(); }

void SecurityAgent::onUsbPresence(uint id, uint event, uint target, const QString &rule, const QMap<QString, QString> &attributes)
{
    // Unplugged: its card goes, and so does its wait for the unlock
    if (event == 3) {
        removeQuestion(QStringLiteral("usb-%1").arg(id));
        m_waitingUnlock.erase(std::remove_if(m_waitingUnlock.begin(), m_waitingUnlock.end(), [id](const Usb &d) { return d.id == id; }),
                              m_waitingUnlock.end());
        return;
    }
    if (event != 1 || target != 1) return;   // only devices just plugged in and blocked
    // The session in front answers; this one asks once it's in front, if
    // nobody has answered by then (the security service keeps it: UsbWaiting)
    if (!sessionActive()) {
        if (!m_sample) m_unlockPoll.start();
        return;
    }
    Usb d{id, usbName(rule, attributes), usbKind(rule, attributes), false, zirah::devboard::attribute(rule, attributes, QStringLiteral("id"))};
    if (locked()) {
        d.whileLocked = true;
        m_waitingUnlock.append(d);
        m_unlockPoll.start();
        // The only keyboard types the password meanwhile, if it's nothing
        // but a keyboard and no other is there (the service decides); its
        // card still asks after unlocking
        if (!m_sample) {
            QDBusMessage m = method(QStringLiteral("UsbOnlyKeyboard"));
            m << id;
            auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
            connect(w, &QDBusPendingCallWatcher::finished, this, [this, id](QDBusPendingCallWatcher *w) {
                w->deleteLater();
                const QDBusMessage r = w->reply();
                if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty() || !r.arguments().first().toBool()) return;
                for (Usb &d : m_waitingUnlock)
                    if (d.id == id) d.typing = true;
            });
        }
        return;
    }
    // Standard, with hardware work on (Lockers): known probes and boards whose
    // interfaces are only serial ports, the maker's own or a firmware loader
    // go in without the question, so a board that re-plugs itself in its
    // loader mode while being flashed isn't stopped (devboard.h)
    if (standard() && zirah::devboard::hardwareOn()
        && zirah::devboard::quietInterfaces(zirah::devboard::attribute(rule, attributes, QStringLiteral("with-interface")))) {
        devboardOrAsk(d, zirah::devboard::attribute(rule, attributes, QStringLiteral("via-port")),
                      zirah::devboard::attribute(rule, attributes, QStringLiteral("id")), 0);
        return;
    }
    askOrLetIn(d);
}

bool SecurityAgent::standard() const
{
    return m_status.value(QStringLiteral("level")).toString() != QLatin1String("strict") && !TravelGuard::holds(m_status, QStringLiteral("usb"));   // (travelling: every new device asks)
}

// USB answers go through the security service, which takes them only from
// this (kernel-protected) shell and passes them to USBGuard as root: USBGuard
// itself asks other callers for an administrator's password
// (50-zirah-security.rules), so no app can let a device in on its own.
void SecurityAgent::answerUsb(uint id, bool allow, bool remember)
{
    // Lent (src/lend): the borrower's answer counts for this lending only, never remembered
    if (const LendInfo *lend = LendInfo::instance(); lend && lend->borrower()) remember = false;
    QDBusMessage m = method(QStringLiteral("AnswerUsb"));
    m << id << allow << remember;
    QDBusConnection::systemBus().asyncCall(m);
}

void SecurityAgent::allowUsb(uint id) { answerUsb(id, true, false); }

void SecurityAgent::askOrLetIn(const Usb &d)
{
    // Standard: harmless kinds just work while you're here
    if (standard() && d.kind == QLatin1String("other")) {
        allowUsb(d.id);
        return;
    }
    askUsb(d);
}

void SecurityAgent::devboardOrAsk(const Usb &d, const QString &port, const QString &usbId, int attempt)
{
    QString kind;
    const auto listed = zirah::devboard::listed(port, usbId, &kind);
    if (listed == zirah::devboard::Listed::NotYet && attempt < 30) {
        QTimer::singleShot(100, this, [this, d, port, usbId, attempt] { devboardOrAsk(d, port, usbId, attempt + 1); });
        return;
    }
    // Still Standard and still on (either may have changed meanwhile)
    if (listed != zirah::devboard::Listed::Yes || !standard() || !zirah::devboard::hardwareOn()) {
        askOrLetIn(d);
        return;
    }
    allowUsb(d.id);
    static const QHash<QString, const char *> words{{QStringLiteral("probe"), QT_TR_NOOP("debug probe")},
                                                     {QStringLiteral("cable"), QT_TR_NOOP("JTAG cable")},
                                                     {QStringLiteral("programmer"), QT_TR_NOOP("programmer")},
                                                     {QStringLiteral("analyser"), QT_TR_NOOP("logic analyser")},
                                                     {QStringLiteral("instrument"), QT_TR_NOOP("instrument")}};
    const QString what = tr(words.value(kind, QT_TR_NOOP("development board")));
    if (NotificationServer *n = NotificationServer::instance())
        n->notify(tr("USB control"), 0, QStringLiteral("org.zirah.Lockers"), tr("Allowed the %1 %2").arg(what, d.name),
                  tr("Hardware work is on: known probes and boards don't ask at the Standard level."), {},
                  {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Lockers")}, {QStringLiteral("transient"), true},
                   {QStringLiteral("category"), QStringLiteral("device.added")}},
                  6000);
}

void SecurityAgent::askUsb(const Usb &d)
{
    addQuestion(QVariantMap{{QStringLiteral("id"), QStringLiteral("usb-%1").arg(d.id)}, {QStringLiteral("source"), QStringLiteral("usb")},
                            {QStringLiteral("kind"), d.kind}, {QStringLiteral("usbId"), d.id}, {QStringLiteral("name"), d.name},
                            {QStringLiteral("hwId"), d.hwId}, {QStringLiteral("whileLocked"), d.whileLocked},
                            {QStringLiteral("whileAway"), d.whileAway}, {QStringLiteral("typing"), d.typing}});
}

void SecurityAgent::answer(const QString &id, const QVariantMap &a)
{
    const bool allow = a.value(QStringLiteral("verdict")).toString() == QLatin1String("allow");
    QDBusConnection bus = QDBusConnection::systemBus();
    if (id.startsWith(QLatin1String("give-"))) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.VmUsb"), QStringLiteral("/org/zirah/VmUsb"),
                                                        QStringLiteral("org.zirah.VmUsb1"), QStringLiteral("Answer"));
        m << id.mid(5) << allow;
        bus.asyncCall(m);
        removeQuestion(id);
        return;
    }
    if (id.startsWith(QLatin1String("screen-"))) {
        if (RemoteDesktop *rd = RemoteDesktop::instance()) rd->answer(id, allow, a.value(QStringLiteral("can")).toString());
        return;   // the door removes the question
    }
    if (id.startsWith(QLatin1String("usb-"))) {
        answerUsb(id.mid(4).toUInt(), allow, a.value(QStringLiteral("remember")).toBool());
    } else {
        QDBusMessage m = method(QStringLiteral("Answer"));
        m << id << QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(a)).toJson(QJsonDocument::Compact));
        bus.asyncCall(m);
    }
    removeQuestion(id);
}

void SecurityAgent::hold(const QString &id)
{
    if (id.startsWith(QLatin1String("usb-")) || id.startsWith(QLatin1String("screen-")) || id.startsWith(QLatin1String("give-"))) return;
    auto markHeld = [this, id] {
        for (int i = 0; i < m_questions.size(); ++i) {
            QVariantMap q = m_questions.at(i).toMap();
            if (q.value(QStringLiteral("id")).toString() != id) continue;
            q.insert(QStringLiteral("held"), true);
            m_questions[i] = q;
            emit questionsChanged();
            return;
        }
    };
    if (m_sample) { markHeld(); return; }
    // An older service without Hold says no: the timer then runs on, and the card keeps counting
    QDBusMessage m = method(QStringLiteral("Hold"));
    m << id;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [markHeld](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->reply().type() == QDBusMessage::ReplyMessage) markHeld();
    });
}

void SecurityAgent::setOffline(bool on)
{
    QDBusMessage m = method(QStringLiteral("SetOffline"));
    m << on;
    QDBusConnection::systemBus().asyncCall(m);
}

void SecurityAgent::openNetworkMonitor()
{
    if (ShellController *s = ShellController::instance()) s->launchOrFocus(QStringLiteral("org.zirah.NetworkMonitor"));
}

// Zirah's own lock screen is up in this session: a zirah-lock the kernel
// vouches for (setgid zirah-lock, this person's, trust.hpp; one started
// against someone else's compositor gives the group up) in this very login
// session (its audit session id). Until 0.9.10 a name was enough, and any
// program of the person's can take one: a process merely called zirah-lock
// held every USB card back until it ended, as if the screen were locked, and
// made the cards say so (security-0.9.10). swaylock isn't Zirah's lock screen
// any more (mkosi.conf). The security service checks the same itself before
// it lets the only keyboard in (src/securityd/service.cpp, lockedInFront).
static QByteArray readSmall(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(64).trimmed() : QByteArray();
}

bool SecurityAgent::locked() const
{
    const QByteArray session = readSmall(QStringLiteral("/proc/self/sessionid"));
    if (session.isEmpty()) return false;
    const QDir proc(QStringLiteral("/proc"));
    const uint me = getuid();
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.front().isDigit() || QFileInfo(proc.filePath(pid)).ownerId() != me) continue;
        if (readSmall(proc.filePath(pid) + QStringLiteral("/comm")) != "zirah-lock") continue;
        if (readSmall(proc.filePath(pid) + QStringLiteral("/sessionid")) != session) continue;
        if (zirah_trust::is_protected(pid_t(pid.toInt()), -1, zirah_trust::protected_program::lock, uid_t(me))) return true;
    }
    return false;
}

bool SecurityAgent::sessionActive() const
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1/session/auto"),
                                                    QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m << QStringLiteral("org.freedesktop.login1.Session") << QStringLiteral("Active");
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 1000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return true;   // can't tell: assume it's us
    return r.arguments().first().value<QDBusVariant>().variant().toBool();
}

void SecurityAgent::restartIdle()
{
    QProcess::execute(QStringLiteral("pkill"), {QStringLiteral("-x"), QStringLiteral("-u"), QString::number(getuid()), QStringLiteral("swayidle")});
    QProcess::startDetached(QStringLiteral("systemd-cat"), {QStringLiteral("-t"), QStringLiteral("swayidle"), QStringLiteral("swayidle"), QStringLiteral("-w"),
                                                           QStringLiteral("-C"), QStringLiteral("/etc/xdg/swayidle/config")});
}
