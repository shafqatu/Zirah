#include "crashes.h"
#include "explain.h"
#include "opener.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QtConcurrent>

static QString stateFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/zirah/console-dismissed";
}

static QString whenText(const QDateTime &when)
{
    const QDate d = when.date(), today = QDate::currentDate();
    const QString time = QLocale().toString(when.time(), "HH:mm");
    if (d == today) return QObject::tr("Today %1").arg(time);
    if (d == today.addDays(-1)) return QObject::tr("Yesterday %1").arg(time);
    return QLocale().toString(when, "ddd HH:mm");
}

static QString run(const QString &program, const QStringList &args, int ms = 8000)
{
    QProcess p;
    p.start(program, args);
    p.waitForFinished(ms);
    return QString::fromUtf8(p.readAllStandardOutput());
}

CrashReports::CrashReports(QObject *parent) : QObject(parent) { reload(); }

bool CrashReports::available() const { return !QStandardPaths::findExecutable("coredumpctl").isEmpty(); }

void CrashReports::reload()
{
    m_loading = true;
    emit changed();
    auto *w = new QFutureWatcher<QVariantList>(this);
    connect(w, &QFutureWatcher<QVariantList>::finished, this, [this, w] {
        w->deleteLater();
        m_list = w->result();
        m_loading = false;
        emit changed();
    });
    w->setFuture(QtConcurrent::run([] {
        // Removed from the list: a program's reports up to a time ("group\tms")
        QHash<QString, qint64> dismissed;
        {
            QFile f(stateFile());
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                for (const QString &l : QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts)) {
                    const QStringList p = l.split('\t');
                    if (p.size() == 2) dismissed[p.at(0)] = qMax(dismissed.value(p.at(0)), p.at(1).toLongLong());
                }
        }
        struct Crash { QString key, exe, kind; int pid = 0, signal = 0; QDateTime when; bool core = false; };
        QList<Crash> crashes;
        const QDateTime weekAgo = QDateTime::currentDateTime().addDays(-7);
        // Programs that crashed: systemd-coredump keeps a report of each
        const QJsonArray dumps = QJsonDocument::fromJson(run("coredumpctl", {"--json=short", "--no-pager", "-q", "--since", "-7d", "list"}).toUtf8()).array();
        // Not the crashes of someone this computer was lent to (their account
        // zlent0…, uids 59000–59099, src/lend/CONTRACT.md): what went wrong in
        // their desktop is theirs, and gone with it
        const auto lent = [](qint64 uid) { return uid >= 59000 && uid <= 59099; };
        for (const QJsonValue &v : dumps) {
            const QJsonObject o = v.toObject();
            if (lent(o.value("uid").toInteger(-1))) continue;
            Crash c;
            c.pid = o.value("pid").toInt();
            c.signal = o.value("sig").toInt();
            c.exe = o.value("exe").toString();
            c.when = QDateTime::fromMSecsSinceEpoch(qint64(o.value("time").toDouble() / 1000));
            c.core = o.value("corefile").toString() == "present";
            c.kind = "crash";
            c.key = QString("core:%1:%2").arg(c.pid).arg(c.when.toMSecsSinceEpoch());
            crashes << c;
        }
        // Programs the kernel stopped for using up memory
        static const QRegularExpression oom("Out of memory: Killed process (\\d+) \\(([^)]+)\\)");
        static const QRegularExpression oomUid("\\bUID:(\\d+)");   // (the kernel names whose process it was)
        for (const QString &line : run("journalctl", {"-o", "json", "--no-pager", "-k", "--since", "-7d", "-g", "Out of memory: Killed process"}).split('\n', Qt::SkipEmptyParts)) {
            const QJsonObject o = QJsonDocument::fromJson(line.toUtf8()).object();
            const QString message = o.value("MESSAGE").toString();
            const auto m = oom.match(message);
            if (!m.hasMatch()) continue;
            if (const auto u = oomUid.match(message); u.hasMatch() && lent(u.captured(1).toLongLong())) continue;
            Crash c;
            c.pid = m.captured(1).toInt();
            c.exe = m.captured(2);
            c.when = QDateTime::fromMSecsSinceEpoch(o.value("__REALTIME_TIMESTAMP").toString().toLongLong() / 1000);
            c.kind = "oom";
            c.key = QString("oom:%1:%2").arg(c.pid).arg(c.when.toMSecsSinceEpoch());
            crashes << c;
        }
        std::sort(crashes.begin(), crashes.end(), [](const Crash &a, const Crash &b) { return a.when > b.when; });
        QHash<QString, int> times;
        for (const Crash &c : crashes) if (c.when >= weekAgo) ++times[QFileInfo(c.exe).fileName()];
        QVariantList out;
        QSet<QString> listed;   // one row per program and kind of failure: the newest
        for (const Crash &c : crashes) {
            const QString same = QFileInfo(c.exe).fileName() + "/" + c.kind + "/" + QString::number(c.signal);
            if (dismissed.contains(same) && c.when.toMSecsSinceEpoch() <= dismissed.value(same)) continue;
            if (listed.contains(same)) continue;
            listed.insert(same);
            const QString program = QFileInfo(c.exe).fileName();
            QString appId;
            const QString app = console::crashedApp(c.exe, &appId);
            const QString summary = console::crashSummary(c.kind, c.signal);
            out << QVariantMap{{"key", c.key}, {"kind", c.kind}, {"pid", c.pid}, {"signal", c.signal}, {"exe", c.exe},
                               {"program", program}, {"app", app}, {"appId", appId}, {"when", whenText(c.when)},
                               {"whenRaw", c.when}, {"group", same}, {"summary", summary}, {"times", times.value(program)}, {"core", c.core}};
        }
        return out;
    }));
}

QVariantMap CrashReports::find(const QString &key) const
{
    for (const QVariant &v : m_list) if (v.toMap().value("key") == key) return v.toMap();
    return {};
}

void CrashReports::open(const QString &key)
{
    const QVariantMap c = find(key);
    if (c.isEmpty()) { m_details = {}; emit detailsChanged(); return; }
    m_details = QVariantMap{{"key", key}, {"loading", true}};
    emit detailsChanged();
    auto *w = new QFutureWatcher<QVariantMap>(this);
    connect(w, &QFutureWatcher<QVariantMap>::finished, this, [this, w, key] {
        w->deleteLater();
        if (m_details.value("key") != key) return;
        m_details = w->result();
        emit detailsChanged();
    });
    w->setFuture(QtConcurrent::run([c, key] {
        const QDateTime when = c.value("whenRaw").toDateTime();
        const bool oom = c.value("kind") == "oom";
        QVariantMap d{{"key", key}, {"loading", false}};
        // Which package (and version) the program came from
        QString version;
        if (c.value("exe").toString().startsWith('/')) {
            const QString pkg = run("dpkg-query", {"-S", c.value("exe").toString()}).section(':', 0, 0).trimmed();
            if (!pkg.isEmpty()) version = pkg + " " + run("dpkg-query", {"-W", "-f", "${Version}", pkg}).trimmed();
        }
        if (c.value("appId").toString().startsWith("org.zirah.")) version = QObject::tr("Part of Zirah");
        d["version"] = version.isEmpty() ? QObject::tr("Version not known") : version;
        d["title"] = oom ? QObject::tr("%1 was stopped: out of memory").arg(c.value("app").toString())
                         : QObject::tr("%1 stopped unexpectedly").arg(c.value("app").toString());
        QString plain = oom ? QObject::tr("“%1” used up all the free memory, so Linux stopped it to keep the computer running. If it was building or loading something large, closing other apps first can help.").arg(c.value("program").toString())
                            : console::signalMeaning(c.value("signal").toInt());
        const int times = c.value("times").toInt();
        if (times > 1) plain += " " + QObject::tr("This has happened %1 times this week, so it is likely a bug in this version.").arg(times);
        d["plain"] = plain;
        QVariantList facts{QVariantMap{{"label", QObject::tr("Happened")}, {"value", QLocale().toString(when, QLocale::ShortFormat)}},
                           QVariantMap{{"label", QObject::tr("Kind of failure")}, {"value", oom ? QObject::tr("Out of memory") : console::signalName(c.value("signal").toInt())}},
                           QVariantMap{{"label", QObject::tr("Times this week")}, {"value", QString::number(times)}},
                           QVariantMap{{"label", QObject::tr("Program")}, {"value", c.value("exe")}},
                           QVariantMap{{"label", QObject::tr("Process")}, {"value", QString::number(c.value("pid").toInt())}}};
        if (!oom) facts << QVariantMap{{"label", QObject::tr("Report kept until")}, {"value", QLocale().toString(when.date().addDays(14), QLocale::ShortFormat)}};
        d["facts"] = facts;
        // Where it failed: the first thread's stack, as systemd-coredump wrote it
        QString trace;
        if (!oom) {
            const QString info = run("coredumpctl", {"info", "--no-pager", "-q", QString::number(c.value("pid").toInt())}, 15000);
            const int at = info.indexOf("Stack trace of thread");
            if (at >= 0) {
                QStringList frames;
                for (const QString &l : info.mid(at).split('\n').mid(1)) {
                    if (l.trimmed().isEmpty() || l.contains("Stack trace of thread")) break;
                    frames << l.trimmed();
                    if (frames.size() >= 16) break;
                }
                trace = frames.join('\n');
            }
            if (trace.isEmpty()) trace = QObject::tr("No stack was recorded. Programs built without debugging information leave none.");
        } else {
            trace = QObject::tr("The kernel stopped it; there is no stack for this kind of stop.");
        }
        d["trace"] = trace;
        // What it logged just before
        const QString before = run("journalctl", {"--no-pager", "-q", "-o", "short-precise", "-n", "15",
                                                  "_PID=" + QString::number(c.value("pid").toInt()),
                                                  "--until", "@" + QString::number(when.toSecsSinceEpoch() + 1)});
        d["before"] = before.trimmed().isEmpty() ? QObject::tr("It logged nothing in the moments before.") : before.trimmed();
        return d;
    }));
}

void CrashReports::dismiss(const QString &key)
{
    const QVariantMap c = find(key);
    if (c.isEmpty()) return;
    QDir().mkpath(QFileInfo(stateFile()).path());
    QFile f(stateFile());
    if (f.open(QIODevice::Append | QIODevice::Text))
        f.write((c.value("group").toString() + "\t" + QString::number(c.value("whenRaw").toDateTime().toMSecsSinceEpoch()) + "\n").toUtf8());
    for (int i = 0; i < m_list.size(); ++i)
        if (m_list.at(i).toMap().value("key") == key) { m_list.removeAt(i); break; }
    if (m_details.value("key") == key) { m_details = {}; emit detailsChanged(); }
    emit changed();
}

QString CrashReports::reopen(const QString &key)
{
    const QVariantMap c = find(key);
    const QString id = c.value("appId").toString();
    if (id.isEmpty()) return tr("“%1” isn't an app that can be opened from here.").arg(c.value("program").toString());
    return zirah::launchApp(id) ? QString() : tr("Couldn't start %1.").arg(c.value("app").toString());
}

bool CrashReports::reports() const
{
    // As src/problems/core/store.cpp reads it: an address on the file's first line
    QFile f(qEnvironmentVariable("ZIRAH_PROBLEMS_RECEIVER_FILE", QStringLiteral("/usr/share/zirah/problems/receiver")));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray line = f.readLine(1024).trimmed();
    return line.startsWith("https://") || line.startsWith("http://");
}

void CrashReports::sendReport(const QString &key)
{
    const QVariantMap c = find(key);
    if (c.isEmpty() || !reports()) return;
    // The report window shows the report first, cleaned; it goes only with that window's Send.
    // Stopped for using all the memory: Linux's figures for it, found by its process and time
    QStringList args{QStringLiteral("--crash"), QString::number(c.value("pid").toLongLong())};
    if (c.value("kind") == QLatin1String("oom"))
        args = {QStringLiteral("--oom"), QString::number(c.value("pid").toLongLong()),
                QStringLiteral("--at"), QString::number(c.value("whenRaw").toDateTime().toMSecsSinceEpoch())};
    if (!c.value("appId").toString().isEmpty()) args << QStringLiteral("--app") << c.value("appId").toString();
    if (!c.value("app").toString().isEmpty()) args << QStringLiteral("--name") << c.value("app").toString();
    QProcess::startDetached(QStringLiteral("zirah-problems"), args);
}

QString CrashReports::reportText() const
{
    const QVariantMap c = find(m_details.value("key").toString());
    QString t = m_details.value("title").toString() + "\n" + m_details.value("version").toString() + "\n\n" + m_details.value("plain").toString() + "\n\n";
    for (const QVariant &f : m_details.value("facts").toList()) t += f.toMap().value("label").toString() + ": " + f.toMap().value("value").toString() + "\n";
    t += "\n" + tr("Where it failed") + ":\n" + m_details.value("trace").toString() + "\n\n" + tr("Logged just before") + ":\n" + m_details.value("before").toString() + "\n";
    return t;
}
