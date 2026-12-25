// zirah-pim: invitations Mail hands over (iMIP, RFC 6047). Mail reads the
// message's calendar part and asks here what to show; the answer goes the way
// the account expects (Google's or a CalDAV server's own scheduling, Microsoft
// Graph, or a reply e-mail that Mail sends), so nobody gets two.
//
// Strangers' invitations are shown too (the person's choice), but never added
// by themselves; "Decline quietly" sends nothing and only remembers the no.
#include "service.h"

#include "accountsfile.h"

#include <QCryptographicHash>
#include <QDateTime>

namespace
{
QString answerWords(const QString &partstat)
{
    if (partstat == "ACCEPTED") return QObject::tr("Yes");
    if (partstat == "TENTATIVE") return QObject::tr("Maybe");
    if (partstat == "DECLINED") return QObject::tr("No");
    return {};
}

// One address, nothing else: an ORGANIZER line can say anything (several
// addresses, line breaks), and Mail sends the answer to what this gives it
bool plainAddress(const QString &a)
{
    if (a.count(u'@') != 1 || a.startsWith(u'@') || a.endsWith(u'@')) return false;
    for (const QChar c : a)
        if (c.isSpace() || c.unicode() < 32 || c == u',' || c == u';' || c == u'<' || c == u'>' || c == u'"') return false;
    return true;
}
}

QString PimService::calendarForAddress(const QString &email) const
{
    const QString e = email.trimmed().toLower();
    for (const QJsonValue &v : m_accounts) {
        const QJsonObject a = v.toObject();
        if (a.value("email").toString().toLower() != e && a.value("dav").toObject().value("principalEmail").toString().toLower() != e) continue;
        if (!a.value("calendar").toObject().value("on").toBool()) continue;
        for (const pim::Collection &c : m_store.collections("calendar"))
            if (c.account == a.value("id").toString() && !c.readOnly && c.enabled) return c.id;
    }
    return QStringLiteral("local:calendar");
}

void PimService::invitation(const QJsonObject &req, Reply reply)
{
    const QByteArray ics = req.value("ics").toString().toUtf8();
    if (ics.isEmpty() || ics.size() > 2 * 1024 * 1024 || !pim::ical::looksLikeCalendar(ics)) {
        reply({{"error", tr("The message’s calendar part couldn’t be read.")}});
        return;
    }
    QStringList mine = myEmails();
    const QString to = req.value("to").toString().trimmed().toLower();
    if (!to.isEmpty() && !mine.contains(to)) mine.prepend(to);
    QJsonObject inv = pim::ical::invitation(ics, mine);
    if (inv.isEmpty()) { reply({{"error", tr("The message’s calendar part couldn’t be read.")}}); return; }
    const QString method = inv.value("method").toString();
    const QString uid = inv.value("uid").toString();
    const QString from = req.value("from").toString().trimmed().toLower();
    const QString organizer = inv.value("organizer").toObject().value("email").toString().toLower();
    QString me = inv.value("me").toObject().value("email").toString().toLower();
    if (me.isEmpty()) me = to;

    // Known: in Contacts, or written to before
    const bool known = !m_store.cardsWithEmail(from).isEmpty() || m_store.knownAddress(from)
                       || (!organizer.isEmpty() && (!m_store.cardsWithEmail(organizer).isEmpty() || m_store.knownAddress(organizer)));
    QJsonObject out{{"invitation", inv}, {"known", known}};
    if (!organizer.isEmpty() && !from.isEmpty() && organizer != from) out["onBehalf"] = true;

    // The copy already in a calendar of mine
    std::optional<pim::EventRow> stored;
    std::optional<pim::Collection> storedIn;
    for (const pim::EventRow &e : m_store.eventsWithUid(uid)) {
        if (e.dirty == 2) continue;
        stored = e;
        storedIn = m_store.collection(e.collection);
        break;
    }
    const int seq = inv.value("sequence").toInt();
    const int storedSeq = stored ? pim::ical::sequenceOf(stored->ics) : -1;
    // The stored copy's own ORGANIZER, exactly: an invitation with none (which
    // matched any "mailto:" in the copy) or a look-alike address (a prefix of
    // the real one) mustn't change or cancel it
    const QString storedOrganizer = stored ? pim::ical::details(stored->ics, 0).value("organizer").toObject().value("email").toString().toLower() : QString();
    const bool sameOrganizer = stored && !organizer.isEmpty() && organizer == storedOrganizer;
    // Scheduling servers (Google, Microsoft, CalDAV with auto-schedule) apply updates themselves
    const QJsonObject acc = storedIn ? account(storedIn->account) : QJsonObject();
    const bool serverDoes = storedIn && (storedIn->source == "graph" || acc.value("kind").toString() == "google"
                                         || acc.value("dav").toObject().value("scheduling").toBool());
    QString state = "new";
    if (method == "CANCEL") {
        state = stored ? QStringLiteral("cancelled") : QStringLiteral("cancelledUnknown");
        if (stored && sameOrganizer && !serverDoes && storedIn) {
            bool gone = false;
            const QByteArray left = pim::ical::applyCancel(stored->ics, ics, &gone);
            m_cancelled.insert(uid, stored->ics);
            if (gone) {
                if (storedIn->source == "local" || stored->href.isEmpty()) m_store.removeEvent(storedIn->id, uid);
                else { stored->dirty = 2; m_store.putEvent(*stored); }
            } else if (!left.isEmpty()) {
                stored->ics = left;
                if (storedIn->source != "local") stored->dirty = 1;
                m_store.putEvent(*stored);
            }
            eventChanged(*storedIn);
            out["removed"] = true;
        }
    } else if (method == "REPLY") {
        // Someone answered an invitation of mine: their answer goes on my copy
        state = "reply";
        if (stored && storedIn && !serverDoes && !storedIn->readOnly) {
            for (const QJsonValue &v : inv.value("attendees").toArray()) {
                const QJsonObject p = v.toObject();
                if (p.value("email").toString().toLower() != from) continue;
                QJsonObject d = pim::ical::details(stored->ics, 0);
                QJsonArray people = d.value("attendees").toArray();
                for (int i = 0; i < people.size(); ++i) {
                    QJsonObject x = people[i].toObject();
                    if (x.value("email").toString().toLower() == from) { x["status"] = p.value("status"); people[i] = x; }
                }
                QString err;
                QByteArray split;
                const QByteArray text = pim::ical::applyEdit(stored->ics, {{"attendees", people}, {"organizer", d.value("organizer")}}, "all", 0, &split, &err);
                if (!text.isEmpty()) {
                    stored->ics = text;
                    if (storedIn->source != "local") stored->dirty = 1;
                    m_store.putEvent(*stored);
                    eventChanged(*storedIn);
                    out["recorded"] = true;
                }
            }
        }
    } else if (stored) {
        const QString myStatus = pim::ical::invitation(stored->ics, mine).value("me").toObject().value("status").toString();
        out["myStatus"] = myStatus;
        if (seq < storedSeq) state = "stale";        // an older copy: it can't undo a newer one
        else if (seq > storedSeq) {
            state = "update";
            if (sameOrganizer && !serverDoes && storedIn && !storedIn->readOnly) {
                // The new time goes in; my answer stays unless I change it
                stored->ics = pim::ical::asCalendarCopy(ics, me, myStatus.isEmpty() ? QStringLiteral("NEEDS-ACTION") : myStatus);
                if (storedIn->source != "local") stored->dirty = 1;
                m_store.putEvent(*stored);
                eventChanged(*storedIn);
                out["applied"] = true;
            }
        } else if (seq > 0 && !myStatus.isEmpty() && myStatus != "NEEDS-ACTION") {
            // An update already in the calendar (opened again): say so, the answer stays
            state = "update";
            out["applied"] = true;
        } else state = myStatus.isEmpty() || myStatus == "NEEDS-ACTION" ? QStringLiteral("new") : QStringLiteral("answered");
    }
    if (m_store.setting("declined:" + uid) == "1" && state == "new") state = "declinedQuietly";
    out["state"] = state;

    // Where it would go, and who'd tell the organizer
    const QString calendar = storedIn ? storedIn->id : calendarForAddress(me);
    auto c = m_store.collection(calendar);
    out["calendar"] = calendar;
    out["calendarName"] = c ? c->name : QString();
    out["color"] = c ? c->color : QString();
    const QJsonObject ca = c ? account(c->account) : QJsonObject();
    const QString kind = ca.value("kind").toString();
    out["answerBy"] = c && c->source == "graph" ? QStringLiteral("microsoft")
                    : kind == "google" && stored ? QStringLiteral("google")
                    : stored && ca.value("dav").toObject().value("scheduling").toBool() ? QStringLiteral("server")
                    : QStringLiteral("mail");
    out["calendarWords"] = c ? (c->source == "local" ? tr("%1 on this computer").arg(c->name)
                                                      : tr("%1 on %2").arg(c->name, ca.value("email").toString()))
                             : QString();

    // My day around it, and what it clashes with
    const qint64 start = pim::ical::seconds(inv.value("start")), end = pim::ical::seconds(inv.value("end"));
    if (start > 0) {
        const QDate day = QDateTime::fromSecsSinceEpoch(start).date();
        const qint64 a = day.startOfDay().toSecsSinceEpoch(), b = day.addDays(1).startOfDay().toSecsSinceEpoch();
        QJsonArray dayList, clashes;
        for (const QJsonValue &v : occurrences(a, b, {})) {
            QJsonObject o = v.toObject();
            if (o.value("uid").toString() == uid) continue;
            dayList << o;
            if (!o.value("allDay").toBool() && o.value("start").toDouble() < end && o.value("end").toDouble() > start
                && o.value("myStatus").toString() != "DECLINED")
                clashes << QJsonObject{{"summary", o.value("summary")}, {"start", o.value("start")}, {"end", o.value("end")},
                                       {"calendarName", o.value("calendarName")}, {"color", o.value("color")}};
        }
        out["day"] = dayList;
        out["clashes"] = clashes;
    }
    reply(out);
}

void PimService::answer(const QJsonObject &req, Reply reply)
{
    const QByteArray ics = req.value("ics").toString().toUtf8();
    const QString how = req.value("how").toString();   // ACCEPTED, TENTATIVE, DECLINED
    if (!(how == "ACCEPTED" || how == "TENTATIVE" || how == "DECLINED") || !pim::ical::looksLikeCalendar(ics)) {
        reply({{"error", tr("That answer can’t be given.")}});
        return;
    }
    const bool quiet = req.value("quiet").toBool() && how == "DECLINED";
    const QString comment = req.value("comment").toString().left(2000);
    QStringList mine = myEmails();
    const QString to = req.value("to").toString().trimmed().toLower();
    if (!to.isEmpty() && !mine.contains(to)) mine.prepend(to);
    const QJsonObject inv = pim::ical::invitation(ics, mine);
    const QString uid = inv.value("uid").toString();
    QString me = inv.value("me").toObject().value("email").toString().toLower();
    if (me.isEmpty()) me = to;
    if (uid.isEmpty() || me.isEmpty()) { reply({{"error", tr("You aren’t on this invitation’s list, so there’s nothing to answer.")}}); return; }

    if (quiet) {
        // Nothing sent; the no is remembered so it isn't asked again
        m_store.setSetting("declined:" + uid, "1");
        for (const pim::EventRow &e : m_store.eventsWithUid(uid))
            if (auto c = m_store.collection(e.collection); c && c->source == "local") {
                m_store.removeEvent(c->id, uid);
                eventChanged(*c);
            }
        reply({{"ok", true}, {"sent", "nobody"}, {"words", tr("Declined quietly. Nobody was told.")}});
        return;
    }

    std::optional<pim::EventRow> stored;
    std::optional<pim::Collection> storedIn;
    for (const pim::EventRow &e : m_store.eventsWithUid(uid)) {
        if (e.dirty == 2) continue;
        stored = e;
        storedIn = m_store.collection(e.collection);
        break;
    }
    const QString words = answerWords(how);

    // Microsoft: Graph accepts or declines, and Microsoft tells the organizer
    if (storedIn && storedIn->source == "graph") {
        State &s = m_states[storedIn->account];
        const QString id = stored->href;
        const QString accountId = storedIn->account;
        auto self = QPointer<PimService>(this);
        withToken(accountId, [self, accountId, id, how, comment, reply, words](const QString &token, const QString &error) {
            if (!self) return;
            if (token.isEmpty()) { reply({{"error", error}}); return; }
            State &st = self->m_states[accountId];
            if (!st.graph) {
                st.graph = std::make_shared<pim::Graph>(&self->m_nam, accountId);
                QObject::connect(st.graph.get(), &pim::Graph::traffic, self, [self](const QString &a, qint64 n) { self->m_store.addTraffic(a, n); });
            }
            st.graph->setToken(token);
            const QString verb = how == "ACCEPTED" ? QStringLiteral("accept") : how == "TENTATIVE" ? QStringLiteral("tentativelyAccept") : QStringLiteral("decline");
            st.graph->answer(id, verb, comment, true, [self, accountId, reply, words](bool ok, const QString &err) {
                if (!self) return;
                if (!ok) { reply({{"error", err}}); return; }
                self->syncAccount(accountId, true);
                reply({{"ok", true}, {"sent", "microsoft"}, {"words", QObject::tr("You said %1. Microsoft told the organizer.").arg(words)}});
            });
        });
        Q_UNUSED(s);
        return;
    }

    // Google and CalDAV servers that schedule: my answer on the server's copy, the server tells the organizer
    if (storedIn && storedIn->source == "dav") {
        const QJsonObject a = account(storedIn->account);
        const bool scheduling = a.value("kind").toString() == "google" || a.value("dav").toObject().value("scheduling").toBool();
        if (scheduling && !storedIn->readOnly) {
            stored->ics = pim::ical::asCalendarCopy(stored->ics, me, how);
            stored->dirty = 1;
            m_store.putEvent(*stored);
            eventChanged(*storedIn);
            reply({{"ok", true}, {"sent", a.value("kind").toString() == "google" ? "google" : "server"},
                   {"words", a.value("kind").toString() == "google" ? tr("You said %1. Google tells the organizer.").arg(words)
                                                                    : tr("You said %1. Your calendar server tells the organizer.").arg(words)}});
            return;
        }
    }

    // Otherwise the copy goes in the calendar picked, and Mail sends the answer as an e-mail
    QString calendar = req.value("calendar").toString();
    if (calendar.isEmpty()) calendar = storedIn ? storedIn->id : calendarForAddress(me);
    auto c = m_store.collection(calendar);
    if (!c || c->readOnly || c->source == "webcal" || c->source == "holidays" || c->source == "birthdays") c = m_store.collection("local:calendar");
    if (c) {
        if (how == "DECLINED") {
            if (stored && storedIn) {
                if (storedIn->source == "local" || stored->href.isEmpty()) m_store.removeEvent(storedIn->id, uid);
                else { stored->dirty = 2; m_store.putEvent(*stored); }
                eventChanged(*storedIn);
            }
        } else {
            pim::EventRow e;
            if (stored && storedIn && storedIn->id == c->id) e = *stored;
            e.collection = c->id;
            e.ics = pim::ical::asCalendarCopy(ics, me, how);
            e.dirty = c->source == "local" ? 0 : 1;
            m_store.putEvent(e);
            if (stored && storedIn && storedIn->id != c->id) {
                if (storedIn->source == "local" || stored->href.isEmpty()) m_store.removeEvent(storedIn->id, uid);
                else { stored->dirty = 2; m_store.putEvent(*stored); }
            }
            eventChanged(*c);
        }
    }
    // The answer goes to the ORGANIZER only when that is one plain address: an
    // invitation without one has nobody to tell (Mail used to be handed "")
    const QString organizer = inv.value("organizer").toObject().value("email").toString();
    if (!plainAddress(organizer)) {
        reply({{"ok", true}, {"sent", "nobody"}, {"calendar", c ? c->id : QString()},
               {"words", tr("You said %1. The invitation names no organizer, so nobody was told.").arg(words)}});
        return;
    }
    const QString subject = (how == "ACCEPTED" ? tr("Accepted: %1") : how == "TENTATIVE" ? tr("Maybe: %1") : tr("Declined: %1")).arg(inv.value("summary").toString());
    reply({{"ok", true}, {"sent", "mail"}, {"calendar", c ? c->id : QString()},
           {"reply", QJsonObject{{"to", organizer}, {"from", me}, {"subject", subject},
                                 {"ics", QString::fromUtf8(pim::ical::reply(ics, me, how, comment))}, {"comment", comment}}},
           {"words", tr("You said %1. Mail sends your answer to %2.").arg(words, organizer)}});
}
