#include "onceinfo.h"
#include "../language/language.h"

#include <QDateTime>
#include <QJsonArray>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>

#include <algorithm>
#include <unistd.h>

namespace
{
constexpr qint64 kMostDiary = 4 << 20, kMostState = 256 * 1024;   // bytes: bigger isn't ours
constexpr int kMostEntries = 2000, kMostNames = 40;
constexpr qint64 kDays30 = 30 * 86400;

QString dataDir() { return QDir::homePath() + QStringLiteral("/.local/share/zirah/once"); }
QString diaryPath() { return dataDir() + QStringLiteral("/diary.json"); }
QString runDir()
{
    const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return (run.isEmpty() ? QStringLiteral("/run/user/%1").arg(::getuid()) : run) + QStringLiteral("/zirah-once");
}

QJsonDocument readJson(const QString &path, qint64 most)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.size() > most) return {};   // (a pipe by that name would hang the window)
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(most)) : QJsonDocument();
}

// One plain line, whoever wrote it: a file's name may hold line breaks, or the
// marks that turn text round ("exe.pdf" for a name that ends in fdp.exe)
QString line(const QJsonValue &v, int most = 200)
{
    QString s = v.toString().left(4 * most);
    for (QChar &c : s)
        if (c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph) c = u' ';
    s.removeIf([](QChar c) {
        const char16_t u = c.unicode();
        return (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069) || u == 0x200E || u == 0x200F;
    });
    s = s.simplified();
    return s.size() > most ? s.left(most - 1) + u'…' : s;
}

qint64 number(const QJsonValue &v, double most)
{
    const double d = v.toDouble(0);
    return d > 0 && d <= most ? qint64(d) : 0;
}

QStringList lines(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &one : v.toArray())
        if (const QString s = line(one); !s.isEmpty() && out.size() < kMostNames) out << s;
    return out;
}

QString kindOf(const QJsonValue &v)
{
    static const QStringList kinds{QStringLiteral("windows"), QStringLiteral("linux"), QStringLiteral("document"), QStringLiteral("link")};
    const QString k = v.toString();
    return kinds.contains(k) ? k : QString();
}

QString sizeWords(qint64 bytes)
{
    return zirah::language::digits(QLocale().formattedDataSize(bytes, bytes >= 1'000'000'000 ? 1 : 0, QLocale::DataSizeSIFormat));
}
}

OnceInfo::OnceInfo(QObject *parent) : QObject(parent)
{
    // Made when they aren't there yet, for the person only, so there's something to watch
    const QFile::Permissions mine = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
    QDir().mkpath(QFileInfo(dataDir()).path());
    QDir().mkdir(dataDir(), mine);
    QDir().mkdir(runDir(), mine);
    m_soon.setSingleShot(true);
    m_soon.setInterval(200);
    connect(&m_soon, &QTimer::timeout, this, &OnceInfo::refresh);
    const auto soon = [this] { if (!m_soon.isActive()) m_soon.start(); };
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, soon);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, soon);
    refresh();
}

void OnceInfo::refresh()
{
    watch();
    readSettings();
    readDiary();
    readRunning();
}

// The folders see a file replaced whole; the file itself is watched too, for
// someone who edits once.json by hand
void OnceInfo::watch()
{
    const QStringList now = m_watcher.files() + m_watcher.directories();
    const QString settings = zirah::once::Settings::path();
    for (const QString &p : {QFileInfo(settings).path(), dataDir(), runDir(), settings})
        if (!now.contains(p) && QFileInfo::exists(p)) m_watcher.addPath(p);
}

void OnceInfo::readSettings()
{
    m_settings = zirah::once::Settings::load();
    emit settingsChanged();
}

void OnceInfo::readDiary()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QDate today = QDate::currentDate();
    QVariantList list;
    QList<int> days(7, 0);
    int total = 0, keptThisWeek = 0;
    for (const QJsonValue &v : readJson(diaryPath(), kMostDiary).array()) {
        if (list.size() >= kMostEntries) break;
        const QJsonObject o = v.toObject();
        const QString name = line(o.value(QLatin1String("name")));
        const qint64 started = number(o.value(QLatin1String("started")), double(now + 86400));
        const qint64 ended = number(o.value(QLatin1String("ended")), double(now + 86400));
        if (name.isEmpty() || started == 0 || qMax(started, ended) < now - kDays30) continue;

        QVariantList sites;
        int stopped = 0;
        for (const QJsonValue &s : o.value(QLatin1String("tried")).toArray()) {
            const QJsonObject site = s.toObject();
            const QString host = line(site.value(QLatin1String("name")), 120);
            if (host.isEmpty() || sites.size() >= kMostNames) continue;
            const bool allowed = site.value(QLatin1String("allowed")).toBool();
            stopped += allowed ? 0 : 1;
            sites << QVariantMap{{"name", host}, {"times", int(qMax<qint64>(1, number(site.value(QLatin1String("times")), 1e6)))}, {"allowed", allowed}};
        }
        const QJsonObject written = o.value(QLatin1String("written")).toObject();
        const qint64 bytes = number(written.value(QLatin1String("bytes")), 1e15);
        const QStringList kept = lines(o.value(QLatin1String("kept")));
        const QString id = line(o.value(QLatin1String("id")), 16);
        list << QVariantMap{{"key", id + u'-' + QString::number(started)}, {"kind", kindOf(o.value(QLatin1String("kind")))}, {"name", name},
                            {"app", line(o.value(QLatin1String("app")), 60)}, {"started", double(started)}, {"ended", double(ended)},
                            {"minutes", ended >= started ? int((ended - started + 30) / 60) : -1},
                            {"online", o.value(QLatin1String("online")).toBool()}, {"password", o.value(QLatin1String("password")).toBool()},
                            {"sites", sites}, {"stopped", stopped},
                            {"files", int(number(written.value(QLatin1String("files")), 1e9))}, {"size", bytes > 0 ? sizeWords(bytes) : QString()},
                            {"programs", lines(o.value(QLatin1String("programs")))}, {"kept", kept}};
        const qint64 ago = QDateTime::fromSecsSinceEpoch(started).date().daysTo(today);
        if (ago >= 0 && ago < 7) {
            ++days[6 - ago];
            ++total;
            keptThisWeek += int(kept.size());
        }
    }
    std::stable_sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("started")).toDouble() > b.toMap().value(QStringLiteral("started")).toDouble();
    });
    m_diary = list;
    m_weekTotal = total;
    m_weekKept = keptThisWeek;
    m_week.clear();
    for (int i = 0; i < 7; ++i)
        m_week << QVariantMap{{"day", zirah::language::date(today.addDays(i - 6), QStringLiteral("ddd"))}, {"n", days.at(i)}, {"today", i == 6}};
    emit diaryChanged();
}

void OnceInfo::readRunning()
{
    static const QRegularExpression state(QStringLiteral("^[0-9a-f]{8}\\.json$"));
    static const QStringList open{QStringLiteral("starting"), QStringLiteral("open"), QStringLiteral("closing")};
    QVariantList list;
    for (const QString &file : QDir(runDir()).entryList(QDir::Files, QDir::Time | QDir::Reversed)) {
        if (!state.match(file).hasMatch() || list.size() >= 64) continue;
        const QJsonObject o = readJson(runDir() + u'/' + file, kMostState).object();
        if (!open.contains(o.value(QLatin1String("state")).toString())) continue;   // "gone" and "failed" are over
        list << QVariantMap{{"id", file.left(8)}, {"kind", kindOf(o.value(QLatin1String("kind")))}, {"name", line(o.value(QLatin1String("name")))},
                            {"app", line(o.value(QLatin1String("app")), 60)}, {"online", o.value(QLatin1String("online")).toBool()},
                            {"started", double(number(o.value(QLatin1String("started")), 1e11))}};
    }
    std::stable_sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("started")).toDouble() < b.toMap().value(QStringLiteral("started")).toDouble();
    });
    if (list == m_running) return;
    m_running = list;
    emit runningChanged();
}

QString OnceInfo::set(const QString &key, const QVariant &value)
{
    // Over what the file says now, not what was read earlier
    zirah::once::Settings s = zirah::once::Settings::load();
    const QString v = value.toString();
    const auto oneOf = [&v](const QStringList &values, QString *to) { if (values.contains(v)) *to = v; };
    if (key == QLatin1String("ask.programs")) s.askPrograms = value.toBool();
    else if (key == QLatin1String("ask.macros")) s.askMacros = value.toBool();
    else if (key == QLatin1String("ask.attachments")) s.askAttachments = value.toBool();
    else if (key == QLatin1String("ask.links")) s.askLinks = value.toBool();
    else if (key == QLatin1String("internet")) oneOf({QStringLiteral("off"), QStringLiteral("ask"), QStringLiteral("on")}, &s.internet);
    else if (key == QLatin1String("clipboard")) oneOf({QStringLiteral("in"), QStringLiteral("both")}, &s.clipboard);
    else if (key == QLatin1String("files")) oneOf({QStringLiteral("ask"), QStringLiteral("never")}, &s.files);
    else return {};
    const bool saved = s.save();
    watch();
    readSettings();
    return saved ? QString() : tr("The setting couldn’t be saved. Is the disk full?");
}

QString OnceInfo::clear()
{
    QSaveFile f(diaryPath());
    const bool ok = f.open(QIODevice::WriteOnly) && f.write("[]\n") == 3 && f.commit();
    readDiary();
    return ok ? QString() : tr("The list couldn’t be cleared.");
}

QString OnceInfo::throwAll()
{
    // They leave the list here as zirah-once removes their state files
    return QProcess::startDetached(QString::fromLatin1(zirah::once::kProgram), {QStringLiteral("throw"), QStringLiteral("all")})
               ? QString() : tr("They couldn’t be thrown away from here. Closing their windows does the same.");
}

QString OnceInfo::when(double seconds) const
{
    if (!(seconds > 0 && seconds < 1e11)) return {};
    const QDateTime t = QDateTime::fromSecsSinceEpoch(qint64(seconds));
    const QString time = zirah::language::date(t.time(), QStringLiteral("HH:mm"));
    const qint64 ago = t.date().daysTo(QDate::currentDate());
    if (ago == 0) return tr("today %1").arg(time);
    if (ago == 1) return tr("yesterday %1").arg(time);
    return zirah::language::date(t.date(), QStringLiteral("ddd d MMM")) + u' ' + time;
}
