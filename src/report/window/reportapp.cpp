// SPDX-License-Identifier: GPL-3.0-or-later
#include "reportapp.h"

#include "weekly.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QGuiApplication>

static ReportApp *g_app = nullptr;

ReportApp *ReportApp::create(QQmlEngine *, QJSEngine *)
{
    if (!g_app) g_app = new ReportApp(qApp);
    QJSEngine::setObjectOwnership(g_app, QJSEngine::CppOwnership);
    return g_app;
}

ReportApp::ReportApp(QObject *parent) : QObject(parent)
{
    m_toastGoes.setSingleShot(true);
    connect(&m_toastGoes, &QTimer::timeout, this, [this] { m_toast.clear(); m_undo = {}; emit toastChanged(); });
    WeeklyClient *w = WeeklyClient::instance();
    connect(w, &WeeklyClient::changed, this, [this] { read(); emit changed(); });
    connect(w, &WeeklyClient::wayBack, this, [this](const QString &key, const QString &way, const QString &day) {
        if (key != m_look.value(QStringLiteral("key")).toString()) return;
        m_way = way;
        m_wayDay = day;
        emit changed();
    });
}

static QDBusMessage toShell(const char *method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"), QLatin1String(method));
}

// A question about the report goes to the professor's card in the top bar, when
// his AI is on; without it the button opens Network Monitor
void ReportApp::askWhetherHeAnswers()
{
    if (qEnvironmentVariableIsSet("ZIRAH_SNAPSHOT")) { m_answers = !qEnvironmentVariableIsSet("ZIRAH_WEEKLY_NO_AI"); return; }
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(toShell("ProfessorAnswers"), 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<bool> r = *w;
        const bool yes = !r.isError() && r.value();
        if (yes != m_answers) { m_answers = yes; emit changed(); }
    });
}

void ReportApp::start(const QStringList &args)
{
    QString week, look;
    for (qsizetype i = 0; i < args.size(); ++i) {
        if (args.at(i) == QLatin1String("--weeks")) { go(QStringLiteral("weeks")); return; }
        if (args.at(i) == QLatin1String("--how")) { go(QStringLiteral("how")); return; }
        if (args.at(i) == QLatin1String("--look")) look = args.value(++i);
        else if (weekly::Week::fromKey(args.at(i)).valid()) week = args.at(i);
    }
    open(week);
    if (!look.isEmpty()) this->look(look);
    askWhetherHeAnswers();
}

void ReportApp::Show(const QStringList &args, const QString &token)
{
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toLatin1());
    start(args);
    emit show();
}

void ReportApp::read()
{
    WeeklyClient *w = WeeklyClient::instance();
    if (m_week.isEmpty() || w->report(m_week).isEmpty()) m_week = w->latest();
    m_report = m_week.isEmpty() ? QVariantMap() : w->report(m_week);
    m_look = m_id.isEmpty() ? QVariantMap() : w->look(m_week, m_id);
    if (m_page == QLatin1String("report") || m_page == QLatin1String("quiet"))
        m_page = m_report.isEmpty() ? QStringLiteral("weeks") : m_report.value(QStringLiteral("quiet")).toBool() && !m_whole ? QStringLiteral("quiet") : QStringLiteral("report");
    if (m_page == QLatin1String("look") && m_look.isEmpty()) m_page = QStringLiteral("report");
}

void ReportApp::go(const QString &page)
{
    m_whole = page == QLatin1String("whole") || (page == QLatin1String("report") && m_whole);
    m_page = page == QLatin1String("whole") ? QStringLiteral("report") : page;
    m_said.clear();
    read();
    emit changed();
}

void ReportApp::open(const QString &key)
{
    m_week = key;
    m_whole = false;
    m_id.clear();
    go(QStringLiteral("report"));
    if (!m_week.isEmpty()) WeeklyClient::instance()->markRead(m_week);
}

void ReportApp::look(const QString &id)
{
    m_id = id;
    m_way.clear();
    m_wayDay.clear();
    go(QStringLiteral("look"));
    if (m_look.isEmpty()) return;
    WeeklyClient *w = WeeklyClient::instance();
    w->readBlocked();
    w->findWayBack(m_look.value(QStringLiteral("key")).toString(), m_look.value(QStringLiteral("since")).toString());
}

// Back goes to the page before; on the first page it does nothing (Esc used to close the window there).
void ReportApp::back()
{
    if (!canGoBack()) return;
    if (m_page == QLatin1String("look") || m_page == QLatin1String("report")) { m_whole = false; go(QStringLiteral("report")); }
    else if (m_page == QLatin1String("how")) go(QStringLiteral("weeks"));
    else go(QStringLiteral("report"));
}
void ReportApp::close() { QGuiApplication::quit(); }

void ReportApp::tell(const QString &text, std::function<void()> undo)
{
    m_toast = text;
    m_undo = std::move(undo);
    m_toastGoes.start(m_undo ? 9000 : 6000);
    emit toastChanged();
}
void ReportApp::undo()
{
    const auto back = m_undo;
    m_toast.clear();
    m_undo = {};
    emit toastChanged();
    if (back) back();
}

void ReportApp::fine(const QString &id, const QString &name, bool fine)
{
    const QString page = m_page, look = m_id;
    if (m_page == QLatin1String("look")) m_page = QStringLiteral("report");
    // (the report stays open: it doesn't turn into the quiet page under the pointer)
    m_whole = true;
    WeeklyClient::instance()->setFine(id, name, fine);
    tell(tr("Fine. He won’t bring it up again.", "the professor, about an app"), [this, id, name, page, look] {
        m_page = page;
        m_id = look;
        WeeklyClient::instance()->setFine(id, name, false);
    });
}

void ReportApp::block(const QString &key, const QString &host, bool on)
{
    if (m_busy) return;
    m_busy = true;
    m_said.clear();
    emit changed();
    WeeklyClient::instance()->block(key, host, on, [this, key, host, on](bool ok, const QString &why) {
        m_busy = false;
        if (!ok) { m_said = why; emit changed(); return; }
        emit changed();
        tell(on ? tr("%1 is blocked for this app.", "a site").arg(host) : tr("%1 is let through again.", "a site").arg(host), [this, key, host, on] { block(key, host, !on); });
    });
}

void ReportApp::ask()
{
    if (!m_answers) { WeeklyClient::instance()->open(QStringLiteral("app:org.zirah.NetworkMonitor")); return; }
    QDBusMessage m = toShell("AskAboutWeek");
    m << m_week;
    QDBusConnection::sessionBus().call(m, QDBus::NoBlock);
}
