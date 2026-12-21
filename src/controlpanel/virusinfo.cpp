#include "virusinfo.h"
#include "../common/opener.h"
#include "../common/sysfacts.h"
#include "../language/language.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>

using namespace zirah::viruses;

namespace
{
QString number(qint64 n) { return zirah::language::number(n); }
// One plain line of someone else's file name
QString plain(QString s)
{
    for (QChar &c : s)
        if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph) c = u' ';
    return s.simplified().left(200);
}
}   // namespace

VirusInfo::VirusInfo(QObject *parent) : QObject(parent)
{
    m_sample = qEnvironmentVariableIsSet("ZIRAH_VIRUS_SAMPLE");
    connect(&m_service, &Service::changed, this, &VirusInfo::serviceChanged);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &VirusInfo::read);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &VirusInfo::read);
    read();
    m_service.refresh();
}

void VirusInfo::read()
{
    m_settings = Settings::load();
    const QString folder = QDir::homePath() + QStringLiteral("/.local/share/zirah/viruscheck");
    if (QFileInfo(folder).isDir() && !m_watcher.directories().contains(folder)) m_watcher.addPath(folder);
    if (QFileInfo::exists(Settings::path()) && !m_watcher.files().contains(Settings::path())) m_watcher.addPath(Settings::path());
    m_checks.clear();
    QList<Check> all = lastChecks();
    if (m_sample) {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const auto make = [](const char *what, const char *name, qint64 at, qint64 files, int known, int away) {
            Check c;
            c.what = QString::fromLatin1(what);
            c.name = QString::fromUtf8(name);
            c.when = at;
            c.files = files;
            c.known = known;
            c.away = away;
            return c;
        };
        all = {make("drive", "Sara’s stick", now - 1100, 1240, 1, 1), make("program", "TinyTasks-Setup.exe", now - 1700, 1, 0, 0), make("folder", "Downloads", now - 6 * 86400, 318, 0, 0)};
    }
    for (const Check &c : std::as_const(all)) {
        const int still = c.known - c.away;
        const QString files = c.what == QLatin1String("file") || c.what == QLatin1String("program") ? QString() : c.files == 1 ? tr("1 file") : tr("%1 files").arg(number(c.files));
        m_checks << QVariantMap{{"kind", c.what}, {"name", plain(c.name)}, {"when", files.isEmpty() ? when(c.when) : when(c.when) + QStringLiteral(" · ") + files},
                                {"bad", c.known > 0}, {"path", c.path},
                                {"result", still > 0 ? tr("%1 known").arg(number(still)) : c.away > 0 ? tr("%1 locked away").arg(number(c.away)) : c.through > 0 ? tr("%1 let through").arg(number(c.through)) : c.stopped ? tr("Stopped") : c.files == 0 || (c.files == 1 && c.skipped > 0) ? tr("Not looked into") : tr("None known")}};
    }
    emit changed();
}

QString VirusInfo::when(qint64 seconds, bool inside) const
{
    const QDateTime t = QDateTime::fromSecsSinceEpoch(seconds);
    const QString time = zirah::language::date(t, QLocale().timeFormat(QLocale::ShortFormat).remove(QLatin1String(":ss")));
    const QDate today = QDate::currentDate();
    if (t.date() == today) return inside ? tr("today, %1").arg(time) : tr("Today, %1").arg(time);
    if (t.date() == today.addDays(-1)) return inside ? tr("yesterday, %1").arg(time) : tr("Yesterday, %1").arg(time);
    return zirah::language::date(t, t.date().year() == today.year() ? QStringLiteral("d MMMM") : QStringLiteral("d MMMM yyyy"));
}

void VirusInfo::serviceChanged()
{
    m_away.clear();
    QVariantList rows = m_service.away();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (m_sample)
        rows = {QVariantMap{{"id", "a"}, {"name", "Invoice viewer.exe"}, {"place", "/media/alex/Sara’s stick"}, {"virus", "Win.Trojan.MadeUp-1"}, {"when", double(now - 600)}},
                QVariantMap{{"id", "b"}, {"name", "free-fonts.zip"}, {"place", QDir::homePath() + QStringLiteral("/Downloads")}, {"virus", "Win.Adware.MadeUp-7"}, {"when", double(now - 17 * 86400)}}};
    for (const QVariant &v : std::as_const(rows)) {
        const QVariantMap m = v.toMap();
        const qint64 at = m.value(QStringLiteral("when")).toLongLong();
        const int left = std::clamp(int((at + 30 * 86400 - now + 86399) / 86400), 0, 30);
        const QString place = m.value(QStringLiteral("place")).toString();
        m_away << QVariantMap{{"id", m.value(QStringLiteral("id"))}, {"name", plain(m.value(QStringLiteral("name")).toString().section(u'/', -1))},
                              {"line", tr("%1, %2").arg(plain(place == QDir::homePath() ? tr("Your files") : place.section(u'/', -1)), when(at, true)) + QStringLiteral(" · ") + plain(m.value(QStringLiteral("virus")).toString())},
                              {"leftLine", left == 1 ? tr("1 day left") : tr("%1 days left").arg(number(left))}, {"part", left / 30.0}};
    }
    // The checker came in: now its list
    if (m_listNext && m_service.info().value(QStringLiteral("engine")).toBool()) {
        m_listNext = false;
        m_service.fetch(true);
    }
    if (const QString why = m_service.addon().value(QStringLiteral("error")).toString(); m_listNext && !why.isEmpty()) {
        m_listNext = false;
        emit said(why);
    }
    emit changed();
}

bool VirusInfo::here() const { return m_sample ? qEnvironmentVariable("ZIRAH_VIRUS_SAMPLE") != QLatin1String("no") : m_service.info().value(QStringLiteral("engine")).toBool(); }
bool VirusInfo::offered() const { return m_sample || m_service.addon().value(QStringLiteral("offered")).toBool(); }
bool VirusInfo::busy() const { return m_moving || m_listNext || m_service.info().value(QStringLiteral("fetching")).toBool() || m_service.addon().value(QStringLiteral("getting")).toBool(); }

double VirusInfo::progress() const
{
    if (m_service.info().value(QStringLiteral("fetching")).toBool()) return m_service.info().value(QStringLiteral("fraction"), -1).toDouble();
    if (m_service.addon().value(QStringLiteral("getting")).toBool()) {
        const int p = m_service.addon().value(QStringLiteral("progress")).toInt();
        return p > 0 ? p / 100.0 : -1;
    }
    return -1;
}

QString VirusInfo::listLine() const
{
    const QVariantMap info = m_service.info(), list = info.value(QStringLiteral("list")).toMap();
    if (m_sample) return tr("From %1 · %2 known").arg(tr("today, %1").arg(QStringLiteral("06:12")), tr("%1 million").arg(zirah::language::digits(QLocale().toString(3.6, 'f', 1))));
    if (info.value(QStringLiteral("fetching")).toBool()) return tr("Being fetched from ClamAV’s server…");
    if (!list.value(QStringLiteral("have")).toBool()) return tr("Not here yet");
    const QString age = when(list.value(QStringLiteral("time")).toLongLong(), true);
    const qint64 known = list.value(QStringLiteral("known")).toLongLong();
    QString line = tr("From %1 · %2 known").arg(age, known >= 1'000'000 ? tr("%1 million").arg(zirah::language::digits(QLocale().toString(double(known) / 1e6, 'f', 1))) : number(known));
    if (info.value(QStringLiteral("error")) == QLatin1String("unreachable")) line += QStringLiteral(". ") + tr("A newer one couldn’t be fetched.");
    return line;
}

bool VirusInfo::listOld() const
{
    if (m_sample) return false;
    const QVariantMap info = m_service.info(), list = info.value(QStringLiteral("list")).toMap();
    return list.value(QStringLiteral("have")).toBool() && list.value(QStringLiteral("time")).toLongLong() < QDateTime::currentSecsSinceEpoch() - 8 * 86400;
}

QString VirusInfo::sizeLine() const
{
    const double disk = m_sample ? 131e6 : m_service.info().value(QStringLiteral("disk")).toDouble();
    return tr("The checker takes %1 of the disk.").arg(zirah::humanSize(qint64(disk)));
}
QString VirusInfo::firstSize() const { return zirah::humanSize(kFirstBytes); }

void VirusInfo::setPrograms(bool on)
{
    if (on == m_settings.programs || m_sample) return;
    m_settings.programs = on;
    if (!m_settings.save()) emit said(tr("That couldn’t be saved."));
    emit changed();
}

void VirusInfo::setSticks(bool on)
{
    if (on == m_settings.sticks || m_sample) return;
    m_settings.sticks = on;
    if (!m_settings.save()) emit said(tr("That couldn’t be saved."));
    emit changed();
}

void VirusInfo::refresh()
{
    read();
    m_service.refresh();
}

void VirusInfo::fetchList()
{
    if (busy() || m_sample) return;
    m_service.fetch(true, [this](const QString &answer) {
        if (answer == QLatin1String("wait")) emit said(tr("ClamAV’s server asked to wait a while. The list that’s here is used until then."));
        else if (answer == QLatin1String("failed")) emit said(tr("The list couldn’t be fetched."));
    });
}

void VirusInfo::get()
{
    if (busy() || m_sample) return;
    m_listNext = true;
    m_service.getAddon();
    emit changed();
}

void VirusInfo::remove()
{
    if (busy() || m_sample) return;
    m_service.removeAddon([this](const QString &why) { emit said(why.isEmpty() ? tr("The checker and its list are gone when the computer restarts.") : why); });
}

void VirusInfo::putBack(const QString &id)
{
    if (busy() || m_sample) return;
    m_moving = true;
    emit changed();
    m_service.putBack(id, [this](const QString &where, const QString &why) {
        m_moving = false;
        emit changed();
        emit said(!why.isEmpty() ? why : tr("“%1” is back in %2. It’s let through from now on.").arg(plain(QFileInfo(where).fileName()), plain(QFileInfo(where).path().section(u'/', -1))));
    });
}

void VirusInfo::deleteNow(const QString &id)
{
    if (busy() || m_sample) return;
    m_service.deleteNow(id, [this](const QString &why) { if (!why.isEmpty()) emit said(why); });
}

void VirusInfo::forget()
{
    if (m_sample) return;
    forgetChecks();
    read();
}

void VirusInfo::check() { zirah::launchDetached({QString::fromLatin1(kProgram)}, QStringLiteral("zirah-viruscheck")); }
void VirusInfo::how() { zirah::launchDetached({QString::fromLatin1(kProgram), QStringLiteral("--how")}, QStringLiteral("zirah-viruscheck")); }
