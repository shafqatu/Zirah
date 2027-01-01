#include "earbudcards.h"
#include "buscaller.h"

#include "earbuds.h"
#include "earbudsbus.h"
#include "opener.h"
#include "trust.hpp"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QFile>

namespace
{
const char *kProgram = "/usr/libexec/zirah-earbuds";
}

EarbudCards::EarbudCards(QObject *parent) : QObject(parent)
{
    Earbuds::genuine = &EarbudCards::genuine;
    if (const QString sample = qEnvironmentVariable("ZIRAH_EARBUDS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) m_cards = QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("cards")).toArray().toVariantList();
        m_sample = true;
        return;
    }
    using namespace earbuds::bus;
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(kService, kPath, kInterface, QStringLiteral("Cards"), this, SLOT(onCards()));
    bus.connect(kService, kPath, kInterface, QStringLiteral("Held"), this, SLOT(onHeld()));
    bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
                QStringLiteral("NameOwnerChanged"), QStringList{kService}, QString(), this, SLOT(onOwnerChanged(QString, QString, QString)));
    m_soon.setSingleShot(true);
    m_soon.setInterval(60);
    connect(&m_soon, &QTimer::timeout, this, &EarbudCards::fetch);
    if (running()) m_soon.start();          // (the desktop started again; they were here before)
}

// The real service owns the name: its own file, unsteered (as with the phone link)
bool EarbudCards::genuine()
{
#ifdef ZIRAH_EARBUDS_TESTING
    return true;
#else
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return false;
    const zirah::BusCaller service = zirah::busCallerOf(QDBusConnection::sessionBus(), earbuds::bus::kService);
    if (!service.known()) return false;
    if (!zirah_trust::runs(pid_t(service.pid), kProgram)) { qWarning("zirah-shell: org.zirah.Earbuds (pid %u) isn't %s", service.pid, kProgram); return false; }
    const std::string why = zirah_trust::distrust(pid_t(service.pid), kProgram);
    if (!why.empty()) qWarning("zirah-shell: not showing the earbuds: their service %s", why.c_str());
    return why.empty();
#endif
}

void EarbudCards::onCards() { if (!m_soon.isActive()) m_soon.start(); }

void EarbudCards::onHeld()
{
    if (genuine()) zirah::launchApp(QStringLiteral("org.zirah.Ask"));
}

void EarbudCards::onOwnerChanged(const QString &, const QString &, const QString &now)
{
    if (!now.isEmpty()) { onCards(); return; }
    if (m_cards.isEmpty()) return;
    m_cards.clear();
    emit changed();
}

void EarbudCards::fetch()
{
    if (!earbuds::bus::running()) return;
    earbuds::bus::call(this, QStringLiteral("Cards"), {}, [this](const QJsonValue &v, const QString &err) {
        const QVariantList cards = err.isEmpty() && genuine() ? v.toArray().toVariantList() : QVariantList();
        if (cards == m_cards) return;
        m_cards = cards;
        emit changed();
    });
}

void EarbudCards::act(const QString &id, const QString &action, bool yes)
{
    m_cards.removeIf([&id](const QVariant &c) { return c.toMap().value(QStringLiteral("id")).toString() == id; });
    emit changed();
    if (!m_sample) earbuds::bus::call(this, QStringLiteral("Act"), {id, action, yes});
}
