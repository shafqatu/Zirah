// SPDX-License-Identifier: GPL-3.0-or-later
#include "problemsapp.h"
#include "sender.h"
#include "store.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPointer>
#include <QProcess>
#include <QThread>
#include <QUrl>

#include <cstdio>
#include <utility>

namespace
{
ProblemsApp *s_instance = nullptr;

// Runs work on a thread of its own, then hands its result back here
template <typename Work, typename Done>
void inThread(QObject *owner, Work work, Done done)
{
    QPointer<QObject> guard(owner);
    QThread *t = QThread::create([guard, work = std::move(work), done = std::move(done)]() mutable {
        auto result = work();
        if (guard) QMetaObject::invokeMethod(guard.data(), [done = std::move(done), result = std::move(result)]() mutable { done(result); }, Qt::QueuedConnection);
    });
    QObject::connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

// A desktop file's name, in the person's language when it has one
QString desktopName(const QString &appId)
{
    QFile f(QStringLiteral("/usr/share/applications/%1.desktop").arg(appId));
    if (appId.isEmpty() || appId.contains(u'/') || !f.open(QIODevice::ReadOnly)) return {};
    const QString lang = QLocale().name(), shortLang = lang.section(u'_', 0, 0);
    QString plain, local, localShort;
    bool entry = false;
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(u'[')) { entry = line == QLatin1String("[Desktop Entry]"); continue; }
        if (!entry) continue;
        if (line.startsWith(QLatin1String("Name="))) plain = line.mid(5);
        else if (line.startsWith(QStringLiteral("Name[%1]=").arg(lang))) local = line.section(u'=', 1);
        else if (line.startsWith(QStringLiteral("Name[%1]=").arg(shortLang))) localShort = line.section(u'=', 1);
    }
    return !local.isEmpty() ? local : !localShort.isEmpty() ? localShort : plain;
}

QString when(const QString &iso)
{
    const QDateTime t = QDateTime::fromString(iso, Qt::ISODate);
    if (!t.isValid()) return {};
    const QString time = QLocale().toString(t.time(), QLocale::ShortFormat);
    return t.date() == QDate::currentDate() ? QObject::tr("today at %1").arg(time) : QLocale().toString(t.date(), QStringLiteral("d MMM")) + u' ' + time;
}

QString kb(qint64 bytes) { return QLocale().toString(qMax(0.1, bytes / 1024.0), 'f', 1) + QStringLiteral(" KB"); }

// A kept report's title, as the waiting list and the report's own page show it
QString titleOf(const QJsonObject &r)
{
    const QString name = r.value(QLatin1String("appName")).toString(), kind = r.value(QLatin1String("kind")).toString();
    const QString summary = r.value(QLatin1String("summary")).toString();
    if (kind == QLatin1String("crash")) return ProblemsApp::tr("%1 stopped").arg(name);
    // (a check's summary is the computer's maker and model)
    if (kind == QLatin1String("check"))
        return summary.isEmpty() ? ProblemsApp::tr("Your check of this computer") : ProblemsApp::tr("Your check of %1", "a computer's maker and model").arg(summary);
    return name + QStringLiteral(": ") + summary;
}
}   // namespace

ProblemsApp::ProblemsApp(QObject *parent) : QObject(parent) { s_instance = this; }
ProblemsApp *ProblemsApp::instance() { return s_instance ? s_instance : new ProblemsApp(qApp); }
ProblemsApp *ProblemsApp::create(QQmlEngine *, QJSEngine *)
{
    ProblemsApp *p = instance();
    QJSEngine::setObjectOwnership(p, QJSEngine::CppOwnership);
    return p;
}

bool ProblemsApp::available() const { return problems::available(); }
QString ProblemsApp::host() const { return QUrl(problems::receiver()).host(); }

QVariantMap ProblemsApp::blanks() const
{
    // Filled in by whoever runs the receiver, with the receiver's address (CONTRACT.md)
    const QJsonObject o = problems::readJson(QStringLiteral("/usr/share/zirah/problems/privacy.json"));
    QVariantMap m;
    for (const char *k : {"keeper", "contact"}) m[QLatin1String(k)] = o.value(QLatin1String(k)).toString().left(300);
    return m;
}

QString ProblemsApp::chosen() const { return problems::choice().mode; }
QString ProblemsApp::since() const
{
    const problems::Choice c = problems::choice();
    return c.since.isValid() ? QLocale().toString(c.since, QLocale::ShortFormat) : QString();
}

QVariantMap ProblemsApp::app() const
{
    const QDateTime t = m_draft.about == QLatin1String("log") ? m_draft.picked.when : m_draft.crash.when;
    return {{"id", m_draft.appId}, {"name", m_draft.appName}, {"when", t.isValid() ? QLocale().toString(t.time(), QLocale::ShortFormat) : QString()}};
}

QString ProblemsApp::marked(const QString &text, const QString &bg, const QString &ink) const
{
    QString html = text.toHtmlEscaped();
    QString out;
    qsizetype at = 0;
    while (true) {
        const qsizetype open = html.indexOf(u'‹', at);
        if (open < 0) break;
        const qsizetype close = html.indexOf(u'›', open);
        if (close < 0) break;
        out += html.mid(at, open - at);
        out += QStringLiteral("<span style=\"background-color:%1;color:%2;font-weight:600\">").arg(bg, ink) + html.mid(open, close - open + 1) + QStringLiteral("</span>");
        at = close + 1;
    }
    out += html.mid(at);
    out.replace(u'\n', QStringLiteral("<br>"));
    return QStringLiteral("<span style=\"white-space:pre-wrap\">") + out + QStringLiteral("</span>");
}

QVariantList ProblemsApp::tags() const
{
    // In the order the board shows them
    QVariantList out;
    for (const char *t : {"home", "you", "computer", "wifi", "drive", "file", "address", "taken"})
        if (m_counts.value(QLatin1String(t))) out << QVariantMap{{"tag", QLatin1String(t)}, {"mark", problems::tag(QLatin1String(t))}, {"count", m_counts.value(QLatin1String(t))}};
    return out;
}

QVariantMap ProblemsApp::parts() const { return {{"frames", m_draft.withFrames}, {"log", m_draft.withLog}, {"facts", m_draft.withFacts}}; }
int ProblemsApp::logCount() const
{
    if (m_draft.about == QLatin1String("log")) return int(m_draft.picked.before.size() + m_draft.picked.after.size());
    return int((m_draft.kind == QLatin1String("crash") ? m_draft.crash.log : m_draft.log).size());
}
QString ProblemsApp::logPreview() const
{
    const QStringList lines = m_draft.about == QLatin1String("log") ? m_draft.picked.before + m_draft.picked.after
                              : m_draft.kind == QLatin1String("crash") ? m_draft.crash.log : m_draft.log;
    return m_scrubber.clean(lines.mid(qMax(0, int(lines.size()) - 6)).join(u'\n'));
}
QString ProblemsApp::size() const { return kb(QJsonDocument(problems::body(m_draft, m_paper, m_scrubber)).toJson(QJsonDocument::Compact).size()); }

QVariantList ProblemsApp::apps() const
{
    QVariantList out{QVariantMap{{"value", "org.zirah.Desktop"}, {"label", tr("Zirah’s desktop: the bar, the dock, the menus")}}};
    QStringList names = QDir(QStringLiteral("/usr/share/applications")).entryList({QStringLiteral("org.zirah.*.desktop")}, QDir::Files, QDir::Name);
    for (const QString &file : names) {
        const QString id = file.chopped(8);
        QFile f(QStringLiteral("/usr/share/applications/") + file);
        if (!f.open(QIODevice::ReadOnly) || f.readAll().contains("NoDisplay=true")) continue;
        const QString name = desktopName(id);
        if (!name.isEmpty()) out << QVariantMap{{"value", id}, {"label", name}};
    }
    return out;
}

QVariantList ProblemsApp::waitingList() const
{
    QVariantList out;
    for (const QJsonObject &r : problems::waiting()) {
        out << QVariantMap{{"id", r.value(QLatin1String("id")).toString()}, {"appId", r.value(QLatin1String("appId")).toString()}, {"title", titleOf(r)},
                           {"line", tr("Waiting since %1 · %2").arg(when(r.value(QLatin1String("made")).toString()), kb(r.value(QLatin1String("size")).toInt()))}};
    }
    return out;
}

QVariantMap ProblemsApp::check() const
{
    if (m_draft.kind != QLatin1String("check")) return {};
    // The row exactly as it would go: from the body, so cleaned as it is sent
    const QJsonObject c = problems::body(m_draft, m_paper, m_scrubber).value(QLatin1String("check")).toObject();
    const QJsonObject pc = c.value(QLatin1String("computer")).toObject(), verdicts = c.value(QLatin1String("parts")).toObject();
    QStringList chips{pc.value(QLatin1String("cpu")).toString()};
    for (const QJsonValue &g : pc.value(QLatin1String("gpu")).toArray()) chips << g.toString();
    chips << pc.value(QLatin1String("wifi")).toString();
    chips.removeAll(QString());
    QVariantList parts;
    for (const QString &key : problems::checkParts())
        parts << QVariantMap{{"key", key}, {"verdict", verdicts.value(key).toString(QStringLiteral("untried"))}};
    const QString name = (pc.value(QLatin1String("maker")).toString() + u' ' + pc.value(QLatin1String("model")).toString()).simplified();
    return {{"list", m_draft.check.list}, {"name", name}, {"chips", chips.join(QStringLiteral(" · "))},
            {"zirah", m_draft.check.zirah}, {"arch", m_draft.check.arch},
            // (the receiver writes the month it arrives: this one, unless it waits for a connection)
            {"month", QLocale().toString(QDate::currentDate(), QStringLiteral("MMMM yyyy"))},
            {"parts", parts}, {"steps", int(m_draft.check.steps().size())}};
}

void ProblemsApp::setList(bool on)
{
    if (m_draft.kind != QLatin1String("check") || m_draft.check.list == on) return;
    m_draft.check.list = on;
    emit changed();
}

void ProblemsApp::setWords(const QString &w) { if (w == m_draft.words) return; m_draft.words = w.left(2000); remake(); }
void ProblemsApp::setHappened(const QString &w) { if (w == m_draft.happened) return; m_draft.happened = w.left(4000); remake(); }
void ProblemsApp::setExpected(const QString &w) { if (w == m_draft.expected) return; m_draft.expected = w.left(4000); remake(); }
void ProblemsApp::setProblemKind(const QString &k) { if (k == m_draft.problemKind) return; m_draft.problemKind = k; remake(); }

void ProblemsApp::setPart(const QString &name, bool on)
{
    if (name == QLatin1String("frames")) m_draft.withFrames = on;
    else if (name == QLatin1String("log")) m_draft.withLog = on;
    else if (name == QLatin1String("facts")) m_draft.withFacts = on;
    remake();
}

void ProblemsApp::pickApp(const QString &appId)
{
    m_draft.appId = appId;
    m_draft.appName = appId == QLatin1String("org.zirah.Desktop") ? tr("Zirah’s desktop") : appNameOf(appId);
    m_draft.appVersion = problems::appVersion({}, appId);
    m_draft.log.clear();
    remake();
}

void ProblemsApp::takeOut(const QString &part)
{
    const QString p = part.trimmed();
    if (p.isEmpty() || p.size() > 400 || m_draft.takenOut.contains(p)) return;
    m_draft.takenOut << p;
    remake();
}

void ProblemsApp::putBack()
{
    m_draft.takenOut.clear();
    remake();
}

void ProblemsApp::look()
{
    if (m_draft.problemKind.isEmpty() || m_draft.happened.trimmed().isEmpty()) return;
    go(QStringLiteral("look"));
}

void ProblemsApp::send()
{
    if (m_busy || !problems::available()) return;
    remake();
    // (the list's line in Control Panel: what happened, the line of the log reported, or the
    // computer a check is of)
    QString summary = m_draft.kind == QLatin1String("check") ? check().value(QLatin1String("name")).toString()
                    : m_draft.about == QLatin1String("log") ? m_draft.picked.line.section(QStringLiteral("  "), 1).trimmed()
                                                            : m_draft.happened.trimmed().section(u'\n', 0, 0);
    if (summary.size() > 60) summary = summary.left(59) + u'…';
    const QJsonObject b = problems::body(m_draft, m_paper, m_scrubber);
    QJsonObject r{{"id", problems::newId()}, {"made", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"sentBy", "person"}, {"kind", m_draft.kind},
                  {"appId", m_draft.appId}, {"appName", m_draft.appName}, {"summary", m_scrubber.clean(summary)},
                  {"size", int(QJsonDocument(b).toJson(QJsonDocument::Compact).size())}, {"state", "waiting"}, {"body", b}};
    if (!problems::save(r)) {
        m_result = {{"error", tr("The report couldn’t be kept on this computer. Is the disk full?")}};
        emit changed();
        return;
    }
    m_busy = true;
    m_result.clear();
    emit changed();
    inThread(this, [r]() mutable { const problems::Answer a = problems::sendOne(r); return std::make_pair(a, r); },
             [this](const std::pair<problems::Answer, QJsonObject> &done) {
                 m_busy = false;
                 const problems::Answer &a = done.first;
                 if (a.ok) {
                     m_result = {{"number", done.second.value(QLatin1String("number")).toString()}, {"when", when(done.second.value(QLatin1String("sentAt")).toString())}};
                     if (m_draft.kind == QLatin1String("check") && m_draft.check.list)
                         keepListedOnStick(done.second.value(QLatin1String("number")).toString(), done.second.value(QLatin1String("key")).toString());
                     go(QStringLiteral("sent"));
                 } else if (a.error == QLatin1String("refused")) {
                     m_result = {{"error", tr("Zirah’s report server didn’t take this report (%1). It’s kept here; you can delete it in Control Panel › Privacy.")
                                               .arg(a.data.value(QLatin1String("detail")).toString().left(80))}};
                     emit changed();
                 } else {
                     // Offline, or the server is busy: it waits here and goes by itself later
                     go(QStringLiteral("waiting"));
                 }
             });
}

// A check sent for the public list from the install stick: this copy (in the guest's home,
// in memory) is gone at the stick's next start, and the row's key with it. So the number
// and key go into the check Doctor kept on the stick too (zirah-doctor-helper check-keep:
// the stick's polkit rule lets Try Zirah's guest), which Install Zirah takes along
void ProblemsApp::keepListedOnStick(const QString &number, const QString &key)
{
    if (number.isEmpty() || key.isEmpty() || !m_checkFile.startsWith(QLatin1String("/var/lib/zirah/checks/c-"))) return;
    QFile f(m_checkFile);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 120 * 1024) return;
    QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (o.value(QLatin1String("format")).toInt() != 1) return;
    o.insert(QStringLiteral("listed"), QJsonObject{{"number", number.left(40)}, {"key", key.left(200)}, {"when", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}});
    auto *p = new QProcess(this);
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
    connect(p, &QProcess::started, p, [p, json] { p->write(json); p->closeWriteChannel(); });
    connect(p, &QProcess::finished, p, &QObject::deleteLater);
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) p->deleteLater(); });
    p->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/libexec/zirah/zirah-doctor-helper"), QStringLiteral("check-keep")});
}

void ProblemsApp::dontSend(const QString &id)
{
    problems::remove(id);
    emit changed();
}

void ProblemsApp::askDelete(const QString &id)
{
    if (m_busy) return;
    m_busy = true;
    m_result.clear();
    emit changed();
    inThread(this, [id]() { return problems::askDelete(id); }, [this](const problems::Answer &a) {
        m_busy = false;
        if (a.ok) m_seen["state"] = QStringLiteral("deleted");
        else m_result = {{"error", a.error == QLatin1String("offline") || a.error == QLatin1String("busy")
                                       ? tr("Zirah’s report server can’t be reached just now. Try again later.")
                                       : tr("Zirah’s report server didn’t delete it. Write to the address on the privacy page, with the report’s number.")}};
        emit changed();
    });
}

void ProblemsApp::showPage(const QString &page)
{
    static const QStringList pages{QStringLiteral("privacy"), QStringLiteral("how"), QStringLiteral("waiting")};
    if (pages.contains(page)) go(page);
}

void ProblemsApp::back()
{
    if (m_history.isEmpty()) { close(); return; }
    m_page = m_history.takeLast();
    emit pageChanged();
}

void ProblemsApp::openPrivacySettings() { QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), QStringLiteral("privacy")}); }
void ProblemsApp::close() { QCoreApplication::quit(); }

void ProblemsApp::go(const QString &page)
{
    if (page == m_page) { emit changed(); return; }
    // Sent and waiting end a report: there's no going back into it
    if (m_page != QLatin1String("loading") && m_page != QLatin1String("sent") && m_page != QLatin1String("waiting") && m_page != QLatin1String("gone"))
        m_history << m_page;
    if (page == QLatin1String("sent") || page == QLatin1String("waiting")) m_history.clear();
    m_page = page;
    emit pageChanged();
    emit changed();
}

void ProblemsApp::remake()
{
    m_counts.clear();
    m_paper = problems::text(m_draft, m_scrubber, &m_counts);
    emit changed();
}

QString ProblemsApp::appNameOf(const QString &appId) const
{
    const QString n = desktopName(appId);
    return n.isEmpty() ? appId.section(u'.', -1) : n;
}

void ProblemsApp::loadCrash(qint64 pid, const QString &appId, const QString &appName)
{
    m_draft = problems::Draft();
    m_draft.kind = QStringLiteral("crash");
    m_draft.appId = appId;
    m_draft.appName = appName.isEmpty() ? appNameOf(appId) : appName;
    m_busy = true;
    go(QStringLiteral("loading"));
    // The desktop's own (pid -1): the newest crash of the shell or Wayfire
    // The versions when it stopped, not today's (it may be from before an update)
    inThread(this, [pid, appId]() {
                 const problems::Crash c = pid < 0 ? problems::readDesktopCrash() : problems::readCrash(pid);
                 return std::make_tuple(c, problems::Scrubber::here(), problems::facts(), c.found ? problems::versionsAt(c, appId) : problems::Then());
             },
             [this](const std::tuple<problems::Crash, problems::Scrubber, problems::Facts, problems::Then> &got) {
                 m_busy = false;
                 m_draft.crash = std::get<0>(got);
                 m_scrubber = std::get<1>(got);
                 m_draft.facts = std::get<2>(got);
                 if (!m_draft.crash.found) { go(QStringLiteral("gone")); return; }
                 if (m_draft.appName.isEmpty()) m_draft.appName = m_draft.crash.exe.section(u'/', -1);
                 m_draft.then = std::get<3>(got);
                 m_draft.appVersion = m_draft.then.app;
                 remake();
                 go(QStringLiteral("crash"));
             });
}

void ProblemsApp::loadOutOfMemory(qint64 pid, const QDateTime &when, const QString &appId, const QString &appName)
{
    // Console › Crash reports: a program Linux stopped for using all the memory. No stack;
    // Linux's figures for it and its last lines. By hand only: it goes with this window's Send
    m_draft = problems::Draft();
    m_draft.kind = QStringLiteral("crash");
    m_draft.about = QStringLiteral("oom");
    m_draft.appId = appId;
    m_draft.appName = appName.isEmpty() && !appId.isEmpty() ? appNameOf(appId) : appName;
    m_busy = true;
    go(QStringLiteral("loading"));
    const QString id = appId;
    inThread(this, [pid, when, id]() {
                 const problems::Crash c = problems::readOutOfMemory(pid, when);
                 return std::make_tuple(c, problems::Scrubber::here(), problems::facts(),
                                        c.found && !id.isEmpty() ? problems::versionsAt(c, id) : problems::Then());
             },
             [this](const std::tuple<problems::Crash, problems::Scrubber, problems::Facts, problems::Then> &got) {
                 m_busy = false;
                 m_draft.crash = std::get<0>(got);
                 m_scrubber = std::get<1>(got);
                 m_draft.facts = std::get<2>(got);
                 if (!m_draft.crash.found) { go(QStringLiteral("gone")); return; }
                 if (m_draft.appName.isEmpty()) m_draft.appName = m_draft.crash.exe;
                 m_draft.then = std::get<3>(got);
                 m_draft.appVersion = m_draft.then.app;
                 remake();
                 go(QStringLiteral("crash"));
             });
}

void ProblemsApp::loadLogLine(const QString &cursor)
{
    // Console › Log: an error or a warning the person picked, with the same process's lines
    // around it. A problem (doesn't work) the receiver already takes; by hand only
    m_draft = problems::Draft();
    m_draft.kind = QStringLiteral("problem");
    m_draft.about = QStringLiteral("log");
    m_draft.problemKind = QStringLiteral("doesnt-work");
    m_busy = true;
    go(QStringLiteral("loading"));
    inThread(this, [cursor]() {
                 const problems::Picked p = problems::readLogLine(cursor);
                 return std::make_tuple(p, problems::Scrubber::here(), problems::facts(), p.found ? problems::appVersion(p.exe, {}) : QString());
             },
             [this](const std::tuple<problems::Picked, problems::Scrubber, problems::Facts, QString> &got) {
                 m_busy = false;
                 m_draft.picked = std::get<0>(got);
                 m_scrubber = std::get<1>(got);
                 m_draft.facts = std::get<2>(got);
                 m_draft.appVersion = std::get<3>(got);
                 if (!m_draft.picked.found) { go(QStringLiteral("gone")); return; }
                 const QString who = m_draft.picked.program.isEmpty() ? m_draft.picked.unit : m_draft.picked.program;
                 m_draft.appId = problems::receiverAppId(who);
                 m_draft.appName = who.isEmpty() ? QStringLiteral("unknown") : who;
                 remake();
                 go(QStringLiteral("crash"));
             });
}

void ProblemsApp::loadProblem(const QString &appId, qint64 pid)
{
    m_draft = problems::Draft();
    m_draft.kind = QStringLiteral("problem");
    m_draft.problemKind = QStringLiteral("doesnt-work");
    m_draft.appId = appId.isEmpty() ? QStringLiteral("org.zirah.Desktop") : appId;
    m_draft.appName = m_draft.appId == QLatin1String("org.zirah.Desktop") ? tr("Zirah’s desktop") : appNameOf(m_draft.appId);
    m_pid = pid;
    m_busy = true;
    go(QStringLiteral("loading"));
    const QString id = m_draft.appId;
    inThread(this, [pid, id]() { return std::make_tuple(problems::readLog(pid, 10, 40), problems::Scrubber::here(), problems::facts(), problems::appVersion({}, id)); },
             [this](const std::tuple<QStringList, problems::Scrubber, problems::Facts, QString> &got) {
                 m_busy = false;
                 m_draft.log = std::get<0>(got);
                 m_scrubber = std::get<1>(got);
                 m_draft.facts = std::get<2>(got);
                 m_draft.appVersion = std::get<3>(got);
                 remake();
                 go(QStringLiteral("problem"));
             });
}

void ProblemsApp::loadCheck(const QString &path)
{
    // Zirah Doctor's "Will Zirah work on this computer?", from the install stick: the file
    // Doctor wrote, read only from Doctor's own folders. Its text is what goes, cleaned once
    // more; nothing goes without Send, and the public list only with the second tick
    m_draft = problems::Draft();
    m_draft.kind = QStringLiteral("check");
    m_draft.appId = QStringLiteral("org.zirah.Doctor");
    m_draft.appName = desktopName(m_draft.appId);
    if (m_draft.appName.isEmpty()) m_draft.appName = QStringLiteral("Zirah Doctor");
    m_busy = true;
    go(QStringLiteral("loading"));
    inThread(this, [path]() {
                 problems::Check c;
                 const QString wrong = problems::loadCheck(path, &c);
                 return std::make_tuple(wrong, c, problems::Scrubber::here(), problems::facts());
             },
             [this](const std::tuple<QString, problems::Check, problems::Scrubber, problems::Facts> &got) {
                 m_busy = false;
                 if (!std::get<0>(got).isEmpty()) {
                     std::fprintf(stderr, "zirah-problems: the check can't be read: %s\n", qPrintable(std::get<0>(got)));
                     go(QStringLiteral("gone"));
                     return;
                 }
                 m_draft.check = std::get<1>(got);
                 m_draft.check.list = false;   // the second tick is the person's, off at the start
                 m_scrubber = std::get<2>(got);
                 m_draft.facts = std::get<3>(got);
                 m_draft.appVersion = m_draft.check.zirah;
                 m_draft.withFrames = m_draft.withLog = false;
                 remake();
                 go(QStringLiteral("check"));
             });
}

void ProblemsApp::see(const QString &id)
{
    const QJsonObject r = problems::load(id);
    if (r.isEmpty()) { go(QStringLiteral("gone")); return; }
    const QJsonObject b = r.value(QLatin1String("body")).toObject();
    m_seen = {{"id", id}, {"appId", r.value(QLatin1String("appId")).toString()}, {"title", titleOf(r)},
              {"kind", r.value(QLatin1String("kind")).toString()},
              {"listed", b.value(QLatin1String("check")).toObject().value(QLatin1String("list")).toBool()},
              {"number", r.value(QLatin1String("number")).toString()}, {"state", r.value(QLatin1String("state")).toString()},
              {"status", r.value(QLatin1String("status")).toString()}, {"fixedIn", r.value(QLatin1String("fixedIn")).toString()},
              {"sentBy", r.value(QLatin1String("sentBy")).toString()}, {"made", when(r.value(QLatin1String("made")).toString())},
              {"text", b.value(QLatin1String("text")).toString()}};
    go(QStringLiteral("see"));
}

void ProblemsApp::start(const QStringList &args)
{
    if (!problems::available()) { go(QStringLiteral("off")); return; }
    problems::makeFolders();     // only the person's, an older one's mode put right
    qint64 pid = 0, oom = 0, at = 0;
    QString appId, name, crash, seeId, logLine, checkFile;
    QString page;
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &a = args.at(i);
        const QString next = i + 1 < args.size() ? args.at(i + 1) : QString();
        if (a == QLatin1String("--crash")) { crash = next; ++i; }
        else if (a == QLatin1String("--pid")) { pid = next.toLongLong(); ++i; }
        else if (a == QLatin1String("--app")) { appId = next; ++i; }
        else if (a == QLatin1String("--name")) { name = next; ++i; }
        else if (a == QLatin1String("--see")) { seeId = next; ++i; }
        else if (a == QLatin1String("--oom")) { oom = next.toLongLong(); ++i; }
        else if (a == QLatin1String("--at")) { at = next.toLongLong(); ++i; }
        else if (a == QLatin1String("--log")) { logLine = next; ++i; }
        else if (a == QLatin1String("--check")) { checkFile = next; ++i; m_checkFile = next; }
        else if (a == QLatin1String("--privacy")) page = QStringLiteral("privacy");
        else if (a == QLatin1String("--how")) page = QStringLiteral("how");
        else if (a == QLatin1String("--waiting")) page = QStringLiteral("waiting");
    }
    m_history.clear();
    if (!page.isEmpty()) { m_page = QStringLiteral("loading"); go(page); }
    else if (!seeId.isEmpty()) see(seeId);
    else if (crash == QLatin1String("desktop")) loadCrash(-1, QStringLiteral("org.zirah.Desktop"), name.isEmpty() ? tr("Zirah’s desktop") : name);
    else if (!crash.isEmpty()) loadCrash(crash.toLongLong(), appId, name);
    else if (oom > 0) loadOutOfMemory(oom, QDateTime::fromMSecsSinceEpoch(at), appId, name);
    else if (!logLine.isEmpty()) loadLogLine(logLine);
    else if (!checkFile.isEmpty()) loadCheck(checkFile);
    else loadProblem(appId, pid);
}

void ProblemsApp::Show(const QStringList &args, const QString &token)
{
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toLatin1());
    // A report being written isn't thrown away for another one
    const bool writing = m_page == QLatin1String("problem") || m_page == QLatin1String("look") || m_page == QLatin1String("crash")
                         || m_page == QLatin1String("check");
    if (!writing || args.contains(QStringLiteral("--privacy")) || args.contains(QStringLiteral("--how"))) {
        if (writing) { if (args.contains(QStringLiteral("--privacy"))) go(QStringLiteral("privacy")); else go(QStringLiteral("how")); }
        else start(args);
    }
    emit raise();
}
