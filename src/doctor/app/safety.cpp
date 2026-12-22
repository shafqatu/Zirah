// SPDX-License-Identifier: GPL-3.0-or-later
#include "safety.h"
#include "doctorapp.h"
#include "safetyread.h"
#include "sysfacts.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtConcurrent>

using namespace doctor::safety;

static SafetyCheck *g_safety = nullptr;

namespace
{
// Everything read, off the window's thread: the files, then the services that answer on the system bus
Facts readAll()
{
    Facts f = readFiles();
    QDBusConnection bus = QDBusConnection::systemBus();
    // Zirah's security service: the firewall's rules, the app firewall's engine, the level
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                    QStringLiteral("org.zirah.Security1"), QStringLiteral("Status"));
    const QDBusMessage r = bus.call(m, QDBus::Block, 4000);
    if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
        const QJsonObject s = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).object();
        f.service = !s.isEmpty();
        f.firewall = s.value(QLatin1String("firewall")).toBool();
        f.appFirewall = s.value(QLatin1String("engine")).toObject().value(QLatin1String("connected")).toBool();
        f.level = s.value(QLatin1String("level")).toString();
        f.usbGuard = s.value(QLatin1String("usb")).toBool();
    }
    // USBGuard itself, whatever the service says
    if (bus.isConnected() && bus.interface()) f.usbGuard = f.usbGuard || bus.interface()->isServiceRegistered(QStringLiteral("org.usbguard1")).value();
    // Encrypted DNS as resolved has it now (its files can be newer than what it read)
    QDBusMessage p = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.resolve1"), QStringLiteral("/org/freedesktop/resolve1"),
                                                    QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    p << QStringLiteral("org.freedesktop.resolve1.Manager") << QStringLiteral("DNSOverTLS");
    const QDBusMessage d = bus.call(p, QDBus::Block, 2000);
    if (d.type() == QDBusMessage::ReplyMessage && !d.arguments().isEmpty()) {
        const QString live = d.arguments().first().value<QDBusVariant>().variant().toString().toLower();
        if (live == QLatin1String("yes") || live == QLatin1String("no") || live == QLatin1String("opportunistic")) f.dnsOverTls = live;
    }
    f.secureBoot = zirah::secureBootState();
    if (f.encrypted < 0) f.encrypted = zirah::rootIsEncrypted() ? 1 : 0;
    return f;
}
}

SafetyCheck::SafetyCheck(QObject *parent) : DoctorArea(QStringLiteral("safety"), parent) {}

SafetyCheck *SafetyCheck::instance()
{
    if (!g_safety) g_safety = new SafetyCheck(qApp);
    QJSEngine::setObjectOwnership(g_safety, QJSEngine::CppOwnership);
    return g_safety;
}

void SafetyCheck::look(bool forCheckUp)
{
    m_forCheckUp = m_forCheckUp || forCheckUp;
    if (m_busy) return;
    m_busy = true;
    emit changed();
    auto *w = new QFutureWatcher<Facts>(this);
    connect(w, &QFutureWatcher<Facts>::finished, this, [this, w] {
        w->deleteLater();
        const QList<Row> all = doctor::safety::rows(w->result());
        m_rows = toList(all);
        count(all, &m_on, &m_of);
        m_findings = findings(all);
        m_fine = fine(all);
        m_busy = false;
        m_read = true;
        setGlance(doctor::safety::glance(all));
        emit changed();
        if (m_forCheckUp) {
            m_forCheckUp = false;
            finishCheckUp(m_findings, m_fine);
        }
    });
    w->setFuture(QtConcurrent::run(readAll));
}

void SafetyCheck::checkUp()
{
    setChecking(true);
    emit checkUpProgress(tr("Reading the safety settings"), -1);
    look(true);
}

void SafetyCheck::stopCheckUp()
{
    // The reading takes seconds at most: what's known so far is all there is
    if (!m_forCheckUp) return;
    m_forCheckUp = false;
    finishCheckUp(m_findings, m_fine);
}

void SafetyCheck::act(const QString &name)
{
    if (name == QLatin1String("open")) DoctorApp::instance()->openSettings(QStringLiteral("security"));
}

void SafetyCheck::refreshGlance() { look(false); }
