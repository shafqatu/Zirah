// SPDX-License-Identifier: GPL-3.0-or-later
#include "travelguard.h"

#include "btcontrol.h"
#include "drivemounts.h"
#include "opener.h"
#include "shell.h"
#include "travelstate.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>

namespace
{
TravelGuard *s_instance = nullptr;
QString unseenPath() { return ferrix::travel::stateDir() + QStringLiteral("/unseen.json"); }
QDBusMessage nearby(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.ferrix.Nearby"), QStringLiteral("/org/ferrix/Nearby"), QStringLiteral("org.ferrix.Nearby1"), method);
}
}

TravelGuard::TravelGuard(QObject *parent) : QObject(parent)
{
    s_instance = this;
    // logind knows whether the lid is shut but doesn't say when that changes
    // (and Ferrix has no UPower, which would): it's asked every 2 s, and only
    // on a computer with a lid, on a trip, with this lock on
    m_lidLook.setInterval(2000);
    connect(&m_lidLook, &QTimer::timeout, this, &TravelGuard::lidLook);
}

TravelGuard *TravelGuard::instance() { return s_instance; }

TravelGuard *TravelGuard::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new TravelGuard(QCoreApplication::instance());
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void TravelGuard::setPill(const QRectF &r)
{
    if (r == m_pill) return;
    m_pill = r;
    emit pillChanged();
}

bool TravelGuard::holds(const QVariantMap &status, const QString &lock)
{
    const QVariantMap t = status.value(QStringLiteral("travel")).toMap();
    return t.value(QStringLiteral("away")).toBool() && t.value(lock).toBool();
}

void TravelGuard::apply(const QVariantMap &status)
{
    if (!status.contains(QStringLiteral("travel"))) return;      // the service isn't answering: nothing is loosened by that
    if (const bool lid = holds(status, QStringLiteral("idle")); lid != m_lid) {
        m_lid = lid;
        m_shut = false;
        if (!lid) m_lidLook.stop();
        else { lidLook(); m_lidLook.start(); }
    }
    const bool hide = holds(status, QStringLiteral("hidden"));
    if (m_known && hide == m_unseen) return;
    m_known = true;
    m_unseen = hide;
    unseen(hide);
}

void TravelGuard::lidLook()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                    QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m << QStringLiteral("org.freedesktop.login1.Manager") << QStringLiteral("LidClosed");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QDBusVariant> r = *w;
        if (r.isError() || !m_lid) return;
        const bool shut = r.value().variant().toBool();
        if (shut && !m_shut)
            if (ShellController *s = ShellController::instance()) s->lock();
        m_shut = shut;
    });
}

// ---- not seen by others ------------------------------------------------------------------------------

QVariantMap TravelGuard::keptBefore() const
{
    QFile f(unseenPath());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(4096)).object().toVariantMap() : QVariantMap();
}

void TravelGuard::keepBefore(const QVariantMap &before)
{
    QDir().mkpath(QFileInfo(unseenPath()).path());
    QSaveFile f(unseenPath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject::fromVariantMap(before)).toJson(QJsonDocument::Compact));
    f.commit();
}

void TravelGuard::switchOff(const QVariantMap &before)
{
    if (before.value(QStringLiteral("nearby")).toString() != QLatin1String("off")) {
        QDBusMessage m = nearby(QStringLiteral("SetMode"));
        m << QStringLiteral("off");
        QDBusConnection::sessionBus().asyncCall(m);
    }
    if (before.value(QStringLiteral("bluetooth")).toBool() && m_bluetooth) m_bluetooth->setPowered(false);
    QVariantMap done = before;
    done.insert(QStringLiteral("done"), true);
    keepBefore(done);
}

void TravelGuard::unseen(bool on)
{
    const QVariantMap kept = keptBefore();
    if (!on && kept.isEmpty()) return;
    if (on && kept.value(QStringLiteral("done")).toBool()) return;       // a new session: it's off already, and what you turned on since is yours
    if (m_working) { QTimer::singleShot(3000, this, [this, on] { if (m_unseen == on) unseen(on); }); return; }
    m_working = true;
    if (!m_bluetooth) m_bluetooth = new BtControl(this);
    m_bluetooth->refresh();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(nearby(QStringLiteral("Status")), 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, on, kept](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        QString mode = r.isError() ? QStringLiteral("off") : QJsonDocument::fromJson(r.value().toUtf8()).object().value(QLatin1String("mode")).toString();
        if (mode == QLatin1String("everyone")) mode = QStringLiteral("known");         // (everyone lasts ten minutes: not to be opened again by itself)
        QTimer::singleShot(1200, this, [this, on, kept, mode] {                         // BlueZ has answered by then
            m_working = false;
            if (on) {
                QVariantMap before = kept;
                if (before.isEmpty()) {
                    before = {{QStringLiteral("nearby"), mode}, {QStringLiteral("bluetooth"), m_bluetooth->present() && m_bluetooth->powered()}};
                    keepBefore(before);
                }
                switchOff(before);
                return;
            }
            const QString was = kept.value(QStringLiteral("nearby")).toString();
            if (was == QLatin1String("known") && mode == QLatin1String("off")) {
                QDBusMessage m = nearby(QStringLiteral("SetMode"));
                m << was;
                QDBusConnection::sessionBus().asyncCall(m);
            }
            if (kept.value(QStringLiteral("bluetooth")).toBool() && m_bluetooth->present() && !m_bluetooth->powered()) m_bluetooth->setPowered(true);
            QFile::remove(unseenPath());
        });
    });
}

// ---- the drive, back in ------------------------------------------------------------------------------

void TravelGuard::driveHere(const QString &place)
{
    static const QRegularExpression plain(QStringLiteral("^[a-z0-9]{1,20}$"));
    const ferrix::travel::State s = ferrix::travel::readState();
    if (!s.away() || s.placeKind != QLatin1String("drive") || !plain.match(s.id).hasMatch()) return;
    if (!QFileInfo(place + QStringLiteral("/Ferrix Travel/") + s.id).isDir()) return;
    ferrix::launchDetached({QStringLiteral("ferrix-travel"), QStringLiteral("--unpack")}, QStringLiteral("ferrix-travel"));
}

void TravelGuard::atStart()
{
    const ferrix::travel::State s = ferrix::travel::readState();
    if (!s.away() || s.placeKind != QLatin1String("drive")) return;
    const QString folder = QStringLiteral("/Ferrix Travel/") + s.id;
    for (const QString &drive : ferrix::mountsBelow(ferrix::mountTable(), {QStringLiteral("/media")}))
        if (QFileInfo(drive + folder).isDir()) { driveHere(drive); return; }
    for (const QString &uuid : {s.driveUuid, s.secondUuid})
        if (!uuid.isEmpty()) emit wanted(uuid);
}
