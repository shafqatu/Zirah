#include "logs.h"
#include "explain.h"
#include "rowsmodel.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>

#include <grp.h>
#include <unistd.h>

static const int kMaxRows = 4000;

JournalView::JournalView(QObject *parent)
    : QObject(parent), m_rows(new zirah::RowsModel({"key", "time", "level", "priority", "source", "message", "explain"}, this))
{
    // The whole system's log needs the systemd-journal (or adm) group; without
    // it journalctl shows only this person's own messages.
    if (getuid() == 0) m_systemAccess = true;
    QList<gid_t> groups(std::max(0, getgroups(0, nullptr)));
    // Only the groups it really gave (a failed call leaves zeros: root's group)
    groups.resize(std::max(0, getgroups(int(groups.size()), groups.data())));
    for (const char *name : {"systemd-journal", "adm", "wheel"}) {
        if (const group *g = getgrnam(name)) m_systemAccess = m_systemAccess || groups.contains(g->gr_gid) || getgid() == g->gr_gid;
    }
    // New messages while live: the boot's errors counted again (a whole
    // journalctl over them) at most every few seconds, not at every batch
    m_countSoon.setSingleShot(true);
    m_countSoon.setInterval(3000);
    connect(&m_countSoon, &QTimer::timeout, this, &JournalView::countProblems);
    reload();
    countProblems();
}

JournalView::~JournalView() { stopFollowing(); }

QAbstractItemModel *JournalView::rows() const { return m_rows; }
int JournalView::shown() const { return m_rows->count(); }

void JournalView::setTopic(const QString &t)
{
    if (t == m_topic) return;
    m_topic = t;
    if (t == "problems" && m_level == "all") m_level = "warnings";
    emit changed();
    reload();
}
void JournalView::setLevel(const QString &l)
{
    if (l == m_level) return;
    m_level = l;
    emit changed();
    reload();
    countProblems();         // the badge counts what Problems lists
}
void JournalView::setSearch(const QString &s)
{
    if (s == m_search) return;
    m_search = s;
    emit changed();
    refilter();
}
void JournalView::setLive(bool on)
{
    if (on == m_live) return;
    m_live = on;
    emit changed();
    if (on) startFollowing(); else stopFollowing();
}

// journalctl matches for each topic (different fields OR'ed with "+")
QStringList JournalView::filterArgs() const
{
    QStringList a;
    if (m_level == "errors") a << "-p" << "err";
    else if (m_level == "warnings" || m_topic == "problems") a << "-p" << "warning";
    auto ids = [](const QStringList &names) {
        QStringList out;
        for (const QString &n : names) { if (!out.isEmpty()) out << "+"; out << "SYSLOG_IDENTIFIER=" + n; }
        return out;
    };
    if (m_topic == "security")
        // (sudo is run0 on Zirah: polkitd says who was allowed and the command,
        // [run0 -- …]; a wrong password comes from polkit's helper and unix_chkpwd;
        // run0 itself says when a request wasn't allowed)
        a << ids({"sudo", "run0", "su", "polkitd", "polkit-agent-helper-1", "unix_chkpwd", "usbguard-daemon", "opensnitchd", "sshd",
                  "login", "greetd", "audit"}) << "+" << "_TRANSPORT=audit";
    else if (m_topic == "login")
        a << ids({"systemd-logind", "systemd-sleep", "greetd", "login", "systemd-shutdown", "swayidle"});
    else if (m_topic == "hardware")
        a << "_TRANSPORT=kernel" << "+" << ids({"systemd-udevd", "NetworkManager", "systemd-networkd", "bluetoothd", "wireplumber", "pipewire", "fwupd"});
    else if (m_topic == "updates")
        a << ids({"apt", "apt-get", "unattended-upgrade", "unattended-upgrades", "dpkg", "packagekitd", "zirah-update", "fwupd"});
    return a;
}

QVariantMap JournalView::parse(const QByteArray &line)
{
    const QJsonObject o = QJsonDocument::fromJson(line).object();
    if (o.isEmpty()) return {};
    auto text = [](const QJsonValue &v) {
        if (v.isString()) return v.toString();
        if (v.isArray()) {   // not valid UTF-8: journald sends the bytes
            QByteArray b;
            for (const QJsonValue &x : v.toArray()) b.append(char(x.toInt()));
            return QString::fromUtf8(b);
        }
        return QString();
    };
    const qint64 us = o.value("__REALTIME_TIMESTAMP").toString().toLongLong();
    const QDateTime when = QDateTime::fromMSecsSinceEpoch(us / 1000);
    const int prio = o.value("PRIORITY").toString("6").toInt();
    QString source = text(o.value("SYSLOG_IDENTIFIER"));
    if (source.isEmpty()) source = text(o.value("_COMM"));
    if (o.value("_TRANSPORT").toString() == "kernel") source = "kernel";
    if (source.isEmpty()) source = QObject::tr("unknown");
    QString message = text(o.value("MESSAGE")).simplified();
    QString heard = message;      // (what explain() goes by)
    // A crash systemd-coredump kept: its line carries every thread's stack, often more than the
    // 4096 bytes journalctl puts in its JSON (null instead). Said from the crash's own short
    // fields then, as Crash reports names it: "Calculator (zirah-calculator) — Used memory it
    // didn't own". Reporting the line reports that crash (report())
    QVariantMap crash;
    if (const qint64 pid = text(o.value("COREDUMP_PID")).toLongLong(); pid > 0) {
        const QString exe = text(o.value("COREDUMP_EXE"));
        QString appId;
        QString app = exe.isEmpty() ? QString() : console::crashedApp(exe, &appId);
        if (app.isEmpty()) app = text(o.value("COREDUMP_COMM"));
        crash = {{"pid", pid}, {"appId", appId}, {"app", app}};
        if (message.isEmpty() && !app.isEmpty()) {
            const QString program = QFileInfo(exe).fileName();
            message = (program.isEmpty() || program == app ? app : app + " (" + program + ")") + QStringLiteral(" — ")
                      + console::crashSummary("crash", text(o.value("COREDUMP_SIGNAL")).toInt());
            heard = QStringLiteral("dumped core");    // (as its own words would have it)
        }
    }
    // A line with nothing in it says nothing (the NVIDIA driver prints an empty error as it loads:
    // the Acer's Console, 29 Dec 2026)
    if (message.isEmpty()) return {};
    const bool today = when.date() == QDate::currentDate();
    return {{"key", o.value("__CURSOR").toString()},
            {"time", today ? QLocale().toString(when.time(), "HH:mm:ss") : QLocale().toString(when, "ddd HH:mm")},
            {"when", when},
            {"priority", prio},
            {"level", prio <= 3 ? QObject::tr("Error") : (prio == 4 ? QObject::tr("Warning") : QObject::tr("Info"))},
            {"source", source}, {"message", message},
            {"explain", console::explain(source, heard, prio, o.value("_RUNTIME_SCOPE").toString() == QLatin1String("initrd"))},
            {"crash", crash}};
}

void JournalView::reload()
{
    stopFollowing();
    const int generation = ++m_generation;
    m_loading = true;
    emit loadingChanged();
    const QStringList args = QStringList{"-o", "json", "--no-pager", "-b", "-r", "-n", QString::number(kMaxRows)} + filterArgs();
    auto *w = new QFutureWatcher<QVariantList>(this);
    connect(w, &QFutureWatcher<QVariantList>::finished, this, [this, w, generation] {
        w->deleteLater();
        if (generation != m_generation) return;   // the view changed meanwhile
        m_all = w->result();
        m_loading = false;
        emit loadingChanged();
        refilter();
        if (m_live) startFollowing();
    });
    w->setFuture(QtConcurrent::run([args] {
        QProcess p;
        p.start("journalctl", args);
        p.waitForFinished(20000);
        QVariantList out;
        for (const QByteArray &line : p.readAllStandardOutput().split('\n')) {
            const QVariantMap row = parse(line);
            if (!row.isEmpty()) out << row;
        }
        return out;
    }));
}

bool JournalView::wanted(const QVariantMap &row) const
{
    if (m_search.trimmed().isEmpty()) return true;
    const QString s = m_search.trimmed();
    return row.value("message").toString().contains(s, Qt::CaseInsensitive) || row.value("source").toString().contains(s, Qt::CaseInsensitive);
}

void JournalView::refilter()
{
    QVariantList rows;
    for (const QVariant &v : m_all)
        if (wanted(v.toMap())) rows << v;
    m_rows->clear();
    m_rows->append(rows);
    emit shownChanged();
}

void JournalView::startFollowing()
{
    if (m_follow) return;
    m_follow = new QProcess(this);
    m_followBuffer.clear();
    connect(m_follow, &QProcess::readyReadStandardOutput, this, [this] {
        m_followBuffer += m_follow->readAllStandardOutput();
        QVariantList fresh;
        int nl;
        while ((nl = m_followBuffer.indexOf('\n')) >= 0) {
            const QVariantMap row = parse(m_followBuffer.left(nl));
            m_followBuffer.remove(0, nl + 1);
            if (row.isEmpty()) continue;
            m_all.prepend(row);
            if (wanted(row)) fresh.prepend(row);
        }
        while (m_all.size() > kMaxRows) m_all.removeLast();
        if (!fresh.isEmpty()) { m_rows->prepend(fresh, kMaxRows); emit shownChanged(); if (!m_countSoon.isActive()) m_countSoon.start(); }
    });
    m_follow->start("journalctl", QStringList{"-o", "json", "--no-pager", "-f", "-n", "0"} + filterArgs());
}

void JournalView::stopFollowing()
{
    if (!m_follow) return;
    m_follow->disconnect(this);
    m_follow->kill();
    m_follow->waitForFinished(1000);
    m_follow->deleteLater();
    m_follow = nullptr;
}

void JournalView::countProblems()
{
    if (m_counting) { m_countSoon.start(); return; }   // one at a time
    m_counting = true;
    auto *w = new QFutureWatcher<int>(this);
    connect(w, &QFutureWatcher<int>::finished, this, [this, w] {
        w->deleteLater();
        m_counting = false;
        if (w->result() != m_problemCount) { m_problemCount = w->result(); emit countsChanged(); }
    });
    // Problems' own messages, as its list has them (errors, or errors and warnings): one line
    // each in JSON, however many lines a message has (a crash's stack has dozens)
    const QString priority = m_level == QLatin1String("errors") ? QStringLiteral("err") : QStringLiteral("warning");
    w->setFuture(QtConcurrent::run([priority] {
        QProcess p;
        p.start("journalctl", {"-o", "json", "--output-fields=PRIORITY", "--no-pager", "-b", "-p", priority, "-q"});
        p.waitForFinished(10000);
        return int(p.readAllStandardOutput().count('\n'));
    }));
}

void JournalView::report(const QString &key) const
{
    for (const QVariant &v : m_all) {
        const QVariantMap r = v.toMap();
        if (r.value("key").toString() != key) continue;
        if (r.value("priority").toInt() > 4 || key.isEmpty()) return;      // errors and warnings only
        // A crash's line: that crash's report, as Crash reports sends it (its line is mostly
        // the stack, and the report has that and more)
        const QVariantMap crash = r.value("crash").toMap();
        if (!crash.isEmpty()) {
            QStringList args{QStringLiteral("--crash"), QString::number(crash.value("pid").toLongLong())};
            if (!crash.value("appId").toString().isEmpty()) args << QStringLiteral("--app") << crash.value("appId").toString();
            if (!crash.value("app").toString().isEmpty()) args << QStringLiteral("--name") << crash.value("app").toString();
            QProcess::startDetached(QStringLiteral("zirah-problems"), args);
            return;
        }
        QProcess::startDetached(QStringLiteral("zirah-problems"), {QStringLiteral("--log"), key});
        return;
    }
}

QString JournalView::exportShown() const
{
    QString text;
    for (int i = 0; i < m_rows->count(); ++i) {
        const QVariantMap r = m_rows->get(i);
        text += r.value("time").toString() + "  " + r.value("level").toString().leftJustified(8) + r.value("source").toString() + ": "
                + r.value("message").toString() + "\n";
    }
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir)) dir = QDir::homePath();
    QString path = dir + "/" + tr("Console log %1.txt").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH.mm"));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return {};
    f.write(text.toUtf8());
    return f.commit() ? path : QString();
}
