#include "agenda.h"

#include "notifications.h"
#include "language.h"
#include "opener.h"
#include "pimclient.h"

#include <QDateTime>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>

namespace
{
Agenda *s_agenda = nullptr;
// (as the top bar's clock: the person's choice, else their formats' language's)
QString hm(qint64 s) { return zirah::language::clock(QDateTime::fromSecsSinceEpoch(s)); }
}

Agenda::Agenda(QObject *parent) : QObject(parent)
{
    s_agenda = this;
    m_pim = new PimClient(PimClient::Full, true, this);
    connect(m_pim, &PimClient::connectedChanged, this, &Agenda::changed);
    connect(m_pim, &PimClient::changed, this, [this](const QString &what) {
        if (what == "events" || what == "calendars" || what == "today" || what == "connected" || what == "contacts" || what == "accounts") refresh();
    });
    connect(m_pim, &PimClient::reminder, this, &Agenda::remind);
    // The pill counts minutes, and today becomes tomorrow at midnight
    m_tick.setInterval(30 * 1000);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        const QString day = QDate::currentDate().toString(Qt::ISODate);
        if (day != m_today.value("date").toString()) refresh();
        else emit changed();   // the pill's minutes
    });
    m_tick.start();
    if (NotificationServer *n = NotificationServer::instance()) {
        connect(n, &NotificationServer::actionInvoked, this, &Agenda::onAction);
        connect(n, &NotificationServer::closed, this, [this](uint id, uint) { m_notes.remove(id); });
    }
    refresh();
}

Agenda *Agenda::instance() { return s_agenda; }

Agenda *Agenda::create(QQmlEngine *, QJSEngine *)
{
    if (!s_agenda) new Agenda;
    QJSEngine::setObjectOwnership(s_agenda, QJSEngine::CppOwnership);
    return s_agenda;
}

bool Agenda::connected() const { return m_pim && m_pim->connected(); }

void Agenda::refresh()
{
    m_pim->ask("today", {}, [this](const QJsonObject &answer) {
        if (answer.contains("error")) return;
        m_today = answer.toVariantMap();
        emit changed();
    });
}

QVariantList Agenda::events() const { return m_today.value("events").toList(); }
QVariantMap Agenda::tomorrow() const { return m_today.value("tomorrow").toMap(); }
QStringList Agenda::busy() const { return m_today.value("busy").toStringList(); }
int Agenda::pillMinutes() const { return m_today.value("pill", 15).toInt(); }

QVariantMap Agenda::pill() const
{
    // From N minutes before and while it lasts (Control Panel › Desktop & Dock › Top bar › Next event)
    const int before = pillMinutes();
    const QVariantMap next = m_today.value("next").toMap();
    if (before <= 0 || next.isEmpty()) return {};
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 start = qint64(next.value("start").toDouble()), end = qint64(next.value("end").toDouble());
    if (now < start - qint64(before) * 60 || now >= end) return {};
    QVariantMap p = next;
    const qint64 mins = (start - now + 59) / 60;
    if (now < start) p["words"] = mins <= 1 ? tr("%1 now").arg(next.value("summary").toString()) : tr("%1 in %2 min").arg(next.value("summary").toString()).arg(mins);
    else p["words"] = tr("%1 · %2 min left").arg(next.value("summary").toString()).arg((end - now + 59) / 60);
    p["started"] = now >= start;
    return p;
}

void Agenda::setPillMinutes(int minutes)
{
    m_pim->ask("setSetting", {{"key", "pill.minutes"}, {"value", QString::number(qBound(0, minutes, 240))}}, [this](const QJsonObject &) { refresh(); });
}

void Agenda::openCalendar(const QString &what)
{
    // "" today; "yyyy-mm-dd" a day; "CAL|UID|RID" an event; "new" a new one
    QStringList args;
    if (what == "new") args << "--new";
    else if (what.contains('|')) args << "--event" << what;
    else if (!what.isEmpty()) args << "--date" << what;
    zirah::launchDetached(QStringList{QStringLiteral("zirah-calendar")} + args, QStringLiteral("org.zirah.Calendar"));
}

void Agenda::join(const QString &link)
{
    const QUrl u(link);
    if (u.scheme() != "https" && u.scheme() != "http") return;
    // The meeting's page, in Firefox (web pages always open there)
    zirah::launchDetached({QStringLiteral("firefox-esr"), u.toString()}, QStringLiteral("firefox-esr"));
}

void Agenda::remind(const QVariantMap &note)
{
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    const qint64 start = qint64(note.value("start").toDouble()), end = qint64(note.value("end").toDouble());
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QString title = note.value("title").toString();
    const QString place = note.value("location").toString();
    QString when;
    if (note.value("allDay").toBool()) when = tr("Today, all day");
    else if (start > now) {
        const qint64 m = (start - now + 59) / 60;
        if (m >= 24 * 60) when = tr("Tomorrow, %1 – %2").arg(hm(start), hm(end));
        else if (m >= 60) when = tr("In %1 h %2 min, %3 – %4").arg(m / 60).arg(m % 60).arg(hm(start), hm(end));
        else if (m <= 1) when = tr("In a minute, %1 – %2").arg(hm(start), hm(end));
        else when = tr("In %1 minutes, %2 – %3").arg(m).arg(hm(start), hm(end));
    } else {
        const qint64 ago = (now - start) / 60;
        when = ago < 1 ? tr("Now, %1 – %2").arg(hm(start), hm(end)) : tr("Started at %1, %2 minutes ago").arg(hm(start)).arg(ago);
    }
    QString body = when + (place.isEmpty() ? QString() : QStringLiteral(" · ") + place);
    if (note.value("missed").toBool()) body += QStringLiteral(". ") + tr("Shown now because the computer was asleep or nobody was signed in.");
    // While the screen is shared or recorded, banners don't say what the event is
    const bool hide = n->quietReason() == "sharing";
    const QString summary = hide ? tr("An event at %1").arg(hm(start)) : title;
    QStringList actions{QStringLiteral("snooze"), tr("Snooze 5 min"), QStringLiteral("open"), tr("Open")};
    if (!note.value("link").toString().isEmpty()) actions << QStringLiteral("join") << tr("Join call");
    actions << QStringLiteral("default") << tr("Open");
    const QString app = tr("Calendar") + QStringLiteral(" · ") + note.value("calendarName").toString();
    const uint id = n->notify(app, 0, QStringLiteral("org.zirah.Calendar"), summary, hide ? QString() : body, actions,
                              {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Calendar")},
                               {QStringLiteral("urgency"), 1},   // Do Not Disturb holds it in the clock's list
                               {QStringLiteral("category"), QStringLiteral("x-zirah.reminder")}},
                              0);
    m_notes.insert(id, note);
}

void Agenda::onAction(uint id, const QString &key)
{
    if (!m_notes.contains(id)) return;
    const QVariantMap note = m_notes.take(id);
    if (key == "snooze") {
        m_pim->ask("snooze", {{"key", note.value("key").toString()}, {"note", QJsonObject::fromVariantMap(note)}, {"minutes", 5}}, PimClient::Answer());
    } else if (key == "join") {
        join(note.value("link").toString());
    } else {
        openCalendar(note.value("event").toString());
    }
    if (NotificationServer *n = NotificationServer::instance()) n->close(id, 2);
}
