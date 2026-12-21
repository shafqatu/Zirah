#include "netnotes.h"
#include "netextras.h"
#include "notifications.h"
#include "shell.h"

#include <QDate>
#include <QFileInfo>
#include <QLocale>

NetNotes::NetNotes(NetExtras *extras, QObject *parent) : QObject(parent), m_extras(extras)
{
    if (!m_extras) return;
    connect(m_extras, &NetExtras::note, this, &NetNotes::onNote);
    connect(m_extras, &NetExtras::changed, this, &NetNotes::onChanged);
}

void NetNotes::onNote(const QString &kind, const QVariantMap &what)
{
    if (kind == QLatin1String("vpn-dropped")) {
        const QString name = what.value(QStringLiteral("name")).toString();
        const QString summary = name.isEmpty() ? tr("The VPN dropped") : tr("%1 dropped").arg(name);
        const QString over = m_extras->network().value(QStringLiteral("name")).toString();
        if (what.value(QStringLiteral("blocked")).toBool()) {
            // The kill switch holds everything back meanwhile
            const QString body = over.isEmpty() ? tr("The internet is blocked until it’s back, so nothing goes out without it. Zirah is trying again every few seconds.")
                                                : tr("The internet is blocked until it’s back, so nothing goes out over %1. Zirah is trying again every few seconds.").arg(over);
            say(kind, summary, body,
                {QStringLiteral("default"), QString(), QStringLiteral("stop"), tr("Stop blocking"), QStringLiteral("other"), tr("Use another VPN")},
                [this](const QString &key) {
                    if (key == QLatin1String("stop")) m_extras->disconnectVpn();
                    else openPage(QStringLiteral("network/vpn"));
                }, true);
        } else {
            const QString body = over.isEmpty() ? tr("Apps go out without it meanwhile. Zirah is trying again every few seconds.")
                                                : tr("Apps go out over %1 meanwhile. Zirah is trying again every few seconds.").arg(over);
            say(kind, summary, body,
                {QStringLiteral("default"), QString(), QStringLiteral("stop"), tr("Stop trying"), QStringLiteral("other"), tr("Use another VPN")},
                [this](const QString &key) {
                    if (key == QLatin1String("stop")) m_extras->disconnectVpn();
                    else openPage(QStringLiteral("network/vpn"));
                });
        }
    } else if (kind == QLatin1String("metered")) {
        const QString id = what.value(QStringLiteral("id")).toString();
        const QString name = what.value(QStringLiteral("name")).toString();
        // What waits, as set in Control Panel › Network
        const QVariantMap waits = m_extras->waits();
        QStringList waiting;
        if (waits.value(QStringLiteral("updates")).toBool()) waiting << tr("Updates");
        if (waits.value(QStringLiteral("downloads")).toBool()) waiting << tr("downloads");
        if (waits.value(QStringLiteral("backup")).toBool()) waiting << tr("backups");
        if (!waiting.isEmpty()) waiting.first()[0] = waiting.first()[0].toUpper();
        const QString list = waiting.size() > 1 ? tr("%1 and %2").arg(QStringList(waiting.mid(0, waiting.size() - 1)).join(QStringLiteral(", ")), waiting.last())
                                                : waiting.value(0);
        const QString body = waiting.isEmpty() ? tr("Nothing waits on metered networks, as you chose. Everything works as usual.")
                                               : tr("%1 wait while you’re on it. Everything else works as usual.").arg(list);
        // Said by hand ("yes") needs no way back here
        QStringList actions{QStringLiteral("default"), QString()};
        if (what.value(QStringLiteral("choice")).toString() != QLatin1String("yes")) actions << QStringLiteral("no") << tr("It isn’t metered");
        actions << QStringLiteral("ok") << tr("OK");
        say(kind, name.isEmpty() ? tr("This network is metered") : tr("%1 is metered").arg(name), body, actions, [this, id](const QString &key) {
            if (key == QLatin1String("no")) m_extras->setMetered(id, QStringLiteral("no"));
            else if (key == QLatin1String("default")) openPage(QStringLiteral("network/data"));
        });
    } else if (kind == QLatin1String("plan")) {
        const QString name = what.value(QStringLiteral("name")).toString();
        const double used = what.value(QStringLiteral("used")).toDouble() / 1e9;
        const double gb = what.value(QStringLiteral("gb")).toDouble();
        const QDate resets = QDate::fromString(what.value(QStringLiteral("resets")).toString(), Qt::ISODate);
        const QLocale here;
        const QString usedWords = used >= 10 || used == qRound(used) ? QString::number(qRound(used)) : here.toString(used, 'f', 1);
        QString body;
        if (resets.isValid())
            body = tr("Counted on this computer since %1. The plan starts again on %2.")
                       .arg(here.toString(resets.addMonths(-1), QStringLiteral("d MMM")), here.toString(resets, QStringLiteral("d MMM")));
        say(kind, tr("%1 GB of %2 GB used on %3").arg(usedWords, here.toString(gb, 'g', 4), name.isEmpty() ? tr("this network") : name), body,
            {QStringLiteral("default"), QString(), QStringLiteral("data"), tr("See data used")},
            [this](const QString &) { openPage(QStringLiteral("network/data")); });
    } else if (kind == QLatin1String("vpn-pq-stopped")) {
        // Post-quantum keys (Rosenpass) stopped: the VPN goes on with
        // WireGuard's own key ("plain", the default) or waits ("wait")
        const QString name = what.value(QStringLiteral("name")).toString();
        const bool wait = what.value(QStringLiteral("mode")).toString() == QLatin1String("wait");
        const QString summary = wait ? tr("%1 waits for its post-quantum key").arg(name.isEmpty() ? tr("The VPN") : name)
                                     : tr("%1: not post-quantum right now").arg(name.isEmpty() ? tr("The VPN") : name);
        const QString body = wait ? tr("Its Rosenpass hasn’t answered, so nothing goes through the VPN until it does. Zirah keeps trying.")
                                  : tr("Its Rosenpass hasn’t answered, so the VPN goes on with WireGuard’s own key. Zirah keeps trying.");
        say(kind, summary, body,
            {QStringLiteral("default"), QString(), QStringLiteral("why"), tr("Why?"),
             QStringLiteral("other"), wait ? tr("Plain WireGuard this time") : tr("Wait for it instead")},
            [this, wait](const QString &key) {
                const QString id = m_extras->vpn().value(QStringLiteral("active")).toString();
                if (key == QLatin1String("other") && !id.isEmpty()) m_extras->setPq(id, QVariantMap{{"mode", wait ? QStringLiteral("plain") : QStringLiteral("wait")}});
                else openPage(id.isEmpty() ? QStringLiteral("network/vpn") : QStringLiteral("network/vpn/") + id);
            }, wait);
    } else if (kind == QLatin1String("vpn-pq-back")) {
        // Post-quantum again: the stopped note has nothing more to say
        const uint old = m_byKind.value(QStringLiteral("vpn-pq-stopped"));
        if (old) {
            m_byKind.remove(QStringLiteral("vpn-pq-stopped"));
            m_acts.remove(old);
            if (NotificationServer *notes = NotificationServer::instance()) notes->close(old, 3);
        }
    } else if (kind == QLatin1String("ts-exit-vpn-off") || kind == QLatin1String("ts-vpn-exit-off")) {
        // An exit node (Tailscale) and a VPN that carries everything take turns
        const QString vpn = what.value(QStringLiteral("vpn")).toString();
        const QString exitNode = what.value(QStringLiteral("exitNode")).toString();
        const bool exitWon = kind == QLatin1String("ts-exit-vpn-off");
        const QString summary = exitWon ? tr("%1 turned off").arg(vpn.isEmpty() ? tr("The VPN") : vpn)
                                        : tr("Exit node %1 turned off").arg(exitNode);
        const QString body = exitWon ? tr("Everything now goes through %1, your exit node. Only one of them can carry everything.").arg(exitNode)
                                     : tr("Everything now goes through %1. Only one of them can carry everything.").arg(vpn.isEmpty() ? tr("the VPN") : vpn);
        say(kind, summary, body, {QStringLiteral("default"), QString()},
            [this, exitWon](const QString &) { openPage(exitWon ? QStringLiteral("network/tailscale/exit") : QStringLiteral("network/vpn")); });
    } else if (kind == QLatin1String("hotspot-off-idle")) {
        const int minutes = what.value(QStringLiteral("minutes")).toInt();
        say(kind, tr("Hotspot turned itself off"), tr("Nobody was connected for %n minute(s).", "", minutes),
            {QStringLiteral("default"), QString(), QStringLiteral("on"), tr("Turn on again")}, [this](const QString &key) {
                if (key == QLatin1String("on")) m_extras->hotspotOn();
                else openPage(QStringLiteral("network/hotspot"));
            });
    } else if (kind == QLatin1String("hotspot-off-battery")) {
        say(kind, tr("Hotspot off to save battery"),
            tr("The battery dropped below %1%. Devices were told to leave.").arg(what.value(QStringLiteral("percent")).toInt()),
            {QStringLiteral("default"), QString(), QStringLiteral("on"), tr("Turn on anyway")}, [this](const QString &key) {
                if (key == QLatin1String("on")) m_extras->hotspotOn();
                else openPage(QStringLiteral("network/hotspot"));
            });
    } else if (kind == QLatin1String("hotspot-off-uplink")) {
        say(kind, tr("Hotspot turned off"), tr("This computer lost the connection it was sharing."), {QStringLiteral("default"), QString()},
            [this](const QString &) { openPage(QStringLiteral("network/hotspot")); });
    } else if (kind == QLatin1String("hotspot-joined")) {
        // Its name, if the hotspot's list has it yet
        const QString mac = what.value(QStringLiteral("mac")).toString();
        QString name;
        for (const QVariant &v : m_extras->hotspot().value(QStringLiteral("devices")).toList()) {
            const QVariantMap d = v.toMap();
            if (d.value(QStringLiteral("mac")).toString().compare(mac, Qt::CaseInsensitive) == 0)
                name = d.value(QStringLiteral("name")).toString().replace(QLatin1Char('-'), QLatin1Char(' '));
        }
        say(kind, name.isEmpty() ? tr("A device joined your hotspot") : tr("%1 joined your hotspot").arg(name),
            tr("It can use this computer’s connection. Hotspot settings can block it."), {QStringLiteral("default"), QString()},
            [this](const QString &) { openPage(QStringLiteral("network/hotspot")); });
    }
}

// The VPN back (or turned off): its "dropped" note has nothing more to say
void NetNotes::onChanged()
{
    const uint id = m_byKind.value(QStringLiteral("vpn-dropped"));
    if (!id) return;
    const QString state = m_extras->vpn().value(QStringLiteral("state")).toString();
    if (state != QLatin1String("on") && state != QLatin1String("off")) return;
    m_byKind.remove(QStringLiteral("vpn-dropped"));
    m_acts.remove(id);
    if (NotificationServer *notes = NotificationServer::instance()) notes->close(id, 3);
}

void NetNotes::say(const QString &kind, const QString &summary, const QString &body, const QStringList &actions, Act act, bool urgent)
{
    NotificationServer *notes = NotificationServer::instance();
    if (!notes) return;
    if (!m_hooked) {
        m_hooked = true;
        connect(notes, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
            const Act a = m_acts.value(id);
            if (!a) return;
            a(key);
        });
        connect(notes, &NotificationServer::closed, this, [this](uint id, uint) {
            m_acts.remove(id);
            for (auto it = m_byKind.begin(); it != m_byKind.end();) it = it.value() == id ? m_byKind.erase(it) : std::next(it);
        });
    }
    QVariantMap hints;
    if (urgent) hints.insert(QStringLiteral("urgency"), 2);
    const uint before = m_byKind.value(kind);
    const uint id = notes->notify(tr("Network"), before, iconPath(), summary, body, actions, hints, -1);
    if (!id) return;
    m_acts.insert(id, act);
    m_byKind.insert(kind, id);
}

void NetNotes::openPage(const QString &page)
{
    if (ShellController *shell = ShellController::instance()) shell->openSettingsPage(page);
}

// The Network picture for the theme (as Control Panel shows it), or none
QString NetNotes::iconPath() const
{
    static const QHash<QString, QString> keys{{QStringLiteral("Frosted"), QStringLiteral("frosted")}, {QStringLiteral("Glass"), QStringLiteral("glass")},
                                              {QStringLiteral("Gel"), QStringLiteral("gel")}, {QStringLiteral("Unix Classic"), QStringLiteral("unix")},
                                              {QStringLiteral("Gray Classic"), QStringLiteral("gray")}, {QStringLiteral("Mono"), QStringLiteral("mono")}};
    const ShellController *shell = ShellController::instance();
    const QString key = keys.value(shell ? shell->themeName() : QString(), QStringLiteral("frosted"));
    const QString path = QStringLiteral("/usr/share/zirah/icons/%1/network.png").arg(key);
    return QFileInfo::exists(path) ? path : QString();
}
