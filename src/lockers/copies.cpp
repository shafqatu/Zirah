#include "copies.h"
#include "engine.h"
#include "vms.h"
#include "rowsmodel.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include <csignal>
#include <unistd.h>

namespace lockers
{
namespace
{
const char kTool[] = "/usr/libexec/zirah/zirah-lockers-copy";

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

QString runtimeDir()
{
    const QString r = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return r.isEmpty() ? QStringLiteral("/run/user/%1").arg(getuid()) : r;
}

QString stateFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/lockers-copies.json"); }
QString settingsFile() { return QDir::homePath() + QStringLiteral("/.config/zirah/lockers/copies.json"); }
QString progressFile() { return runtimeDir() + QStringLiteral("/zirah-lockers/copy-progress.json"); }
QString cacheFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/lockers-copies.json"); }
QString jobsDir() { return QDir::homePath() + QStringLiteral("/.config/zirah/jobs"); }

qint64 msOf(const QString &iso)
{
    const QDateTime t = QDateTime::fromString(iso, Qt::ISODate);
    return t.isValid() ? t.toMSecsSinceEpoch() : 0;
}

// The words for a part, as the Copies page shows it
QString partLabel(const QString &part, const QString &kind)
{
    if (part == QLatin1String("home")) return QObject::tr("Home");
    if (part == QLatin1String("system")) return kind == QLatin1String("box") ? QObject::tr("Software") : QObject::tr("Changes inside");
    if (part == QLatin1String("data")) return QObject::tr("Saved data");
    if (part == QLatin1String("image")) return QObject::tr("Image");
    if (part == QLatin1String("disk")) return QObject::tr("Disk");
    if (part == QLatin1String("files")) return kind == QLatin1String("vm") ? QObject::tr("Disk and folder") : QObject::tr("Folder");
    return QObject::tr("Settings");
}

// The job's command: zirah-lockers backup NAME… (as Zirah Jobs writes it)
QStringList namesIn(const QString &command)
{
    static const QRegularExpression re(QStringLiteral("^\\s*(?:/usr/bin/)?zirah-lockers\\s+backup((?:\\s+[A-Za-z0-9:][A-Za-z0-9_.:-]*)*)\\s*$"));
    const auto m = re.match(command);
    if (!m.hasMatch()) return {};
    return m.captured(1).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
}
}

static Copies *s_instance = nullptr;

Copies *Copies::instance()
{
    if (!s_instance) s_instance = new Copies(nullptr);
    return s_instance;
}

Copies::Copies(QObject *parent) : QObject(parent)
{
    m_sample = !qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE").isEmpty();
    m_poll.setInterval(1000);
    connect(&m_poll, &QTimer::timeout, this, &Copies::readProgress);
    // A copy made at night (the job) shows here too while it runs
    // Lockers that come and go change the list
    connect(Engine::instance()->items(), &zirah::RowsModel::countChanged, this, &Copies::build);
    connect(Engine::instance()->projects(), &zirah::RowsModel::countChanged, this, &Copies::build);
    connect(Machines::instance(), &Machines::namesChanged, this, &Copies::build);
    if (!m_sample) {
        const QJsonObject cached = readJson(cacheFile());
        if (!cached.isEmpty()) readList(QJsonDocument(cached).toJson(), true);
        readState();
        readJob();
        readProgress();
        m_poll.start();
    } else {
        refresh();
    }
}

// The sample's times, moved so that its "now" is now: its last night is always last night
static QJsonValue shifted(const QJsonValue &v, qint64 by)
{
    if (v.isObject()) {
        QJsonObject o = v.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            const QString k = it.key();
            if ((k == u"time" || k == u"start" || k == u"end" || k == u"lastTry" || k == u"lastKept" || k == u"next") && it->isString()) {
                const QDateTime t = QDateTime::fromString(it->toString(), Qt::ISODate).addMSecs(by);
                *it = k == u"next" ? QJsonValue(double(t.toMSecsSinceEpoch())) : QJsonValue(t.toUTC().toString(Qt::ISODate));
            } else if (k == u"id" && it->isString() && it->toString().size() == 16 && it->toString().endsWith(u'Z')) {
                *it = QDateTime::fromString(it->toString(), QStringLiteral("yyyyMMdd'T'HHmmss'Z'")).addMSecs(by).toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'"));
            } else {
                *it = shifted(*it, by);
            }
        }
        return o;
    }
    if (v.isArray()) {
        QJsonArray a = v.toArray();
        for (auto it = a.begin(); it != a.end(); ++it) *it = shifted(*it, by);
        return a;
    }
    return v;
}

void Copies::refresh()
{
    if (m_sample) {
        QFile f(qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"));
        QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("copies")).toObject() : QJsonObject();
        if (const QDateTime then = QDateTime::fromString(o.value(QLatin1String("now")).toString(), Qt::ISODate); then.isValid()) {
            // Whole days, so the copies stay at night
            const qint64 days = then.daysTo(QDateTime::currentDateTimeUtc());
            o = shifted(o, days * 86400000).toObject();
        }
        readList(QJsonDocument(o).toJson(), false);
        m_state = o.value(QLatin1String("state")).toObject().toVariantMap();
        m_job = o.value(QLatin1String("job")).toObject().toVariantMap();
        m_progress = o.value(QLatin1String("progress")).toObject().toVariantMap();
        takeLastRun();
        build();
        emit progressChanged();
        return;
    }
    readState();
    readJob();
    if (m_list) return;
    m_loading = true;
    emit changed();
    m_list = new QProcess(this);
    connect(m_list, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
        const QByteArray out = m_list->readAllStandardOutput();
        m_list->deleteLater();
        m_list = nullptr;
        m_loading = false;
        readList(out, false);
    });
    m_list->start(QString::fromLatin1(kTool), {QStringLiteral("copies"), QStringLiteral("--json")});
}

void Copies::readList(const QByteArray &json, bool fromCache)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString problem = o.value(QLatin1String("problem")).toString();
    if (!o.value(QLatin1String("where")).toString().isEmpty()) m_where = o.value(QLatin1String("where")).toString();
    if (problem.isEmpty() || fromCache) {
        m_listed = o.value(QLatin1String("lockers")).toArray().toVariantList();
        if (!fromCache && !m_sample) {
            QJsonObject keep = o;
            keep.remove(QStringLiteral("state"));
            writeJson(cacheFile(), keep);
        }
    }
    if (!fromCache) m_problem = problem;
    if (problem == QLatin1String("notSetUp")) m_listed.clear();
    build();
}

void Copies::readState()
{
    m_state = readJson(stateFile()).toVariantMap();
    takeLastRun();
}

void Copies::takeLastRun()
{
    QVariantMap run = m_state.value(QStringLiteral("lastRun")).toMap();
    if (!run.isEmpty()) {
        int kept = 0;
        const QVariantList rows = run.value(QStringLiteral("rows")).toList();
        for (const QVariant &r : rows) kept += r.toMap().value(QStringLiteral("result")).toString() == QLatin1String("ok");
        run.insert(QStringLiteral("kept"), kept);
        run.insert(QStringLiteral("count"), rows.size());
        run.insert(QStringLiteral("startMs"), msOf(run.value(QStringLiteral("start")).toString()));
        run.insert(QStringLiteral("endMs"), msOf(run.value(QStringLiteral("end")).toString()));
    }
    m_lastRun = run;
}

void Copies::readJob()
{
    QVariantMap found;
    for (const QFileInfo &fi : QDir(jobsDir()).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        const QJsonObject j = readJson(fi.filePath());
        const QStringList names = namesIn(j.value(QLatin1String("command")).toString());
        if (names.isEmpty() || j.value(QLatin1String("where")).toString(QStringLiteral("zirah")) != QLatin1String("zirah")) continue;
        found = {{"id", fi.completeBaseName()}, {"name", j.value(QLatin1String("name")).toString()}, {"names", names},
                 {"when", j.value(QLatin1String("typed")).toString()}, {"paused", j.value(QLatin1String("paused")).toBool()},
                 {"command", j.value(QLatin1String("command")).toString()}};
        break;
    }
    if (!found.isEmpty()) {
        // When it runs next, as systemd has it (list-timers' JSON gives it in
        // microseconds; show -P gives words, whatever --timestamp says)
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("SYSTEMD_COLORS"), QStringLiteral("0"));
        env.insert(QStringLiteral("SYSTEMD_PAGER"), QString());
        p.setProcessEnvironment(env);
        p.start(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("list-timers"), QStringLiteral("--all"), QStringLiteral("--output=json"),
                                              QStringLiteral("--no-pager"), QStringLiteral("zirah-job-%1.timer").arg(found.value(QStringLiteral("id")).toString())});
        if (p.waitForFinished(3000)) {
            const QJsonObject t = QJsonDocument::fromJson(p.readAllStandardOutput()).array().at(0).toObject();
            const double next = t.value(QLatin1String("next")).toDouble();
            if (next > 0) found.insert(QStringLiteral("next"), next / 1000);
        }
    }
    m_job = found;
}

void Copies::readProgress()
{
    QVariantMap p = readJson(progressFile()).toVariantMap();
    // Its program ended without clearing it (stopped hard): nothing's running
    if (!p.isEmpty() && ::kill(pid_t(p.value(QStringLiteral("pid")).toLongLong()), 0) != 0) p.clear();
    const bool was = !m_progress.isEmpty();
    if (p == m_progress) return;
    m_progress = p;
    emit progressChanged();
    // One just ended (the job's, at night, or ours): what it made
    if (was && p.isEmpty()) {
        readState();
        refresh();
    }
}

void Copies::build()
{
    // Here: boxes, containers (not those of a project), projects, VMs
    QHash<QString, QString> here;
    zirah::RowsModel *items = Engine::instance()->items();
    for (int i = 0; i < items->count(); ++i) {
        const QVariantMap it = items->get(i);
        if (!it.value(QStringLiteral("project")).toString().isEmpty()) continue;
        here.insert(it.value(QStringLiteral("name")).toString(), it.value(QStringLiteral("kind")).toString());
    }
    zirah::RowsModel *projects = Engine::instance()->projects();
    for (int i = 0; i < projects->count(); ++i) here.insert(projects->get(i).value(QStringLiteral("name")).toString(), QStringLiteral("project"));
    for (const QString &n : Machines::instance()->names()) here.insert(n, QStringLiteral("vm"));

    const QStringList inJob = m_job.value(QStringLiteral("names")).toStringList();
    const QVariantMap stateLockers = m_state.value(QStringLiteral("lockers")).toMap();
    QVariantList hereRows, goneRows;
    QSet<QString> seen;
    auto rowFor = [&](const QString &name, const QString &kind, const QVariantList &copiesIn) {
        QVariantList copies;
        qint64 last = 0, lastBytes = 0;
        QVariantList parts;
        for (const QVariant &cv : copiesIn) {
            QVariantMap c = cv.toMap();
            c.insert(QStringLiteral("time"), msOf(c.value(QStringLiteral("time")).toString()));
            copies << c;
        }
        int complete = 0;
        for (const QVariant &cv : std::as_const(copies)) {
            const QVariantMap c = cv.toMap();
            if (!c.value(QStringLiteral("complete")).toBool()) continue;
            ++complete;
            if (last) continue;   // newest first: the first complete one is the last copy
            last = c.value(QStringLiteral("time")).toLongLong();
            lastBytes = c.value(QStringLiteral("bytes")).toLongLong();
            QMap<QString, qint64> byPart;
            for (const QVariant &pv : c.value(QStringLiteral("parts")).toList()) {
                const QVariantMap p = pv.toMap();
                if (p.value(QStringLiteral("part")).toString() == QLatin1String("settings")) continue;
                byPart[p.value(QStringLiteral("part")).toString()] += p.value(QStringLiteral("bytes")).toLongLong();
            }
            // A stopped VM's folder holds its disk; one copied while running has the disk apart
            for (auto it = byPart.begin(); it != byPart.end(); ++it)
                parts << QVariantMap{{"key", it.key()}, {"bytes", it.value()},
                                     {"label", it.key() == QLatin1String("files") && byPart.contains(QStringLiteral("disk")) ? QObject::tr("Folder") : partLabel(it.key(), kind)}};
        }
        const QVariantMap st = stateLockers.value(name).toMap();
        return QVariantMap{{"name", name}, {"kind", kind}, {"copies", copies}, {"count", complete}, {"last", last}, {"lastBytes", lastBytes},
                           {"parts", parts}, {"result", st.value(QStringLiteral("lastResult")).toString()}, {"why", st.value(QStringLiteral("why")).toString()},
                           {"lastTry", msOf(st.value(QStringLiteral("lastTry")).toString())},
                           {"inJob", inJob.contains(name) || inJob.contains(QStringLiteral("project:") + name)}};
    };
    for (const QVariant &lv : std::as_const(m_listed)) {
        const QVariantMap l = lv.toMap();
        const QString name = l.value(QStringLiteral("name")).toString();
        const QString kind = l.value(QStringLiteral("kind")).toString();
        seen.insert(name);
        QVariantMap row = rowFor(name, kind, l.value(QStringLiteral("copies")).toList());
        const bool isHere = here.contains(name) || m_sample && l.value(QStringLiteral("here")).toBool();
        row.insert(QStringLiteral("here"), isHere);
        (isHere ? hereRows : goneRows) << row;
    }
    for (auto it = here.begin(); it != here.end(); ++it) {
        if (seen.contains(it.key())) continue;
        QVariantMap row = rowFor(it.key(), it.value(), {});
        row.insert(QStringLiteral("here"), true);
        hereRows << row;
    }
    // Kept ones first (newest copy first), then those never kept, by name
    auto order = [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const bool kx = x.value(QStringLiteral("count")).toInt() > 0, ky = y.value(QStringLiteral("count")).toInt() > 0;
        if (kx != ky) return kx;
        static const QStringList kinds{QStringLiteral("box"), QStringLiteral("container"), QStringLiteral("project"), QStringLiteral("vm")};
        const int ix = kinds.indexOf(x.value(QStringLiteral("kind")).toString()), iy = kinds.indexOf(y.value(QStringLiteral("kind")).toString());
        if (ix != iy) return ix < iy;
        return x.value(QStringLiteral("name")).toString() < y.value(QStringLiteral("name")).toString();
    };
    std::sort(hereRows.begin(), hereRows.end(), order);
    std::sort(goneRows.begin(), goneRows.end(), order);
    m_lockers = hereRows + goneRows;

    // The last 14 nights: what was new each night (copies by their local day)
    QMap<QDate, qint64> added;
    for (const QVariant &lv : std::as_const(m_lockers))
        for (const QVariant &cv : lv.toMap().value(QStringLiteral("copies")).toList()) {
            const QVariantMap c = cv.toMap();
            added[QDateTime::fromMSecsSinceEpoch(c.value(QStringLiteral("time")).toLongLong()).date()] += c.value(QStringLiteral("added")).toLongLong();
        }
    m_nights.clear();
    const QDate today = QDate::currentDate();
    for (int i = 13; i >= 0; --i) {
        const QDate d = today.addDays(-i);
        m_nights << QVariantMap{{"day", QDateTime(d, QTime(12, 0)).toMSecsSinceEpoch()}, {"added", added.value(d, -1)}, {"today", i == 0}};
    }
    emit changed();
}

QVariantMap Copies::locker(const QString &name) const
{
    for (const QVariant &v : m_lockers)
        if (v.toMap().value(QStringLiteral("name")).toString() == name) return v.toMap();
    return {};
}

QVariantMap Copies::settingsFor(const QString &name) const
{
    QVariantMap s = readJson(settingsFile()).value(QLatin1String("lockers")).toObject().value(name).toObject().toVariantMap();
    if (!s.contains(QStringLiteral("how"))) s.insert(QStringLiteral("how"), QStringLiteral("pause"));
    if (!s.contains(QStringLiteral("image"))) s.insert(QStringLiteral("image"), false);
    if (!s.contains(QStringLiteral("changes"))) s.insert(QStringLiteral("changes"), false);
    if (!s.contains(QStringLiteral("leaveOut"))) s.insert(QStringLiteral("leaveOut"), QStringList());
    return s;
}

void Copies::setSetting(const QString &name, const QString &key, const QVariant &value)
{
    static const QSet<QString> keys{QStringLiteral("how"), QStringLiteral("image"), QStringLiteral("changes"), QStringLiteral("leaveOut")};
    if (m_sample || !keys.contains(key)) return;
    QJsonObject o = readJson(settingsFile());
    QJsonObject lockers = o.value(QLatin1String("lockers")).toObject();
    QJsonObject l = lockers.value(name).toObject();
    l.insert(key, QJsonValue::fromVariant(value));
    lockers.insert(name, l);
    o.insert(QStringLiteral("lockers"), lockers);
    writeJson(settingsFile(), o);
    emit changed();
}

void Copies::startUnit(const QString &what, const QStringList &args)
{
    if (m_sample || m_unit || busy()) {
        if (!m_sample) emit done(what, false, tr("Lockers is busy with copies: one thing at a time."));
        return;
    }
    // As its own user unit: it goes on when this window closes
    m_unit = new QProcess(this);
    connect(m_unit, &QProcess::finished, this, [this, what](int code, QProcess::ExitStatus) {
        const QString err = QString::fromUtf8(m_unit->readAllStandardError()).trimmed();
        m_unit->deleteLater();
        m_unit = nullptr;
        readProgress();
        readState();
        if (what == QLatin1String("restore")) {
            const QVariantMap last = m_state.value(QStringLiteral("lastRestore")).toMap();
            const bool ok = last.value(QStringLiteral("result")).toString() == QLatin1String("ok");
            const QStringList notes = last.value(QStringLiteral("notes")).toStringList();
            emit done(what, ok, ok ? (notes.isEmpty() ? tr("%1 is back.").arg(last.value(QStringLiteral("as")).toString()) : notes.join(QStringLiteral(" ")))
                                   : last.value(QStringLiteral("why")).toString());
            Engine::instance()->refresh();
        } else {
            const int kept = m_lastRun.value(QStringLiteral("kept")).toInt(), count = m_lastRun.value(QStringLiteral("count")).toInt();
            QString why;
            for (const QVariant &r : m_lastRun.value(QStringLiteral("rows")).toList())
                if (r.toMap().value(QStringLiteral("result")).toString() != QLatin1String("ok")) why = r.toMap().value(QStringLiteral("name")).toString() + QStringLiteral(": ") + r.toMap().value(QStringLiteral("why")).toString();
            emit done(what, code == 0, code == 0 ? tr("%1 of %2 kept in %3.").arg(kept).arg(count).arg(m_where)
                                                 : (why.isEmpty() ? (err.isEmpty() ? tr("The copies couldn’t be made.") : err.section(u'\n', -1)) : why));
        }
        refresh();
    });
    const QString unit = QStringLiteral("zirah-lockers-copy-%1").arg(QDateTime::currentMSecsSinceEpoch());
    m_unit->start(QStringLiteral("systemd-run"), QStringList{QStringLiteral("--user"), QStringLiteral("--wait"), QStringLiteral("--collect"), QStringLiteral("--quiet"),
                                                             QStringLiteral("--unit=") + unit, QStringLiteral("--property=Nice=10"),
                                                             QStringLiteral("--description=Lockers: copies")}
                                                     + QStringList{QString::fromLatin1(kTool)} + args);
    // The progress file comes in a moment
    QTimer::singleShot(400, this, &Copies::readProgress);
}

void Copies::backUpNow(const QStringList &names)
{
    QStringList list;
    for (const QString &n : names) {
        const QVariantMap l = locker(n);
        list << (l.value(QStringLiteral("kind")).toString() == QLatin1String("project") ? QStringLiteral("project:") + n : n);
    }
    if (!list.isEmpty()) startUnit(QStringLiteral("backup"), QStringList{QStringLiteral("backup")} + list);
}

void Copies::putBack(const QString &name, const QString &copy, const QString &mode)
{
    QStringList a{QStringLiteral("restore"), name, copy};
    if (mode == QLatin1String("inPlace")) a << QStringLiteral("--in-place");
    startUnit(QStringLiteral("restore"), a);
}

void Copies::lookInside(const QString &name, const QString &copy)
{
    if (m_sample) {
        QFile f(qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"));
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        QVariantMap m = o.value(QLatin1String("copies")).toObject().value(QLatin1String("manifests")).toObject().value(name).toObject().toVariantMap();
        m.insert(QStringLiteral("copy"), copy);
        emit manifestReady(name, copy, m);
        return;
    }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, name, copy](int code, QProcess::ExitStatus) {
        const QVariantMap m = code == 0 ? QJsonDocument::fromJson(p->readAllStandardOutput()).object().toVariantMap() : QVariantMap();
        p->deleteLater();
        emit manifestReady(name, copy, m);
    });
    p->start(QString::fromLatin1(kTool), {QStringLiteral("copy-settings"), name, copy});
}

QString Copies::besideName(const QString &name, double time) const
{
    // As zirah-lockers restore names it (copy/putback.cpp): NAME-13dec, or
    // NAME-13dec-2… when that's taken by one of the same sort
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(qint64(time));
    const bool thisYear = t.date().year() == QDate::currentDate().year();
    const QString base = name + u'-' + QLocale::c().toString(t.date(), thisYear ? QStringLiteral("dMMM") : QStringLiteral("dMMMyyyy")).toLower();
    QString kind;
    for (const QVariant &lv : m_listed)
        if (lv.toMap().value(QStringLiteral("name")).toString() == name) kind = lv.toMap().value(QStringLiteral("kind")).toString();
    QSet<QString> taken;
    if (kind == QLatin1String("vm")) {
        for (const QString &n : Machines::instance()->names()) taken.insert(n);
    } else if (kind == QLatin1String("project")) {
        zirah::RowsModel *projects = Engine::instance()->projects();
        for (int i = 0; i < projects->count(); ++i) taken.insert(projects->get(i).value(QStringLiteral("name")).toString());
    } else {
        zirah::RowsModel *items = Engine::instance()->items();
        for (int i = 0; i < items->count(); ++i) taken.insert(items->get(i).value(QStringLiteral("name")).toString());
    }
    QString as = base;
    for (int i = 2; taken.contains(as) && i < 100; ++i) as = base + u'-' + QString::number(i);
    return as;
}

QString Copies::dayWords(double time) const
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(qint64(time));
    return QLocale().toString(t.date(), t.date().year() == QDate::currentDate().year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}

QString Copies::whenWords(double time) const
{
    if (time <= 0) return {};
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(qint64(time));
    const QDate d = t.date(), today = QDate::currentDate();
    const QString clock = QLocale().toString(t.time(), QStringLiteral("H:mm"));
    if (d == today) return tr("Today %1").arg(clock);
    if (d == today.addDays(-1)) return tr("Yesterday %1").arg(clock);
    if (d == today.addDays(1)) return tr("Tomorrow %1").arg(clock);
    if (qAbs(d.daysTo(today)) < 7) return QLocale().toString(d, QStringLiteral("dddd")) + u' ' + clock;
    return dayWords(time);
}

void Copies::openJob()
{
    if (m_job.isEmpty()) QProcess::startDetached(QStringLiteral("zirah-jobs"), {QStringLiteral("--page"), QStringLiteral("new-lockers")});
    else QProcess::startDetached(QStringLiteral("zirah-jobs"), {QStringLiteral("--job"), m_job.value(QStringLiteral("id")).toString()});
}

void Copies::openBackupSettings()
{
    QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), QStringLiteral("backup")});
}

void Copies::addToJob(const QString &name)
{
    if (m_sample) return;
    const QString entry = locker(name).value(QStringLiteral("kind")).toString() == QLatin1String("project") ? QStringLiteral("project:") + name : name;
    if (m_job.isEmpty()) {
        QProcess::startDetached(QStringLiteral("zirah-jobs"), {QStringLiteral("--page"), QStringLiteral("new-lockers"), QStringLiteral("--lockers"), entry});
        return;
    }
    // The job reads its command from its file each run (zirah-job-run)
    const QString file = jobsDir() + u'/' + m_job.value(QStringLiteral("id")).toString() + QStringLiteral(".json");
    QJsonObject j = readJson(file);
    QStringList names = namesIn(j.value(QLatin1String("command")).toString());
    if (names.contains(entry)) return;
    names << entry;
    j.insert(QStringLiteral("command"), QStringLiteral("zirah-lockers backup ") + names.join(u' '));
    if (writeJson(file, j)) emit done(QStringLiteral("job"), true, tr("%1 is in the job “%2” from tonight.").arg(name, m_job.value(QStringLiteral("name")).toString()));
    readJob();
    build();
}

void Copies::stop()
{
    const QVariantMap p = m_progress;
    if (p.isEmpty()) return;
    ::kill(pid_t(p.value(QStringLiteral("pid")).toLongLong()), SIGTERM);
}
}
