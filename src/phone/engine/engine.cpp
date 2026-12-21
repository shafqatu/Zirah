#include "bmessage.h"
#include "engine.h"
#include "frames.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace phone
{
namespace
{
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
qint64 nowS() { return QDateTime::currentSecsSinceEpoch(); }

const char *const kShares[] = {"texts", "notifications", "names", "battery", "ring", "music", "clipboard", "calls", "files"};

QJsonObject defaultShares()
{
    QJsonObject o;
    // All on: the person picks on the last linking step (the shared clipboard
    // too, the user's answer, 4 Dec 2026; never passwords)
    for (const char *k : kShares) o.insert(QLatin1String(k), true);
    return o;
}

bool laptop()
{
    const QDir ps(QStringLiteral("/sys/class/power_supply"));
    for (const QString &n : ps.entryList(QDir::AllEntries | QDir::NoDotAndDotDot))
        if (n.startsWith(QLatin1String("BAT"))) return true;
    return false;
}

QString defaultName()
{
    // "Alex’s Zirah" (the typographic apostrophe: KDE Connect strips the plain one)
    QString user = qEnvironmentVariable("ZIRAH_PHONE_OWNER");
    if (user.isEmpty()) {
        QFile f(QStringLiteral("/etc/passwd"));
        const QByteArray me = qgetenv("USER");
        if (f.open(QIODevice::ReadOnly))
            for (const QByteArray &l : f.readAll().split('\n'))
                if (l.startsWith(me + ':')) user = QString::fromUtf8(l.split(':').value(4)).section(u',', 0, 0).section(u' ', 0, 0);
        if (user.isEmpty()) user = QString::fromLocal8Bit(me);
    }
    return user.isEmpty() ? QStringLiteral("Zirah") : cleanName(user + QStringLiteral("’s Zirah"));
}
}

Engine::Engine(const Paths &paths, QObject *parent)
    : QObject(parent), m_paths(paths), m_store(&m_vault, paths.data + QStringLiteral("/messages")), m_lan(&m_me)
{
    m_flush.setSingleShot(true);
    m_flush.setInterval(1500);
    connect(&m_flush, &QTimer::timeout, this, [this] { m_store.flush(); });
    m_changed.setSingleShot(true);
    m_changed.setInterval(150);
    connect(&m_changed, &QTimer::timeout, this, &Engine::changed);
    m_tick.setInterval(60 * 1000);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        const qint64 now = nowMs();
        static qint64 lastPrune = 0;
        if (now - lastPrune > 6 * 3600 * 1000LL) { lastPrune = now; if (m_store.prune(now) > 0) m_changed.start(); }
        // Cards older than two hours go; pairing asks after a minute
        bool cardsGone = false;
        for (qsizetype i = m_cards.size() - 1; i >= 0; --i)
            if (now - qint64(m_cards.at(i).toObject().value(QLatin1String("at")).toDouble()) > 2 * 3600 * 1000LL) { m_cards.removeAt(i); cardsGone = true; }
        QStringList asksGone;
        for (auto it = m_pending.begin(); it != m_pending.end();) {
            if (now - it->at > 60 * 1000) { asksGone << it.key(); it = m_pending.erase(it); }
            else ++it;
        }
        // (its card and the window's key go with it, so an old key can't be answered)
        for (const QString &id : std::as_const(asksGone)) dropCards(id, QStringLiteral("pair"), QString());
        if (!asksGone.isEmpty()) m_changed.start();
        if (cardsGone) emit cardsChanged();
        if (m_lookingUntil && now > m_lookingUntil) { m_lookingUntil = 0; m_lan.setLooking(false); m_heard.clear(); m_changed.start(); }
        hotspotCheck();
    });
    // A linked Android phone not here yet: say who we are now and then (only
    // where the door is open: the phone couldn't reach us elsewhere anyway)
    m_announce.setInterval(2 * 60 * 1000);
    connect(&m_announce, &QTimer::timeout, this, [this] {
        bool missing = false;
        for (const Phone &p : std::as_const(m_phones)) missing = missing || (p.kind == QLatin1String("android") && !p.link);
        if ((missing || m_lan.looking()) && m_net.value(QLatin1String("open")).toBool()) m_lan.announce();
    });
    m_ancsTimer.setSingleShot(true);
    m_ancsTimer.setInterval(4000);
    connect(&m_ancsTimer, &QTimer::timeout, this, [this] {
        // An answer that never came: ask for the next one
        for (auto it = m_ancsAsking.begin(); it != m_ancsAsking.end(); ++it) {
            m_ancs[it.key()].clear();
            if (Phone *p = find(it.key())) { m_ancsAsking.remove(it.key()); ancsNext(*p); break; }
        }
    });
    m_lan.identityFor = [this](const QString &id) { return identityFor(id); };
    m_lan.pinned = [this](const QString &id) {
        const Phone *p = find(id);
        return p && !p->cert.isEmpty() ? QSslCertificate(p->cert.toLatin1(), QSsl::Pem) : QSslCertificate();
    };
    m_lan.isLinked = [this](const QString &id) { const Phone *p = find(id); return p && p->link; };
    connect(&m_lan, &LanProvider::linked, this, &Engine::linked);
    connect(&m_lan, &LanProvider::heard, this, [this](const QString &id, const QString &name, const QHostAddress &a) {
        if (find(id)) return;
        m_heard.insert(id, {{"id", id}, {"name", name}, {"address", a.toString()}, {"at", nowMs()}});
        m_changed.start();
    });
}

Engine::~Engine() { m_store.flush(); }

Engine::Phone *Engine::find(const QString &id)
{
    auto it = m_phones.find(id);
    return it == m_phones.end() ? nullptr : &*it;
}

bool Engine::start()
{
    if (!m_me.load(m_paths.data + QStringLiteral("/identity"))) {
        qWarning("zirah-phone-engine: %s", qPrintable(m_me.error()));
        return false;
    }
    QDir().mkpath(m_paths.run + QStringLiteral("/icons"));
    QDir().mkpath(m_paths.run + QStringLiteral("/obex"));
    loadSettings();
    m_lan.name = QStringLiteral("Zirah");   // outside TLS only a plain name; the real one goes inside
    m_lan.start();
    m_tick.start();
    m_announce.start();
    return true;
}

void Engine::attach(FrameLink *bridge)
{
    m_bridge = bridge;
    connect(bridge, &FrameLink::frame, this, &Engine::bridgeFrame);
    tellBridgePhones();
}

void Engine::setKey(QByteArray &key)
{
    if (key.isEmpty()) { m_keyState = QStringLiteral("memory"); m_changed.start(); return; }
    m_vault.setKey(key);
    m_keyState = m_vault.hasKey() ? QStringLiteral("keyring") : QStringLiteral("memory");
    // What's kept, with anything that came before the key added, and old ones gone
    m_store.adoptDisk();
    m_store.prune(nowMs());
    m_changed.start();
}

// ---- Settings (~/.config/zirah/phone.json: no messages, no keys) -------------

void Engine::loadSettings()
{
    QFile f(m_paths.settings);
    const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 20)).object() : QJsonObject();
    m_name = cleanName(o.value(QLatin1String("name")).toString());
    if (m_name.isEmpty()) m_name = defaultName();
    m_store.setKeep(o.value(QLatin1String("keep")).toString(QStringLiteral("30days")));
    for (const QJsonValue &v : o.value(QLatin1String("phones")).toArray()) {
        const QJsonObject j = v.toObject();
        Phone p;
        p.id = j.value(QLatin1String("id")).toString();
        p.kind = j.value(QLatin1String("kind")).toString();
        if (p.id.isEmpty() || (p.kind != QLatin1String("android") && p.kind != QLatin1String("iphone"))) continue;
        p.name = j.value(QLatin1String("name")).toString().left(64);
        p.model = j.value(QLatin1String("model")).toString().left(64);
        p.cert = j.value(QLatin1String("cert")).toString();
        p.address = j.value(QLatin1String("address")).toString();
        p.linkedAt = qint64(j.value(QLatin1String("linkedAt")).toDouble());
        p.shares = defaultShares();
        const QJsonObject s = j.value(QLatin1String("shares")).toObject();
        for (auto it = s.begin(); it != s.end(); ++it) p.shares.insert(it.key(), it.value().toBool());
        p.apps = j.value(QLatin1String("apps")).toObject();
        m_phones.insert(p.id, p);
    }
    m_hotspots = o.value(QLatin1String("hotspots")).toArray();
    for (const QJsonValue &v : o.value(QLatin1String("hotspotAsked")).toArray()) m_hotspotAsked.append(v.toString());
}

void Engine::saveSettings()
{
    QJsonArray phones;
    for (const Phone &p : std::as_const(m_phones))
        phones.append(QJsonObject{{"id", p.id}, {"kind", p.kind}, {"name", p.name}, {"model", p.model}, {"cert", p.cert}, {"address", p.address},
                                  {"linkedAt", p.linkedAt}, {"shares", p.shares}, {"apps", p.apps}});
    const QJsonObject o{{"name", m_name}, {"keep", m_store.keep()}, {"phones", phones}, {"hotspots", m_hotspots},
                        {"hotspotAsked", QJsonArray::fromStringList(m_hotspotAsked.mid(qMax<qsizetype>(0, m_hotspotAsked.size() - 50)))}};
    QDir().mkpath(QFileInfo(m_paths.settings).absolutePath());
    QSaveFile f(m_paths.settings);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.commit();
}

bool Engine::share(const Phone &p, const char *key) const { return p.shares.value(QLatin1String(key)).toBool(true); }

// What we take from this phone and send it: only what the person lets it share
QJsonObject Engine::identityFor(const QString &peerId)
{
    const Phone *p = find(peerId);
    const QJsonObject s = p ? p->shares : defaultShares();
    auto on = [&](const char *k) { return s.value(QLatin1String(k)).toBool(true); };
    QStringList in{QStringLiteral("kdeconnect.ping")}, out{QStringLiteral("kdeconnect.ping")};
    if (on("files")) in << QStringLiteral("kdeconnect.share.request") << QStringLiteral("kdeconnect.share.request.update");
    if (on("battery")) {
        in << QStringLiteral("kdeconnect.battery") << QStringLiteral("kdeconnect.connectivity_report");
        out << QStringLiteral("kdeconnect.connectivity_report.request");
    }
    if (on("notifications")) {
        in << QStringLiteral("kdeconnect.notification");
        out << QStringLiteral("kdeconnect.notification.request") << QStringLiteral("kdeconnect.notification.reply") << QStringLiteral("kdeconnect.notification.action");
    }
    if (on("texts")) {
        in << QStringLiteral("kdeconnect.sms.messages") << QStringLiteral("kdeconnect.sms.attachment_file");
        out << QStringLiteral("kdeconnect.sms.request") << QStringLiteral("kdeconnect.sms.request_conversations")
            << QStringLiteral("kdeconnect.sms.request_conversation") << QStringLiteral("kdeconnect.sms.request_attachment");
    }
    if (on("calls")) {
        in << QStringLiteral("kdeconnect.telephony");
        out << QStringLiteral("kdeconnect.telephony.request_mute");
    }
    if (on("clipboard")) {
        in << QStringLiteral("kdeconnect.clipboard") << QStringLiteral("kdeconnect.clipboard.connect");
        out << QStringLiteral("kdeconnect.clipboard") << QStringLiteral("kdeconnect.clipboard.connect");
    }
    if (on("music")) { in << QStringLiteral("kdeconnect.mpris"); out << QStringLiteral("kdeconnect.mpris.request"); }
    if (on("ring")) out << QStringLiteral("kdeconnect.findmyphone.request");
    if (on("names")) {
        in << QStringLiteral("kdeconnect.contacts.response_uids_timestamps") << QStringLiteral("kdeconnect.contacts.response_vcards");
        out << QStringLiteral("kdeconnect.contacts.request_all_uids_timestamps") << QStringLiteral("kdeconnect.contacts.request_vcards_by_uid");
    }
    return {{"deviceName", m_name}, {"deviceType", laptop() ? "laptop" : "desktop"},
            {"incomingCapabilities", QJsonArray::fromStringList(in)}, {"outgoingCapabilities", QJsonArray::fromStringList(out)}};
}

QJsonObject Engine::phoneJson(const Phone &p, bool full) const
{
    const bool here = p.kind == QLatin1String("android") ? !p.link.isNull()
                                                         : (p.iphone.value(QLatin1String("map")).toBool() || p.iphone.value(QLatin1String("ancs")).toBool());
    int unread = 0;
    if (m_store.has(p.id)) {
        const QJsonObject threads = const_cast<Store &>(m_store).data(p.id).value(QLatin1String("threads")).toObject();
        for (const QJsonValue &t : threads)
            for (const QJsonValue &m : t.toObject().value(QLatin1String("messages")).toArray())
                if (!m.toObject().value(QLatin1String("out")).toBool() && !m.toObject().value(QLatin1String("read")).toBool()) ++unread;
    }
    QJsonObject o{{"id", p.id}, {"kind", p.kind}, {"name", p.name}, {"model", p.model}, {"linkedAt", p.linkedAt}, {"here", here},
                  {"since", p.since}, {"lastSeen", p.lastSeen}, {"battery", p.battery}, {"charging", p.charging}, {"signal", p.signal},
                  {"media", p.media}, {"ringing", p.ringing}, {"shares", p.shares}, {"unread", unread}, {"notes", p.notes.size()},
                  {"iphone", p.iphone}, {"address", p.kind == QLatin1String("android") && p.link ? p.link->info().address.toString() : p.address}};
    if (full) {
        o.insert(QStringLiteral("apps"), p.apps);
        o.insert(QStringLiteral("batteryToday"), p.batteryToday);
        if (m_store.has(p.id)) {
            const QString day = QDate::currentDate().toString(Qt::ISODate);
            o.insert(QStringLiteral("today"), const_cast<Store &>(m_store).data(p.id).value(QLatin1String("counts")).toObject().value(day));
            o.insert(QStringLiteral("week"), const_cast<Store &>(m_store).data(p.id).value(QLatin1String("counts")).toObject());
        }
    }
    return o;
}

void Engine::touched(const QString &phone)
{
    m_store.changed(phone);
    if (!m_flush.isActive()) m_flush.start();
    if (!m_changed.isActive()) m_changed.start();
}

// ---- Cards for the desktop ---------------------------------------------------------

void Engine::addCard(QJsonObject card)
{
    card.insert(QStringLiteral("id"), QStringLiteral("c%1").arg(++m_cardSeq));
    card.insert(QStringLiteral("at"), nowMs());
    if (const Phone *p = find(card.value(QLatin1String("phone")).toString())) card.insert(QStringLiteral("phoneName"), p->name);
    m_cards.append(card);
    while (m_cards.size() > 30) m_cards.removeFirst();
    emit cardsChanged();
}

void Engine::dropCards(const QString &phone, const QString &kind, const QString &ref)
{
    bool gone = false;
    for (qsizetype i = m_cards.size() - 1; i >= 0; --i) {
        const QJsonObject c = m_cards.at(i).toObject();
        if (c.value(QLatin1String("phone")).toString() == phone && (kind.isEmpty() || c.value(QLatin1String("kind")).toString() == kind)
            && (ref.isEmpty() || c.value(QLatin1String("ref")).toString() == ref)) {
            m_cards.removeAt(i);
            gone = true;
        }
    }
    if (gone) emit cardsChanged();
}

QString Engine::nameFor(const QString &phone, const QString &number)
{
    const QString k = numberKey(number);
    if (k.isEmpty()) return {};
    return m_store.data(phone).value(QLatin1String("names")).toObject().value(k).toString();
}

void Engine::count(Phone &ph, const QString &app, bool shown)
{
    QJsonObject &d = m_store.data(ph.id);
    QJsonObject counts = d.value(QLatin1String("counts")).toObject();
    const QString day = QDate::currentDate().toString(Qt::ISODate);
    QJsonObject today = counts.value(day).toObject();
    QJsonObject apps = today.value(QLatin1String("apps")).toObject();
    QJsonArray a = apps.value(app).toArray();
    if (a.size() != 2) a = {0, 0};
    a[shown ? 0 : 1] = a.at(shown ? 0 : 1).toInt() + 1;
    apps.insert(app, a);
    QJsonArray hours = today.value(QLatin1String("hours")).toArray();
    while (hours.size() < 24) hours.append(QJsonArray{0, 0});
    const int h = QTime::currentTime().hour();
    QJsonArray hh = hours.at(h).toArray();
    hh[shown ? 0 : 1] = hh.at(shown ? 0 : 1).toInt() + 1;
    hours[h] = hh;
    today.insert(QStringLiteral("apps"), apps);
    today.insert(QStringLiteral("hours"), hours);
    counts.insert(day, today);
    d.insert(QStringLiteral("counts"), counts);
    // A new app: in the list, on until switched off
    if (!ph.apps.contains(app)) { ph.apps.insert(app, true); saveSettings(); }
    touched(ph.id);
}

// ---- The calls -----------------------------------------------------------------------

QJsonValue Engine::call(const QString &m, const QJsonArray &a, const QString &who, QString *error)
{
    const QString phone = a.at(0).toString();
    const bool shell = who == QLatin1String("shell");
    auto need = [&](bool ok, const char *why) { if (!ok && error->isEmpty()) *error = QString::fromUtf8(why); return ok; };

    if (m == QLatin1String("Status")) return status(who);
    if (m == QLatin1String("LockCounts")) {
        // Counts only, never names or words (the lock screen)
        QJsonArray out;
        for (const Phone &p : std::as_const(m_phones)) {
            int n = 0;
            for (const QJsonValue &c : std::as_const(m_cards)) {
                const QString k = c.toObject().value(QLatin1String("kind")).toString();
                if (c.toObject().value(QLatin1String("phone")).toString() == p.id && (k == QLatin1String("text") || k == QLatin1String("note") || k == QLatin1String("missed"))) ++n;
            }
            if (n) out.append(QJsonObject{{"phone", p.name}, {"count", n}});
        }
        return out;
    }
    if (who == QLatin1String("lock")) { *error = QStringLiteral("The lock screen sees counts only."); return {}; }
    if (m == QLatin1String("Cards")) { if (!need(shell, "Only the desktop shows cards.")) return {}; return m_cards; }
    if (m == QLatin1String("CardDone")) {
        for (qsizetype i = 0; i < m_cards.size(); ++i)
            if (m_cards.at(i).toObject().value(QLatin1String("id")).toString() == phone) { m_cards.removeAt(i); emit cardsChanged(); break; }
        return {};
    }
    if (m == QLatin1String("Threads")) return threads(phone);
    if (m == QLatin1String("Thread")) return thread(phone, a.at(1).toString(), a.at(2).toBool());
    if (m == QLatin1String("Notifications")) { const Phone *p = find(phone); return p ? p->notes : QJsonArray(); }
    if (m == QLatin1String("Calls")) return m_store.data(phone).value(QLatin1String("calls")).toArray();
    if (m == QLatin1String("Picture")) return picture(phone, a.at(1).toString());
    if (m == QLatin1String("Names")) {
        // For a new message: the phone's names that match what's typed
        const QString q = a.at(1).toString().trimmed().toLower();
        QJsonArray out;
        const QJsonObject names = m_store.data(phone).value(QLatin1String("names")).toObject();
        const QJsonObject numbers = m_store.data(phone).value(QLatin1String("numbers")).toObject();
        for (auto it = names.begin(); it != names.end() && out.size() < 12; ++it)
            if (q.isEmpty() || it.value().toString().toLower().contains(q) || it.key().contains(q))
                out.append(QJsonObject{{"name", it.value()}, {"number", numbers.value(it.key()).toString(it.key())}});
        return out;
    }
    if (m == QLatin1String("Send")) return send(a.at(0).toObject(), error);
    if (m == QLatin1String("Reply") || m == QLatin1String("Act") || m == QLatin1String("Dismiss")) {
        Phone *p = find(phone);
        if (!need(p, "No such phone.")) return {};
        const QString id = a.at(1).toString();
        dropCards(p->id, QString(), id);
        if (p->kind == QLatin1String("iphone")) {
            // ANCS: the iPhone's own two buttons, or clearing it
            bool ok = false;
            const quint32 uid = id.mid(4).toUInt(&ok);
            if (!ok || !m_bridge) return {};
            const bool positive = m == QLatin1String("Act") && a.at(2).toString() == QLatin1String("positive");
            if (m == QLatin1String("Reply")) { *error = QStringLiteral("An iPhone's notifications can't be answered from here."); return {}; }
            m_bridge->send({{"t", "gatt-write"}, {"dev", p->address}, {"b", QString::fromLatin1(ancs::performAction(uid, positive).toBase64())}});
            return {};
        }
        if (m == QLatin1String("Reply")) {
            QString replyId;
            for (const QJsonValue &n : std::as_const(p->notes))
                if (n.toObject().value(QLatin1String("id")).toString() == id) replyId = n.toObject().value(QLatin1String("replyId")).toString();
            if (!need(!replyId.isEmpty(), "That notification can't be answered.")) return {};
            sendTo(p->id, QStringLiteral("kdeconnect.notification.reply"), {{"requestReplyId", replyId}, {"message", a.at(2).toString().left(4000)}});
        } else if (m == QLatin1String("Act")) {
            sendTo(p->id, QStringLiteral("kdeconnect.notification.action"), {{"key", id}, {"action", a.at(2).toString().left(200)}});
        } else {
            sendTo(p->id, QStringLiteral("kdeconnect.notification.request"), {{"cancel", id}});
            for (qsizetype i = 0; i < p->notes.size(); ++i)
                if (p->notes.at(i).toObject().value(QLatin1String("id")).toString() == id) { p->notes.removeAt(i); break; }
            m_changed.start();
        }
        return {};
    }
    if (m == QLatin1String("Ring")) {
        Phone *p = find(phone);
        if (!need(p && p->kind == QLatin1String("android"), "Only an Android phone can be rung from here.")) return {};
        if (!need(share(*p, "ring"), "Ring my phone is off for this phone.")) return {};
        const bool on = a.at(1).toBool(true);
        // A second request stops it (KDE Connect's way)
        if (on != p->ringing && sendTo(p->id, QStringLiteral("kdeconnect.findmyphone.request"))) p->ringing = on;
        if (on && p->ringing) QTimer::singleShot(60 * 1000, this, [this, id = p->id] { if (Phone *q = find(id)) { q->ringing = false; m_changed.start(); } });
        m_changed.start();
        return {};
    }
    if (m == QLatin1String("Mute")) { sendTo(phone, QStringLiteral("kdeconnect.telephony.request_mute")); return {}; }
    if (m == QLatin1String("Media")) {
        Phone *p = find(phone);
        if (!p) return {};
        const QString action = a.at(1).toString();
        if (action != QLatin1String("PlayPause") && action != QLatin1String("Next") && action != QLatin1String("Previous")) return {};
        sendTo(phone, QStringLiteral("kdeconnect.mpris.request"), {{"player", p->media.value(QLatin1String("player")).toString()}, {"action", action}});
        return {};
    }
    if (m == QLatin1String("Clipboard")) {
        if (!need(shell, "Only the desktop says what was copied.")) return {};
        const QString text = a.at(0).toString();
        if (text.isEmpty() || text.size() > 65536 || text == m_lastClip) return {};
        m_lastClip = text;
        m_lastClipAt = nowMs();
        for (const Phone &p : std::as_const(m_phones))
            if (p.kind == QLatin1String("android") && p.link && share(p, "clipboard")) sendTo(p.id, QStringLiteral("kdeconnect.clipboard"), {{"content", text}});
        return {};
    }
    if (m == QLatin1String("Look")) {
        // Linking an Android phone: unknown phones heard are shown for 10 minutes
        const bool on = a.at(0).toBool();
        m_lookingUntil = on ? nowMs() + 10 * 60 * 1000 : 0;
        m_lan.setLooking(on);
        if (!on) m_heard.clear();
        if (on) m_lan.announce();
        m_changed.start();
        return {};
    }
    if (m == QLatin1String("AddAddress")) {
        const QHostAddress addr(a.at(0).toString());
        if (!need(!addr.isNull() && addr.protocol() == QAbstractSocket::IPv4Protocol, "That isn't an address like 192.168.1.24.")) return {};
        m_lookingUntil = nowMs() + 10 * 60 * 1000;
        m_lan.setLooking(true);
        m_lan.announce({addr});   // KDE Connect's way: it hears us and connects
        return {};
    }
    if (m == QLatin1String("Pair")) { startPairing(phone); return {}; }
    if (m == QLatin1String("AnswerPair")) {
        need(pairAnswer(phone, a.at(1).toBool()), "The phone’s request ran out or it went away. Ask again from the phone.");
        return {};
    }
    if (m == QLatin1String("Visible")) {
        // Linking an iPhone: this computer shows up in its Bluetooth list for two minutes
        m_visibleUntil = nowMs() + 120 * 1000;
        if (m_bridge) m_bridge->send({{"t", "bt"}, {"e", "visible"}, {"secs", 120}, {"name", m_name}});
        m_changed.start();
        return {};
    }
    if (m == QLatin1String("AddIphone")) {
        const QString addr = a.at(0).toString().toUpper();
        const QJsonObject d = m_btDevices.value(addr).toObject();
        if (!need(!d.isEmpty() && d.value(QLatin1String("paired")).toBool(), "Pair the iPhone over Bluetooth first.")) return {};
        if (find(QStringLiteral("bt:") + addr)) return {};
        Phone p;
        p.id = QStringLiteral("bt:") + addr;
        p.kind = QStringLiteral("iphone");
        p.address = addr;
        p.name = d.value(QLatin1String("name")).toString().left(64);
        p.model = QStringLiteral("iPhone");
        p.linkedAt = nowS();
        p.shares = defaultShares();
        m_phones.insert(p.id, p);
        saveSettings();
        tellBridgePhones();
        m_changed.start();
        return p.id;
    }
    if (m == QLatin1String("Unlink")) { unlink(phone); return {}; }
    if (m == QLatin1String("Rename")) {
        Phone *p = find(phone);
        if (p) { p->name = cleanName(a.at(1).toString()).left(32); saveSettings(); m_changed.start(); }
        return {};
    }
    if (m == QLatin1String("SetShare")) {
        Phone *p = find(phone);
        const QString key = a.at(1).toString();
        bool known = false;
        for (const char *k : kShares) known = known || key == QLatin1String(k);
        if (!p || !known) return {};
        p->shares.insert(key, a.at(2).toBool());
        if (key == QLatin1String("texts") && !a.at(2).toBool()) { m_store.data(p->id).insert(QStringLiteral("threads"), QJsonObject()); touched(p->id); }
        if (key == QLatin1String("names") && !a.at(2).toBool()) { m_store.data(p->id).insert(QStringLiteral("names"), QJsonObject()); touched(p->id); }
        saveSettings();
        // Android learns what it may send from our identity: link again
        if (p->link) { p->link->close(); QTimer::singleShot(1500, this, [this] { m_lan.announce(); }); }
        m_changed.start();
        return {};
    }
    if (m == QLatin1String("SetApp")) {
        Phone *p = find(phone);
        if (p) { p->apps.insert(a.at(1).toString().left(120), a.at(2).toBool()); saveSettings(); m_changed.start(); }
        return {};
    }
    if (m == QLatin1String("SetKeep")) { m_store.setKeep(a.at(0).toString()); saveSettings(); m_changed.start(); return {}; }
    if (m == QLatin1String("SetName")) {
        const QString n = cleanName(a.at(0).toString());
        if (!n.isEmpty()) { m_name = n; saveSettings(); m_changed.start(); }
        return {};
    }
    if (m == QLatin1String("Forget")) {
        // Every message kept from this phone (the phone keeps its own)
        m_store.drop(phone);
        dropCards(phone, QString(), QString());
        m_changed.start();
        return {};
    }
    if (m == QLatin1String("MarkRead")) {
        QJsonObject &d = m_store.data(phone);
        QJsonObject threads = d.value(QLatin1String("threads")).toObject();
        QJsonObject t = threads.value(a.at(1).toString()).toObject();
        QJsonArray msgs = t.value(QLatin1String("messages")).toArray();
        for (qsizetype i = 0; i < msgs.size(); ++i) { QJsonObject x = msgs.at(i).toObject(); x.insert(QStringLiteral("read"), true); msgs[i] = x; }
        t.insert(QStringLiteral("messages"), msgs);
        threads.insert(a.at(1).toString(), t);
        d.insert(QStringLiteral("threads"), threads);
        dropCards(phone, QStringLiteral("text"), a.at(1).toString());
        touched(phone);
        return {};
    }
    if (m == QLatin1String("Export")) return exportThread(phone, a.at(1).toString());
    if (m == QLatin1String("Hotspot")) {
        if (!need(shell, "Only the desktop's card answers that.")) return {};
        const QString network = a.at(1).toString();
        if (!m_hotspotAsked.contains(network)) m_hotspotAsked.append(network);
        dropCards(phone, QStringLiteral("hotspot"), QString());
        if (a.at(2).toBool() && m_bridge && network == m_net.value(QLatin1String("id")).toString()) {
            const Phone *p = find(phone);
            m_hotspots.append(QJsonObject{{"network", network}, {"phone", phone}, {"name", p ? p->name : QString()}, {"at", nowS()}});
            m_bridge->send({{"t", "door"}, {"e", "hotspot"}, {"on", true}, {"network", network}});
        }
        saveSettings();
        m_changed.start();
        return {};
    }
    if (m == QLatin1String("ForgetHotspot")) {
        for (qsizetype i = m_hotspots.size() - 1; i >= 0; --i)
            if (m_hotspots.at(i).toObject().value(QLatin1String("network")).toString() == phone) m_hotspots.removeAt(i);
        if (m_bridge) m_bridge->send({{"t", "door"}, {"e", "hotspot"}, {"on", false}, {"network", phone}});
        saveSettings();
        m_changed.start();
        return {};
    }
    if (m == QLatin1String("UseHere")) {
        if (m_bridge) m_bridge->send({{"t", "door"}, {"e", "here"}, {"secs", qBound(60, a.at(0).toInt(3600), 3600)}});
        return {};
    }
    *error = QStringLiteral("No such call: %1").arg(m);
    return {};
}

QJsonValue Engine::status(const QString &who)
{
    Q_UNUSED(who);
    QJsonArray phones;
    for (const Phone &p : std::as_const(m_phones)) phones.append(phoneJson(p, true));
    QJsonArray heard;
    for (const QJsonObject &h : std::as_const(m_heard)) heard.append(h);
    QJsonArray pending;
    for (const Pending &p : std::as_const(m_pending))
        pending.append(QJsonObject{{"id", p.id}, {"name", p.name}, {"key", p.key}, {"theyAsked", p.theyAsked}, {"at", p.at}});
    QJsonArray bt;
    for (auto it = m_btDevices.begin(); it != m_btDevices.end(); ++it) {
        QJsonObject d = it.value().toObject();
        if (!d.value(QLatin1String("apple")).toBool()) continue;
        d.insert(QStringLiteral("address"), it.key());
        d.insert(QStringLiteral("linked"), m_phones.contains(QStringLiteral("bt:") + it.key()));
        bt.append(d);
    }
    return QJsonObject{{"name", m_name}, {"btName", m_btName.isEmpty() ? m_name : m_btName}, {"id", m_me.id()}, {"port", int(m_lan.tcpPort())}, {"keep", m_store.keep()}, {"store", m_keyState},
                       {"kept", m_store.stats()}, {"looking", m_lan.looking()}, {"lookingUntil", m_lookingUntil},
                       {"bluetooth", m_bt}, {"visibleUntil", m_bt.value(QLatin1String("visible")).toBool() ? m_visibleUntil : 0},
                       {"heard", heard}, {"pending", pending}, {"iphones", bt}, {"network", m_net}, {"hotspots", m_hotspots},
                       {"phones", phones}, {"cards", m_cards.size()}};
}

QJsonValue Engine::threads(const QString &phone)
{
    if (!find(phone)) return QJsonArray();
    const QJsonObject all = m_store.data(phone).value(QLatin1String("threads")).toObject();
    QList<QJsonObject> list;
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonObject t = it.value().toObject();
        const QJsonArray msgs = t.value(QLatin1String("messages")).toArray();
        if (msgs.isEmpty()) continue;
        const QJsonObject last = msgs.last().toObject();
        int unread = 0;
        for (const QJsonValue &m : msgs) if (!m.toObject().value(QLatin1String("out")).toBool() && !m.toObject().value(QLatin1String("read")).toBool()) ++unread;
        QJsonArray people;
        for (const QJsonValue &n : t.value(QLatin1String("people")).toArray())
            people.append(QJsonObject{{"number", n.toString()}, {"name", nameFor(phone, n.toString())}});
        list.append({{"id", it.key()}, {"people", people}, {"group", people.size() > 1}, {"unread", unread}, {"via", t.value(QLatin1String("via"))},
                     {"last", QJsonObject{{"body", last.value(QLatin1String("body")).toString().left(140)}, {"date", last.value(QLatin1String("date"))},
                                          {"out", last.value(QLatin1String("out"))}, {"pictures", last.value(QLatin1String("parts")).toArray().size()}}}});
    }
    std::sort(list.begin(), list.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value(QLatin1String("last")).toObject().value(QLatin1String("date")).toDouble() > b.value(QLatin1String("last")).toObject().value(QLatin1String("date")).toDouble();
    });
    QJsonArray out;
    for (const QJsonObject &o : std::as_const(list)) out.append(o);
    return out;
}

QJsonValue Engine::thread(const QString &phone, const QString &id, bool older)
{
    Phone *p = find(phone);
    if (!p) return QJsonObject();
    QJsonObject t = m_store.data(phone).value(QLatin1String("threads")).toObject().value(id).toObject();
    const QJsonArray msgs = t.value(QLatin1String("messages")).toArray();
    // An Android phone has the whole conversation: fetched when it's opened, older on asking
    if (p->kind == QLatin1String("android") && p->link && share(*p, "texts")) {
        bool ok = false;
        const qint64 tid = id.toLongLong(&ok);
        if (ok && (older || msgs.size() < 2 || !t.value(QLatin1String("fetched")).toBool())) {
            QJsonObject body{{"threadID", tid}, {"numberToRequest", 40}};
            if (older && !msgs.isEmpty()) body.insert(QStringLiteral("rangeStartTimestamp"), msgs.first().toObject().value(QLatin1String("date")).toDouble());
            sendTo(phone, QStringLiteral("kdeconnect.sms.request_conversation"), body);
            p->asked.insert(id);
        }
    }
    QJsonArray people;
    for (const QJsonValue &n : t.value(QLatin1String("people")).toArray())
        people.append(QJsonObject{{"number", n.toString()}, {"name", nameFor(phone, n.toString())}});
    QJsonArray shown;
    for (const QJsonValue &v : msgs) {
        QJsonObject m = v.toObject();
        if (!m.value(QLatin1String("out")).toBool()) m.insert(QStringLiteral("fromName"), nameFor(phone, m.value(QLatin1String("from")).toString()));
        shown.append(m);
    }
    t.insert(QStringLiteral("id"), id);
    t.insert(QStringLiteral("people"), people);
    t.insert(QStringLiteral("group"), people.size() > 1);
    t.insert(QStringLiteral("messages"), shown);
    return t;
}

QJsonValue Engine::send(const QJsonObject &o, QString *error)
{
    Phone *p = find(o.value(QLatin1String("phone")).toString());
    const QString text = o.value(QLatin1String("text")).toString().left(5000);
    QStringList to;
    for (const QJsonValue &v : o.value(QLatin1String("to")).toArray()) if (!v.toString().trimmed().isEmpty()) to.append(v.toString().trimmed().left(40));
    QString threadId = o.value(QLatin1String("thread")).toString();
    if (!p || text.trimmed().isEmpty()) { *error = QStringLiteral("Nothing to send."); return {}; }
    if (to.isEmpty() && !threadId.isEmpty())
        for (const QJsonValue &n : m_store.data(p->id).value(QLatin1String("threads")).toObject().value(threadId).toObject().value(QLatin1String("people")).toArray())
            to.append(n.toString());
    if (to.isEmpty()) { *error = QStringLiteral("Who is it to?"); return {}; }
    if (!share(*p, "texts")) { *error = QStringLiteral("Texts are off for this phone."); return {}; }
    const QString key = QStringLiteral("local:%1").arg(nowMs());
    if (p->kind == QLatin1String("android")) {
        QJsonArray addresses;
        for (const QString &n : std::as_const(to)) addresses.append(QJsonObject{{"address", n}});
        QJsonObject body{{"version", 2}, {"addresses", addresses}, {"messageBody", text}};
        if (o.contains(QLatin1String("sim"))) body.insert(QStringLiteral("subID"), o.value(QLatin1String("sim")).toInt());
        if (!sendTo(p->id, QStringLiteral("kdeconnect.sms.request"), body)) { *error = QStringLiteral("The phone isn't here."); return {}; }
    } else {
        // An iPhone: one person per message, pushed to its outbox over MAP
        if (to.size() != 1) { *error = QStringLiteral("From an iPhone you can write to one person at a time."); return {}; }
        if (!p->iphone.value(QLatin1String("map")).toBool() || !m_bridge) { *error = QStringLiteral("The iPhone isn't in reach."); return {}; }
        const QString file = m_paths.run + QStringLiteral("/obex/push-%1.bmsg").arg(nowMs());
        QSaveFile f(file);
        if (!f.open(QIODevice::WriteOnly)) { *error = QStringLiteral("Couldn't write the message."); return {}; }
        f.write(makeBMessage(to.first(), nameFor(p->id, to.first()), text));
        f.commit();
        m_pushes.insert(key, {{"phone", p->id}, {"file", file}});
        m_bridge->send({{"t", "map-push"}, {"dev", p->address}, {"file", file}, {"id", key}});
        if (threadId.isEmpty()) threadId = QStringLiteral("i") + numberKey(to.first());
    }
    // Shown at once as sending; the phone's own copy replaces it
    if (threadId.isEmpty()) {
        const QJsonObject threads = m_store.data(p->id).value(QLatin1String("threads")).toObject();
        for (auto it = threads.begin(); it != threads.end(); ++it) {
            QStringList people;
            for (const QJsonValue &n : it.value().toObject().value(QLatin1String("people")).toArray()) people.append(numberKey(n.toString()));
            QStringList want;
            for (const QString &n : std::as_const(to)) want.append(numberKey(n));
            std::sort(people.begin(), people.end());
            std::sort(want.begin(), want.end());
            if (people == want) { threadId = it.key(); break; }
        }
    }
    if (!threadId.isEmpty()) {
        bool fresh = false;
        message(*p, threadId, {{"id", key}, {"out", true}, {"body", text}, {"date", nowMs()}, {"read", true}, {"status", "sending"},
                               {"people", QJsonArray::fromStringList(to)}}, &fresh);
    }
    return threadId;
}

QJsonValue Engine::picture(const QString &phone, const QString &key)
{
    const QByteArray b = m_store.picture(phone, key);
    if (!b.isEmpty()) return QString::fromLatin1(b.toBase64());
    Phone *p = find(phone);
    if (p && p->kind == QLatin1String("android") && p->link)
        sendTo(phone, QStringLiteral("kdeconnect.sms.request_attachment"), {{"part_id", key.section(u'|', 0, 0).toLongLong()}, {"unique_identifier", key.section(u'|', 1)}});
    return QString();
}

QString Engine::exportThread(const QString &phone, const QString &id)
{
    const QJsonObject t = thread(phone, id, false).toObject();
    QStringList out;
    for (const QJsonValue &v : t.value(QLatin1String("messages")).toArray()) {
        const QJsonObject m = v.toObject();
        const QString when = QDateTime::fromMSecsSinceEpoch(qint64(m.value(QLatin1String("date")).toDouble())).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        const QString who = m.value(QLatin1String("out")).toBool() ? QStringLiteral("Me")
                          : (m.value(QLatin1String("fromName")).toString().isEmpty() ? m.value(QLatin1String("from")).toString() : m.value(QLatin1String("fromName")).toString());
        out.append(QStringLiteral("[%1] %2: %3").arg(when, who, m.value(QLatin1String("body")).toString()));
    }
    return out.join(u'\n') + u'\n';
}

void Engine::unlink(const QString &id)
{
    Phone *p = find(id);
    if (!p) return;
    if (p->kind == QLatin1String("android")) {
        sendTo(id, QStringLiteral("kdeconnect.pair"), {{"pair", false}});
        if (p->link) p->link->close();
    } else if (m_bridge) {
        // Unlinking an iPhone removes the Bluetooth pairing too
        m_bridge->send({{"t", "bt"}, {"e", "forget"}, {"dev", p->address}});
    }
    m_phones.remove(id);
    m_store.drop(id);
    dropCards(id, QString(), QString());
    saveSettings();
    tellBridgePhones();
    m_changed.start();
}

// ---- Linking an Android phone ----------------------------------------------------------

void Engine::startPairing(const QString &id)
{
    // It must be connected (heard while linking, or connected by address)
    for (Link *l : m_lan.findChildren<Link *>()) {
        if (l->info().id != id || find(id)) continue;
        const qint64 ts = nowS();
        Pending p{id, l->info().name, l->info().type, verificationKey(m_me.certificate(), l->info().cert, ts), ts, false, l, nowMs()};
        m_pending.insert(id, p);
        l->send(Packet(QStringLiteral("kdeconnect.pair"), {{"pair", true}, {"timestamp", ts}}));
        m_changed.start();
        return;
    }
}

bool Engine::pairAnswer(const QString &id, bool yes)
{
    auto it = m_pending.find(id);
    if (it == m_pending.end()) { dropCards(id, QStringLiteral("pair"), QString()); m_changed.start(); return !yes; }
    Pending p = *it;
    m_pending.erase(it);
    dropCards(id, QStringLiteral("pair"), QString());
    if (!p.link) { m_changed.start(); return !yes; }
    p.link->send(Packet(QStringLiteral("kdeconnect.pair"), {{"pair", yes}}));
    if (yes) {
        Phone ph;
        ph.id = id;
        ph.kind = QStringLiteral("android");
        ph.name = p.name;
        ph.model = p.model;
        ph.cert = QString::fromLatin1(p.link->info().cert.toPem());
        ph.linkedAt = nowS();
        ph.shares = defaultShares();
        ph.link = p.link;
        ph.since = nowMs();
        m_phones.insert(id, ph);
        m_heard.remove(id);
        saveSettings();
        onLinked(m_phones[id]);
    }
    m_changed.start();
    return true;
}

void Engine::hotspotCheck()
{
    // On a network the door is shut on, a linked phone may be the router: its
    // own hotspot. Asked once per network, by connecting out to it.
    if (m_net.isEmpty() || m_net.value(QLatin1String("open")).toBool()) return;
    const QString net = m_net.value(QLatin1String("id")).toString(), gw = m_net.value(QLatin1String("gateway")).toString();
    if (net.isEmpty() || gw.isEmpty() || m_hotspotAsked.contains(net)) return;
    const QHostAddress addr(gw);
    if (addr.isNull()) return;
    // A few tries per network (the phone may be just joining it), not one a minute for ever
    if (++m_hotspotTries[net] > 3) return;
    for (const Phone &p : std::as_const(m_phones))
        if (p.kind == QLatin1String("android") && !p.link) m_lan.connectTo(addr, kMinTcpPort, p.id);
}
}
