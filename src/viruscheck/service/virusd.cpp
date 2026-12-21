// SPDX-License-Identifier: GPL-3.0-or-later
#include "virusd.h"

#include "passwordwait.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLibraryInfo>
#include <QThread>

#include <algorithm>
#include <fcntl.h>
#include <unistd.h>

namespace
{
const QString kList = QStringLiteral("/var/lib/zirah-viruslist");
const QString kFetch = QStringLiteral("zirah-virus-list.service");
const QString kEngine = QStringLiteral("/usr/libexec/zirah/zirah-virus-engine"), kFresh = QStringLiteral("/usr/libexec/zirah/freshclam");
const QString kAddon = QStringLiteral("/var/lib/zirah/addons/viruscheck");
constexpr qint64 kDay = 24 * 3600, kPause = 10 * 60;
constexpr double kFirstSize = 113e6;                          // main 89, daily 23.5, bytecode 0.3 MB (18 Dec 2026)

struct List
{
    qint64 time = 0, fetched = 0, known = 0, bytes = 0;
    bool have = false;
};

// The front of a .cvd: "ClamAV-VDB:18 Dec 2026 06-24 +0000:28215:355844:90:…:builder:seconds"
void readHead(const QString &path, List *l)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QList<QByteArray> p = f.read(512).trimmed().split(':');
    if (p.size() < 4 || p.at(0) != "ClamAV-VDB") return;
    l->have = true;
    l->known += std::clamp<qint64>(p.at(3).toLongLong(), 0, 100'000'000);
    const qint64 when = p.size() > 8 ? p.at(8).toLongLong() : 0;
    if (when > 1'000'000'000 && when < 10'000'000'000) l->time = std::max(l->time, when);
}

List listHere()
{
    List l;
    bool main = false;
    for (const QFileInfo &i : QDir(kList).entryInfoList({QStringLiteral("*.cvd"), QStringLiteral("*.cld")}, QDir::Files)) {
        readHead(i.filePath(), &l);
        l.bytes += i.size();
        main = main || i.completeBaseName() == QLatin1String("main");
    }
    l.have = l.have && main;                                  // (a first fetch that was stopped half way isn't a list yet)
    l.fetched = QFileInfo(kList + QStringLiteral("/fetched")).lastModified().toSecsSinceEpoch();
    if (!QFileInfo::exists(kList + QStringLiteral("/fetched"))) l.fetched = 0;
    return l;
}

// ClamAV's version, as Debian's library file names it ("libclamav.so.12.0.3" doesn't): the
// add-on writes it beside the engine
QString version()
{
    QFile f(QStringLiteral("/usr/share/zirah/viruscheck/version"));
    return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.read(40)).trimmed() : QString();
}

qint64 programBytes()
{
    const QString libs = QLibraryInfo::path(QLibraryInfo::LibrariesPath);
    qint64 n = QFileInfo(kEngine).size() + QFileInfo(kFresh).size();
    for (const QFileInfo &i : QDir(libs).entryInfoList({QStringLiteral("libclamav.so*"), QStringLiteral("libfreshclam.so*"), QStringLiteral("libmspack.so*")}, QDir::Files | QDir::NoSymLinks))
        n += i.size();
    return n;
}

bool engineHere() { return QFileInfo(kEngine).isExecutable() && QFileInfo(kFresh).isExecutable(); }
}   // namespace

Viruses::Viruses(QObject *parent) : QObject(parent)
{
    m_idle.setSingleShot(true);
    m_idle.setInterval(60 * 1000);
    connect(&m_idle, &QTimer::timeout, this, [this] {
        if (m_fetching || m_busy > 0) m_idle.start();
        else QCoreApplication::quit();
    });
    m_idle.start();
    m_follow.setInterval(500);
    connect(&m_follow, &QTimer::timeout, this, &Viruses::follow);
}

bool Viruses::start()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.registerObject(QStringLiteral("/org/zirah/Viruses"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)
        || !bus.registerService(QStringLiteral("org.zirah.Viruses"))) {
        qWarning("zirah-virusd: the bus name is taken");
        return false;
    }
    return true;
}

int Viruses::tidy()
{
    const int left = viruses::Store().tidy(QDateTime::currentSecsSinceEpoch());
    qInfo("zirah-virusd: %d locked away", left);
    return 0;
}

void Viruses::stay() { m_idle.start(); }

uint Viruses::callerUid()
{
    stay();
    const QDBusReply<uint> r = connection().interface()->serviceUid(message().service());
    return r.isValid() ? r.value() : uint(-1);
}

void Viruses::systemd(const QString &method, const QString &unit)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), method);
    m << unit << QStringLiteral("replace");
    QDBusConnection::systemBus().call(m, QDBus::Block, 15000);
}

// ---- the list ------------------------------------------------------------------------------

QString Viruses::Info()
{
    const uint who = callerUid();
    const List l = listHere();
    const QJsonObject o{{"engine", engineHere()}, {"version", version()},
                        {"list", QJsonObject{{"have", l.have}, {"time", double(l.time)}, {"fetched", double(l.fetched)}, {"known", double(l.known)}, {"bytes", double(l.bytes)}}},
                        {"fetching", m_fetching}, {"fraction", m_fraction}, {"error", m_error}, {"away", m_store.count(who)},
                        {"disk", double(l.bytes + programBytes())}};
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

QString Viruses::FetchList(bool force)
{
    callerUid();
    if (m_fetching) return QStringLiteral("busy");
    if (!engineHere()) {
        sendErrorReply(QDBusError::Failed, tr("The virus checker isn’t on this computer."));
        return {};
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const List l = listHere();
    const qint64 age = now - l.fetched;
    if (l.have && age >= 0) {
        if (!force && age < kDay) return QStringLiteral("fresh");
        if (force && age < kPause) return QStringLiteral("wait");
    }
    // A fetch that failed isn't tried over and over, whoever asks: ClamAV's servers count
    if (m_lastForced > 0 && now - m_lastForced < 20) return QStringLiteral("wait");
    m_lastForced = now;
    m_first = !l.have;
    m_fraction = m_first ? 0 : -1;
    m_error.clear();
    m_fetching = true;
    m_began = now;
    systemd(QStringLiteral("StartUnit"), kFetch);
    m_follow.start();
    emit Changed();
    return QStringLiteral("started");
}

void Viruses::StopFetch()
{
    callerUid();
    if (m_fetching) systemd(QStringLiteral("StopUnit"), kFetch);
}

void Viruses::follow()
{
    QDBusMessage get = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                      QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("LoadUnit"));
    get << kFetch;
    const QDBusReply<QDBusObjectPath> unit = QDBusConnection::systemBus().call(get, QDBus::Block, 5000);
    const auto property = [&](const char *interface, const char *name) {
        QDBusMessage p = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), unit.value().path(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        p << QString::fromLatin1(interface) << QString::fromLatin1(name);
        const QDBusReply<QVariant> r = QDBusConnection::systemBus().call(p, QDBus::Block, 5000);
        return r.isValid() ? r.value().toString() : QString();
    };
    const QString state = unit.isValid() ? property("org.freedesktop.systemd1.Unit", "ActiveState") : QString();
    if (state == QLatin1String("activating") || state == QLatin1String("active") || state == QLatin1String("reloading")) {
        if (m_first) {
            // What has come down so far, finished parts and the one under way
            double bytes = 0;
            QDirIterator it(kList, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext()) bytes += double(it.nextFileInfo().size());
            const double now = std::min(0.99, bytes / kFirstSize);
            if (now > m_fraction + 0.004) {
                m_fraction = now;
                emit Changed();
            }
        }
        return;
    }
    m_follow.stop();
    m_fetching = false;
    m_fraction = -1;
    const QString result = unit.isValid() ? property("org.freedesktop.systemd1.Service", "Result") : QString();
    const qint64 fetched = listHere().fetched;
    if (fetched < m_began - 1) m_error = result == QLatin1String("success") || result.isEmpty() ? QStringLiteral("stopped") : QStringLiteral("unreachable");
    stay();
    emit Changed();
}

void Viruses::RemoveList()
{
    callerUid();
    if (QFileInfo::exists(kAddon)) {
        sendErrorReply(QDBusError::AccessDenied, tr("The list goes with the virus checker: remove that first."));
        return;
    }
    if (m_fetching) systemd(QStringLiteral("StopUnit"), kFetch);
    for (const QFileInfo &i : QDir(kList).entryInfoList(QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
        if (i.isDir() && !i.isSymLink()) QDir(i.filePath()).removeRecursively();
        else QFile::remove(i.filePath());
    }
    emit Changed();
}

// ---- locked away ------------------------------------------------------------------------------

QString Viruses::LockAway(const QDBusUnixFileDescriptor &file, const QString &about)
{
    const uint who = callerUid();
    const int fd = file.isValid() ? ::fcntl(file.fileDescriptor(), F_DUPFD_CLOEXEC, 3) : -1;
    if (who == uint(-1) || fd < 0) {
        sendErrorReply(QDBusError::InvalidArgs, tr("That isn’t a file."));
        return {};
    }
    // Not more than a few at a time: each is a copy of up to 2 GB
    if (m_busy >= 4) {
        ::close(fd);
        sendErrorReply(QDBusError::LimitsExceeded, tr("Other files are being locked away. Try again in a moment."));
        return {};
    }
    setDelayedReply(true);
    const QDBusMessage msg = message();
    QDBusConnection conn = connection();
    const QJsonObject o = QJsonDocument::fromJson(about.toUtf8().left(32 * 1024)).object();
    ++m_busy;
    auto *thread = QThread::create([this, who, fd, o, msg, conn]() mutable {
        QString why;
        const QString id = m_store.lockAway(who, fd, o, &why);
        ::close(fd);
        QMetaObject::invokeMethod(this, [this, id, why, msg, conn]() mutable {
            --m_busy;
            stay();
            if (id.isEmpty()) {
                conn.send(msg.createErrorReply(QDBusError::Failed, why));
                return;
            }
            conn.send(msg.createReply(id));
            systemd(QStringLiteral("StartUnit"), QStringLiteral("zirah-viruses-tidy.timer"));
            emit Changed();
        });
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
    return {};
}

QString Viruses::Away() { return QString::fromUtf8(QJsonDocument(m_store.list(callerUid())).toJson(QJsonDocument::Compact)); }

QDBusUnixFileDescriptor Viruses::PutBack(const QString &id)
{
    const uint who = callerUid();
    authorize(QStringLiteral("org.zirah.viruses.put-back"), [this, who, id](const QDBusMessage &msg, QDBusConnection conn) {
        ++m_busy;
        auto *thread = QThread::create([this, who, id, msg, conn]() mutable {
            QString why;
            const int fd = m_store.putBack(who, id, &why);
            QMetaObject::invokeMethod(this, [this, fd, why, msg, conn]() mutable {
                --m_busy;
                stay();
                if (fd < 0) {
                    conn.send(msg.createErrorReply(QDBusError::Failed, why));
                    return;
                }
                conn.send(msg.createReply(QVariant::fromValue(QDBusUnixFileDescriptor(fd))));
                ::close(fd);
            });
        });
        connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    });
    return {};
}

void Viruses::DeleteNow(const QString &id)
{
    if (m_store.remove(callerUid(), id)) emit Changed();
    else sendErrorReply(QDBusError::Failed, tr("It isn’t locked away any more."));
}

bool Viruses::LetThrough(const QString &sha256) { return m_store.letThrough(callerUid(), sha256); }

// polkit asks (the person's own password), then it's done; the reply waits for both
void Viruses::authorize(const QString &action, const std::function<void(const QDBusMessage &, QDBusConnection)> &then)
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
    const QString cancelId = QStringLiteral("zirah-virusd-%1").arg(++asked);
    call << QVariant::fromValue(subject) << action << QVariant::fromValue(details) << uint(1) << cancelId;
    ++m_busy;
    auto *watcher = new QDBusPendingCallWatcher(conn.asyncCall(call, ZirahPassword::kServiceWaitMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, msg, conn, then, cancelId](QDBusPendingCallWatcher *w) mutable {
        w->deleteLater();
        --m_busy;
        stay();
        bool authorized = false;
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage
            && (reply.errorName() == QLatin1String("org.freedesktop.DBus.Error.NoReply") || reply.errorName() == QLatin1String("org.freedesktop.DBus.Error.Timeout"))) {
            QDBusMessage cancel = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                                 QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CancelCheckAuthorization"));
            cancel << cancelId;
            conn.call(cancel, QDBus::NoBlock);
        }
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
            arg.beginStructure();
            arg >> authorized;
            arg.endStructure();
        }
        if (authorized) then(msg, conn);
        else conn.send(msg.createErrorReply(QDBusError::AccessDenied, tr("Not put back: it needs your password.")));
    });
}
