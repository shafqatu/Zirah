#include "service.h"
#include "../common/protectedcaller.h"

#include "engine.h"
#include "trust.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QJsonArray>
#include <QJsonDocument>

namespace
{
QString text(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }

// The programs that may change Nearby Share or send with it
const char *const kOwnPrograms[] = {"/usr/bin/zirah-nearby", "/usr/bin/zirah-shell", "/usr/bin/zirah-control-panel", "/usr/bin/zirah-files"};
}

NearbyService::NearbyService(Engine *engine, QObject *parent) : QObject(parent), m_engine(engine)
{
    // Progress comes many times a second; the bus hears at most 4 a second
    m_changed.setSingleShot(true);
    m_changed.setInterval(250);
    connect(&m_changed, &QTimer::timeout, this, &NearbyService::Changed);
    connect(m_engine, &Engine::changed, this, [this] { if (!m_changed.isActive()) m_changed.start(); idleCheck(); });
    connect(m_engine, &Engine::asking, this, [this](const QJsonObject &o) { emit Asking(text(o)); });
    connect(m_engine, &Engine::askDone, this, &NearbyService::AskDone);
    connect(m_engine, &Engine::message, this, [this](const QJsonObject &o) { emit Message(text(o)); });
    connect(m_engine, &Engine::received, this, [this](const QJsonObject &o) { emit Received(text(o)); });
    // With Nearby Share off and nothing going on, the service ends after 5 minutes
    m_idle.setSingleShot(true);
    m_idle.setInterval(5 * 60 * 1000);
    connect(&m_idle, &QTimer::timeout, this, [this] {
        const QJsonObject s = m_engine->status();
        if (s.value(QLatin1String("mode")).toString() == QLatin1String("off") && m_engine->jobs().isEmpty()
            && m_engine->incoming().isEmpty() && (!m_watcher || m_watcher->watchedServices().isEmpty()))
            QCoreApplication::quit();
    });
}

QString NearbyService::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return QStringLiteral("no session bus");
    if (!bus.registerObject(QStringLiteral("/org/zirah/Nearby"), this, QDBusConnection::ExportScriptableContents))
        return QStringLiteral("can't register /org/zirah/Nearby");
    if (!bus.registerService(QStringLiteral("org.zirah.Nearby"))) return QStringLiteral("org.zirah.Nearby is taken");
    m_watcher = new QDBusServiceWatcher(this);
    m_watcher->setConnection(bus);
    m_watcher->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &name) {
        m_watcher->removeWatchedService(name);
        if (m_watcher->watchedServices().isEmpty()) m_engine->setLooking(false);
        idleCheck();
    });
    idleCheck();
    return {};
}

void NearbyService::idleCheck()
{
    const bool idle = m_engine->status().value(QLatin1String("mode")).toString() == QLatin1String("off") && m_engine->jobs().isEmpty()
                      && m_engine->incoming().isEmpty() && (!m_watcher || m_watcher->watchedServices().isEmpty());
    if (idle && !m_idle.isActive()) m_idle.start();
    if (!idle) m_idle.stop();
}

bool NearbyService::trusted()
{
#ifdef ZIRAH_NEARBY_TESTING
    return true;
#else
    if (!calledFromDBus()) return true;
    // One answer from the bus for every check (nobody when it can't say)
    const zirah::BusCaller caller = connection().interface() ? zirah::busCaller(connection(), message()) : zirah::BusCaller();
    if (!caller.known()) return false;
    // The shell can't be looked at (not dumpable): the group it keeps says it
    if (zirah::callerIsProtected(caller, zirah_trust::protected_program::shell)) return true;
    for (const char *program : kOwnPrograms) {
        if (!zirah_trust::runs(pid_t(caller.pid), program)) continue;
        const std::string why = zirah_trust::distrust(pid_t(caller.pid), program);
        if (why.empty()) return true;
        qWarning("zirah-nearby: not trusting %s (pid %u): it %s", program, caller.pid, why.c_str());
        break;
    }
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah’s own apps can change Nearby Share or send with it."));
    return false;
#endif
}

bool NearbyService::fromShell()
{
#ifdef ZIRAH_NEARBY_TESTING
    return true;
#else
    QDBusConnectionInterface *bus = connection().interface();
    if (!bus) return false;
    // The shell's own connection, and the kernel-protected shell
    // (src/capture/capture.h: not dumpable, so known by the group it keeps)
    const QDBusReply<QString> owner = bus->serviceOwner(QStringLiteral("org.zirah.Shell"));
    if (owner.isValid() && owner.value() == message().service()
        && zirah::callerIsProtected(connection(), message(), zirah_trust::protected_program::shell))
        return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the desktop’s own card can answer."));
    return false;
#endif
}

QString NearbyService::Status()
{
    QJsonObject s = m_engine->status();
    s.insert(QStringLiteral("peers"), m_engine->peers());
    s.insert(QStringLiteral("jobs"), m_engine->jobs());
    s.insert(QStringLiteral("incoming"), m_engine->incoming());
    s.insert(QStringLiteral("asks"), m_engine->asks());
    return text(s);
}

QString NearbyService::Code() { return trusted() ? m_engine->code() : QString(); }
void NearbyService::SetMode(const QString &mode) { if (trusted()) m_engine->setMode(mode); }
void NearbyService::UseHere(int seconds) { if (trusted()) m_engine->useHere(seconds); }
void NearbyService::SetLooking(bool on) { if (trusted()) m_engine->setLooking(on); }
void NearbyService::LookHarder() { if (trusted()) m_engine->lookHarder(); }
QString NearbyService::AddAddress(const QString &host) { return trusted() ? m_engine->addAddress(host) : QString(); }
QString NearbyService::Send(const QString &peer, const QStringList &paths, const QString &text) { return trusted() ? m_engine->send(peer, paths, text) : QString(); }
void NearbyService::Cancel(const QString &job) { if (trusted()) m_engine->cancel(job); }
void NearbyService::GiveCode(const QString &job, const QString &code) { if (trusted()) m_engine->giveCode(job, code); }
void NearbyService::Answer(const QString &ask, bool accept, bool always, bool keep) { if (fromShell()) m_engine->answer(ask, accept, always, keep); }
void NearbyService::StopReceiving(const QString &id) { if (trusted()) m_engine->stopReceiving(id); }
void NearbyService::Keep(const QString &fp) { if (trusted()) m_engine->keep(fp); }
void NearbyService::Forget(const QString &fp) { if (trusted()) m_engine->store()->forget(fp); }
void NearbyService::SetAutoAccept(const QString &fp, bool on) { if (trusted()) m_engine->store()->setAutoAccept(fp, on); }
void NearbyService::RenameDevice(const QString &fp, const QString &name) { if (trusted()) m_engine->store()->rename(fp, name); }
void NearbyService::SetName(const QString &name) { if (trusted() && !name.trimmed().isEmpty()) m_engine->store()->setName(name); }
void NearbyService::SetSaveDir(const QString &dir) { if (trusted() && dir.startsWith(u'/')) m_engine->store()->setSaveDir(dir); }
void NearbyService::ClearHistory() { if (trusted()) m_engine->store()->clearHistory(); }

QString NearbyService::ShareLink(const QStringList &paths) { return trusted() ? m_engine->shareLink(paths) : QString(); }
void NearbyService::StopLink() { if (trusted()) m_engine->stopLink(); }
QString NearbyService::Link() { return trusted() ? text(m_engine->link()) : QString(); }

void NearbyService::Watch()
{
    // The window: while it's open the service stays, and the Send page's
    // looking stops when it goes
    if (calledFromDBus() && m_watcher && !m_watcher->watchedServices().contains(message().service()))
        m_watcher->addWatchedService(message().service());
    idleCheck();
}
