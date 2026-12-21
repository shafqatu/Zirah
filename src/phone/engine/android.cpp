// The engine's Android side: what a phone with KDE Connect sends, packet by
// packet (protocol 8), and what we ask of it. See engine.h.
#include "bmessage.h"
#include "engine.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QTemporaryDir>

#include <sys/xattr.h>

namespace phone
{
namespace
{
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString clean(QString s, int max)
{
    for (QChar &c : s)
        if ((c.unicode() < 0x20 && c != u'\n') || c.unicode() == 0x7f || (c.unicode() >= 0x202a && c.unicode() <= 0x202e) || (c.unicode() >= 0x2066 && c.unicode() <= 0x2069)) c = u' ';
    return s.left(max);
}

// A picture from a phone, decoded here (inside the walls) and written again
// as a plain PNG or JPEG no bigger than @side, so nothing outside reads the phone's own bytes
QByteArray safeImage(const QString &path, int side, const char *format)
{
    QImageReader r(path);
    r.setAllocationLimit(256);
    if (!r.canRead()) return {};
    const QSize s = r.size();
    if (s.isValid() && (s.width() > 16000 || s.height() > 16000)) return {};
    if (s.isValid() && qMax(s.width(), s.height()) > side) r.setScaledSize(s.scaled(side, side, Qt::KeepAspectRatio));
    r.setAutoTransform(true);
    const QImage img = r.read();
    if (img.isNull()) return {};
    QByteArray out;
    QBuffer b(&out);
    b.open(QIODevice::WriteOnly);
    img.save(&b, format, qstrcmp(format, "PNG") == 0 ? 50 : 88);
    return out;
}

// Downloads › Nearby, a name that's safe and free there
QString freeName(const QString &dir, QString name)
{
    name = QFileInfo(name).fileName();
    name.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f/\\\\]")));
    if (name.startsWith(u'.')) name.prepend(u'_');
    if (name.isEmpty() || name == QLatin1String("..")) name = QStringLiteral("From phone");
    name = name.left(200);
    QString out = dir + u'/' + name;
    const QFileInfo fi(name);
    for (int i = 2; QFileInfo::exists(out) && i < 1000; ++i)
        out = dir + u'/' + fi.completeBaseName() + QStringLiteral(" (%1)").arg(i) + (fi.suffix().isEmpty() ? QString() : u'.' + fi.suffix());
    return out;
}
}

bool Engine::sendTo(const QString &phone, const QString &type, const QJsonObject &body)
{
    Phone *p = find(phone);
    return p && p->link && p->link->send(Packet(type, body));
}

void Engine::linked(Link *link)
{
    const QString id = link->info().id;
    connect(link, &Link::packet, this, [this, link](const Packet &p) {
        Phone *ph = find(link->info().id);
        if (!ph || ph->link != link) { pairPacket(link, p); return; }
        packet(ph->id, p);
    });
    connect(link, &Link::closed, this, [this, link] {
        if (Phone *ph = find(link->info().id); ph && ph->link == link) {
            ph->link = nullptr;
            ph->lastSeen = nowMs();
            ph->notes = {};
            ph->media = {};
            ph->ringing = false;
            dropCards(ph->id, QStringLiteral("call"), QString());
            m_changed.start();
        }
        link->deleteLater();
    });
    Phone *ph = find(id);
    if (!ph) {
        // An unknown phone, while someone links one: it may only ask to pair
        m_heard.insert(id, {{"id", id}, {"name", link->info().name}, {"type", link->info().type}, {"address", link->info().address.toString()},
                            {"at", nowMs()}, {"connected", true}});
        m_changed.start();
        return;
    }
    if (ph->link && ph->link != link) ph->link->deleteLater();
    ph->link = link;
    ph->since = nowMs();
    if (!link->info().name.isEmpty()) ph->name = link->info().name;
    // Reached at the router's address: this network is the phone's own hotspot
    const QString net = m_net.value(QLatin1String("id")).toString();
    if (!m_net.value(QLatin1String("open")).toBool() && !net.isEmpty() && link->info().address.toString() == m_net.value(QLatin1String("gateway")).toString()
        && !m_hotspotAsked.contains(net)) {
        m_hotspotAsked.append(net);
        saveSettings();
        addCard({{"kind", "hotspot"}, {"phone", ph->id}, {"network", net}, {"networkName", m_net.value(QLatin1String("name"))}});
    }
    onLinked(*ph);
    m_changed.start();
}

// What a phone that isn't linked may say: only about pairing
void Engine::pairPacket(Link *link, const Packet &p)
{
    if (p.type != QLatin1String("kdeconnect.pair")) return;
    const QString id = link->info().id;
    const bool want = p.body.value(QLatin1String("pair")).toBool();
    auto it = m_pending.find(id);
    if (!want) {
        if (it != m_pending.end()) { m_pending.erase(it); dropCards(id, QStringLiteral("pair"), QString()); m_changed.start(); }
        return;
    }
    if (it != m_pending.end() && !it->theyAsked) {
        // We asked, and the phone said yes (after its person compared the key)
        it->link = link;
        pairAnswer(id, true);
        return;
    }
    const qint64 ts = qint64(p.body.value(QLatin1String("timestamp")).toDouble());
    if (!freshPairing(ts, QDateTime::currentSecsSinceEpoch())) {
        // A request older than 30 minutes (or a clock far off) is thrown away
        link->send(Packet(QStringLiteral("kdeconnect.pair"), {{"pair", false}}));
        return;
    }
    if (!m_lan.looking()) { link->send(Packet(QStringLiteral("kdeconnect.pair"), {{"pair", false}})); return; }
    Pending pend{id, link->info().name, link->info().type, verificationKey(m_me.certificate(), link->info().cert, ts), ts, true, link, nowMs()};
    m_pending.insert(id, pend);
    addCard({{"kind", "pair"}, {"phone", id}, {"name", pend.name}, {"key", pend.key}});
    m_changed.start();
}

// Just linked (or back): what we ask for at once
void Engine::onLinked(Phone &ph)
{
    if (share(ph, "notifications")) sendTo(ph.id, QStringLiteral("kdeconnect.notification.request"), {{"request", true}});
    if (share(ph, "texts")) sendTo(ph.id, QStringLiteral("kdeconnect.sms.request_conversations"));
    if (share(ph, "names")) sendTo(ph.id, QStringLiteral("kdeconnect.contacts.request_all_uids_timestamps"));
    if (share(ph, "music")) sendTo(ph.id, QStringLiteral("kdeconnect.mpris.request"), {{"requestPlayerList", true}});
    if (share(ph, "battery")) sendTo(ph.id, QStringLiteral("kdeconnect.connectivity_report.request"));
    // The last thing copied here, if it's new (never a secret: the shell sends only those)
    if (share(ph, "clipboard") && !m_lastClip.isEmpty() && nowMs() - m_lastClipAt < 10 * 60 * 1000)
        sendTo(ph.id, QStringLiteral("kdeconnect.clipboard.connect"), {{"content", m_lastClip}, {"timestamp", m_lastClipAt}});
}

void Engine::packet(const QString &id, const Packet &p)
{
    Phone *ph = find(id);
    if (!ph) return;
    ph->lastSeen = nowMs();
    const QString &t = p.type;
    if (t == QLatin1String("kdeconnect.pair")) {
        // Unlinked from the phone's side
        if (!p.body.value(QLatin1String("pair")).toBool()) {
            m_phones.remove(id);
            m_store.drop(id);
            dropCards(id, QString(), QString());
            saveSettings();
            m_changed.start();
        } else if (p.body.contains(QLatin1String("timestamp"))) {
            // The phone forgot us and asks again: answered as linked already
            if (ph->link) ph->link->send(Packet(QStringLiteral("kdeconnect.pair"), {{"pair", true}}));
        }
        return;
    }
    if (t == QLatin1String("kdeconnect.battery") && share(*ph, "battery")) {
        const int level = p.body.value(QLatin1String("currentCharge")).toInt(-1);
        ph->battery = level >= -1 && level <= 100 ? level : -1;
        ph->charging = p.body.value(QLatin1String("isCharging")).toBool();
        // Today's line for the top bar's panel: a point at most every 10 minutes
        const QJsonArray last = ph->batteryToday.isEmpty() ? QJsonArray() : ph->batteryToday.last().toArray();
        if (last.isEmpty() || nowMs() - qint64(last.at(0).toDouble()) > 10 * 60 * 1000 || last.at(1).toInt() != ph->battery) {
            const qint64 midnight = QDateTime(QDate::currentDate(), QTime(0, 0)).toMSecsSinceEpoch();
            while (!ph->batteryToday.isEmpty() && qint64(ph->batteryToday.first().toArray().at(0).toDouble()) < midnight) ph->batteryToday.removeFirst();
            ph->batteryToday.append(QJsonArray{nowMs(), ph->battery, ph->charging});
        }
        m_changed.start();
    } else if (t == QLatin1String("kdeconnect.connectivity_report") && share(*ph, "battery")) {
        const QJsonObject s = p.body.value(QLatin1String("signalStrengths")).toObject();
        QJsonObject out;
        for (auto it = s.begin(); it != s.end() && out.size() < 4; ++it) {
            const QJsonObject x = it.value().toObject();
            out.insert(it.key().left(8), QJsonObject{{"type", clean(x.value(QLatin1String("networkType")).toString(), 12)},
                                                     {"bars", qBound(0, x.value(QLatin1String("signalStrength")).toInt(), 4)}});
        }
        ph->signal = out;
        m_changed.start();
    } else if (t == QLatin1String("kdeconnect.notification") && share(*ph, "notifications")) onNotification(*ph, p);
    else if (t == QLatin1String("kdeconnect.sms.messages") && share(*ph, "texts")) onMessages(*ph, p);
    else if (t == QLatin1String("kdeconnect.sms.attachment_file") && share(*ph, "texts")) onAttachment(*ph, p);
    else if (t == QLatin1String("kdeconnect.telephony") && share(*ph, "calls")) onTelephony(*ph, p);
    else if ((t == QLatin1String("kdeconnect.clipboard") || t == QLatin1String("kdeconnect.clipboard.connect")) && share(*ph, "clipboard")) onClipboard(*ph, p);
    else if (t == QLatin1String("kdeconnect.mpris") && share(*ph, "music")) onMedia(*ph, p);
    else if (t == QLatin1String("kdeconnect.share.request") && share(*ph, "files")) onShare(*ph, p);
    else if (t.startsWith(QLatin1String("kdeconnect.contacts.")) && share(*ph, "names")) onContacts(*ph, p);
}

void Engine::onNotification(Phone &ph, const Packet &p)
{
    const QString id = clean(p.body.value(QLatin1String("id")).toString(), 200);
    if (id.isEmpty()) return;
    for (qsizetype i = 0; i < ph.notes.size(); ++i)
        if (ph.notes.at(i).toObject().value(QLatin1String("id")).toString() == id) { ph.notes.removeAt(i); break; }
    if (p.body.value(QLatin1String("isCancel")).toBool()) {
        dropCards(ph.id, QStringLiteral("note"), id);
        m_changed.start();
        return;
    }
    const QString app = clean(p.body.value(QLatin1String("appName")).toString(), 80);
    const bool allowed = ph.apps.value(app).toBool(true);
    const bool fresh = !p.body.value(QLatin1String("silent")).toBool();
    QJsonArray actions;
    for (const QJsonValue &a : p.body.value(QLatin1String("actions")).toArray())
        if (actions.size() < 3) actions.append(clean(a.toString(), 40));
    QString text = clean(p.body.value(QLatin1String("text")).toString(), 2000);
    QString title = clean(p.body.value(QLatin1String("title")).toString(), 200);
    if (title.isEmpty() && text.isEmpty()) {
        const QString ticker = clean(p.body.value(QLatin1String("ticker")).toString(), 2000);
        title = ticker.section(u':', 0, 0);
        text = ticker.section(u':', 1).trimmed();
    }
    QJsonObject n{{"id", id}, {"app", app}, {"title", title}, {"text", text},
                  {"time", qint64(p.body.value(QLatin1String("time")).toVariant().toLongLong()) ? p.body.value(QLatin1String("time")).toVariant().toLongLong() : nowMs()},
                  {"replyId", clean(p.body.value(QLatin1String("requestReplyId")).toString(), 80)},
                  {"clearable", p.body.value(QLatin1String("isClearable")).toBool(true)}, {"actions", actions}, {"held", !allowed}};
    // Android 15 keeps one-time sign-in codes from other apps (the words come as a stand-in)
    if (text.contains(QLatin1String("Sensitive notification content hidden"), Qt::CaseInsensitive)) n.insert(QStringLiteral("hidden"), true);
    ph.notes.prepend(n);
    while (ph.notes.size() > 100) ph.notes.removeLast();
    if (p.hasPayload()) fetchIcon(ph, p, id);
    // Only for those still coming (not the list sent when linking)
    if (fresh && nowMs() - qint64(n.value(QLatin1String("time")).toDouble()) < 5 * 60 * 1000) {
        count(ph, app, allowed);
        // A text already shown from the Messages conversation isn't shown twice
        bool twice = false;
        for (const QJsonValue &c : std::as_const(m_cards)) {
            const QJsonObject o = c.toObject();
            twice = twice || (o.value(QLatin1String("kind")).toString() == QLatin1String("text") && o.value(QLatin1String("phone")).toString() == ph.id
                              && !text.isEmpty() && o.value(QLatin1String("text")).toString() == text);
        }
        if (allowed && !twice) {
            dropCards(ph.id, QStringLiteral("note"), id);
            addCard({{"kind", "note"}, {"phone", ph.id}, {"ref", id}, {"app", app}, {"title", title}, {"text", text}, {"canReply", !n.value(QLatin1String("replyId")).toString().isEmpty()},
                     {"actions", actions}, {"hidden", n.value(QLatin1String("hidden"))}});
        }
    }
    m_changed.start();
}

void Engine::fetchIcon(Phone &ph, const Packet &p, const QString &noteId)
{
    if (!ph.link) return;
    const QString hash = p.body.value(QLatin1String("payloadHash")).toString();
    const QString key = QString::fromLatin1(QCryptographicHash::hash((ph.id + hash + noteId).toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    const QString out = m_paths.run + QStringLiteral("/icons/") + key + QStringLiteral(".png");
    auto set = [this, id = ph.id, noteId, out] {
        Phone *q = find(id);
        if (!q) return;
        for (qsizetype i = 0; i < q->notes.size(); ++i) {
            QJsonObject n = q->notes.at(i).toObject();
            if (n.value(QLatin1String("id")).toString() == noteId) { n.insert(QStringLiteral("icon"), out); q->notes[i] = n; }
        }
        for (qsizetype i = 0; i < m_cards.size(); ++i) {
            QJsonObject c = m_cards.at(i).toObject();
            if (c.value(QLatin1String("ref")).toString() == noteId && c.value(QLatin1String("phone")).toString() == id) { c.insert(QStringLiteral("icon"), out); m_cards[i] = c; emit cardsChanged(); }
        }
        m_changed.start();
    };
    if (QFileInfo::exists(out)) { set(); return; }
    const QString tmp = QDir::tempPath() + QStringLiteral("/icon-") + key;
    ph.link->fetchPayload(p, tmp, 512 * 1024, [tmp, out, set](bool ok) {
        if (ok) {
            const QByteArray png = safeImage(tmp, 96, "PNG");
            QFile f(out);
            if (!png.isEmpty() && f.open(QIODevice::WriteOnly)) { f.write(png); f.close(); set(); }
        }
        QFile::remove(tmp);
    });
}

// SMS and MMS: the latest of each conversation when linking, a conversation
// when it's opened, and each new one as it comes
void Engine::onMessages(Phone &ph, const Packet &p)
{
    bool any = false;
    QHash<QString, int> here;   // the threads this packet brought, and how many messages of each
    const QJsonArray list = p.body.value(QLatin1String("messages")).toArray();
    for (const QJsonValue &v : list) {
        const QJsonObject m = v.toObject();
        const qint64 tid = m.value(QLatin1String("thread_id")).toVariant().toLongLong();
        if (tid <= 0) continue;
        const int type = m.value(QLatin1String("type")).toInt();   // 1 received, 2 sent, 4 outbox, 5 failed, 6 queued
        if (type == 3) continue;                                    // drafts stay on the phone
        QStringList people;
        for (const QJsonValue &a : m.value(QLatin1String("addresses")).toArray()) {
            const QString n = clean(a.toObject().value(QLatin1String("address")).toString(), 40).trimmed();
            if (!n.isEmpty() && people.size() < 30) people.append(n);
        }
        QJsonArray parts;
        for (const QJsonValue &a : m.value(QLatin1String("attachments")).toArray()) {
            const QJsonObject x = a.toObject();
            const QString mime = clean(x.value(QLatin1String("mime_type")).toString(), 60);
            const QString key = QStringLiteral("%1|%2").arg(x.value(QLatin1String("part_id")).toVariant().toLongLong()).arg(clean(x.value(QLatin1String("unique_identifier")).toString(), 120));
            parts.append(QJsonObject{{"key", key}, {"mime", mime}});
            if (parts.size() >= 10) break;
        }
        const qint64 date = m.value(QLatin1String("date")).toVariant().toLongLong();
        const QString status = type == 5 ? QStringLiteral("failed") : (type == 4 || type == 6) ? QStringLiteral("sending") : QString();
        QJsonObject msg{{"id", QStringLiteral("%1:%2").arg(m.value(QLatin1String("_id")).toVariant().toLongLong()).arg(date)},
                        {"out", type != 1}, {"from", type == 1 ? people.value(0) : QString()}, {"body", clean(m.value(QLatin1String("body")).toString(), 20000)},
                        {"date", date}, {"read", m.value(QLatin1String("read")).toInt() != 0 || type != 1}, {"status", status}, {"parts", parts},
                        {"sim", m.value(QLatin1String("sub_id")).toInt()}, {"people", QJsonArray::fromStringList(people)}};
        bool fresh = false;
        message(ph, QString::number(tid), msg, &fresh);
        ++here[QString::number(tid)];
        any = true;
        // A new text that came just now: a card (not the history sent when linking)
        if (fresh && type == 1 && !msg.value(QLatin1String("read")).toBool() && nowMs() - date < 3 * 60 * 1000) {
            const QString from = people.value(0);
            const QString name = nameFor(ph.id, from);
            // (the Messages app's own notification of it: the same words)
            QStringList same;
            for (const QJsonValue &v : std::as_const(m_cards)) {
                const QJsonObject c = v.toObject();
                if (c.value(QLatin1String("phone")).toString() == ph.id && c.value(QLatin1String("kind")).toString() == QLatin1String("note")
                    && c.value(QLatin1String("text")).toString().trimmed() == msg.value(QLatin1String("body")).toString().trimmed()
                    && !c.value(QLatin1String("ref")).toString().isEmpty())
                    same << c.value(QLatin1String("ref")).toString();
            }
            for (const QString &ref : std::as_const(same)) dropCards(ph.id, QStringLiteral("note"), ref);
            addCard({{"kind", "text"}, {"phone", ph.id}, {"ref", QString::number(tid)}, {"thread", QString::number(tid)}, {"from", from},
                     {"fromName", name}, {"text", msg.value(QLatin1String("body"))}, {"group", people.size() > 1}, {"pictures", parts.size()}, {"canReply", true}});
        }
    }
    // The answer to a conversation asked for (Engine::thread): that thread is whole now.
    // (Not any thread with two messages: a new text beside the latest one isn't its history;
    // a new text comes alone, the phone's answer with the conversation's messages.)
    for (auto it = here.cbegin(); it != here.cend(); ++it) {
        const QString &tid = it.key();
        if (it.value() < 2 || !ph.asked.remove(tid)) continue;
        QJsonObject &d = m_store.data(ph.id);
        QJsonObject threads = d.value(QLatin1String("threads")).toObject();
        QJsonObject t = threads.value(tid).toObject();
        t.insert(QStringLiteral("fetched"), true);
        threads.insert(tid, t);
        d.insert(QStringLiteral("threads"), threads);
    }
    if (any) touched(ph.id);
}

// A message into its conversation, kept in date order; one with the same id
// replaces it, and a "sending" stand-in of ours goes when the phone's copy comes
QJsonObject Engine::message(Phone &ph, const QString &threadId, const QJsonObject &m, bool *isNew)
{
    QJsonObject &d = m_store.data(ph.id);
    QJsonObject threads = d.value(QLatin1String("threads")).toObject();
    QJsonObject t = threads.value(threadId).toObject();
    QJsonArray msgs = t.value(QLatin1String("messages")).toArray();
    const QString id = m.value(QLatin1String("id")).toString();
    *isNew = true;
    for (qsizetype i = msgs.size() - 1; i >= 0; --i) {
        const QJsonObject x = msgs.at(i).toObject();
        if (x.value(QLatin1String("id")).toString() == id) { *isNew = false; msgs.removeAt(i); continue; }
        if (m.value(QLatin1String("out")).toBool() && x.value(QLatin1String("status")).toString() == QLatin1String("sending")
            && x.value(QLatin1String("id")).toString().startsWith(QLatin1String("local:")) && x.value(QLatin1String("body")) == m.value(QLatin1String("body")))
            msgs.removeAt(i);
    }
    QJsonObject keep = m;
    const QJsonArray people = keep.take(QStringLiteral("people")).toArray();
    qsizetype at = msgs.size();
    const double date = keep.value(QLatin1String("date")).toDouble();
    while (at > 0 && msgs.at(at - 1).toObject().value(QLatin1String("date")).toDouble() > date) --at;
    msgs.insert(at, keep);
    while (msgs.size() > 5000) msgs.removeFirst();
    t.insert(QStringLiteral("messages"), msgs);
    if (!people.isEmpty() && (t.value(QLatin1String("people")).toArray().isEmpty() || people.size() > t.value(QLatin1String("people")).toArray().size()))
        t.insert(QStringLiteral("people"), people);
    t.insert(QStringLiteral("via"), ph.kind);
    threads.insert(threadId, t);
    d.insert(QStringLiteral("threads"), threads);
    touched(ph.id);
    return keep;
}

void Engine::onAttachment(Phone &ph, const Packet &p)
{
    if (!ph.link || !p.hasPayload()) return;
    // "filename" is the part's unique identifier: find which part asked for it
    const QString uid = clean(p.body.value(QLatin1String("filename")).toString(), 120);
    QString key;
    const QJsonObject threads = m_store.data(ph.id).value(QLatin1String("threads")).toObject();
    for (const QJsonValue &t : threads)
        for (const QJsonValue &m : t.toObject().value(QLatin1String("messages")).toArray())
            for (const QJsonValue &part : m.toObject().value(QLatin1String("parts")).toArray())
                if (part.toObject().value(QLatin1String("key")).toString().section(u'|', 1) == uid) key = part.toObject().value(QLatin1String("key")).toString();
    if (key.isEmpty()) return;
    const QString tmp = QDir::tempPath() + QStringLiteral("/part-") + QString::number(nowMs());
    ph.link->fetchPayload(p, tmp, 64LL * 1024 * 1024, [this, id = ph.id, key, tmp](bool ok) {
        if (ok) {
            const QByteArray jpg = safeImage(tmp, 2048, "JPG");
            if (!jpg.isEmpty()) { m_store.putPicture(id, key, jpg); m_changed.start(); }
        }
        QFile::remove(tmp);
    });
}

void Engine::onTelephony(Phone &ph, const Packet &p)
{
    const QString event = p.body.value(QLatin1String("event")).toString();
    const QString number = clean(p.body.value(QLatin1String("phoneNumber")).toString(), 40);
    QString name = clean(p.body.value(QLatin1String("contactName")).toString(), 120);
    if (name.isEmpty()) name = nameFor(ph.id, number);
    if (p.body.value(QLatin1String("isCancel")).toBool() || event == QLatin1String("talking")) {
        dropCards(ph.id, QStringLiteral("call"), QString());
        if (event == QLatin1String("talking")) {
            QJsonArray calls = m_store.data(ph.id).value(QLatin1String("calls")).toArray();
            calls.append(QJsonObject{{"date", nowMs()}, {"event", "answered"}, {"number", number}, {"name", name}});
            m_store.data(ph.id).insert(QStringLiteral("calls"), calls);
            touched(ph.id);
        }
        return;
    }
    if (event == QLatin1String("ringing")) {
        dropCards(ph.id, QStringLiteral("call"), QString());
        addCard({{"kind", "call"}, {"phone", ph.id}, {"number", number}, {"name", name}, {"canMute", true}});
    } else if (event == QLatin1String("missedCall")) {
        dropCards(ph.id, QStringLiteral("call"), QString());
        addCard({{"kind", "missed"}, {"phone", ph.id}, {"number", number}, {"name", name}});
        QJsonArray calls = m_store.data(ph.id).value(QLatin1String("calls")).toArray();
        calls.append(QJsonObject{{"date", nowMs()}, {"event", "missed"}, {"number", number}, {"name", name}});
        while (calls.size() > 500) calls.removeFirst();
        m_store.data(ph.id).insert(QStringLiteral("calls"), calls);
        touched(ph.id);
    }
}

void Engine::onClipboard(Phone &ph, const Packet &p)
{
    const QString text = p.body.value(QLatin1String("content")).toString();
    if (text.isEmpty() || text.size() > 65536 || text == m_lastClip) return;
    // On linking the phone sends what it has; taken only if it was copied in the last minute
    if (p.type == QLatin1String("kdeconnect.clipboard.connect")) {
        const qint64 ts = p.body.value(QLatin1String("timestamp")).toVariant().toLongLong();
        if (ts <= 0 || ts <= m_lastClipAt || nowMs() - ts > 60 * 1000) return;
    }
    m_lastClip = text;
    m_lastClipAt = nowMs();
    // The shell puts it on the clipboard and says so (never showing it)
    dropCards(ph.id, QStringLiteral("clipboard"), QString());
    addCard({{"kind", "clipboard"}, {"phone", ph.id}, {"text", text}, {"chars", int(text.size())}});
}

void Engine::onMedia(Phone &ph, const Packet &p)
{
    const QJsonObject b = p.body;
    if (b.contains(QLatin1String("playerList"))) {
        const QJsonArray players = b.value(QLatin1String("playerList")).toArray();
        const QString cur = ph.media.value(QLatin1String("player")).toString();
        if (!players.isEmpty() && !players.contains(cur)) {
            ph.media = {{"player", clean(players.first().toString(), 80)}};
            sendTo(ph.id, QStringLiteral("kdeconnect.mpris.request"), {{"player", ph.media.value(QLatin1String("player"))}, {"requestNowPlaying", true}});
        }
        if (players.isEmpty()) ph.media = {};
    }
    if (b.contains(QLatin1String("player")) && (b.contains(QLatin1String("title")) || b.contains(QLatin1String("isPlaying")))) {
        QJsonObject m = ph.media;
        m.insert(QStringLiteral("player"), clean(b.value(QLatin1String("player")).toString(), 80));
        for (const char *k : {"title", "artist", "album"})
            if (b.contains(QLatin1String(k))) m.insert(QLatin1String(k), clean(b.value(QLatin1String(k)).toString(), 200));
        for (const char *k : {"isPlaying", "canGoNext", "canGoPrevious", "canPause", "canPlay"})
            if (b.contains(QLatin1String(k))) m.insert(QLatin1String(k), b.value(QLatin1String(k)).toBool());
        for (const char *k : {"pos", "length"})
            if (b.contains(QLatin1String(k))) m.insert(QLatin1String(k), b.value(QLatin1String(k)).toDouble());
        m.insert(QStringLiteral("at"), nowMs());
        ph.media = m;
    }
    m_changed.start();
}

// Shared from the KDE Connect app: files land like Nearby Share's (Downloads ›
// Nearby, marked where they came from); text and links become a card
void Engine::onShare(Phone &ph, const Packet &p)
{
    const QJsonObject b = p.body;
    if (b.contains(QLatin1String("text"))) {
        addCard({{"kind", "shared-text"}, {"phone", ph.id}, {"text", clean(b.value(QLatin1String("text")).toString(), 20000)}});
        return;
    }
    if (b.contains(QLatin1String("url"))) {
        const QUrl u(b.value(QLatin1String("url")).toString().left(4000), QUrl::StrictMode);
        if (u.isValid() && (u.scheme() == QLatin1String("https") || u.scheme() == QLatin1String("http")))
            addCard({{"kind", "link"}, {"phone", ph.id}, {"url", u.toString(QUrl::FullyEncoded)}});
        return;
    }
    if (!p.hasPayload() || !ph.link) return;
    QDir().mkpath(m_paths.shares);
    const QString dest = freeName(m_paths.shares, b.value(QLatin1String("filename")).toString());
    // Written as "….phone-part" until whole, then named (not hidden: the
    // engine may write no hidden files, its AppArmor profile says)
    const QString part = dest + QStringLiteral(".phone-part");
    ph.link->fetchPayload(p, part, 8LL * 1024 * 1024 * 1024, [this, id = ph.id, name = ph.name, part, dest](bool ok) {
        if (!ok) { QFile::remove(part); return; }
        if (QFileInfo::exists(dest) || !QFile::rename(part, dest)) { QFile::remove(part); return; }
        QFile::setPermissions(dest, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
        const QByteArray path = QFile::encodeName(dest);
        const QByteArray via = "phone", from = name.toUtf8(), when = QByteArray::number(QDateTime::currentSecsSinceEpoch());
        ::setxattr(path.constData(), "user.zirah.via", via.constData(), size_t(via.size()), 0);
        ::setxattr(path.constData(), "user.zirah.from", from.constData(), size_t(from.size()), 0);
        ::setxattr(path.constData(), "user.zirah.downloaded", when.constData(), size_t(when.size()), 0);
        addCard({{"kind", "file"}, {"phone", id}, {"name", QFileInfo(dest).fileName()}, {"path", dest}, {"size", QFileInfo(dest).size()}});
    });
}

// The phone's names, used for names only: number → name, nothing added to Contacts
void Engine::onContacts(Phone &ph, const Packet &p)
{
    if (p.type == QLatin1String("kdeconnect.contacts.response_uids_timestamps")) {
        QJsonArray uids;
        for (const QJsonValue &u : p.body.value(QLatin1String("uids")).toArray()) {
            uids.append(u.toString().left(64));
            if (uids.size() == 200) {
                sendTo(ph.id, QStringLiteral("kdeconnect.contacts.request_vcards_by_uid"), {{"uids", uids}});
                uids = {};
            }
        }
        if (!uids.isEmpty()) sendTo(ph.id, QStringLiteral("kdeconnect.contacts.request_vcards_by_uid"), {{"uids", uids}});
        return;
    }
    if (p.type != QLatin1String("kdeconnect.contacts.response_vcards")) return;
    QJsonObject &d = m_store.data(ph.id);
    QJsonObject names = d.value(QLatin1String("names")).toObject(), numbers = d.value(QLatin1String("numbers")).toObject();
    for (const QJsonValue &u : p.body.value(QLatin1String("uids")).toArray()) {
        for (const VCardPerson &person : parseVCards(p.body.value(u.toString()).toString().left(64 * 1024))) {
            if (person.name.isEmpty()) continue;
            for (const QString &n : person.numbers) {
                const QString k = numberKey(n);
                if (k.isEmpty()) continue;
                names.insert(k, person.name);
                numbers.insert(k, n);
            }
        }
        if (names.size() > 20000) break;
    }
    d.insert(QStringLiteral("names"), names);
    d.insert(QStringLiteral("numbers"), numbers);
    touched(ph.id);
}
}
