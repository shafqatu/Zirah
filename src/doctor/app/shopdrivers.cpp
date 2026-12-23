// SPDX-License-Identifier: GPL-3.0-or-later
#include "shopdrivers.h"
#include "lendinfo.h"
#include "shop.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

static ShopDrivers *g_drivers = nullptr;

namespace
{
const QString kService = QStringLiteral("org.zirah.Updates");
const QString kPath = QStringLiteral("/org/zirah/Updates");
const QString kInterface = QStringLiteral("org.zirah.Updates1");

QVariantList readList(const QString &path, bool sample)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    return (sample ? doc.object().value(QLatin1String("list")).toArray() : doc.array()).toVariantList();
}

// "NVIDIA graphics add-on" for a graphics driver ("NVIDIA driver" in the catalog); "… add-on" for the rest
QString titleOf(const QVariantMap &a)
{
    const QString title = a.value(QStringLiteral("title")).toString().trimmed();
    if (a.value(QStringLiteral("kind")).toString() == QLatin1String("graphics")) {
        const QString maker = title.section(u' ', 0, 0);
        if (!maker.isEmpty()) return ShopDrivers::tr("%1 graphics add-on").arg(maker);
    }
    return ShopDrivers::tr("%1 add-on").arg(title.isEmpty() ? a.value(QStringLiteral("name")).toString() : title);
}
}

ShopDrivers::ShopDrivers(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(200);
    connect(&m_soon, &QTimer::timeout, this, &ShopDrivers::refresh);
    if (!qEnvironmentVariableIsSet("ZIRAH_DRIVERS_SAMPLE"))
        QDBusConnection::systemBus().connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(serviceChanged()));
    // zirah-lendd's answer to Install: a refusal in words, or done (it's busy no longer, with no problem)
    LendInfo *lend = LendInfo::create(nullptr, nullptr);
    connect(lend, &LendInfo::failed, this, [this](const QString &why) {
        if (m_pending.isEmpty()) return;
        m_pending.clear();
        m_error = why;
        emit changed();
    });
    connect(lend, &LendInfo::busyChanged, this, [this, lend] {
        if (m_pending.isEmpty() || lend->busy() || !lend->problem().isEmpty()) return;
        const QString name = m_pending;
        QString title = name;
        for (const QVariant &v : std::as_const(m_list))
            if (v.toMap().value(QStringLiteral("name")).toString() == name) title = v.toMap().value(QStringLiteral("title")).toString();
        m_pending.clear();
        emit changed();
        RepairShop::instance()->recordAddon(name, title);
        refresh();
    });
}

ShopDrivers *ShopDrivers::instance()
{
    if (!g_drivers) g_drivers = new ShopDrivers(qApp);
    QJSEngine::setObjectOwnership(g_drivers, QJSEngine::CppOwnership);
    return g_drivers;
}

void ShopDrivers::serviceChanged() { m_soon.start(); }

void ShopDrivers::refresh()
{
    const QString sample = qEnvironmentVariable("ZIRAH_DRIVERS_SAMPLE");
    if (!sample.isEmpty()) {
        take(readList(sample, true));
        return;
    }
    if (m_reading) return;
    m_reading = true;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_reading = false;
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty())
            take(QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).array().toVariantList());
        else
            // The update service's last answer, kept for whoever reads files
            take(readList(QStringLiteral("/run/zirah/addons.json"), false));
    });
}

// The ones for this computer's own parts: a device of its kind is here and it suits it (NVIDIA's
// list: the open or the closed modules), or it's on this computer already
void ShopDrivers::take(const QVariantList &all)
{
    m_all = all;
    QVariantList out;
    for (const QVariant &v : all) {
        const QVariantMap a = v.toMap();
        const bool installed = a.value(QStringLiteral("installed")).toBool() || a.value(QStringLiteral("merged")).toBool();
        const bool fits = a.value(QStringLiteral("deviceFound")).toBool() && a.value(QStringLiteral("suits"), QStringLiteral("yes")).toString() != QLatin1String("no")
                          && !a.value(QStringLiteral("cardUnsupported")).toBool();
        if (!fits && !(installed && a.value(QStringLiteral("deviceFound")).toBool())) continue;
        QString state = a.value(QStringLiteral("state")).toString();
        if (state.isEmpty()) state = installed ? QStringLiteral("on") : QStringLiteral("none");
        out << QVariantMap{{QStringLiteral("name"), a.value(QStringLiteral("name"))},
                           {QStringLiteral("title"), titleOf(a)},
                           {QStringLiteral("variant"), a.value(QStringLiteral("variant"))},
                           {QStringLiteral("device"), a.value(QStringLiteral("deviceName"))},
                           {QStringLiteral("icon"), a.value(QStringLiteral("icon"), QStringLiteral("drivers"))},
                           {QStringLiteral("state"), state},
                           {QStringLiteral("progress"), a.value(QStringLiteral("progress"), 0)},
                           {QStringLiteral("installed"), installed},
                           // In use now (merged), or only at the next start
                           {QStringLiteral("merged"), a.value(QStringLiteral("merged")).toBool()},
                           {QStringLiteral("why"), a.value(QStringLiteral("reason"))}};
    }
    m_list = out;
    m_loaded = true;
    emit changed();
}

void ShopDrivers::install(const QString &name)
{
    if (!m_pending.isEmpty() || !RepairShop::instance()->addons()) return;
    // (zirah-lendd's rule for an add-on's name)
    static const QRegularExpression kName(QStringLiteral("^[a-z0-9][a-z0-9-]{0,40}$"));
    if (!kName.match(name).hasMatch()) return;
    m_pending = name;
    m_error.clear();
    emit changed();
    if (qEnvironmentVariableIsSet("ZIRAH_DRIVERS_SAMPLE")) {
        // Pictures: no service is asked
        m_pending.clear();
        emit changed();
        return;
    }
    LendInfo::instance()->installAddon(name);
}

void ShopDrivers::clearError()
{
    if (m_error.isEmpty()) return;
    m_error.clear();
    emit changed();
}
