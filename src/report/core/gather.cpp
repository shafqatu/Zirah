// SPDX-License-Identifier: GPL-3.0-or-later
#include "gather.h"

#include <QSet>

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>

#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace weekly
{
namespace
{
QJsonDocument readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(16 * 1024 * 1024));
}
QString stateFolder()
{
    const QString set = qEnvironmentVariable("XDG_STATE_HOME");
    return (set.startsWith(u'/') ? set : QDir::homePath() + QStringLiteral("/.local/state")) + QStringLiteral("/zirah");
}
QDate changeOf(const QString &path, bool link = false)
{
    struct stat st;
    const QByteArray p = QFile::encodeName(path);
    if ((link ? ::lstat(p.constData(), &st) : ::stat(p.constData(), &st)) != 0) return {};
    // When it was put there, not the date its maker gave it (st_mtime)
    return QDateTime::fromSecsSinceEpoch(st.st_ctim.tv_sec).date();
}
QStringList flatpakFolders() { return {QStringLiteral("/var/lib/flatpak/app"), QDir::homePath() + QStringLiteral("/.local/share/flatpak/app")}; }

QDBusMessage ask(const QString &service, const QString &path, const QString &interface, const QString &method, const QVariantList &args, int wait)
{
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, interface, method);
    m.setArguments(args);
    return QDBusConnection::systemBus().call(m, QDBus::Block, wait);
}
}

Gather::Gather() : m_folder(qEnvironmentVariable("ZIRAH_WEEKLY_SOURCES"))
{
    if (!m_folder.isEmpty()) m_given = readJson(m_folder + QStringLiteral("/now.json")).object();
    m_now = QDateTime::fromString(m_given.value(QLatin1String("now")).toString(), Qt::ISODate);
    if (!m_now.isValid()) m_now = QDateTime::currentDateTime();
}

bool Gather::clockChecked() const
{
    if (!m_folder.isEmpty()) return m_given.value(QLatin1String("clockChecked")).toBool(true);
    const QDBusMessage r = ask(QStringLiteral("org.freedesktop.timedate1"), QStringLiteral("/org/freedesktop/timedate1"), QStringLiteral("org.freedesktop.DBus.Properties"),
                               QStringLiteral("Get"), {QStringLiteral("org.freedesktop.timedate1"), QStringLiteral("NTPSynchronized")}, 5000);
    return r.type() == QDBusMessage::ReplyMessage && r.arguments().value(0).value<QDBusVariant>().variant().toBool();
}

QJsonObject Gather::net(const QDate &day)
{
    const QString date = day.toString(Qt::ISODate);
    if (!m_folder.isEmpty()) {
        const QJsonObject o = readJson(m_folder + QStringLiteral("/net-") + date + QStringLiteral(".json")).object();
        return o.isEmpty() ? QJsonObject{{"date", date}, {"known", false}, {"apps", QJsonArray()}} : o;
    }
    if (m_noService) return {};
    const QDBusMessage r = ask(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"), QStringLiteral("Day"), {date}, 20000);
    if (r.type() != QDBusMessage::ReplyMessage) {
        qWarning("zirah-weekly: the security service didn't answer (%s)", qPrintable(r.errorMessage()));
        m_noService = true;          // (asking for thirty days would wait thirty times)
        return {};
    }
    return QJsonDocument::fromJson(r.arguments().value(0).toString().toUtf8()).object();
}

QJsonArray Gather::uses(QDateTime *written) const
{
    const QString path = (m_folder.isEmpty() ? stateFolder() : m_folder) + QStringLiteral("/privacy-log.json");
    // While something is in use the shell writes the file every few seconds:
    // "still going" goes on until then, not until now (the computer may have
    // been switched off in the middle of a call)
    if (written) *written = m_folder.isEmpty() ? std::min(m_now, QFileInfo(path).lastModified().addSecs(60)) : m_now;
    return readJson(path).array();
}

QJsonArray Gather::updates()
{
    if (!m_folder.isEmpty()) return readJson(m_folder + QStringLiteral("/updates.json")).array();
    // Without it the service doesn't start (a computer that isn't updated as a whole): no 15 seconds' wait
    if (!QFileInfo(QStringLiteral("/usr/lib/sysupdate.d")).isDir()) return {};
    const QDBusMessage r = ask(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"), QStringLiteral("org.freedesktop.DBus.Properties"),
                               QStringLiteral("Get"), {QStringLiteral("org.zirah.Updates1"), QStringLiteral("History")}, 15000);
    if (r.type() != QDBusMessage::ReplyMessage) return {};
    return QJsonDocument::fromJson(r.arguments().value(0).value<QDBusVariant>().variant().toString().toUtf8()).array();
}

int Gather::appsUpdated(const QDate &day) const
{
    if (!m_folder.isEmpty()) return m_given.value(QLatin1String("appsUpdated")).toObject().value(day.toString(Qt::ISODate)).toInt(0);
    int n = 0;
    for (const QString &dir : flatpakFolders())
        for (const QString &id : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (changeOf(dir + u'/' + id + QStringLiteral("/current/active"), true) == day) ++n;
    return n;
}

QJsonObject Gather::doctor(const QDate &day) const
{
    const QString path = (m_folder.isEmpty() ? stateFolder() : m_folder) + QStringLiteral("/doctor/checkups.json");
    for (const QJsonValue &v : readJson(path).object().value(QLatin1String("checkups")).toArray()) {
        const QJsonObject c = v.toObject();
        if (!c.value(QLatin1String("monthly")).toBool()) continue;
        if (QDateTime::fromSecsSinceEpoch(qint64(c.value(QLatin1String("when")).toDouble())).date() != day) continue;
        // What was put off or fixed since isn't worth a look any more
        QSet<QString> gone;
        for (const char *k : {"later", "fixed"})
            for (const QJsonValue &id : c.value(QLatin1String(k)).toArray()) gone.insert(id.toString());
        QJsonArray titles;
        int n = 0;
        for (const QJsonValue &f : c.value(QLatin1String("findings")).toArray()) {
            const QJsonObject o = f.toObject();
            if (gone.contains(o.value(QLatin1String("id")).toString())) continue;
            ++n;
            if (titles.size() < 3) titles.append(o.value(QLatin1String("title")).toString().left(120));
        }
        return QJsonObject{{"n", n}, {"titles", titles}};
    }
    return {};
}

QJsonObject Gather::backup() const
{
    const QString status = (m_folder.isEmpty() ? stateFolder() : m_folder) + QStringLiteral("/backup-status.json");
    const QJsonObject s = readJson(status).object();
    const QString config = qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + QStringLiteral("/.config")) + QStringLiteral("/zirah/backup.json");
    const QJsonObject c = m_folder.isEmpty() ? readJson(config).object() : s.value(QLatin1String("settings")).toObject();
    QJsonArray times = s.value(QLatin1String("times")).toArray();
    const QDateTime last = QDateTime::fromString(s.value(QLatin1String("lastSuccess")).toString(), Qt::ISODateWithMs);
    if (last.isValid()) times.append(last.toSecsSinceEpoch());
    return QJsonObject{{"on", c.value(QLatin1String("ready")).toBool() && c.value(QLatin1String("enabled")).toBool(true)}, {"times", times},
                       {"missed", s.value(QLatin1String("missed")).toObject()}};
}

int Gather::versions()
{
    if (!m_folder.isEmpty()) return m_given.value(QLatin1String("versions")).toInt(-1);
    const QDBusMessage r = ask(QStringLiteral("org.zirah.Versions"), QStringLiteral("/org/zirah/Versions"), QStringLiteral("org.zirah.Versions1"), QStringLiteral("Status"), {}, 15000);
    if (r.type() != QDBusMessage::ReplyMessage) return -1;
    const QJsonObject o = QJsonDocument::fromJson(r.arguments().value(0).toString().toUtf8()).object();
    return o.value(QLatin1String("on")).toBool() ? o.value(QLatin1String("versions")).toInt() : -1;
}

void Gather::disk(qint64 *used, qint64 *total) const
{
    *used = *total = -1;
    if (!m_folder.isEmpty()) {
        *used = m_given.value(QLatin1String("used")).toInteger(-1);
        *total = m_given.value(QLatin1String("total")).toInteger(-1);
        return;
    }
    struct statvfs v;
    if (::statvfs(QFile::encodeName(QDir::homePath()).constData(), &v) != 0 || v.f_blocks == 0) return;
    *total = qint64(v.f_blocks) * qint64(v.f_frsize);
    *used = qint64(v.f_blocks - v.f_bfree) * qint64(v.f_frsize);
}

QString Gather::health() const
{
    if (!m_folder.isEmpty()) return m_given.value(QLatin1String("health")).toString();
    const QJsonObject o = readJson(QStringLiteral("/run/zirah/disk-health.json")).object();
    for (const QJsonValue &v : o.value(QLatin1String("drives")).toArray()) {
        const QJsonObject d = v.toObject();
        if (!d.value(QLatin1String("system")).toBool()) continue;
        const QString level = d.value(QLatin1String("level")).toString();
        if (level == QLatin1String("ok") || level == QLatin1String("warn") || level == QLatin1String("bad")) return level;
    }
    return {};
}

QHash<QString, Crash> Gather::crashFiles(const QString &folder, uint uid, const QDate &day)
{
    // systemd-coredump's files say whose and when: core.NAME.UID.BOOT.PID.MICROSECONDS.zst
    static const QRegularExpression rx(QStringLiteral("^core\\.(.+)\\.(\\d+)\\.[0-9a-f]{32}\\.\\d+\\.(\\d{10})\\d*(\\.[a-z0-9]+)?$"));
    const QString me = QString::number(uid);
    QHash<QString, Crash> out;
    for (const QString &name : QDir(folder).entryList({QStringLiteral("core.*.") + me + QStringLiteral(".*")}, QDir::Files | QDir::Hidden)) {
        const auto m = rx.match(name);
        if (!m.hasMatch() || m.captured(2) != me || QDateTime::fromSecsSinceEpoch(m.captured(3).toLongLong()).date() != day) continue;
        // What runs Windows apps seldom leaves one, and then the diary has it too
        char exe[4096];
        const ssize_t n = ::getxattr(QFile::encodeName(folder + u'/' + name).constData(), "user.coredump.exe", exe, sizeof exe);
        const QString program = m.captured(1);
        if (n > 0 ? QByteArrayView(exe, n).startsWith("/usr/lib/zirah/windows/") : program.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive) || program.startsWith(QLatin1String("wine"))) continue;
        ++out[program].n;
    }
    return out;
}

// Asked once a round: the first day wanted is the oldest. A short wait, for the
// report can do without it
void Gather::askDiary(const QDate &from)
{
    if (m_diary == Silent || m_diary == Late || (m_diary == Answered && m_diaryFrom <= from)) return;
    m_diary = Silent;
    m_diaryFrom = from;
    QJsonObject week, settings;
    if (!m_folder.isEmpty()) {
        week = readJson(m_folder + QStringLiteral("/diary.json")).object();
        settings = week.value(QLatin1String("settings")).toObject();
        if (week.isEmpty()) return;
    } else {
        auto said = [this](const QString &method, const QVariantList &args, QJsonObject *o) {
            const QDBusMessage r = ask(QStringLiteral("org.zirah.Diary1"), QStringLiteral("/org/zirah/Diary"), QStringLiteral("org.zirah.Diary1"), method, args, 5000);
            if (r.type() != QDBusMessage::ReplyMessage) {
                const QDBusError::ErrorType e = QDBusError(r).type();
                if (e == QDBusError::NoReply || e == QDBusError::Timeout || e == QDBusError::TimedOut) m_diary = Late;
                if (e != QDBusError::ServiceUnknown) qWarning("zirah-weekly: the locker diary didn't answer (%s)", qPrintable(r.errorMessage()));
                return false;
            }
            *o = QJsonDocument::fromJson(r.arguments().value(0).toString().toUtf8()).object();
            return !o->isEmpty();
        };
        if (!said(QStringLiteral("Settings"), {}, &settings)) return;
        if (!said(QStringLiteral("Week"), {int(from.daysTo(m_now.date())) + 1}, &week)) return;
    }
    m_diary = Answered;
    m_diaryDays = settings.value(QLatin1String("days")).toInt(30);
    // It has no switch of its own: off is when none of the four things is written down
    m_diaryOff = true;
    for (const char *k : {"files", "sites", "devices", "passwords"}) m_diaryOff &= !settings.value(QLatin1String(k)).toBool(true);
    m_leftOut.clear();
    for (const QJsonValue &v : settings.value(QLatin1String("leftOut")).toArray()) m_leftOut.insert(v.toString());
    m_fell.clear();
    static const QRegularExpression windows(QStringLiteral("^windows:[A-Za-z0-9._:@+-]{1,290}$"));
    for (const QJsonValue &v : week.value(QLatin1String("apps")).toArray()) {
        const QJsonObject a = v.toObject();
        const QString key = a.value(QLatin1String("key")).toString(), name = a.value(QLatin1String("name")).toString().simplified();
        if (!windows.match(key).hasMatch() || leftOut(key)) continue;
        for (const QJsonValue &dv : a.value(QLatin1String("days")).toArray()) {
            const QJsonObject d = dv.toObject();
            if (const int n = d.value(QLatin1String("crashes")).toInt(); n > 0)
                m_fell[QDate::fromString(d.value(QLatin1String("day")).toString(), Qt::ISODate)].insert(key, {n, name.isEmpty() ? key.mid(8) : name, a.value(QLatin1String("icon")).toString()});
        }
    }
}

QHash<QString, Crash> Gather::crashes(const QDate &day)
{
    QHash<QString, Crash> out = crashFiles(m_folder.isEmpty() ? QStringLiteral("/var/lib/systemd/coredump") : m_folder + QStringLiteral("/coredump"), ::getuid(), day);
    const QJsonObject o = m_given.value(QLatin1String("crashes")).toObject().value(day.toString(Qt::ISODate)).toObject();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) out[it.key()].n += it.value().toInt();
    askDiary(day);
    if (diaryHas(day)) out.insert(m_fell.value(day));
    return out;
}

QString Gather::boot() const
{
    if (!m_folder.isEmpty()) return m_given.value(QLatin1String("boot")).toString();
    QFile f(QStringLiteral("/proc/sys/kernel/random/boot_id"));
    return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed() : QString();
}

QDate Gather::changedOn(const QString &key)
{
    const QString sources = qEnvironmentVariable("ZIRAH_WEEKLY_SOURCES");
    if (!sources.isEmpty())
        return QDate::fromString(readJson(sources + QStringLiteral("/now.json")).object().value(QLatin1String("changed")).toObject().value(key).toString(), Qt::ISODate);
    const QString kind = key.section(u':', 0, 0), id = key.section(u':', 1);
    if (id.isEmpty() || id.contains(QLatin1String(".."))) return {};
    if (kind == QLatin1String("flatpak")) {
        if (id.contains(u'/')) return {};
        QDate latest;
        // (the link is made anew with every update)
        for (const QString &dir : flatpakFolders())
            if (const QDate d = changeOf(dir + u'/' + id + QStringLiteral("/current/active"), true); d.isValid() && (!latest.isValid() || d > latest)) latest = d;
        return latest;
    }
    if (kind == QLatin1String("windows")) {
        if (id.contains(u'/')) return {};
        return changeOf(QDir::homePath() + QStringLiteral("/.local/share/zirah/windows/apps/") + id + QStringLiteral("/app.json"));
    }
    if ((kind == QLatin1String("appimage") || kind == QLatin1String("exe")) && id.startsWith(u'/')) {
        // Zirah's own files come with Zirah: their date is the image's
        if (id.startsWith(QLatin1String("/usr/")) && !id.startsWith(QLatin1String("/usr/local/"))) return {};
        return changeOf(id);
    }
    return {};
}
}
