#include "service.h"

#include "passwordwait.h"

#include "../../capture/trust.hpp"
#include "../../common/buscaller.h"
#include "../../common/travelsweep.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStorageInfo>

#include <sys/stat.h>
#include <unistd.h>

namespace versions
{
namespace
{
const QString kLess = QStringLiteral("org.zirah.versions.less");
const QString kDelete = QStringLiteral("org.zirah.versions.delete");
constexpr double kDiskLow = 5e9;    // the desktop warns below this, or a tenth of a small disk (src/shell/warnings.cpp)
constexpr double kAhead = 1e9;      // and versions go this much earlier

QString compact(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QString link(const QString &path) { char b[128]; const ssize_t n = ::readlink(QFile::encodeName(path).constData(), b, sizeof b); return n > 0 ? QString::fromLatin1(b, n) : QString(); }
QByteArray clean(const QString &path) { return path.startsWith(u'/') ? QFile::encodeName(QDir::cleanPath(path)) : QByteArray(); }
}

Service::Service(const QString &folder, QObject *parent) : QObject(parent), m_store(folder), m_watch(m_store)
{
    m_look.setInterval(60 * 1000);
    connect(&m_look, &QTimer::timeout, this, &Service::look);
    // A program that saves a thousand files: told once
    m_tell.setInterval(400);
    m_tell.setSingleShot(true);
    connect(&m_tell, &QTimer::timeout, this, [this] {
        for (uint uid : std::as_const(m_changed)) emit Changed(uid);
        m_changed.clear();
    });
    connect(&m_watch, &Watch::changed, this, &Service::tell);
}

void Service::tell(uint uid)
{
    m_changed.insert(uid);
    if (!m_tell.isActive()) m_tell.start();
}

bool Service::start(std::function<void()> alive)
{
    QString why;
    if (!m_store.open(&why)) {
        qCritical("older versions: %s", qPrintable(why));
        return false;
    }
    look();
    if (!m_watch.start(std::move(alive), &why)) {
        qCritical("older versions: can't watch files: %s", qPrintable(why));
        return false;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.registerObject(QStringLiteral("/org/zirah/Versions"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)
        || !bus.registerService(QStringLiteral("org.zirah.Versions"))) {
        qCritical("older versions: %s", qPrintable(bus.lastError().message()));
        return false;
    }
    bus.connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
                QStringLiteral("PrepareForSleep"), this, SLOT(prepareForSleep(bool)));
    inhibit();
    // Recognised after an add-on has joined /usr too (trust.hpp)
    zirah_trust::remember_system_file("/usr/libexec/zirah/zirah-travel-engine");
    m_look.start();
    m_watch.watchEveryone();
    return true;
}

// ---- Sleep -----------------------------------------------------------------

// While programs are frozen for sleep nobody answers the gate, and a program
// waiting there can't be frozen: so before sleep there is no gate
void Service::inhibit()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                    QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
    m << QStringLiteral("sleep") << QStringLiteral("Zirah") << QStringLiteral("Letting go of files that are being watched") << QStringLiteral("delay");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QDBusUnixFileDescriptor> r = *w;
        if (r.isValid()) m_awake = r.value();
    });
}

void Service::prepareForSleep(bool sleeping)
{
    if (sleeping) {
        m_watch.pause();
        m_awake = QDBusUnixFileDescriptor();
    } else {
        m_watch.resume();
        inhibit();
    }
}

// ---- The disk, and the keeping rule ----------------------------------------

void Service::look()
{
    const QStorageInfo disk(m_store.newFolder());
    const double total = double(disk.bytesTotal()), avail = double(disk.bytesAvailable());
    if (total <= 0) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_store.setCap(qint64(total * kShare));
    // Travel mode writes over the empty space: no room is missing, so nothing goes for it
    const bool sweeping = zirah::travel::sweeping();
    const double low = qMin(kDiskLow, total * 0.1), needed = sweeping ? 0 : low + qMin(kAhead, total * 0.02) - avail;
    int went = m_store.trim(now, qint64(qMax(0.0, needed)));
    if (now - m_thinned > kHour || now < m_thinned) {
        m_thinned = now;
        went += m_store.thin(now);
    }
    // Still short of room: only files that don't matter to the disk (a hundredth of what's free)
    m_short = sweeping || (needed > 0 && double(QStorageInfo(m_store.newFolder()).bytesAvailable()) < low);
    m_watch.setBiggest(m_short ? qMin(kBiggest, qint64(avail / 100)) : kBiggest);
    if (went > 0) emit Changed(0);
}

// ---- Who asks --------------------------------------------------------------

bool Service::caller(uint *uid, zirah::BusCaller *out)
{
    // Its user and process in one answer from the bus: uid(-1) and pid 0 when
    // it can't say (the caller left already), and nobody is refused
    const zirah::BusCaller who = zirah::busCaller(connection(), message());
    *uid = who.uid;
    if (out) *out = who;
    // A program in walls has its own view of who's who on this computer (a user
    // namespace). What /proc says is the caller's only while its pidfd says the
    // pid is still its own.
    static const QString ours = link(QStringLiteral("/proc/1/ns/user"));
    const bool here = who.known() && !ours.isEmpty() && link(QStringLiteral("/proc/%1/ns/user").arg(who.pid)) == ours && who.stillThere();
    if (here && *uid >= 1000 && *uid < 60000) return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Older versions are for the people of this computer."));
    return false;
}

void Service::authorize(const QString &action, const std::function<void()> &then)
{
    setDelayedReply(true);
    const QDBusMessage msg = message();
    QDBusConnection conn = connection();
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                       QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CheckAuthorization"));
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name");
    subject.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QDBusVariant>());
    subject.beginMapEntry();
    subject << QStringLiteral("name") << QDBusVariant(msg.service());
    subject.endMapEntry();
    subject.endMap();
    subject.endStructure();
    QDBusArgument details;
    details.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    details.endMap();
    static uint asked = 0;
    const QString cancelId = QStringLiteral("zirah-versions-%1").arg(++asked);
    call << QVariant::fromValue(subject) << action << QVariant::fromValue(details) << uint(1) << cancelId;
    auto *watcher = new QDBusPendingCallWatcher(conn.asyncCall(call, ZirahPassword::kServiceWaitMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [msg, conn, then, cancelId](QDBusPendingCallWatcher *w) mutable {
        w->deleteLater();
        bool authorized = false;
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
            arg.beginStructure();
            arg >> authorized;
            arg.endStructure();
        } else {   // nobody answered in time: the prompt goes away (passwordwait.h)
            QDBusMessage cancel = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                                 QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CancelCheckAuthorization"));
            cancel << cancelId;
            conn.call(cancel, QDBus::NoBlock);
        }
        if (!authorized) {
            conn.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Not allowed.")));
            return;
        }
        then();
        conn.send(msg.createReply());
    });
}

// ---- What can be asked -----------------------------------------------------

QString Service::List(const QString &path)
{
    uint uid = 0;
    if (!caller(&uid)) return {};
    const QByteArray p = clean(path);
    struct stat st{};
    const bool there = !p.isEmpty() && ::lstat(p.constData(), &st) == 0 && S_ISREG(st.st_mode);
    const Choice choice = m_store.choice(uid);
    QJsonObject out{{"on", choice.on}, {"days", choice.days}, {"why", QString::fromLatin1(name(m_watch.why(uid, p, there ? &st : nullptr)))}};
    QJsonArray list;
    if (!p.isEmpty()) {
        QByteArray by = p;
        if (there && st.st_uid == uid && !m_store.known(uid, p) && !m_store.adopt(uid, p, inodeOf(p)) && st.st_nlink > 1)
            by = m_store.nameOf(uid, inodeOf(p));   // a file with two names: its versions stand by the other one
        m_watch.settle(p);
        for (const Kept &v : m_store.list(uid, by)) {
            if (there && m_watch.isTheFile(p, st, v)) continue;   // it is the file, as it is now
            list += QJsonObject{{"id", v.id}, {"time", v.time}, {"size", v.size}};
        }
    }
    out.insert(QLatin1String("versions"), list);
    return compact(out);
}

QDBusUnixFileDescriptor Service::Open(qlonglong id)
{
    uint uid = 0;
    if (!caller(&uid)) return {};
    const int fd = m_store.openVersion(uid, id);
    if (fd < 0) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("This version isn’t kept any more."));
        return {};
    }
    QDBusUnixFileDescriptor out;
    out.giveFileDescriptor(fd);
    return out;
}

qlonglong Service::Keep(const QString &path)
{
    uint uid = 0;
    if (!caller(&uid)) return 0;
    setDelayedReply(true);
    const QDBusMessage msg = message();
    const QDBusConnection conn = connection();
    m_watch.keepNow(uid, clean(path), [msg, conn](qint64 id) { QDBusConnection(conn).send(msg.createReply(QVariant::fromValue(qlonglong(id)))); });
    return 0;
}

void Service::ForgetFile(const QString &path)
{
    uint uid = 0;
    zirah::BusCaller sender;
    if (!caller(&uid, &sender)) return;
    // Files asks the person first. Asked by any other program, they're out of
    // sight now and gone in a week: a program that damages files could ask too.
    // (Files only while the pid is still the caller's once /proc was read)
    const bool files = link(QStringLiteral("/proc/%1/exe").arg(sender.pid)) == QLatin1String("/usr/bin/zirah-files") && sender.stillThere();
    if (files) m_store.forget(uid, clean(path), false);
    else m_store.hide(uid, clean(path), false, QDateTime::currentMSecsSinceEpoch());
    m_watch.forgotten();
    tell(uid);
}

QString Service::Status()
{
    uint uid = 0;
    if (!caller(&uid)) return {};
    const Choice choice = m_store.choice(uid);
    QJsonArray left, recent;
    for (const QByteArray &folder : choice.left) left += QFile::decodeName(folder);
    for (const Recent &r : m_store.recent(uid, 12)) recent += QJsonObject{{"path", QFile::decodeName(r.path)}, {"time", r.time}, {"count", r.count}};
    return compact({{"on", choice.on}, {"days", choice.days}, {"left", left}, {"used", m_store.usedBy(uid)}, {"everyone", m_store.used()}, {"cap", m_store.cap()},
                    {"files", m_store.filesOf(uid)}, {"versions", m_store.versionsOf(uid)}, {"short", m_short}, {"recent", recent}});
}

void Service::SetChoice(const QString &json)
{
    uint uid = 0;
    if (!caller(&uid)) return;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    const Choice was = m_store.choice(uid);
    Choice next = was;
    if (o.contains(QLatin1String("on"))) next.on = o.value(QLatin1String("on")).toBool(true);
    if (o.contains(QLatin1String("days"))) {
        const int days = o.value(QLatin1String("days")).toInt();
        if (days != 7 && days != 30 && days != 90) return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("7, 30 or 90 days."));
        next.days = days;
    }
    if (o.contains(QLatin1String("left"))) {
        next.left.clear();
        const QByteArray home = m_watch.homeOf(uid);
        for (const QJsonValue &v : o.value(QLatin1String("left")).toArray()) {
            const QByteArray folder = clean(v.toString());
            if (home.isEmpty() || !within(folder, home) || folder == home || next.left.size() >= 100)
                return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Choose a folder in your home folder."));
            if (!next.left.contains(folder)) next.left += folder;
        }
    }
    bool less = (was.on && !next.on) || next.days < was.days;
    for (const QByteArray &folder : std::as_const(next.left)) less = less || !was.left.contains(folder);
    const auto set = [this, uid, next] {
        const Choice before = m_store.choice(uid);
        m_store.setChoice(uid, next);
        if (before.on != next.on || before.left != next.left) m_watch.choiceChanged(uid);
        if (next.days < before.days) m_store.thin(QDateTime::currentMSecsSinceEpoch());
        tell(uid);
    };
    if (less) authorize(kLess, set);
    else set();
}

// ---- Travel mode -----------------------------------------------------------

bool Service::travels(uint *uid)
{
    zirah::BusCaller sender;
    if (!caller(uid, &sender)) return false;
    // (and the pid still the caller's once /proc was read)
    if (zirah_trust::runs_plainly(pid_t(sender.pid), "/usr/libexec/zirah/zirah-travel-engine") && sender.stillThere()) return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("This is travel mode's."));
    return false;
}

QString Service::ListFolder(const QString &folder)
{
    uint uid = 0;
    if (!travels(&uid)) return {};
    QJsonArray list;
    for (const KeptIn &k : m_store.listIn(uid, clean(folder)))
        list += QJsonObject{{"id", k.version.id}, {"path", QFile::decodeName(k.path)}, {"time", k.version.time}, {"kept", k.version.kept}, {"size", k.version.size}};
    return compact({{"versions", list}});
}

qlonglong Service::PutBack(const QString &path, qlonglong time, qlonglong kept, const QDBusUnixFileDescriptor &bytes)
{
    uint uid = 0;
    if (!travels(&uid)) return 0;
    const QByteArray p = clean(path), home = m_watch.homeOf(uid);
    struct stat st{};
    if (home.isEmpty() || !within(p, home) || p == home || !bytes.isValid() || ::fstat(bytes.fileDescriptor(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > kBiggest) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Not a version of a file in your home folder."));
        return 0;
    }
    State s;
    s.uid = uid;
    s.path = p;
    s.time = time;
    s.copy = m_store.newFolder() + QStringLiteral("/back-%1").arg(QDateTime::currentMSecsSinceEpoch());
    QFile to(s.copy);
    if (!to.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner)) return 0;
    char buffer[65536];
    for (off_t at = 0;;) {
        const ssize_t n = ::pread(bytes.fileDescriptor(), buffer, sizeof buffer, at);
        if (n < 0 || (n > 0 && to.write(buffer, n) != n)) { to.remove(); return 0; }
        if (n == 0) break;
        at += n;
        s.size = at;
    }
    if (!to.flush() || ::fdatasync(to.handle()) != 0) { to.remove(); return 0; }
    to.close();
    const qint64 id = m_store.putBack(s, kept, QDateTime::currentMSecsSinceEpoch());
    tell(uid);
    return id;
}

void Service::ForgetFolder(const QString &folder)
{
    uint uid = 0;
    if (!travels(&uid)) return;
    const QByteArray p = clean(folder), home = m_watch.homeOf(uid);
    if (home.isEmpty() || !within(p, home) || p == home) return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Not a folder in your home folder."));
    m_store.scrub(uid, p);
    m_watch.forgotten();
    tell(uid);
}

void Service::DeleteAll()
{
    uint uid = 0;
    if (!caller(&uid)) return;
    authorize(kDelete, [this, uid] {
        m_store.forgetAll(uid);
        m_watch.forgotten();
        tell(uid);
    });
}
}
