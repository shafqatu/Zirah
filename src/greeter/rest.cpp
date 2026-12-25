// SPDX-License-Identifier: GPL-3.0-or-later
#include "rest.h"
#include "powerstate.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QEvent>
#include <QProcess>

GreeterRest::GreeterRest(QObject *parent) : QObject(parent)
{
    m_since.start();
    m_next.setSingleShot(true);
    connect(&m_next, &QTimer::timeout, this, &GreeterRest::step);
    // Pictures for tests (ZIRAH_SNAPSHOT) are taken at once: nothing rests then
    if (qEnvironmentVariableIsSet("ZIRAH_SNAPSHOT")) return;
    qApp->installEventFilter(this);
    // The charger comes or goes: the times change with it
    m_news.start(this, [this](const QString &what) { if (what == QLatin1String("power_supply")) plan(); });
    // Back from sleep: the screen comes on (opening the lid gives the screen no key)
    QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                         QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("PrepareForSleep"), this,
                                         SLOT(prepareForSleep(bool)));
    plan();
}

int GreeterRest::offAfter() const { return m_hasBattery && m_onBattery ? 120 : 600; }
int GreeterRest::sleepAfter() const { return !m_hasBattery ? 0 : m_onBattery ? 900 : 3600; }   // desktops don't sleep

void GreeterRest::plan()
{
    const zirah::power::Now now = zirah::power::read();
    m_hasBattery = now.hasBattery;
    m_onBattery = now.onBattery;
    step();
}

// Does what's due by now, and waits for the next one
void GreeterRest::step()
{
    const qint64 idle = m_since.elapsed() / 1000;
    if (!m_dark && idle >= kDarkSeconds) { m_dark = true; emit changed(); }
    if (!m_off && idle >= offAfter()) screen(false);
    const int sleep = sleepAfter();
    if (sleep > 0 && !m_slept && idle >= sleep) {
        m_slept = true;
        // As the desktop does (swayidle's "systemctl suspend"); anything holding
        // sleep off (an update, someone else's program) still does
        QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("suspend")});
    }
    qint64 next = -1;
    for (const qint64 at : {qint64(kDarkSeconds), qint64(offAfter()), qint64(sleep > 0 && !m_slept ? sleep : 0)})
        if (at > idle && (next < 0 || at < next)) next = at;
    if (next < 0) m_next.stop();
    else m_next.start(int((next - idle) * 1000 + 50));
}

void GreeterRest::screen(bool on)
{
    if (m_off == !on) return;
    m_off = !on;
    // wlopm: wlroots' output power protocol, which Zirah's cage offers
    QProcess::startDetached(QStringLiteral("wlopm"), {on ? QStringLiteral("--on") : QStringLiteral("--off"), QStringLiteral("*")});
    emit changed();
}

void GreeterRest::wake()
{
    m_since.restart();
    m_slept = false;
    const bool was = m_dark || m_off;
    if (m_off) screen(true);
    if (m_dark) { m_dark = false; emit changed(); }
    if (was) { emit woke(); plan(); }
    else m_next.start(kDarkSeconds * 1000 + 50);     // the usual case, every key and move: nothing else to do
}

void GreeterRest::prepareForSleep(bool going)
{
    if (!going) wake();
}

bool GreeterRest::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::TouchBegin:
        // A click or touch that turns the screen on doesn't press what it
        // happens to land on, unseen (the power menu's Shut down)
        if (m_off) {
            m_swallowRelease = event->type() == QEvent::MouseButtonPress;
            wake();
            return true;
        }
        wake();
        break;
    case QEvent::MouseButtonRelease:
        if (m_swallowRelease) { m_swallowRelease = false; return true; }
        break;
    case QEvent::KeyPress:
    case QEvent::MouseMove:
    case QEvent::Wheel:
    case QEvent::TabletPress:
    case QEvent::InputMethod:
        wake();
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}
