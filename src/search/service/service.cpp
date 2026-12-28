#include "service.h"
#include "language.h"
#include "kinds.h"
#include "mountwatch.h"
#include "powerstate.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <functional>

#include <dirent.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
QString json(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QString thumbDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/search/thumbs"); }

// Clock ticks of a process, from /proc/PID/stat (utime + stime)
qint64 ticksOf(const QString &statPath)
{
    QFile f(statPath);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QByteArray all = f.readAll();
    const qsizetype close = all.lastIndexOf(')');
    if (close < 0) return 0;
    const QList<QByteArray> fields = all.mid(close + 2).split(' ');
    // after "pid (comm) ": state is field 3, utime 14, stime 15 → indexes 11, 12 here
    return fields.size() > 12 ? fields[11].toLongLong() + fields[12].toLongLong() : 0;
}

QString statusValue(const char *key)
{
    QFile f(QStringLiteral("/proc/self/status"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith(QByteArray(key) + ':')) return QString::fromLatin1(line.mid(qstrlen(key) + 1).trimmed());
    return {};
}

QString kindWord(const QString &w)
{
    static const QHash<QString, QString> map{
        {"pdf", "pdf"}, {"pdfs", "pdf"}, {"doc", "document"}, {"docs", "document"}, {"document", "document"}, {"documents", "document"},
        {"word", "document"}, {"picture", "picture"}, {"pictures", "picture"}, {"photo", "picture"}, {"photos", "picture"},
        {"image", "picture"}, {"images", "picture"}, {"music", "music"}, {"song", "music"}, {"songs", "music"}, {"audio", "music"},
        {"video", "video"}, {"videos", "video"}, {"movie", "video"}, {"sheet", "sheet"}, {"sheets", "sheet"}, {"spreadsheet", "sheet"},
        {"spreadsheets", "sheet"}, {"excel", "sheet"}, {"slides", "slides"}, {"presentation", "slides"}, {"presentations", "slides"},
        {"text", "text"}, {"code", "code"}, {"ebook", "ebook"}, {"ebooks", "ebook"}, {"book", "ebook"}, {"books", "ebook"},
        {"folder", "folder"}, {"folders", "folder"}, {"archive", "archive"}, {"archives", "archive"}, {"app", "app"}, {"apps", "app"},
        {"setting", "setting"}, {"settings", "setting"}};
    return map.value(w.toLower());
}

QString kindLabel(const QString &k)
{
    static const QHash<QString, const char *> labels{
        {"pdf", QT_TRANSLATE_NOOP("QObject", "PDF")}, {"document", QT_TRANSLATE_NOOP("QObject", "Documents")}, {"picture", QT_TRANSLATE_NOOP("QObject", "Pictures")},
        {"music", QT_TRANSLATE_NOOP("QObject", "Music")}, {"video", QT_TRANSLATE_NOOP("QObject", "Videos")}, {"sheet", QT_TRANSLATE_NOOP("QObject", "Spreadsheets")},
        {"slides", QT_TRANSLATE_NOOP("QObject", "Presentations")}, {"text", QT_TRANSLATE_NOOP("QObject", "Text")}, {"code", QT_TRANSLATE_NOOP("QObject", "Code")},
        {"ebook", QT_TRANSLATE_NOOP("QObject", "E-books")}, {"folder", QT_TRANSLATE_NOOP("QObject", "Folders")}, {"archive", QT_TRANSLATE_NOOP("QObject", "Archives")},
        {"app", QT_TRANSLATE_NOOP("QObject", "Apps")}, {"setting", QT_TRANSLATE_NOOP("QObject", "Settings")}};
    return labels.contains(k) ? QObject::tr(labels.value(k)) : k;
}

QDate parseDate(const QString &s0)
{
    const QString s = s0.trimmed();
    const QDate today = QDate::currentDate();
    if (s.compare(QLatin1String("today"), Qt::CaseInsensitive) == 0) return today;
    if (s.compare(QLatin1String("yesterday"), Qt::CaseInsensitive) == 0) return today.addDays(-1);
    for (const char *f : {"yyyy-MM-dd", "d MMM yyyy", "d MMMM yyyy", "d/M/yyyy", "yyyy-MM"}) {
        const QDate d = QLocale::c().toDate(s, QString::fromLatin1(f));
        if (d.isValid()) return d;
    }
    for (const char *f : {"d MMM", "d MMMM", "MMM d", "MMMM d", "MMM", "MMMM"}) {
        QString withYear = s + QStringLiteral(" %1").arg(today.year());
        QDate d = QLocale::c().toDate(withYear, QString::fromLatin1(f) + QStringLiteral(" yyyy"));
        if (d.isValid()) return d > today ? d.addYears(-1) : d;
    }
    return {};
}
}

Service::Service(const QString &indexPath, QObject *parent) : QObject(parent), m_indexPath(indexPath)
{
    QString why;
    if (!m_index.open(indexPath, &why)) qWarning("zirah-search: can't open the index %s: %s", qPrintable(indexPath), qPrintable(why));
    QDir().mkpath(thumbDir());
    ::chmod(QFile::encodeName(QFileInfo(thumbDir()).absolutePath()).constData(), 0700);
    m_crawler = new Crawler(&m_index, &m_settings, this);
    readKept();
    // The cloud drives' service rewrites its list (write + rename): watch the folder
    const QString keptDir = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/clouds");
    QDir().mkpath(keptDir);
    m_keptWatch.addPath(keptDir);
    connect(&m_keptWatch, &QFileSystemWatcher::directoryChanged, this, [this] {
        const QList<Kept> before = m_kept;
        readKept();
        bool same = before.size() == m_kept.size();
        for (qsizetype i = 0; same && i < before.size(); ++i) same = before[i].local == m_kept[i].local && before[i].shown == m_kept[i].shown;
        if (!same && m_settings.on()) m_crawler->rescan();
    });
    connect(&m_reader, &ReaderClient::done, this, &Service::readDone);
    startMeaning();
    connect(m_crawler, &Crawler::changed, this, [this] {
        changedSoon();
        m_meaning->filesChanged();
        if (!m_cleanTimer.isActive()) m_cleanTimer.start();
        if (!m_reader.busy() && !m_pumpTimer.isActive()) m_pumpTimer.start(800);
    });
    connect(m_crawler, &Crawler::walkDone, this, [this] { m_pumpTimer.start(200); });
    m_pumpTimer.setSingleShot(true);
    connect(&m_pumpTimer, &QTimer::timeout, this, &Service::pump);
    m_tick.setInterval(60 * 1000);
    connect(&m_tick, &QTimer::timeout, this, &Service::tick);
    m_changedTimer.setSingleShot(true);
    m_changedTimer.setInterval(1500);
    connect(&m_changedTimer, &QTimer::timeout, this, [this] { m_countsAt = 0; emit Changed(); });
    // Drives: when one is mounted or goes (a moment later, when it has settled)
    auto *drives = new QTimer(this);
    drives->setInterval(500);
    drives->setSingleShot(true);
    connect(drives, &QTimer::timeout, this, &Service::scanDrives);
    if (!zirah::watchMounts(this, [drives] { drives->start(); })) {
        drives->setSingleShot(false);
        drives->setInterval(10000);
        drives->start();
    }
    m_tick.start();
    tick();
    scanDrives();
    // A few seconds after logging in, when the desktop has settled
    if (m_settings.on() && m_index.isOpen()) QTimer::singleShot(4000, m_crawler, &Crawler::rescan);
}

void Service::indexNow()
{
    m_crawler->walkAllNow();
    for (;;) {
        const QList<Index::Pending> list = m_index.pending(100);
        if (list.isEmpty()) break;
        for (const Index::Pending &p : list) {
            QString flags = p.reader == QLatin1String("photo") ? QStringLiteral("t") : QString();
            if (p.reader == QLatin1String("photo") && m_settings.reads(QStringLiteral("ocr"))) flags += QLatin1Char('o');
            bool got = false;
            QJsonObject result;
            QMetaObject::Connection c = connect(&m_reader, &ReaderClient::done, this, [&](qint64, const QJsonObject &r) {
                got = true;
                result = r;
            });
            m_reader.read(p.id, p.path, p.reader, flags);
            while (!got) QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 200);
            disconnect(c);
        }
    }
}

// ---- what the person typed ------------------------------------------------------------

::Query Service::parse(const QString &text, const QJsonObject &options) const
{
    ::Query q;
    q.text = text;
    QString rest = text;
    static const QRegularExpression filter(QStringLiteral(R"re((?:^|\s)(kind|type|year|in|after|before|since|name):(?:"([^"]*)"?|(\S+)))re"),
                                           QRegularExpression::CaseInsensitiveOption);
    QList<QPair<qsizetype, qsizetype>> cut;
    for (auto it = filter.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const QString key = m.captured(1).toLower();
        const QString value = m.captured(2).isEmpty() ? m.captured(3) : m.captured(2);
        cut.append({m.capturedStart(0), m.capturedLength(0)});
        if (key == QLatin1String("kind") || key == QLatin1String("type")) {
            const QString k = kindWord(value);
            if (!k.isEmpty() && !q.kinds.contains(k)) {
                q.kinds << k;
                q.chips.append(QJsonObject{{"kind", "kind"}, {"value", k}, {"label", kindLabel(k)}, {"text", m.captured(0).trimmed()}});
            }
        } else if (key == QLatin1String("year")) {
            q.year = value.toInt();
            q.chips.append(QJsonObject{{"kind", "year"}, {"value", value}, {"label", value}, {"text", m.captured(0).trimmed()}});
        } else if (key == QLatin1String("in")) {
            q.in = value;
            q.chips.append(QJsonObject{{"kind", "in"}, {"value", value}, {"label", QStringLiteral("in %1").arg(value)}, {"text", m.captured(0).trimmed()}});
        } else if (key == QLatin1String("after") || key == QLatin1String("since") || key == QLatin1String("before")) {
            const QDate d = parseDate(value);
            if (d.isValid()) {
                const qint64 t = QDateTime(d, QTime(0, 0)).toSecsSinceEpoch();
                if (key == QLatin1String("before")) q.before = t;
                else q.after = t;
                q.chips.append(QJsonObject{{"kind", key == QLatin1String("before") ? "before" : "after"}, {"value", value},
                                           {"label", (key == QLatin1String("before") ? QObject::tr("before %1") : QObject::tr("after %1"))
                                                         .arg(zirah::language::date(d, QStringLiteral("d MMM")))},
                                           {"text", m.captured(0).trimmed()}});
            }
        } else if (key == QLatin1String("name")) {
            q.name = value;
            q.chips.append(QJsonObject{{"kind", "name"}, {"value", value}, {"label", QObject::tr("name: %1").arg(value)}, {"text", m.captured(0).trimmed()}});
        }
    }
    for (qsizetype i = cut.size() - 1; i >= 0; --i) rest.remove(cut[i].first, cut[i].second);
    // Chips picked in the box (Tab › Narrow it down)
    for (const QJsonValue &k : options.value("kinds").toArray()) {
        const QString kind = kindWord(k.toString()).isEmpty() ? k.toString() : kindWord(k.toString());
        if (!q.kinds.contains(kind)) {
            q.kinds << kind;
            q.chips.append(QJsonObject{{"kind", "kind"}, {"value", kind}, {"label", kindLabel(kind)}, {"picked", true}});
        }
    }
    const QString when = options.value("when").toString();
    const QDate today = QDate::currentDate();
    if (when == QLatin1String("today")) q.after = QDateTime(today, QTime(0, 0)).toSecsSinceEpoch();
    else if (when == QLatin1String("week")) q.after = QDateTime(today.addDays(1 - today.dayOfWeek()), QTime(0, 0)).toSecsSinceEpoch();
    else if (when == QLatin1String("month")) q.after = QDateTime(QDate(today.year(), today.month(), 1), QTime(0, 0)).toSecsSinceEpoch();
    else if (when.startsWith(QLatin1String("year:"))) q.year = when.mid(5).toInt();
    if (!when.isEmpty()) {
        const QString label = when == QLatin1String("today") ? QObject::tr("Today") : when == QLatin1String("week") ? QObject::tr("This week")
                              : when == QLatin1String("month") ? QObject::tr("This month") : when.mid(5);
        q.chips.append(QJsonObject{{"kind", "when"}, {"value", when}, {"label", label}, {"picked", true}});
    }
    if (const QString where = options.value("where").toString(); !where.isEmpty() && where != QLatin1String("everywhere")) {
        q.in = where;
        q.chips.append(QJsonObject{{"kind", "where"}, {"value", where}, {"label", QStringLiteral("in %1").arg(where)}, {"picked", true}});
    }
    static const QRegularExpression space(QStringLiteral("\\s+"));
    for (QString w : rest.split(space, Qt::SkipEmptyParts)) {
        static const QRegularExpression edges(QStringLiteral(R"(^[^\w]+|[^\w]+$)"), QRegularExpression::UseUnicodePropertiesOption);
        w.remove(edges);
        if (!w.isEmpty()) q.words << w;
    }
    return q;
}

QString Service::Query(const QString &text, const QString &options)
{
    const QJsonObject opts = QJsonDocument::fromJson(options.toUtf8()).object();
    const ::Query q = parse(text, opts);
    QJsonObject out{{"query", text}, {"chips", q.chips}};
    if (!m_settings.on() || !m_index.isOpen()) {
        out["off"] = true;
        return json(out);
    }
    const int limit = qBound(1, opts.value("limit").toInt(6), 200);
    const bool namesOn = m_settings.finds(QStringLiteral("names")), insideOn = m_settings.finds(QStringLiteral("inside"));
    const bool onlyAppsOrSettings = !q.kinds.isEmpty() && std::all_of(q.kinds.cbegin(), q.kinds.cend(), [](const QString &k) {
        return k == QLatin1String("app") || k == QLatin1String("setting");
    });
    if (m_settings.finds(QStringLiteral("sums")) && q.chips.isEmpty()) {
        const QJsonObject sum = m_sums.calc(text);
        if (!sum.isEmpty()) out["sum"] = sum;
    }
    if ((!q.empty() || !q.kinds.isEmpty() || q.year || q.after || q.before || !q.in.isEmpty()) && !onlyAppsOrSettings) {
        const QJsonObject r = m_index.search(q, limit, insideOn);
        out["files"] = namesOn ? asShown(r.value("files").toArray()) : QJsonArray();
        out["filesTotal"] = namesOn ? r.value("filesTotal") : 0;
        out["inside"] = asShown(r.value("inside").toArray());
        out["insideTotal"] = r.value("insideTotal");
        const QJsonArray drives = namesOn ? searchDrives(q, limit) : QJsonArray();
        if (!drives.isEmpty()) out["drives"] = drives;
        // Nothing at all: the closest words the index knows
        if (r.value("filesTotal").toInt() == 0 && r.value("insideTotal").toInt() == 0 && drives.isEmpty() && !q.words.isEmpty() && !out.contains("sum")) {
            QStringList fixed = q.words;
            bool changed = false;
            for (QString &w : fixed) {
                const QString s = m_index.suggest(w);
                if (!s.isEmpty() && s != w.toLower()) {
                    w = s;
                    changed = true;
                }
            }
            if (changed) {
                ::Query again = q;
                again.words = fixed;
                const QJsonObject r2 = m_index.search(again, 1, insideOn);
                const int n = r2.value("filesTotal").toInt() + r2.value("insideTotal").toInt();
                if (n > 0) out["suggestion"] = QJsonObject{{"text", fixed.join(QLatin1Char(' '))}, {"count", n}};
            }
        }
    }
    // What wasn't looked in: locked drives, network folders, folders left out that match
    QJsonArray notSearched = m_notSearched;
    for (const QString &d : m_settings.leftOut()) {
        const QString name = QFileInfo(d.section(QLatin1String("/**/"), 0, 0)).fileName();
        for (const QString &w : q.words)
            if (name.contains(w, Qt::CaseInsensitive)) {
                notSearched.append(QJsonObject{{"kind", "leftOut"}, {"title", ::Settings::shorten(d).replace(QLatin1Char('/'), QStringLiteral(" › ")).replace(QStringLiteral("~ › "), QString())},
                                               {"detail", tr("You left it out · Control Panel › Search")}});
                break;
            }
    }
    out["notSearched"] = notSearched;
    const Index::Counts c = m_index.counts();
    out["searched"] = QJsonObject{{"files", c.files}, {"waiting", c.waiting}};
    return json(out);
}

QJsonArray Service::searchDrives(const ::Query &q, int limit) const
{
    QJsonArray out;
    if (q.words.isEmpty() && q.name.isEmpty()) return out;
    for (const Drive &d : m_drives) {
        for (const DriveEntry &e : d.entries) {
            bool all = true;
            for (const QString &w : q.words)
                if (!e.name.contains(w, Qt::CaseInsensitive)) { all = false; break; }
            if (all && !q.name.isEmpty() && !e.name.contains(q.name, Qt::CaseInsensitive)) all = false;
            if (!all) continue;
            const kinds::Kind k = e.dir ? kinds::Kind{"", "folder", "Folder", "folder"} : kinds::of(e.name);
            if (!q.kinds.isEmpty() && !q.kinds.contains(QString::fromLatin1(k.filter))) continue;
            out.append(QJsonObject{{"path", e.path}, {"name", e.name}, {"where", tr("On “%1”").arg(d.label)},
                                   {"kind", tr(k.label)}, {"drive", d.label}});
            if (out.size() >= limit) return out;
        }
    }
    return out;
}

QString Service::Preview(const QString &path, const QString &text)
{
    if (!m_index.isOpen()) return QStringLiteral("{}");
    const ::Query q = parse(text, {});
    QJsonObject p = m_index.preview(toLocal(path), q.words);
    // A cloud drive's kept file: shown where it lives in ~/Clouds
    if (p.contains("path")) p = asShown(QJsonArray{p}).first().toObject();
    return json(p);
}

// ---- cloud drives' kept folders ---------------------------------------------------------------

void Service::readKept()
{
    m_kept.clear();
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/clouds/kept.json"));
    if (f.open(QIODevice::ReadOnly) && f.size() < 1024 * 1024) {
        const QString home = QDir::homePath();
        // Only the cloud drives' own folder is read this way, and only shown in ~/Clouds:
        // a list naming any other folder (~/.ssh…) is ignored
        const QString store = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/clouds/");
        const QString clouds = home + QStringLiteral("/Clouds/");
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).object().value("kept").toArray()) {
            const QString local = QDir::cleanPath(v.toObject().value("local").toString());
            const QString shown = QDir::cleanPath(v.toObject().value("shown").toString());
            if (!local.startsWith(store) || !shown.startsWith(clouds) || local.contains(QLatin1String("/../")) || shown.contains(QLatin1String("/../")))
                continue;
            if (QFileInfo(local).isDir()) m_kept.append({local, shown});
        }
    }
    QStringList roots;
    for (const Kept &k : std::as_const(m_kept)) roots << k.local;
    m_crawler->setExtraRoots(roots);
}

QJsonArray Service::asShown(const QJsonArray &files) const
{
    if (m_kept.isEmpty()) return files;
    QJsonArray out;
    for (const QJsonValue &v : files) {
        QJsonObject o = v.toObject();
        const QString path = o.value("path").toString();
        for (const Kept &k : m_kept) {
            if (path != k.local && !path.startsWith(k.local + QLatin1Char('/'))) continue;
            const QString shown = k.shown + path.mid(k.local.size());
            const QString folder = QFileInfo(shown).absolutePath();
            o["path"] = shown;
            o["folder"] = folder;
            QStringList bits = folder.mid(QDir::homePath().size() + 1).split(QLatin1Char('/'));
            if (bits.size() > 3) bits = QStringList{bits.first(), bits.at(1), QStringLiteral("…"), bits.last()};
            o["where"] = bits.join(QStringLiteral(" › "));
            o["cloud"] = true;
            break;
        }
        out.append(o);
    }
    return out;
}

QString Service::toLocal(const QString &path) const
{
    for (const Kept &k : m_kept)
        if (path == k.shown || path.startsWith(k.shown + QLatin1Char('/'))) return k.local + path.mid(k.shown.size());
    return path;
}

// ---- recent things ------------------------------------------------------------------------

QJsonArray Service::recentFiles(int limit, qint64 since)
{
    QHash<QString, qint64> when;
    // Files the person's apps opened or saved (the freedesktop list GTK and Qt apps keep)
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel"));
    if (f.open(QIODevice::ReadOnly)) {
        QXmlStreamReader r(&f);
        while (!r.atEnd()) {
            if (r.readNext() != QXmlStreamReader::StartElement || r.name() != QLatin1String("bookmark")) continue;
            const QUrl url(r.attributes().value(QLatin1String("href")).toString());
            if (!url.isLocalFile()) continue;
            qint64 t = 0;
            for (const char *a : {"modified", "visited", "added"}) {
                const QDateTime d = QDateTime::fromString(r.attributes().value(QLatin1String(a)).toString(), Qt::ISODateWithMs);
                if (d.isValid()) t = qMax(t, d.toSecsSinceEpoch());
            }
            if (t >= since) when.insert(url.toLocalFile(), qMax(when.value(url.toLocalFile()), t));
        }
    }
    for (const QJsonValue &v : m_index.recent(QStringLiteral("file"), 50, since)) {
        const QJsonObject o = v.toObject();
        when.insert(o.value("key").toString(), qMax(when.value(o.value("key").toString()), qint64(o.value("at").toDouble())));
    }
    QList<QPair<qint64, QString>> list;
    for (auto it = when.cbegin(); it != when.cend(); ++it)
        if (QFileInfo::exists(it.key()) && !QFileInfo(it.key()).isHidden()) list.append({it.value(), it.key()});
    std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QJsonArray out;
    for (const auto &[t, path] : list) {
        const QFileInfo fi(path);
        const kinds::Kind k = kinds::of(fi.fileName());
        QJsonObject j = Index::fileJson(path, fi.fileName(), fi.absolutePath(), QString::fromLatin1(k.label), QString::fromLatin1(k.filter), fi.size(),
                                        fi.lastModified().toSecsSinceEpoch());
        j["at"] = double(t);
        const QJsonObject p = m_index.preview(path, {});
        if (p.contains("thumb")) j["thumb"] = p.value("thumb");
        out.append(j);
        if (out.size() >= limit) break;
    }
    return out;
}

QString Service::Recent()
{
    const int days = m_settings.recentDays();
    QJsonObject out{{"keepDays", days}, {"on", m_settings.finds(QStringLiteral("recent"))}};
    if (days == 0 || !m_settings.finds(QStringLiteral("recent")) || !m_index.isOpen()) return json(out);
    const qint64 since = now() - qint64(days) * 86400;
    out["files"] = recentFiles(6, since);
    out["apps"] = m_index.recent(QStringLiteral("app"), 6, since);
    out["settings"] = m_index.recent(QStringLiteral("setting"), 4, since);
    // Today's line: everything used since midnight
    const qint64 midnight = QDateTime(QDate::currentDate(), QTime(0, 0)).toSecsSinceEpoch();
    QJsonArray today;
    for (const QJsonValue &v : recentFiles(30, midnight)) today.append(QJsonObject{{"kind", "file"}, {"title", v.toObject().value("name")}, {"at", v.toObject().value("at")}});
    for (const char *k : {"app", "setting"})
        for (const QJsonValue &v : m_index.recent(QString::fromLatin1(k), 30, midnight))
            today.append(QJsonObject{{"kind", k}, {"title", v.toObject().value("title")}, {"at", v.toObject().value("at")}});
    out["today"] = today;
    return json(out);
}

void Service::NoteUsed(const QString &kind, const QString &key, const QString &title, const QString &detail)
{
    if (m_settings.recentDays() == 0 || !m_settings.finds(QStringLiteral("recent")) || !m_index.isOpen()) return;
    if (kind != QLatin1String("app") && kind != QLatin1String("setting") && kind != QLatin1String("file")) return;
    m_index.noteUsed(kind, key.left(1000), title.left(200), detail.left(200), now());
}

void Service::ClearRecent()
{
    m_index.clearRecent();
    // The freedesktop list too, so "Clear recent" means it
    QFile::remove(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel"));
    changedSoon();
}

// ---- status and settings -----------------------------------------------------------------

QString Service::Status()
{
    QJsonObject out;
    out["on"] = m_settings.on();
    const QString reason = pauseReason();
    if (!m_settings.on()) out["state"] = "off";
    else if (!m_index.isOpen()) out["state"] = "broken";
    if (now() - m_countsAt > 15 || m_countsCache.isEmpty()) {
        const Index::Counts c = m_index.counts();
        m_countsCache = {{"files", c.files}, {"read", c.read}, {"waiting", c.waiting}, {"failed", c.failed}, {"groups", c.groups}, {"folders", c.folders}};
        m_countsAt = now();
    }
    for (auto it = m_countsCache.begin(); it != m_countsCache.end(); ++it) out.insert(it.key(), it.value());
    const bool firstLook = m_index.kv(QStringLiteral("firstLook")).isEmpty();
    if (!out.contains("state")) {
        if (!reason.isEmpty()) out["state"] = "paused";
        else if (m_crawler->walking()) out["state"] = firstLook ? "first" : "looking";
        else if (m_countsCache.value("waiting").toInt() > 0) out["state"] = firstLook ? "first" : "reading";
        else out["state"] = "ready";
    }
    out["reason"] = reason;
    out["pausedUntil"] = double(m_settings.pausedUntil());
    qint64 bytes = 0;
    for (const char *suffix : {"", "-wal", "-shm"}) bytes += QFileInfo(m_indexPath + QLatin1String(suffix)).size();
    out["indexBytes"] = double(bytes);
    out["indexPath"] = ::Settings::shorten(m_indexPath);
    out["lastChange"] = double(m_index.lastChange());
    out["firstLook"] = m_index.kv(QStringLiteral("firstLook")).toDouble();
    // Today's work, hour by hour, and how much of the computer it took
    const qint64 midnightHour = QDateTime(QDate::currentDate(), QTime(0, 0)).toSecsSinceEpoch() / 3600;
    const QJsonArray work = m_index.work(midnightHour, 24);
    double cpuMs = 0;
    for (const QJsonValue &v : work) cpuMs += v.toObject().value("cpuMs").toDouble();
    const double elapsedMs = double(now() - midnightHour * 3600) * 1000.0 * QThread::idealThreadCount();
    out["work"] = work;
    out["cpuPercent"] = elapsedMs > 0 ? cpuMs / elapsedMs * 100.0 : 0;
    out["memoryMB"] = statusValue("VmHWM").section(QLatin1Char(' '), 0, 0).toDouble() / 1024.0;
    out["onBattery"] = m_onBattery;
    out["battery"] = m_batteryPercent;
    QJsonArray drives;
    for (const Drive &d : m_drives) drives.append(QJsonObject{{"label", d.label}, {"mount", d.mount}, {"fs", d.fs}, {"names", int(d.entries.size())}});
    out["drives"] = drives;
    out["notSearched"] = m_notSearched;
    out["settings"] = m_settings.all();
    out["meaning"] = m_meaning->status();
    return json(out);
}

QString Service::Settings() { return json(m_settings.all()); }

QString Service::SetSetting(const QString &key, const QString &jsonValue)
{
    const QJsonArray wrapped = QJsonDocument::fromJson("[" + jsonValue.toUtf8() + "]").array();
    if (wrapped.size() != 1) return QStringLiteral("Not a value: %1").arg(jsonValue);
    const bool wasOn = m_settings.on();
    const QString why = m_settings.set(key, wrapped.first());
    if (!why.isEmpty()) return why;
    if (key == QLatin1String("on")) {
        if (m_settings.on() && !wasOn) m_crawler->rescan();
        if (!m_settings.on()) m_reader.stop();
    } else if (key.startsWith(QLatin1String("meaning."))) {
        m_meaning->settingsChanged();
    } else if (key.startsWith(QLatin1String("kinds.")) || key == QLatin1String("leftOut") || key == QLatin1String("namesOnly")
               || key == QLatin1String("find.inside")) {
        m_queue.clear();
        if (key == QLatin1String("leftOut")) {
            // A folder left out: what's in it leaves the index now
            m_index.begin();
            for (const QString &d : m_settings.leftOut()) if (!d.contains(QLatin1String("/**/"))) m_index.removeUnder(d);
            m_index.commit();
            m_index.clean();
        }
        m_crawler->rescan();
    } else if (key == QLatin1String("recentDays")) {
        if (m_settings.recentDays() == 0) m_index.clearRecent();
        else m_index.prune(now() - qint64(m_settings.recentDays()) * 86400);
    } else if (key == QLatin1String("find.recent") && !m_settings.finds(QStringLiteral("recent"))) {
        m_index.clearRecent();
    }
    m_pumpTimer.start(500);
    changedSoon();
    return {};
}

void Service::Pause(int minutes)
{
    m_settings.set(QStringLiteral("pausedUntil"), minutes > 0 ? double(now() + qint64(minutes) * 60) : 0.0);
    if (minutes > 0) m_reader.stop();
    m_meaning->hostChanged();
    m_crawler->setPaused(minutes > 0);
    m_pumpTimer.start(minutes > 0 ? 30000 : 200);
    changedSoon();
}

void Service::Hold(bool on)
{
    const bool was = m_holdUntil > now();
    m_holdUntil = on ? now() + 600 : 0;
    // Step aside at once: the file being read is read again later
    if (on && !was && m_settings.pauseFullscreen()) m_reader.stop();
    if (on && !was) m_meaning->hostChanged();
    if (!on && was) m_pumpTimer.start(1000);
    if (on != was) changedSoon();
}

void Service::Rebuild()
{
    m_reader.stop();
    m_queue.clear();
    m_meaning->indexCloses();
    m_index.close();
    for (const char *suffix : {"", "-wal", "-shm"}) QFile::remove(m_indexPath + QLatin1String(suffix));
    QDir(thumbDir()).removeRecursively();
    QDir().mkpath(thumbDir());
    m_index.open(m_indexPath);
    m_meaning->indexOpened();
    m_crawler->rescan();
    changedSoon();
}

// ---- working: when, and reading files one at a time -------------------------------------------

QString Service::pauseReason()
{
    const qint64 until = m_settings.pausedUntil();
    if (until > now()) return tr("Paused until %1").arg(zirah::language::date(QDateTime::fromSecsSinceEpoch(until), QStringLiteral("HH:mm")));
    if (m_settings.pauseFullscreen() && m_holdUntil > now()) return tr("Waiting: a full-screen app or a call");
    if (m_onBattery) {
        if (m_settings.battery() == QLatin1String("always")) return tr("On battery");
        if (m_settings.battery() == QLatin1String("below50") && m_batteryPercent < 50) return tr("On battery, under 50%");
    }
    // (its own work for search by meaning isn't somebody else's)
    if (m_settings.notBusy() && !m_meaning->reading()) {
        QFile f(QStringLiteral("/proc/loadavg"));
        if (f.open(QIODevice::ReadOnly)) {
            const double load = f.readAll().split(' ').value(0).toDouble();
            if (load > QThread::idealThreadCount() * 0.85) return tr("The computer is busy");
        }
    }
    return {};
}

void Service::pump()
{
    if (m_reader.busy() || !m_index.isOpen()) return;
    const QString why = m_settings.on() ? pauseReason() : QStringLiteral("off");
    m_crawler->setPaused(!why.isEmpty() && why != tr("The computer is busy"));
    if (why != m_lastReason) {
        m_lastReason = why;
        changedSoon();
    }
    if (!why.isEmpty()) {
        m_pumpTimer.start(30000);
        return;
    }
    if (m_queue.isEmpty()) m_queue = m_index.pending(40);
    if (m_queue.isEmpty()) {
        // Nothing left to read: the sealed reader goes until files change again.
        // It stayed for good after its last file, 47 MB that nobody used
        // (docs/design.md, "Less power and less memory"); a new one starts in a
        // moment when the next file comes.
        m_reader.stop();
        m_meaning->filesChanged();
        changedSoon();
        return;
    }
    const Index::Pending p = m_queue.takeFirst();
    if (!QFileInfo(p.path).isFile()) {
        m_index.setDone(p.id, 2);
        m_pumpTimer.start(0);
        return;
    }
    QString flags;
    if (p.reader == QLatin1String("photo")) {
        flags = QStringLiteral("t");
        if (m_settings.reads(QStringLiteral("ocr"))) flags += QLatin1Char('o');
        if (m_settings.reads(QStringLiteral("places"))) flags += QLatin1Char('p');
    }
    m_reader.read(p.id, p.path, p.reader, flags);
}

void Service::readDone(qint64 id, const QJsonObject &result)
{
    if (!m_index.isOpen()) return;
    if (result.value("ok").toBool()) {
        QString thumb;
        const QByteArray jpg = QByteArray::fromBase64(result.value("thumb").toString().toLatin1());
        if (jpg.startsWith("\xff\xd8")) {
            thumb = thumbDir() + QStringLiteral("/%1.jpg").arg(id);
            QSaveFile f(thumb);
            if (!f.open(QIODevice::WriteOnly) || f.write(jpg) != jpg.size() || !f.commit()) thumb.clear();
        }
        m_index.store(id, result, thumb);
    } else {
        m_index.setDone(id, 2);
    }
    ++m_readThisMinute;
    changedSoon();
    m_pumpTimer.start(25);
}

void Service::tick()
{
    // On battery, and how full
    const zirah::power::Now power = zirah::power::read();
    m_onBattery = power.onBattery;
    m_batteryPercent = power.percent;
    // The processor time search took this minute: itself, readers that have
    // finished, and the one reading now
    rusage self{}, children{};
    getrusage(RUSAGE_SELF, &self);
    getrusage(RUSAGE_CHILDREN, &children);
    auto ms = [](const timeval &t) { return qint64(t.tv_sec) * 1000 + t.tv_usec / 1000; };
    qint64 total = ms(self.ru_utime) + ms(self.ru_stime) + ms(children.ru_utime) + ms(children.ru_stime);
    if (const qint64 pid = m_reader.pid()) total += ticksOf(QStringLiteral("/proc/%1/stat").arg(pid)) * 1000 / sysconf(_SC_CLK_TCK);
    if (m_lastCpuMs >= 0 && m_index.isOpen()) m_index.addWork(now() / 3600, qMax<qint64>(0, total - m_lastCpuMs), m_readThisMinute);
    m_lastCpuMs = total;
    m_readThisMinute = 0;
    if (m_index.isOpen() && m_settings.recentDays() > 0) m_index.prune(now() - qint64(m_settings.recentDays()) * 86400);
    // Locked drives and network folders: asked once a minute (lsblk), not on every key typed
    m_notSearched = lockedAndShared();
    // SQLite found the index damaged (a bad disk, a crash): made again from the files
    if (m_index.damaged()) Rebuild();
    // A pause that has ended
    if (!m_reader.busy() && !m_pumpTimer.isActive()) m_pumpTimer.start(1000);
}

void Service::changedSoon()
{
    if (!m_changedTimer.isActive()) m_changedTimer.start();
}

// ---- drives: names only, in memory ------------------------------------------------------------

void Service::scanDrives()
{
    // Drives udisks mounted for this person (/media/USER/LABEL, /run/media/USER/LABEL)
    const QString user = QString::fromLocal8Bit(qgetenv("USER"));
    QHash<QString, QString> mounted;   // mount point → file system
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n')) {
            const QList<QByteArray> fields = line.split(' ');
            if (fields.size() < 10) continue;
            QString mount = QString::fromUtf8(fields[4]);
            mount.replace(QStringLiteral("\\040"), QStringLiteral(" "));
            const qsizetype dash = fields.indexOf("-");
            const QString fs = dash > 0 && dash + 1 < fields.size() ? QString::fromLatin1(fields[dash + 1]) : QString();
            if ((!user.isEmpty() && (mount.startsWith(QStringLiteral("/media/%1/").arg(user)) || mount.startsWith(QStringLiteral("/run/media/%1/").arg(user))))
                && fs != QLatin1String("cifs") && fs != QLatin1String("smb3") && !fs.startsWith(QLatin1String("fuse.sshfs")))
                mounted.insert(mount, fs);
        }
    }
    bool changed = false;
    for (auto it = m_drives.begin(); it != m_drives.end();) {
        if (!mounted.contains(it.key())) { it = m_drives.erase(it); changed = true; }   // taken out: forgotten
        else ++it;
    }
    if (!m_settings.on() || !m_settings.finds(QStringLiteral("names"))) {
        if (!m_drives.isEmpty()) { m_drives.clear(); changed = true; }
        if (changed) changedSoon();
        return;
    }
    for (auto it = mounted.cbegin(); it != mounted.cend(); ++it) {
        if (m_drives.contains(it.key())) continue;
        Drive d{QFileInfo(it.key()).fileName(), it.key(), it.value(), {}};
        // Names only, read once, never written to: nothing of search's goes onto the drive
        QStringList stack{it.key()};
        while (!stack.isEmpty() && d.entries.size() < 200000) {
            const QString dir = stack.takeLast();
            DIR *dd = opendir(QFile::encodeName(dir).constData());
            if (!dd) continue;
            while (const dirent *e = readdir(dd)) {
                if (e->d_name[0] == '.') continue;
                const QString path = dir + QLatin1Char('/') + QFile::decodeName(e->d_name);
                const bool isDir = e->d_type == DT_DIR;
                if (e->d_type != DT_DIR && e->d_type != DT_REG) continue;
                d.entries.append({QFile::decodeName(e->d_name), path, isDir});
                if (isDir) stack.append(path);
            }
            closedir(dd);
        }
        m_drives.insert(it.key(), d);
        changed = true;
    }
    if (changed) {
        m_notSearched = lockedAndShared();
        changedSoon();
    }
}

QJsonArray Service::lockedAndShared()
{
    QJsonArray out;
    // Encrypted drives nobody has unlocked (lsblk: an encrypted partition with nothing opened under it)
    QProcess p;
    p.start(QStringLiteral("lsblk"), {QStringLiteral("-J"), QStringLiteral("-o"), QStringLiteral("NAME,FSTYPE,LABEL,TYPE,RM,HOTPLUG")});
    if (p.waitForFinished(1500)) {
        std::function<void(const QJsonArray &)> walk = [&](const QJsonArray &list) {
            for (const QJsonValue &v : list) {
                const QJsonObject d = v.toObject();
                const QString fs = d.value("fstype").toString();
                if ((fs == QLatin1String("crypto_LUKS") || fs == QLatin1String("BitLocker")) && d.value("children").toArray().isEmpty()) {
                    const QString label = d.value("label").toString().isEmpty() ? d.value("name").toString() : d.value("label").toString();
                    out.append(QJsonObject{{"kind", "locked"}, {"title", tr("Drive “%1” is locked").arg(label)},
                                           {"detail", tr("Unlock it in Files to search it too")}, {"label", label}});
                }
                walk(d.value("children").toArray());
            }
        };
        walk(QJsonDocument::fromJson(p.readAllStandardOutput()).object().value("blockdevices").toArray());
    }
    // Shared folders on other computers: never searched
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n')) {
            const QList<QByteArray> fields = line.split(' ');
            const qsizetype dash = fields.indexOf("-");
            if (dash < 0 || dash + 1 >= fields.size()) continue;
            const QByteArray fs = fields[dash + 1];
            QString mount = QString::fromUtf8(fields[4]);
            mount.replace(QStringLiteral("\\040"), QStringLiteral(" "));
            if (fs == "cifs" || fs == "smb3" || fs.startsWith("fuse.sshfs") || fs.startsWith("nfs")) {
                out.append(QJsonObject{{"kind", "network"}, {"title", QFileInfo(mount).fileName()}, {"detail", tr("Network folders aren’t searched")}});
            } else if (fs.startsWith("fuse.") && fs != "fuse.portal" && mount.startsWith(QDir::homePath() + QLatin1Char('/'))) {
                // A cloud drive in the home folder (rclone and the like): listing it would go online
                out.append(QJsonObject{{"kind", "network"}, {"title", QFileInfo(mount).fileName()}, {"detail", tr("Online folders aren’t searched")}});
            }
        }
    }
    return out;
}
