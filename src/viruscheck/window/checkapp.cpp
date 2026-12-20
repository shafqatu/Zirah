// SPDX-License-Identifier: GPL-3.0-or-later
#include "checkapp.h"

#include "activation.h"
#include "askopener.h"
#include "drivemounts.h"
#include "language.h"
#include "once.h"
#include "opener.h"
#include "sysfacts.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QUrl>

#include <unistd.h>

using namespace ferrix::viruses;
using ferrix::humanSize;

namespace
{
QStringList s_paths;
bool s_how = false;

QString number(qint64 n) { return ferrix::language::number(n); }

// "today, 06:12", "14 December"
QString listWords(qint64 seconds)
{
    const QDateTime when = QDateTime::fromSecsSinceEpoch(seconds);
    const QDate today = QDate::currentDate();
    const QString time = ferrix::language::date(when, QLocale().timeFormat(QLocale::ShortFormat).remove(QLatin1String(":ss")));
    if (when.date() == today) return CheckApp::tr("List of today, %1").arg(time);
    if (when.date() == today.addDays(-1)) return CheckApp::tr("List of yesterday, %1").arg(time);
    return CheckApp::tr("List of %1").arg(ferrix::language::date(when, when.date().year() == today.year() ? QStringLiteral("d MMMM") : QStringLiteral("d MMMM yyyy")));
}

// 3,628,218 → "3.6 million"
QString millions(qint64 n)
{
    return n >= 1'000'000 ? CheckApp::tr("%1 million").arg(ferrix::language::digits(QLocale().toString(double(n) / 1e6, 'f', 1))) : number(n);
}

QString whyWords(const Item &i)
{
    if (i.why == QLatin1String("locked") || i.why == QLatin1String("password")) return CheckApp::tr("Locked with a password");
    if (i.why == QLatin1String("cant")) return CheckApp::tr("Locked in a way I can’t open, even with its password");
    if (i.why == QLatin1String("big")) return CheckApp::tr("Too big to look into (%1)").arg(humanSize(i.bytes));
    if (i.why == QLatin1String("unread")) return CheckApp::tr("It isn’t yours to read, or it can’t be reached");
    if (i.why == QLatin1String("broke")) return CheckApp::tr("The checker ended at this one");
    return CheckApp::tr("Damaged: it can’t be read to the end");
}

// Without what's been locked away or deleted already
QList<Item> stillThere(const QList<Item> &items)
{
    QList<Item> left;
    for (const Item &i : items)
        if (QFileInfo::exists(i.path)) left << i;
    return left;
}

QDBusMessage udisks(const QString &object, const char *interface, const char *method)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UDisks2"), object, QString::fromLatin1(interface), QString::fromLatin1(method));
    m.setInteractiveAuthorizationAllowed(true);
    return m;
}
QVariant udisksValue(const QString &object, const char *interface, const char *name)
{
    QDBusMessage m = udisks(object, "org.freedesktop.DBus.Properties", "Get");
    m << QString::fromLatin1(interface) << QString::fromLatin1(name);
    const QDBusReply<QVariant> r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
    return r.isValid() ? r.value() : QVariant();
}
}   // namespace

void CheckApp::setStart(const QStringList &paths, bool how)
{
    s_paths = paths;
    s_how = how;
}

CheckApp *CheckApp::create(QQmlEngine *engine, QJSEngine *) { return new CheckApp(engine); }

CheckApp::CheckApp(QObject *parent) : QObject(parent)
{
    connect(&m_service, &Service::changed, this, &CheckApp::serviceChanged);
    connect(&m_checker, &Checker::changed, this, &CheckApp::follow);
    connect(&m_checker, &Checker::finished, this, &CheckApp::ended);
    connect(&m_checker, &Checker::unlocked, this, [this](const QString &path, const QString &word) {
        m_busy = false;
        m_open = stillThere(m_checker.progress().known);
        showEnd();
        emit unlocked(path, word);
    });
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"), QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("ActionInvoked"),
                this, SLOT(onAction(uint, QString)));
    m_patience.setSingleShot(true);
    m_patience.setInterval(8000);
    connect(&m_patience, &QTimer::timeout, this, [this] { if (m_stage == QLatin1String("asking")) setTrouble(QStringLiteral("service")); });

    m_first = {{"size", ferrix::humanSize(kFirstBytes)}, {"can", true}, {"getting", false}};
    if (const QString name = qEnvironmentVariable("FERRIX_VIRUS_SAMPLE"); !name.isEmpty()) {
        sample(name);
        return;
    }
    // The first of this program answers for the others (Show)
    bus.registerObject(QStringLiteral("/org/ferrix/VirusCheck"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableInvokables);
    bus.registerService(QStringLiteral("org.ferrix.VirusCheck"));
    if (s_how) {
        m_how = true;
        m_shown = true;
        return;
    }
    if (s_paths.isEmpty()) {
        findPlaces();
        m_page = QStringLiteral("pick");
        m_shown = true;
        return;
    }
    begin(s_paths);
}

bool CheckApp::Show(const QString &path, const QString &token)
{
    if (m_stage != QLatin1String("checking") && m_stage != QLatin1String("list") && m_stage != QLatin1String("getting")) return false;
    if (!path.isEmpty() && (m_paths.size() != 1 || m_paths.first() != path)) return false;
    ferrix::offerActivationToken(token);
    m_shown = true;
    emit changed();
    QTimer::singleShot(0, this, [token] { ferrix::finishActivation(token); });
    return true;
}

// ---- what's checked -----------------------------------------------------------------------------

void CheckApp::describe()
{
    const QString path = m_paths.first();
    const QFileInfo info(path);
    const QStorageInfo volume(path);
    m_drive.clear();
    m_driveObject.clear();
    // A stick or a disk that can be taken out, when that's where it is
    if (const QString device = QString::fromLocal8Bit(volume.device()); device.startsWith(QLatin1String("/dev/")) && volume.rootPath() != QLatin1String("/")) {
        QDBusMessage m = udisks(QStringLiteral("/org/freedesktop/UDisks2/Manager"), "org.freedesktop.UDisks2.Manager", "ResolveDevice");
        m << QVariantMap{{"path", device}} << QVariantMap();
        const QDBusReply<QList<QDBusObjectPath>> r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
        const QString block = r.isValid() && !r.value().isEmpty() ? r.value().first().path() : QString();
        QString drive = block.isEmpty() ? QString() : qvariant_cast<QDBusObjectPath>(udisksValue(block, "org.freedesktop.UDisks2.Block", "Drive")).path();
        if (drive == QLatin1String("/") || drive.isEmpty()) {
            // (a locked stick: its open side has no drive of its own)
            const QString back = block.isEmpty() ? QString() : qvariant_cast<QDBusObjectPath>(udisksValue(block, "org.freedesktop.UDisks2.Block", "CryptoBackingDevice")).path();
            drive = back.size() > 1 ? qvariant_cast<QDBusObjectPath>(udisksValue(back, "org.freedesktop.UDisks2.Block", "Drive")).path() : QString();
        }
        if (drive.size() > 1 && (udisksValue(drive, "org.freedesktop.UDisks2.Drive", "Removable").toBool()
                                 || udisksValue(drive, "org.freedesktop.UDisks2.Drive", "ConnectionBus").toString() == QLatin1String("usb"))) {
            m_driveObject = drive;
            m_drive = volume.name().isEmpty() ? volume.rootPath().section(u'/', -1) : volume.name();
        }
    }
    const bool whole = !m_drive.isEmpty() && QDir::cleanPath(path) == QDir::cleanPath(volume.rootPath());
    QString name = whole ? m_drive : info.fileName();
    if (name.isEmpty()) name = path;
    if (m_paths.size() > 1) name = tr("%1 files and folders").arg(number(m_paths.size()));
    else if (path == QDir::homePath()) name = tr("Your files");
    m_what = {{"kind", m_paths.size() > 1 ? "files" : whole ? "drive" : info.isDir() ? "folder" : "file"}, {"name", name}, {"path", path},
              {"removable", !m_drive.isEmpty()}, {"drive", m_drive}};
}

void CheckApp::begin(const QStringList &paths)
{
    m_paths = paths;
    m_page.clear();
    m_stage = QStringLiteral("asking");
    m_open.clear();
    m_done.clear();
    m_away = 0;
    m_listFailed = m_hadFetch = false;
    describe();
    m_progress = {{"phase", "starting"}, {"value", -1}, {"middle", tr("Getting ready…")}};
    m_patience.start();
    m_service.refresh();
    if (qEnvironmentVariableIsSet("FERRIX_VIRUS_SOCKET")) ready();       // a test's own engine
    emit changed();
}

// A network that leads nowhere may take minutes to say so: with a list here, 20 seconds without
// anything coming is enough (what still comes is for the next check)
void CheckApp::waitForList(const QStringList &paths)
{
    QTimer::singleShot(20'000, this, [this, paths] {
        if (m_stage != QLatin1String("list") || paths != m_paths) return;
        if (m_service.info().value(QStringLiteral("fraction")).toDouble() > 0) return waitForList(paths);
        m_listFailed = true;
        ready();
    });
}

// The way there: the add-on (asked for once), the list (at most a day old), then the check
void CheckApp::serviceChanged()
{
    if (m_stage != QLatin1String("asking") && m_stage != QLatin1String("getting") && m_stage != QLatin1String("list")) {
        emit changed();
        return;
    }
    if (!m_service.known()) return;
    const QVariantMap info = m_service.info(), addon = m_service.addon(), list = info.value(QStringLiteral("list")).toMap();
    const bool engine = info.value(QStringLiteral("engine")).toBool(), have = list.value(QStringLiteral("have")).toBool(), fetching = info.value(QStringLiteral("fetching")).toBool();
    if (info.isEmpty()) return;                                          // (m_patience says so)
    m_patience.stop();

    if (m_stage == QLatin1String("asking")) {
        if (engine && have) {
            // What's new, then go. With a list here already nothing waits long for it
            m_stage = QStringLiteral("list");
            m_page = QStringLiteral("checking");
            m_shown = true;
            m_progress = {{"phase", "list"}, {"value", -1}, {"middle", tr("Fetching what’s new on the list…")}};
            m_service.fetch(false, [this](const QString &answer) {
                if (m_stage != QLatin1String("list")) return;
                m_hadFetch = answer == QLatin1String("started") || answer == QLatin1String("busy");
                m_listFailed = answer == QLatin1String("failed");
                if (!m_hadFetch) ready();
                else waitForList(m_paths);
            });
            emit changed();
            return;
        }
        m_first.insert("onlyList", engine);
        m_first.insert("can", engine || addon.value(QStringLiteral("offered")).toBool());
        if (engine) m_first.insert("size", ferrix::humanSize(113'000'000));
        else if (!addon.isEmpty() && !m_first.value("can").toBool()) m_first.insert("problem", tr("The checker can’t be fetched for this Ferrix: there’s no add-on of it here."));
        m_page = QStringLiteral("first");
        m_shown = true;
        emit changed();
        return;
    }

    if (m_stage == QLatin1String("getting")) {
        const QString state = addon.value(QStringLiteral("state")).toString(), problem = addon.value(QStringLiteral("error")).toString();
        if (!engine && (!problem.isEmpty() || state == QLatin1String("restart"))) {
            m_first.insert("getting", false);
            m_first.insert("problem", state == QLatin1String("restart") ? tr("The checker is here, but it joins when the computer restarts.") : problem);
            m_stage = QStringLiteral("asking");
            emit changed();
            return;
        }
        if (engine && have && !fetching) {
            m_stage = QStringLiteral("list");
            ready();
            return;
        }
        if (engine && !fetching) {
            if (!m_hadFetch) {
                m_hadFetch = true;
                m_service.fetch(false, [this](const QString &answer) {
                    if (m_stage != QLatin1String("getting") || answer == QLatin1String("started") || answer == QLatin1String("busy") || answer == QLatin1String("fresh")) return;
                    m_first.insert("getting", false);
                    m_first.insert("onlyList", true);
                    m_first.insert("problem", tr("The list couldn’t be fetched. Try again in a minute."));
                    m_stage = QStringLiteral("asking");
                    emit changed();
                });
            } else if (!info.value(QStringLiteral("error")).toString().isEmpty()) {
                m_first.insert("getting", false);
                m_first.insert("onlyList", true);
                m_first.insert("problem", info.value(QStringLiteral("error")) == QLatin1String("stopped") ? tr("Stopped. What came down already is kept for the next time.")
                                                                                                           : tr("ClamAV’s server couldn’t be reached. Check the internet, then try again."));
                m_stage = QStringLiteral("asking");
                emit changed();
                return;
            }
        }
        const int percent = addon.value(QStringLiteral("progress")).toInt();
        const double fraction = info.value(QStringLiteral("fraction"), -1).toDouble();
        m_first.insert("steps", QVariantList{
            QVariantMap{{"title", tr("The checker")}, {"state", engine ? "done" : "now"}, {"value", engine ? 1.0 : percent > 0 ? percent / 100.0 : -1.0},
                        {"text", engine ? tr("Here") : state == QLatin1String("waiting") || state == QLatin1String("ready") ? tr("Joining this computer…") : tr("5 MB")}},
            QVariantMap{{"title", tr("The list of known viruses")}, {"state", engine ? "now" : "next"}, {"value", engine ? (fraction >= 0 ? fraction : -1.0) : 0.0},
                        {"text", engine && fraction >= 0 ? tr("%1 of %2").arg(humanSize(qint64(fraction * 113e6)), humanSize(113'000'000)) : tr("113 MB, from ClamAV’s server")}}});
        emit changed();
        return;
    }

    // "list": the day's update is coming in
    if (m_hadFetch && !fetching) {
        m_listFailed = !info.value(QStringLiteral("error")).toString().isEmpty();
        ready();
    }
}

void CheckApp::get()
{
    m_first.insert("getting", true);
    m_first.remove("problem");
    m_hadFetch = false;
    m_stage = QStringLiteral("getting");
    m_first.insert("steps", QVariantList{QVariantMap{{"title", tr("The checker")}, {"state", "now"}, {"value", -1.0}, {"text", tr("5 MB")}},
                                         QVariantMap{{"title", tr("The list of known viruses")}, {"state", "next"}, {"value", 0.0}, {"text", tr("113 MB, from ClamAV’s server")}}});
    emit changed();
    if (m_service.info().value(QStringLiteral("engine")).toBool()) serviceChanged();
    else m_service.getAddon();
}

void CheckApp::stopGetting()
{
    if (m_service.info().value(QStringLiteral("fetching")).toBool()) {
        m_service.stopFetch();
        return;
    }
    close();
}

void CheckApp::ready()
{
    if (m_stage == QLatin1String("checking")) return;
    checkNow();
}

void CheckApp::checkNow()
{
    m_stage = QStringLiteral("checking");
    m_page = QStringLiteral("checking");
    m_shown = true;
    m_started = QDateTime::currentSecsSinceEpoch();
    m_progress = {{"phase", "counting"}, {"value", -1}, {"middle", tr("Counting the files…")}};
    emit changed();
    m_checker.start(m_paths);
}

void CheckApp::follow()
{
    if (m_stage != QLatin1String("checking")) return;
    const Progress p = m_checker.progress();
    QVariantMap m{{"phase", p.phase}};
    int locked = 0;
    for (const Item &i : p.skipped) locked += i.why == QLatin1String("locked");
    m.insert("known", number(p.known.size()));
    m.insert("anyKnown", !p.known.isEmpty());
    m.insert("locked", number(locked));
    if (p.phase == QLatin1String("counting")) {
        m.insert("middle", tr("Counting the files…"));
        m.insert("value", -1);
        if (p.files > 0) m.insert("files", tr("%1 files so far").arg(number(p.files)));
    } else if (p.phase == QLatin1String("starting")) {
        m.insert("middle", tr("Reading the list of known viruses…"));
        m.insert("value", p.loading > 0 ? p.loading : -1);
        m.insert("files", p.files == 1 ? tr("1 file") : tr("%1 files").arg(number(p.files)));
        m.insert("sizes", humanSize(p.bytes));
    } else {
        m.insert("middle", tr("Compared with %1 known viruses").arg(millions(p.signatures)));
        m.insert("value", p.bytes > 0 ? double(p.bytesDone) / double(p.bytes) : 0.0);
        m.insert("sizes", tr("%1 of %2").arg(humanSize(p.bytesDone), humanSize(p.bytes)));
        m.insert("files", p.files == 1 ? tr("1 file") : tr("%1 of %2 files").arg(number(p.filesDone), number(p.files)));
        if (p.left >= 0)
            m.insert("left", p.left < 45 ? tr("Less than a minute left") : p.left < 90 ? tr("1 minute left") : p.left < 5400 ? tr("%1 minutes left").arg(number((p.left + 30) / 60))
                                                                                                                              : tr("%1 hours left").arg(number((p.left + 1800) / 3600)));
        if (!p.now.isEmpty()) {
            const QFileInfo i(p.now);
            m.insert("now", i.fileName());
            Item at;
            at.path = p.now;
            m.insert("nowText", p.inside > 1 ? tr("Looking at what’s inside, file by file") : placeOf(at));
        }
    }
    m_listTime = p.listed;
    m_progress = m;
    emit changed();
}

// "Sara's stick › From work"
QString CheckApp::placeOf(const Item &i) const
{
    const QString folder = i.folder(), home = QDir::homePath();
    if (!m_drive.isEmpty()) {
        const QString root = QStorageInfo(folder).rootPath();
        const QString rest = folder.mid(root.size());
        return rest.isEmpty() || rest == QLatin1String("/") ? m_drive : m_drive + QStringLiteral(" › ") + rest.split(u'/', Qt::SkipEmptyParts).join(QStringLiteral(" › "));
    }
    if (folder == home) return tr("Your files");
    if (folder.startsWith(home + u'/')) return folder.mid(home.size() + 1).split(u'/', Qt::SkipEmptyParts).join(QStringLiteral(" › "));
    return folder.split(u'/', Qt::SkipEmptyParts).join(QStringLiteral(" › "));
}

void CheckApp::setTrouble(const QString &why)
{
    m_stage = QStringLiteral("done");
    m_page = QStringLiteral("trouble");
    m_shown = true;
    QString title = tr("The check didn’t work"), text, move = QStringLiteral("sad");
    if (why == QLatin1String("memory")) {
        move = QStringLiteral("waiting");
        title = tr("There isn’t enough memory right now");
        text = tr("A check needs about 1 GB until it’s done. Close something large, like a browser with many pages, then try again.");
    } else if (why == QLatin1String("busy")) {
        move = QStringLiteral("waiting");
        title = tr("Two checks are under way already");
        text = tr("Each needs about 1 GB of memory. Try again when one is done.");
    } else if (why == QLatin1String("list")) {
        text = tr("The list of known viruses can’t be read. Fetch it again in Security Center › Viruses, then try again.");
    } else if (why == QLatin1String("service")) {
        text = tr("Ferrix’s virus service didn’t answer. Restart the computer, then try again.");
    } else {
        text = tr("The checker ended before it could look at your files. Nothing was changed.");
    }
    m_trouble = {{"title", title}, {"text", text}, {"move", move}};
    emit changed();
}

void CheckApp::ended()
{
    const Progress p = m_checker.progress();
    if (p.phase == QLatin1String("failed")) {
        setTrouble(p.error);
        return;
    }
    m_stage = QStringLiteral("done");
    m_open = p.known;
    const bool hidden = !m_shown;
    showEnd();
    if (p.filesDone > 0) {
        Check c;
        c.what = m_what.value("kind").toString() == QLatin1String("files") ? QStringLiteral("folder") : m_what.value("kind").toString();
        c.name = m_what.value("name").toString();
        c.path = m_paths.first();
        c.when = m_started;
        c.files = p.filesDone;
        c.bytes = p.bytesDone;
        c.seconds = p.seconds;
        c.known = int(p.known.size());
        c.skipped = int(std::min<qint64>(p.skippedCount, 10'000'000));
        c.through = int(p.letThrough);
        c.stopped = p.phase == QLatin1String("stopped");
        remember(c);
    }
    if (!p.known.isEmpty() && hidden) m_shown = true;                   // this one can't wait in a list of notices
    if (hidden && p.phase == QLatin1String("done"))
        note(m_open.isEmpty() ? (p.letThrough > 0 ? tr("No other known virus found") : tr("No known virus found")) : m_found.value("title").toString(), p.filesDone == 1 ? tr("%1: one file checked.").arg(m_what.value("name").toString()) : tr("%1: %2 files checked.").arg(m_what.value("name").toString(), number(p.filesDone)),
             {QStringLiteral("show"), tr("Show")});
    emit changed();
}

void CheckApp::showEnd()
{
    const Progress p = m_checker.progress();
    const bool stopped = p.phase == QLatin1String("stopped"), single = m_what.value("kind") == QLatin1String("file");
    QString when = m_listTime > 0 ? listWords(m_listTime) : QString();
    if (m_listFailed) when += (when.isEmpty() ? QString() : QStringLiteral(". ")) + tr("A newer one couldn’t be fetched.");

    m_skipped.clear();
    for (const Item &i : p.skipped)
        m_skipped << QVariantMap{{"name", i.name()}, {"path", i.path}, {"why", whyWords(i)}, {"can", i.why == QLatin1String("locked") || i.why == QLatin1String("password")}};

    if (!m_open.isEmpty()) {
        QVariantList files;
        for (const Item &i : std::as_const(m_open)) {
            const Threat t = threat(i.virus);
            files << QVariantMap{{"name", i.name()}, {"place", placeOf(i)}, {"virus", i.virus}, {"system", t.system}, {"does", t.does}, {"test", t.test}, {"path", i.path}};
        }
        const bool one = m_open.size() == 1;
        // what nobody could look into isn't "no known virus": it's said on its own
        const qint64 others = p.filesDone - p.known.size() - p.skippedCount - p.letThrough;
        QString rest = others == 1 ? tr("No known virus in the other file.") : others > 1 ? tr("No known virus in the other %1 files.").arg(number(others)) : p.skippedCount > 0 ? QString() : when;
        if (p.skippedCount > 0)
            rest += (rest.isEmpty() ? QString() : QStringLiteral(" ")) + (p.skippedCount == 1 ? tr("One file I couldn’t look into") : tr("%1 files I couldn’t look into").arg(number(p.skippedCount))) + u'.';
        QVariantMap f{{"files", files}, {"title", one ? tr("One file is a known virus") : tr("%1 files are known viruses").arg(number(m_open.size()))},
                      {"note", stopped ? tr("Stopped after %1 files.").arg(number(p.filesDone)) : rest}, {"problem", m_found.value("problem")}};
        if (!m_drive.isEmpty()) {
            f.insert("deleteText", tr("Gone from the stick for good"));
            f.insert("leaveText", one ? tr("It stays on the stick, and can still do harm") : tr("They stay on the stick, and can still do harm"));
            f.insert("tell", tr("Tell whoever gave you the stick"));
            f.insert("tellText", tr("The stick may have been in other computers. They need a check too."));
        } else {
            f.insert("deleteText", tr("Gone from this computer for good"));
            f.insert("leaveText", one ? tr("It stays where it is, and can still do harm") : tr("They stay where they are, and can still do harm"));
            const ferrix::once::Origin from = ferrix::once::originOf(m_open.first().path);
            if (one && !from.mailFrom.isEmpty()) {
                f.insert("tell", tr("“%1” should know").arg(from.mailFrom));
                f.insert("tellText", tr("It came by mail from them. Their computer may need a check too."));
            } else if (one && !from.site().isEmpty()) {
                f.insert("tell", tr("It came from %1").arg(from.site()));
                f.insert("tellText", tr("Don’t fetch anything else there. Get the program from the people who make it."));
                f.insert("tellIcon", "globe");
            }
        }
        m_found = f;
        m_page = QStringLiteral("found");
        emit changed();
        return;
    }

    QVariantMap r{{"note", when}, {"problem", m_listFailed && m_listTime < QDateTime::currentSecsSinceEpoch() - 8 * 86400}};
    if (!m_done.isEmpty()) {
        const bool lock = m_done == QLatin1String("lock");
        const bool one = m_away == 1;
        r.insert("title", lock ? (one ? tr("It’s locked away") : tr("They’re locked away")) : (one ? tr("It’s gone") : tr("They’re gone")));
        r.insert("text", lock ? tr("Nobody can open what’s locked away, and after 30 days it’s deleted. Until then you’ll find it in Security Center.")
                              : tr("What you deleted can’t come back."));
        r.insert("away", lock);
        r.insert("move", "happy");
    } else if (stopped) {
        r.insert("title", tr("Stopped before the end"));
        r.insert("text", p.filesDone > 0 ? tr("No known virus in the files I looked into. The others weren’t checked.") : tr("Nothing was checked."));
        r.insert("again", true);
    } else if (p.files == 0) {
        r.insert("title", tr("There’s nothing to check"));
        r.insert("text", tr("No files are in it."));
    } else if (single && p.skippedCount > 0) {
        r.insert("title", tr("I couldn’t look into it"));
        r.insert("text", tr("So I can’t say whether there’s a known virus in it."));
        r.insert("move", "thinking");
    } else {
        r.insert("title", p.letThrough > 0 ? tr("No other known virus found") : tr("No known virus found"));
        r.insert("text", tr("Good news, but not a promise. A brand-new virus isn’t on any list yet."));
    }
    if (p.letThrough > 0) r.insert("note", tr("On the list, but let through because you put it back: %1.").arg(number(p.letThrough)) + u' ' + when);
    if (p.filesDone > 0 && p.signatures > 0) r.insert("middle", tr("Compared with %1 known viruses").arg(millions(p.signatures)));
    if (p.filesDone > 0)
        r.insert("numbers", QVariantList{QVariantMap{{"n", number(p.filesDone)}, {"t", p.filesDone == 1 ? tr("file") : tr("files")}}, QVariantMap{{"n", humanSize(p.bytesDone)}, {"t", tr("looked into")}},
                                         QVariantMap{{"n", lasted(p.seconds)}, {"t", tr("it took")}}});
    r.insert("skippedTitle", p.skippedCount == 1 ? tr("One file I couldn’t look into") : tr("%1 files I couldn’t look into").arg(number(p.skippedCount)));
    if (QFileInfo::exists(QString::fromLatin1(ferrix::once::kProgram)) && p.files > 0 && (!single || (ferrix::once::canOpen(m_paths.first()) && QFileInfo::exists(m_paths.first())))) {
        r.insert("onceTitle", single ? tr("Still not sure about it?") : tr("Still not sure about one of them?"));
        r.insert("onceButton", single ? tr("Open just this once") : tr("Choose a file…"));
    }
    if (!m_driveObject.isEmpty()) r.insert("eject", tr("Eject the stick"));
    if (m_result.contains("ejected")) r.remove("eject");
    m_result = r;
    m_page = QStringLiteral("none");
    emit changed();
}

// ---- the buttons ------------------------------------------------------------------------------------

void CheckApp::stop()
{
    if (m_sample) return;
    if (m_checker.running()) m_checker.stop();
    else QCoreApplication::quit();
}

void CheckApp::hide()
{
    if (m_sample) return;
    m_shown = false;
    emit changed();
    note(tr("Checking %1").arg(m_what.value("name").toString()), tr("Go on working. I’ll say when it’s done."), {QStringLiteral("show"), tr("Show"), QStringLiteral("stop"), tr("Stop")});
}

void CheckApp::close()
{
    if (m_how && !m_page.isEmpty()) {
        closeHow();
        return;
    }
    if (m_stage == QLatin1String("checking") && m_checker.running()) {
        hide();
        return;
    }
    if (m_stage == QLatin1String("list") || m_stage == QLatin1String("getting")) {
        hide();
        return;
    }
    if (m_busy) return;                                                 // a file is on its way into the safe
    QCoreApplication::quit();
}

void CheckApp::again()
{
    if (m_sample) return;
    m_result.clear();
    begin(m_paths);
}

void CheckApp::decide(const QString &choice)
{
    if (m_busy || m_sample) return;
    if (choice == QLatin1String("leave")) {
        QCoreApplication::quit();
        return;
    }
    m_busy = true;
    m_found.remove("problem");
    emit changed();
    const QList<Item> items = m_open;
    const bool lock = choice == QLatin1String("lock");
    const auto done = [this, items, lock, choice](int n, const QString &why) {
        m_busy = false;
        m_away += n;
        if (n > 0) m_done = m_done.isEmpty() || lock ? choice : m_done;
        // Whatever is still there is still to decide
        m_open = stillThere(items);
        if (lock && n > 0)
            for (Check c : lastChecks())
                if (c.when == m_started) {
                    c.away += n;
                    remember(c);
                    break;
                }
        if (!why.isEmpty()) m_found.insert("problem", why);
        showEnd();
    };
    if (lock) m_service.lockAway(items, done);
    else m_service.deleteFiles(items, done);
}

void CheckApp::unlock(const QString &path, const QString &password)
{
    if (m_busy || m_sample) return;
    m_busy = true;
    emit changed();
    m_checker.unlock(path, password);
}

void CheckApp::openOnce()
{
    if (m_sample) return;
    const auto open = [](const QString &path) { ferrix::launchDetached({QString::fromLatin1(ferrix::once::kProgram), QStringLiteral("open"), path}, QStringLiteral("once")); };
    if (m_what.value("kind") == QLatin1String("file")) {
        open(m_paths.first());
        return;
    }
    const QString path = m_paths.first();
    choose(tr("Which one should open just this once?"), QFileInfo(path).isDir() ? path : QFileInfo(path).path(), false, open);
}

void CheckApp::showInFiles()
{
    if (m_sample || m_open.isEmpty()) return;
    if (const QString why = ferrix::askOpener({QStringLiteral("folder"), m_open.first().folder(), m_open.first().path}); !why.isEmpty()) {
        m_found.insert("problem", why);
        emit changed();
    }
}

void CheckApp::openSettings()
{
    if (!m_sample) ferrix::launchDetached({QStringLiteral("/usr/bin/ferrix-control-panel"), QStringLiteral("--page"), QStringLiteral("security/viruses/away")}, QStringLiteral("control-panel"));
}

void CheckApp::showHow()
{
    m_how = true;
    emit changed();
}

void CheckApp::closeHow()
{
    if (m_page.isEmpty()) {
        QCoreApplication::quit();
        return;
    }
    m_how = false;
    emit changed();
}

// As Files does it: every part of it closed, then its power off
void CheckApp::eject()
{
    if (m_busy || m_driveObject.isEmpty() || m_sample) return;
    m_busy = true;
    emit changed();
    struct Out
    {
        QString words;
        bool ok = false;
    };
    auto out = std::make_shared<Out>();
    const QString drive = m_driveObject, name = m_drive;
    QThread *thread = QThread::create([drive, name, out] {
        QDBusConnection bus = QDBusConnection::systemBus();
        QDBusMessage all = udisks(QStringLiteral("/org/freedesktop/UDisks2/Manager"), "org.freedesktop.UDisks2.Manager", "GetBlockDevices");
        all << QVariantMap();
        const QDBusReply<QList<QDBusObjectPath>> blocks = bus.call(all, QDBus::Block, 10000);
        const auto driveOf = [](const QString &b) { return qvariant_cast<QDBusObjectPath>(udisksValue(b, "org.freedesktop.UDisks2.Block", "Drive")).path(); };
        QStringList locks;
        for (const QDBusObjectPath &b : blocks.value()) {
            const QString back = qvariant_cast<QDBusObjectPath>(udisksValue(b.path(), "org.freedesktop.UDisks2.Block", "CryptoBackingDevice")).path();
            const bool behind = back.size() > 1 && driveOf(back) == drive;
            if (driveOf(b.path()) != drive && !behind) continue;
            if (behind) locks << back;
            QDBusMessage m = udisks(b.path(), "org.freedesktop.UDisks2.Filesystem", "Unmount");
            m << QVariantMap();
            const QDBusMessage r = bus.call(m, QDBus::Block, 120000);
            if (r.type() == QDBusMessage::ErrorMessage && r.errorName().endsWith(QLatin1String("DeviceBusy"))) {
                out->words = CheckApp::tr("An app is still using “%1”. Close it, then try again.").arg(name);
                return;
            }
        }
        for (const QString &b : std::as_const(locks)) {
            QDBusMessage m = udisks(b, "org.freedesktop.UDisks2.Encrypted", "Lock");
            m << QVariantMap();
            bus.call(m, QDBus::Block, 30000);
        }
        QDBusMessage off = udisks(drive, "org.freedesktop.UDisks2.Drive", "PowerOff");
        off << QVariantMap();
        bus.call(off, QDBus::Block, 60000);
        out->ok = true;
        out->words = CheckApp::tr("You can take out “%1” now.").arg(name);
    });
    connect(thread, &QThread::finished, this, [this, thread, out] {
        thread->deleteLater();
        m_busy = false;
        m_result.insert("note", out->words);
        m_result.insert("problem", !out->ok);
        if (out->ok) {
            m_result.remove("eject");
            m_result.remove("onceTitle");
            m_result.insert("ejected", true);
            for (QVariant &v : m_skipped) {
                QVariantMap row = v.toMap();
                row.insert("can", false);
                v = row;
            }
        }
        emit changed();
    });
    thread->start();
}

// ---- picking something ------------------------------------------------------------------------------

void CheckApp::findPlaces()
{
    m_places.clear();
    for (const QStorageInfo &v : ferrix::drivesBelow({QStringLiteral("/media"), QStringLiteral("/run/media")}))
        m_places << QVariantMap{{"key", v.rootPath()}, {"icon", "usb"}, {"name", v.name().isEmpty() ? v.rootPath().section(u'/', -1) : v.name()}, {"text", tr("%1 on it").arg(humanSize(v.bytesTotal() - v.bytesFree()))}};
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (QFileInfo(downloads).isDir()) m_places << QVariantMap{{"key", downloads}, {"icon", "down"}, {"name", tr("Downloads")}, {"text", tr("Everything that came from websites")}};
    m_places << QVariantMap{{"key", "file"}, {"icon", "doc"}, {"name", tr("A file…")}, {"text", tr("A program, a document or an archive")}}
             << QVariantMap{{"key", "folder"}, {"icon", "folder"}, {"name", tr("A folder…")}, {"text", tr("With everything in it")}};
}

void CheckApp::pick(const QString &key)
{
    if (m_sample) return;
    const QString home = QDir::homePath();
    if (key == QLatin1String("file")) choose(tr("Which file should I check?"), home, false, [this](const QString &p) { begin({p}); });
    else if (key == QLatin1String("folder")) choose(tr("Which folder should I check?"), home, true, [this](const QString &p) { begin({p}); });
    else begin({key});
}

// The desktop's own file window (src/portal)
void CheckApp::choose(const QString &title, const QString &folder, bool folders, const std::function<void(const QString &)> &then)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString token = QStringLiteral("ferrixviruscheck%1").arg(QRandomGenerator::global()->bounded(1000000));
    const QString sender = bus.baseService().mid(1).replace(u'.', u'_');
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token),
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"), this, SLOT(onPortal(uint, QVariantMap)));
    m_chosen = then;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"), QStringLiteral("org.freedesktop.portal.FileChooser"), QStringLiteral("OpenFile"));
    QVariantMap options{{"handle_token", token}, {"modal", true}, {"directory", folders}};
    if (!folder.isEmpty()) options.insert("current_folder", QFile::encodeName(folder) + '\0');
    m << QString() << title << options;
    bus.asyncCall(m);
}

void CheckApp::onPortal(uint response, const QVariantMap &results)
{
    const auto then = std::exchange(m_chosen, {});
    const QString path = QUrl(results.value(QStringLiteral("uris")).toStringList().value(0)).toLocalFile();
    if (response == 0 && !path.isEmpty() && then) then(path);
}

// ---- notices ------------------------------------------------------------------------------------------

void CheckApp::note(const QString &title, const QString &body, const QVariantList &actions)
{
    QStringList keys;
    for (const QVariant &v : actions) keys << v.toString();
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"), QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    m << tr("Check for viruses") << m_note << QStringLiteral("org.ferrix.VirusCheck") << title << body.toHtmlEscaped() << keys
      << QVariantMap{{"desktop-entry", "org.ferrix.VirusCheck"}} << -1;
    const QDBusReply<uint> r = QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
    if (r.isValid()) m_note = r.value();
}

void CheckApp::onAction(uint id, const QString &key)
{
    if (id == 0 || id != m_note) return;
    if (key == QLatin1String("stop")) {
        stop();
        return;
    }
    m_shown = true;
    emit changed();
}

// ---- pictures of the pages (tests) --------------------------------------------------------------------------

void CheckApp::sample(const QString &name)
{
    m_sample = true;
    m_shown = true;
    m_page = name;
    m_what = {{"kind", "drive"}, {"name", "Sara’s stick"}, {"removable", true}};
    m_drive = QStringLiteral("Sara’s stick");
    const QString list = tr("List of today, %1").arg(QStringLiteral("06:12"));
    if (name == QLatin1String("get")) {
        m_page = QStringLiteral("first");
        m_first.insert("getting", true);
        m_first.insert("steps", QVariantList{QVariantMap{{"title", tr("The checker")}, {"state", "done"}, {"value", 1.0}, {"text", tr("Here")}},
                                             QVariantMap{{"title", tr("The list of known viruses")}, {"state", "now"}, {"value", 0.42}, {"text", tr("%1 of %2").arg("47 MB", "113 MB")}}});
    } else if (name == QLatin1String("checking")) {
        m_progress = {{"phase", "checking"}, {"left", tr("1 minute left")}, {"middle", tr("Compared with %1 known viruses").arg(millions(3'628'218))}, {"value", 0.67}, {"sizes", tr("%1 of %2").arg("3.1 GB", "4.6 GB")},
                      {"files", tr("%1 of %2 files").arg(number(812), number(1240))}, {"now", "Photos 2026.zip"}, {"nowText", tr("Looking at what’s inside, file by file")}, {"known", "0"}, {"locked", number(2)}};
    } else if (name == QLatin1String("none")) {
        m_result = {{"title", tr("No known virus found")}, {"text", tr("Good news, but not a promise. A brand-new virus isn’t on any list yet.")}, {"note", list}, {"eject", tr("Eject the stick")},
                    {"numbers", QVariantList{QVariantMap{{"n", number(1240)}, {"t", tr("files")}}, QVariantMap{{"n", "4.6 GB"}, {"t", tr("looked into")}}, QVariantMap{{"n", lasted(180)}, {"t", tr("it took")}}}},
                    {"skippedTitle", tr("%1 files I couldn’t look into").arg(number(3))}, {"onceTitle", tr("Still not sure about one of them?")}, {"onceButton", tr("Choose a file…")}};
        m_skipped = {QVariantMap{{"name", "Taxes 2025.zip"}, {"why", tr("Locked with a password")}, {"can", true}, {"path", "/a"}}, QVariantMap{{"name", "Old phone.7z"}, {"why", tr("Locked with a password")}, {"can", true}, {"path", "/b"}},
                     QVariantMap{{"name", "Scan 0034.pdf"}, {"why", tr("Damaged: it can’t be read to the end")}, {"can", false}, {"path", "/c"}}};
    } else if (name == QLatin1String("found") || name == QLatin1String("several")) {
        m_page = QStringLiteral("found");
        const auto file = [](const QString &n, const QString &place, const QString &virus) {
            const Threat t = threat(virus);
            return QVariantMap{{"name", n}, {"place", place}, {"virus", virus}, {"system", t.system}, {"does", t.does}, {"test", t.test}};
        };
        QVariantList files{file("Invoice viewer.exe", "Sara’s stick › From work", "Win.Trojan.MadeUp-1")};
        if (name == QLatin1String("several"))
            files << file("free-fonts.zip", "Sara’s stick", "Win.Adware.MadeUp-7") << file("Holiday photos.scr", "Sara’s stick › Pictures › 2026", "Win.Worm.MadeUp-3") << file("notes.docm", "Sara’s stick › From work", "Doc.Downloader.MadeUp-2");
        const bool one = files.size() == 1;
        m_found = {{"files", files}, {"title", one ? tr("One file is a known virus") : tr("%1 files are known viruses").arg(number(files.size()))}, {"note", tr("No known virus in the other %1 files.").arg(number(1240 - files.size()))},
                   {"deleteText", tr("Gone from the stick for good")}, {"leaveText", one ? tr("It stays on the stick, and can still do harm") : tr("They stay on the stick, and can still do harm")},
                   {"tell", tr("Tell whoever gave you the stick")}, {"tellText", tr("The stick may have been in other computers. They need a check too.")}};
    } else if (name == QLatin1String("memory")) {
        setTrouble(QStringLiteral("memory"));
    } else if (name == QLatin1String("how")) {
        m_page.clear();
        m_how = true;
    } else if (name == QLatin1String("pick")) {
        m_places = {QVariantMap{{"key", "/media/x"}, {"icon", "usb"}, {"name", "Sara’s stick"}, {"text", tr("%1 on it").arg("4.6 GB")}}, QVariantMap{{"key", "/d"}, {"icon", "down"}, {"name", tr("Downloads")}, {"text", tr("Everything that came from websites")}},
                    QVariantMap{{"key", "file"}, {"icon", "doc"}, {"name", tr("A file…")}, {"text", tr("A program, a document or an archive")}}, QVariantMap{{"key", "folder"}, {"icon", "folder"}, {"name", tr("A folder…")}, {"text", tr("With everything in it")}}};
    }
}
