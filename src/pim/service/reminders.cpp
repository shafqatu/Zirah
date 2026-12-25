// zirah-pim: reminders. The service fires them (Calendar may be closed) and
// the shell shows them as Zirah notifications with Snooze, Open and Join.
// The wall clock is looked at every 30 seconds rather than trusted to a long
// timer, so sleep, clock changes and time-zone moves are noticed; reminders
// whose time passed while the computer slept (or nobody was signed in) come
// at wake, marked missed, oldest first, while their event hasn't ended.
#include "service.h"

#include <QDateTime>

namespace
{
qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }
}

void PimService::scheduleReminders()
{
    // Soon (a change may have made something due), and at most 30 seconds from now
    m_reminderTimer.start(m_reminderTimer.isActive() ? qMin(m_reminderTimer.remainingTime(), 1000) : 1000);
}

void PimService::checkReminders()
{
    const qint64 now = nowSecs();
    // On the first look after starting: what was missed in the last 6 hours
    const qint64 since = m_lastCheck > 0 && m_lastCheck <= now ? m_lastCheck - 1 : now - 6 * 3600;
    qint64 nextDue = now + 30;

    struct Due { qint64 at; QJsonObject note; };
    QHash<QString, Due> perEvent;   // one reminder per event time: the latest one due
    for (const QJsonValue &v : occurrences(now - 36 * 3600, now + 3 * 86400, {})) {   // reminders up to two days ahead
        const QJsonObject o = v.toObject();
        if (o.value("kind").toString() != "event") continue;
        if (o.value("myStatus").toString() == "DECLINED" || o.value("status").toString() == "CANCELLED") continue;
        const qint64 start = pim::ical::seconds(o.value("start")), end = pim::ical::seconds(o.value("end"));
        for (const QJsonValue &m : o.value("alarms").toArray()) {
            const int minutes = m.toInt();
            const qint64 at = start - qint64(minutes) * 60;
            if (at > now) { nextDue = qMin(nextDue, at); continue; }
            if (at <= since) continue;
            const QString key = o.value("key").toString() + '|' + QString::number(minutes);
            if (m_store.reminded(key)) continue;
            m_store.setReminded(key, now);
            if (end <= now) continue;   // over already: nothing to remind of
            const bool missed = now - at > 5 * 60;
            const QString eventKey = o.value("key").toString();
            if (perEvent.contains(eventKey) && perEvent[eventKey].at > at) continue;
            QJsonObject note{{"key", key}, {"event", eventKey}, {"calendar", o.value("calendar")}, {"calendarName", o.value("calendarName")},
                             {"color", o.value("color")}, {"uid", o.value("uid")}, {"recurrenceId", o.value("recurrenceId")},
                             {"title", o.value("summary")}, {"start", double(start)}, {"end", double(end)}, {"allDay", o.value("allDay")},
                             {"location", o.value("location")}, {"link", o.value("link")}, {"minutes", minutes},
                             {"missed", missed}, {"at", double(at)}};
            perEvent.insert(eventKey, Due{at, note});
        }
    }
    QList<Due> due = perEvent.values();
    std::sort(due.begin(), due.end(), [](const Due &a, const Due &b) { return a.at < b.at; });
    for (const Due &d : due) {
        Pending p;
        p.note = d.note;
        p.at = 0;
        m_pending << p;
    }
    // Snoozed ones whose time came
    for (const Pending &p : m_pending)
        if (p.at > now) nextDue = qMin(nextDue, p.at);
    deliverPending();
    if (m_lastCheck == 0 || now - m_lastCheck > 3600) m_store.pruneReminders(now - 40 * 86400);
    m_lastCheck = now;
    m_reminderTimer.start(int(qBound<qint64>(qint64(1), nextDue - now, qint64(30))) * 1000);
}

void PimService::deliverPending()
{
    bool anyone = false;
    for (Client *c : m_clients)
        if (c->watching && !c->mail) anyone = true;
    if (!anyone) return;   // kept until the shell is there
    const qint64 now = nowSecs();
    for (int i = 0; i < m_pending.size();) {
        if (m_pending[i].at > now) { ++i; continue; }
        QJsonObject note = m_pending[i].note;
        // Snoozed while it began: "started 5 minutes ago"
        if (pim::ical::seconds(note.value("start")) < now - 60) note["started"] = true;
        if (pim::ical::seconds(note.value("end")) <= now) { m_pending.removeAt(i); continue; }
        push(QJsonObject{{"push", "reminder"}, {"note", note}});
        m_pending.removeAt(i);
    }
}
