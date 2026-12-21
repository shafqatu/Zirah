// zirah-diary: the locker diary and its ways back, for one person
// (CONTRACT.md, "The command"). Control Panel, the dock and the professor's
// report run it; so does a timer, each night and at sign-in.
#include "../../common/travelsweep.h"
#include "../core/book.h"
#include "lockers.h"
#include "sample.h"

#ifdef ZIRAH_LANGUAGE
#include "language.h"
#endif

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QProcess>
#include <QSaveFile>
#include <QStorageInfo>
#include <QThread>
#include <QWaitCondition>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace diary;

namespace
{
enum { Done = 0, Failed = 1, Wrong = 2, NoSuchWay = 3, Unfinished = 4 };
const QString kSelf = QStringLiteral("/usr/bin/zirah-diary");

QString tr(const char *s) { return QCoreApplication::translate("diary::Tool", s); }
QByteArray compact(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

void say(const QJsonObject &o)
{
    const QByteArray line = compact(o) + '\n';
    std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
    std::fflush(stdout);
}

int wrong(const QString &why, int code = Failed)
{
    say({{"error", why}});
    return code;
}

// ---- The service ------------------------------------------------------------------

bool ask(const QString &method, const QVariantList &args, QString *out, int ms = 8000, QString *why = nullptr)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Diary1"), QStringLiteral("/org/zirah/Diary"), QStringLiteral("org.zirah.Diary1"), method);
    m.setArguments(args);
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, ms);
    if (r.type() != QDBusMessage::ReplyMessage) {
        if (why) *why = r.errorMessage();
        return false;
    }
    if (out) *out = r.arguments().value(0).toString();
    return true;
}

QJsonObject askJson(const QString &method, const QVariantList &args)
{
    QString out;
    ask(method, args, &out);
    return QJsonDocument::fromJson(out.toUtf8()).object();
}

bool report(const QJsonObject &o) { return ask(QStringLiteral("Report"), {QString::fromUtf8(compact(o))}, nullptr, 3000); }

// ---- The work on one locker -----------------------------------------------------------
// Here for a Windows or Store app; for a box in a copy of this program inside
// the box's user IDs ("inside"), which has no session and asks for what needs one.

struct Work
{
    QString what, key, way, why;
    bool skip = false, check = true;
    int days = 7;
    QStringList drop;
    QJsonObject box;
    QJsonObject toJson() const
    {
        return {{"what", what}, {"key", key}, {"way", way}, {"why", why}, {"skip", skip}, {"check", check}, {"days", days}, {"drop", QJsonArray::fromStringList(drop)}, {"box", box}};
    }
    static Work fromJson(const QJsonObject &o)
    {
        Work w;
        w.what = o.value(QLatin1String("what")).toString();
        w.key = o.value(QLatin1String("key")).toString();
        w.way = o.value(QLatin1String("way")).toString();
        w.why = o.value(QLatin1String("why")).toString();
        w.skip = o.value(QLatin1String("skip")).toBool();
        w.check = o.value(QLatin1String("check")).toBool();
        w.days = o.value(QLatin1String("days")).toInt();
        for (const QJsonValue &v : o.value(QLatin1String("drop")).toArray()) w.drop << v.toString();
        w.box = o.value(QLatin1String("box")).toObject();
        return w;
    }
};

using Tell = std::function<void(const QJsonObject &)>;

QJsonObject wayJson(const Way &w, const QString &appId)
{
    QJsonObject o{{"id", w.id}, {"at", w.at}, {"day", w.day}, {"why", w.why}, {"version", w.version}, {"before", w.before}, {"bytes", w.bytes}, {"changed", w.changed}};
    // Each app of a box has its own version in the box's way
    const QJsonObject versions = w.state.value(QLatin1String("versions")).toObject();
    if (versions.contains(appId)) o.insert(QLatin1String("version"), versions.value(appId));
    if (const QJsonObject before = w.state.value(QLatin1String("before")).toObject(); before.contains(appId)) o.insert(QLatin1String("before"), before.value(appId));
    return o;
}

// It's newer than the last way back: that one is from just before an update.
// "after" is when it was last seen as the old one.
QJsonObject noticeUpdates(Ways &ways, const Key &key, const QJsonObject &now)
{
    QJsonObject updated;
    const QList<Way> all = ways.list();
    if (!all.isEmpty()) {
        Way last = all.last();
        const QString was = last.version, is = now.value(QLatin1String("version")).toString();
        // (a store app's by its exact build: its maker may not say a version, or build the same one again)
        const QString buildWas = last.state.value(QLatin1String("commit")).toString(), buildIs = now.value(QLatin1String("commit")).toString();
        const bool newer = buildWas.isEmpty() || buildIs.isEmpty() ? !was.isEmpty() && !is.isEmpty() && was != is : buildWas != buildIs;
        if (last.why == QLatin1String("day") && newer) {
            last.why = QStringLiteral("update");
            last.before = is;
            ways.say(last);
            updated = {{"from", was == is ? QString() : was}, {"to", was == is ? QString() : is}};
        }
        // In a box, each app by itself
        const QJsonObject vWas = last.state.value(QLatin1String("versions")).toObject(), vIs = now.value(QLatin1String("versions")).toObject();
        QJsonObject before = last.state.value(QLatin1String("before")).toObject();
        QJsonArray apps;
        for (auto it = vWas.begin(); it != vWas.end(); ++it)
            if (vIs.contains(it.key()) && vIs.value(it.key()) != it.value() && !before.contains(it.key())) {
                before.insert(it.key(), vIs.value(it.key()));
                apps.append(QJsonObject{{"key", QStringLiteral("box:") + key.box + u':' + it.key()}, {"from", it.value()}, {"to", vIs.value(it.key())}});
            }
        if (!apps.isEmpty() && last.why != QLatin1String("undo")) {
            last.why = QStringLiteral("update");
            last.state.insert(QLatin1String("before"), before);
            ways.say(last);
            updated.insert(QLatin1String("apps"), apps);
        }
        if (!updated.isEmpty()) updated.insert(QLatin1String("after"), last.at);
    }
    return updated;
}

int work(const Work &w, const Ask &asking, const std::atomic<bool> *stop, const Tell &tell)
{
    const Key key = parseKey(w.key);
    Ways ways(waysRoot(), key.fileName());
    // What only looks doesn't wait for a copy being made
    const bool looks = w.what == QLatin1String("ways");
    const bool got = ways.lock(looks ? 0 : w.what == QLatin1String("settle") ? 5000 : 30 * 60 * 1000);
    if (!got && !looks) {
        tell({{"error", tr("Something else is being done with this locker.")}});
        return Failed;
    }
    std::unique_ptr<Locker> locker = openLocker(key, &ways, w.box, asking);
    if (w.what == QLatin1String("drop")) {   // (also for an app that's gone)
        const QStringList left = ways.forget(w.drop);
        ways.countRoom();
        if (!left.isEmpty()) {
            tell({{"error", tr("Some ways back couldn’t be removed.")}, {"left", QJsonArray::fromStringList(left)}});
            return Failed;
        }
        tell({{"done", true}});
        return Done;
    }
    if (!locker) {
        tell({{"error", tr("That app isn’t here any more.")}});
        return Failed;
    }
    if (w.what == QLatin1String("recover")) {
        QString did;
        const bool whole = ways.mayOpen(*locker, &did);
        ways.countRoom();
        if (!whole) {
            tell({{"error", tr("It couldn’t be put back, and isn’t quite as it was yet. Nothing is lost: Zirah finishes it the next time you sign in.")}});
            return Unfinished;
        }
        tell({{"done", true}, {"recovered", did}});
        return Done;
    }
    if (w.what == QLatin1String("skip")) {
        if (!locker->skips(w.skip)) {
            tell({{"error", tr("That couldn’t be changed.")}});
            return Failed;
        }
        tell({{"done", true}});
        return Done;
    }
    if (looks) {
        QJsonArray out;
        const QList<Part> parts = locker->parts();
        for (const Way &x : ways.list()) {
            if (x.hurt || (key.kind == Kind::Box && x.state.value(QLatin1String("base")).toString() != w.box.value(QLatin1String("base")).toString())) continue;
            QJsonObject o = wayJson(x, key.id);
            o.insert(QLatin1String("apart"), ways.differs(x, parts));
            out.append(o);
        }
        tell({{"done", true}, {"ways", out}, {"bytes", ways.knownRoom()}, {"busy", !got}, {"unfinished", got && ways.unfinished()}, {"version", locker->state().value(QLatin1String("version"))},
              {"tooBig", QFileInfo::exists(ways.folder() + QStringLiteral("/too-big"))}});
        return Done;
    }
    if (w.what == QLatin1String("noticed")) {   // (it may be open: nothing is copied)
        const QJsonObject updated = ways.unfinished() ? QJsonObject() : noticeUpdates(ways, key, locker->state());
        tell({{"done", true}, {"updated", updated}});
        return Done;
    }
    if (w.what == QLatin1String("settle") || w.what == QLatin1String("way")) {
        if (ways.unfinished()) ways.recover(*locker);
        if (ways.unfinished()) {   // between two days: not a day to keep
            tell({{"error", tr("Today’s way back couldn’t be kept.")}, {"detail", QStringLiteral("a putting back isn’t finished")}});
            return Failed;
        }
        const QJsonObject now = locker->state();
        QList<Way> all = ways.list();
        // A box made again on another image: the days before don't fit it
        if (key.kind == Kind::Box)
            for (const Way &x : std::as_const(all))
                if (x.state.value(QLatin1String("base")) != now.value(QLatin1String("base"))) ways.drop(x.id);
        all = ways.list();
        const QJsonObject updated = noticeUpdates(ways, key, now);
        const QList<Part> parts = locker->parts();
        all = ways.list();
        const Way last = all.isEmpty() ? Way() : all.last();
        if (!last.id.isEmpty() && !last.hurt && last.state == now && ways.differs(last, parts) == 0) {   // nothing since
            tell({{"done", true}, {"same", true}, {"updated", updated}});
            return Done;
        }
        const QStorageInfo disk(ways.folder());
        Room room;
        room.left = double(disk.bytesAvailable());
        room.total = double(disk.bytesTotal());
        const qint64 wanted = ways.wanted(parts);
        QFile big(ways.folder() + QStringLiteral("/too-big"));
        if (room.full(wanted)) {
            if (big.open(QIODevice::WriteOnly)) big.write(QByteArray::number(wanted));
            tell({{"done", true}, {"skipped", wanted > kMostRoom ? "big" : "full"}, {"wanted", wanted}, {"updated", updated}});
            return Done;
        }
        big.remove();
        Way about;
        about.why = w.why.isEmpty() ? QStringLiteral("day") : w.why;
        about.state = now;
        about.version = now.value(QLatin1String("version")).toString();
        QString why;
        QElapsedTimer t;
        t.start();
        if (!ways.take(parts, &about, &why, stop)) {
            tell({{"error", tr("Today’s way back couldn’t be kept.")}, {"detail", why}, {"stopped", stop && *stop}, {"updated", updated}});
            return Failed;
        }
        ways.countRoom();
        tell({{"done", true}, {"way", about.id}, {"bytes", about.bytes}, {"changed", about.changed}, {"ms", t.elapsed()}, {"updated", updated}});
        return Done;
    }
    if (w.what == QLatin1String("put-back") || w.what == QLatin1String("undo")) {
        if (ways.unfinished()) ways.recover(*locker);
        QString id = w.way;
        if (w.what == QLatin1String("undo")) {
            id.clear();
            for (const Way &x : ways.list())
                if (x.why == QLatin1String("undo") && !x.hurt) id = x.id;
        }
        Way to;
        if (id.isEmpty() || !ways.find(id, &to) || to.hurt) {
            tell({{"error", tr("That way back isn’t there any more.")}});
            return NoSuchWay;
        }
        const QStorageInfo disk(ways.folder());
        if (disk.bytesAvailable() < 2LL << 30) {
            tell({{"error", tr("There isn’t enough room on the disk to do this safely.")}});
            return Failed;
        }
        QString undo, why;
        const bool ok = ways.putBack(*locker, id, w.check, QJsonObject{{"skip", w.skip}}, &undo, &why, [&](const QString &step, double part) { tell({{"step", step}, {"part", part}}); });
        // What it went back from is the one to go back to now; an undo leaves none
        if (ok && w.what == QLatin1String("undo")) ways.drop(id);
        ways.countRoom();
        if (!ok) {
            // (the folders of two days can't always change places at once: src/diary/core/ways.cpp, giveUp)
            tell({{"error", ways.unfinished() ? tr("It couldn’t be put back, and isn’t quite as it was yet. Nothing is lost: Zirah finishes it the next time you sign in.")
                                              : tr("It couldn’t be put back. Everything is as it was.")}, {"detail", why}});
            return Failed;
        }
        tell({{"done", true}, {"undo", undo}, {"day", to.day}, {"at", to.at}, {"version", wayJson(to, key.id).value(QLatin1String("version"))}});
        return Done;
    }
    tell({{"error", QStringLiteral("what?")}});
    return Wrong;
}

// This program again, inside a box's user IDs: the work comes on its standard
// input, what it tells and asks goes out on its standard output
int inside()
{
    std::string line;
    if (!std::getline(std::cin, line)) return Wrong;
    const Work w = Work::fromJson(QJsonDocument::fromJson(QByteArray::fromStdString(line)).object());
    static std::atomic<bool> stop{false};
    static QMutex mutex;
    static QWaitCondition answered;
    static QList<QJsonObject> answers;
    std::thread([] {
        std::string l;
        while (std::getline(std::cin, l)) {
            const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(l)).object();
            if (o.contains(QLatin1String("stop"))) stop = true;
            else {
                const QMutexLocker lock(&mutex);
                answers << o;
                answered.wakeAll();
            }
        }
        // Whoever asked for this is gone: nobody answers, and a copy isn't wanted any more
        stop = true;
        const QMutexLocker lock(&mutex);
        answers << QJsonObject{{"ok", false}, {"why", "gone"}, {"last", true}};
        answered.wakeAll();
    }).detach();
    const Ask asking = [](const QString &what, QString *why) {
        QMutexLocker lock(&mutex);
        if (answers.isEmpty() || !answers.first().value(QLatin1String("last")).toBool()) {
            say({{"ask", what}});
            while (answers.isEmpty()) answered.wait(&mutex);
        }
        const QJsonObject a = answers.first();
        if (!a.value(QLatin1String("last")).toBool()) answers.removeFirst();
        if (!a.value(QLatin1String("ok")).toBool()) *why = a.value(QLatin1String("why")).toString();
        return a.value(QLatin1String("ok")).toBool();
    };
    const int rc = work(w, asking, &stop, say);
    std::fflush(stdout);
    ::_exit(rc);
}

// Does it, wherever it has to be done. The last line it told is in `last`
int run(Work w, const Tell &tell, QJsonObject *last = nullptr)
{
    const Key key = parseKey(w.key);
    QJsonObject lastTold;
    const Tell telling = [&](const QJsonObject &o) {
        lastTold = o;
        if (tell) tell(o);
    };
    const bool copying = w.what == QLatin1String("settle") || w.what == QLatin1String("way");
    int rc = Failed;
    if (key.kind != Kind::Box) {
        // It's opened again while a copy of it is being made: the copy waits for another time
        std::atomic<bool> stop{false}, over{false};
        std::thread watch;
        if (copying)
            watch = std::thread([&] {
                while (!over) {
                    for (int i = 0; i < 10 && !over; ++i) QThread::msleep(100);
                    if (!over && inUse(key)) stop = true;
                }
            });
        rc = work(w, {}, copying ? &stop : nullptr, telling);
        over = true;
        if (watch.joinable()) watch.join();
    } else {
        w.box = boxFacts(key.box);
        if (w.box.isEmpty() && w.what != QLatin1String("drop")) {
            telling({{"error", tr("That box isn’t here any more.")}});
            if (last) *last = lastTold;
            return Failed;
        }
        Hold hold;
        QProcess p;
        p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        p.start(QStringLiteral("/usr/bin/podman"), {QStringLiteral("unshare"), kSelf, QStringLiteral("inside")});
        if (!p.waitForStarted(10000)) {
            telling({{"error", tr("The box’s files couldn’t be opened.")}});
            if (last) *last = lastTold;
            return Failed;
        }
        p.write(compact(w.toJson()) + '\n');
        QElapsedTimer looked;
        looked.start();
        while (p.state() != QProcess::NotRunning || p.canReadLine()) {
            if (!p.canReadLine()) p.waitForReadyRead(500);
            while (p.canReadLine()) {
                const QJsonObject o = QJsonDocument::fromJson(p.readLine()).object();
                const QString asked = o.value(QLatin1String("ask")).toString();
                if (asked.isEmpty()) {
                    if (!o.isEmpty()) telling(o);
                    continue;
                }
                QString why;
                bool ok = false;
                if (asked == QLatin1String("close")) ok = hold.close(key, &why);
                else if (asked == QLatin1String("start")) {
                    hold.letGo();
                    ok = startsWell(key, &why);
                }
                p.write(compact({{"ok", ok}, {"why", why}}) + '\n');
                p.waitForBytesWritten(1000);
            }
            if (copying && looked.elapsed() > 1500) {
                looked.restart();
                if (inUse(key)) p.write("{\"stop\":true}\n");
            }
        }
        rc = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : Failed;
        if (lastTold.isEmpty()) telling({{"error", tr("The box’s files couldn’t be opened.")}});
    }
    if (last) *last = lastTold;
    return rc;
}

// ---- Keeping house ------------------------------------------------------------------------

Settings settings()
{
    const QJsonObject o = askJson(QStringLiteral("Settings"), {});
    Settings s = Settings::fromJson(o);
    if (o.isEmpty()) s.wayDays = 14;   // (no answer: none goes earlier than it might have to)
    return s;
}

// Every way back here, read from outside (way.json is always ours to read)
QList<Kept> allWays(QHash<QString, qint64> *rooms)
{
    QList<Kept> out;
    for (const QString &name : QDir(waysRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const Ways ways(waysRoot(), name);
        if (rooms) rooms->insert(name, ways.knownRoom());
        for (const Way &w : ways.list()) out << Kept{name, w};
    }
    return out;
}

Work dropping(const QString &name, const QStringList &ids)
{
    Work w;
    w.what = QStringLiteral("drop");
    w.key = name.section(u'_', 0, 0) + u':' + name.section(u'_', 1);
    w.drop = ids;
    return w;
}

// Ways back that go. Those still there afterwards: looked at from here, whatever run() said
// (a box's are removed through Podman, which may not answer)
QStringList forget(const QString &name, const QStringList &ids)
{
    run(dropping(name, ids), {});
    const Ways ways(waysRoot(), name);
    QStringList left;
    for (const QString &id : ids)
        if (!ways.gone(id)) left << id;
    if (!left.isEmpty()) std::fprintf(stderr, "zirah-diary: not removed: %s of %s\n", qPrintable(left.join(QStringLiteral(", "))), qPrintable(name));
    return left;
}

// The old ones go, then the oldest until they fit: at most 10 GB, and never on a disk that's
// nearly full. False when some wouldn't go
bool makeRoom(int days)
{
    QSet<QString> stay;   // wouldn't go: not tried over and over
    const auto go = [&stay](const QString &name, const QStringList &ids) {
        for (const QString &id : forget(name, ids)) stay << name + u'/' + id;
    };
    QHash<QString, qint64> rooms;
    QHash<QString, QStringList> old;
    for (const Kept &k : tooOld(allWays(&rooms), QDate::currentDate(), days)) old[k.locker] << k.way.id;
    for (auto it = old.begin(); it != old.end(); ++it) go(it.key(), it.value());
    for (int i = 0; i < 2000; ++i) {
        rooms.clear();
        QList<Kept> all = inOrderToGo(allWays(&rooms));
        all.removeIf([&stay](const Kept &k) { return stay.contains(k.locker + u'/' + k.way.id); });
        Room room;
        for (qint64 r : std::as_const(rooms)) room.used += r;
        const QStorageInfo disk(waysRoot());
        room.total = double(disk.bytesTotal());
        // (travel mode writing over the empty space: the disk only looks full, src/common/travelsweep.h)
        room.left = zirah::travel::sweeping() ? room.total : double(disk.bytesAvailable());
        if (room.over() <= 0 || all.isEmpty()) break;
        go(all.first().locker, {all.first().way.id});
    }
    return stay.isEmpty();
}

void tellUpdates(const Key &key, const QJsonObject &told)
{
    const QJsonObject u = told.value(QLatin1String("updated")).toObject();
    if (key.kind == Kind::Windows && u.contains(QLatin1String("to")))
        report({{"type", "update"}, {"key", key.text()}, {"from", u.value(QLatin1String("from"))}, {"to", u.value(QLatin1String("to"))}, {"after", u.value(QLatin1String("after"))}});
    for (const QJsonValue &a : u.value(QLatin1String("apps")).toArray())
        report({{"type", "update"}, {"key", a[QLatin1String("key")]}, {"from", a[QLatin1String("from")]}, {"to", a[QLatin1String("to")]}, {"after", u.value(QLatin1String("after"))}});
}

int settle(const Key &key, const QString &why, const Settings &s, bool loud)
{
    if (!s.writes(key.text())) {   // left out: no ways back either
        if (loud) say({{"done", true}, {"skipped", "leftOut"}});
        return Done;
    }
    Work w;
    w.what = why.isEmpty() ? QStringLiteral("settle") : QStringLiteral("way");
    w.key = key.locker();
    w.why = why;
    QJsonObject told;
    const int rc = run(w, {}, &told);
    tellUpdates(key, told);
    if (loud) say(told);
    return rc;
}

// Before an app in a locker opens (zirah-windows, zirah-box, and whatever starts a Store
// app): what a putting back left in the middle is finished first. When it can't be, the app
// stays closed, and the person is told why: in the terminal, or on the desktop
int readyToOpen(const Key &key, bool quiet, char **command, mode_t umaskWas)
{
    const auto left = [&key] { return QFileInfo::exists(waysRoot() + u'/' + key.fileName() + QStringLiteral("/doing.json")); };
    if (left() && !qEnvironmentVariableIsSet("ZIRAH_DIARY_CHECKING")) {
        Work w;
        w.what = QStringLiteral("recover");
        w.key = key.locker();
        run(w, {});
        if (left()) {
            const About a = aboutApp(key);
            const QString name = a.name.isEmpty() ? (key.kind == Kind::Box ? key.box : key.id) : a.name;
            const QString why = tr("%1 is being put back to an earlier day, and that couldn’t be finished. Nothing is lost. Restart the computer, and if it still doesn’t open, check the drive in Disks.").arg(name);
            if (!quiet && !::isatty(STDERR_FILENO)) {
                QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                                QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
                m << tr("Diary") << uint(0) << (a.icon.isEmpty() ? QStringLiteral("org.zirah.ControlPanel") : a.icon) << tr("%1 can’t be opened yet").arg(name) << why << QStringList()
                  << QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.ControlPanel")}} << -1;
                QDBusConnection::sessionBus().call(m, QDBus::Block, 2000);
            }
            std::fprintf(stderr, "%s\n", qPrintable(why));   // (the last line: zirah-windows and Lockers show it)
            return Unfinished;
        }
    }
    if (!command || !*command) return Done;
    std::signal(SIGPIPE, SIG_DFL);   // (as this was started)
    ::umask(umaskWas);
    ::execvp(*command, command);
    std::perror(*command);
    return 127;
}

int usage()
{
    std::fputs("usage: zirah-diary week [--days N] | show KEY [--day YYYY-MM-DD] | ways KEY | since KEY WAY | put-back KEY WAY [--skip-update] [--no-check]\n"
               "                     | undo KEY | key DESKTOP-ID | settings | set JSON | clear [KEY] | recover [KEY] | settle KEY | way KEY update | noticed KEY | file KEY PATH… | tidy\n"
               "                     | crashed KEY --from MS --gone MS --run MS [--first] | ready KEY [--quiet] [-- COMMAND…]\n"
               "                     | skip KEY on|off | forget-ways FOLDER…|--all\n", stderr);
    return Wrong;
}

// ---- What the pages ask -----------------------------------------------------------------------

QJsonObject week(int days)
{
    QJsonObject o = askJson(QStringLiteral("Week"), {days});
    QJsonArray apps;
    for (const QJsonValue &v : o.value(QLatin1String("apps")).toArray()) {
        QJsonObject a = v.toObject();
        const Key key = parseKey(a.value(QLatin1String("key")).toString());
        const About about = aboutApp(key);
        a.insert(QLatin1String("here"), about.here);
        if (about.here) {
            if (!about.name.isEmpty()) a.insert(QLatin1String("name"), about.name);
            if (!about.icon.isEmpty()) a.insert(QLatin1String("icon"), about.icon);
            if (about.since > 0) a.insert(QLatin1String("since"), QDateTime::fromSecsSinceEpoch(about.since).date().toString(Qt::ISODate));
        }
        a.insert(QLatin1String("version"), about.version);
        a.insert(QLatin1String("system"), about.system);
        a.insert(QLatin1String("letter"), about.letter);
        a.insert(QLatin1String("hue"), about.hue);
        a.insert(QLatin1String("ways"), QFileInfo::exists(waysRoot() + u'/' + key.fileName()) && !Ways(waysRoot(), key.fileName()).list().isEmpty());
        apps.append(a);
    }
    if (!o.isEmpty()) o.insert(QLatin1String("apps"), apps);
    return o;
}

QJsonObject show(const Key &key, const QString &day)
{
    QJsonObject o = askJson(QStringLiteral("Day"), {key.text(), day});
    if (o.isEmpty()) return o;
    const About about = aboutApp(key);
    o.insert(QLatin1String("here"), about.here);
    if (about.here && !about.name.isEmpty()) o.insert(QLatin1String("name"), about.name);
    if (about.here && !about.icon.isEmpty()) o.insert(QLatin1String("icon"), about.icon);
    if (about.since > 0) o.insert(QLatin1String("since"), QDateTime::fromSecsSinceEpoch(about.since).date().toString(Qt::ISODate));
    o.insert(QLatin1String("version"), about.version);
    o.insert(QLatin1String("system"), about.system);
    o.insert(QLatin1String("letter"), about.letter);
    o.insert(QLatin1String("hue"), about.hue);
    return o;
}

// What the app did from a way back until now that putting it back can't undo
QJsonObject since(const Key &key, qint64 at)
{
    const QDateTime from = QDateTime::fromSecsSinceEpoch(at);
    QMap<QString, int> documents;   // path → when it was last changed
    QMap<QString, qint64> sites;
    const int first = from.time().msecsSinceStartOfDay() / 1000;
    for (QDate d = from.date(); d <= QDate::currentDate(); d = d.addDays(1)) {
        const QJsonObject o = show(key, d.toString(Qt::ISODate));
        for (const QJsonValue &f : o.value(QLatin1String("files")).toArray())
            if (f[QLatin1String("changed")].toBool() && (d > from.date() || f[QLatin1String("last")].toInt() >= first) && QFileInfo::exists(f[QLatin1String("path")].toString()))
                documents[f[QLatin1String("path")].toString()] = int(d.startOfDay().toSecsSinceEpoch()) + f[QLatin1String("last")].toInt();
        for (const QJsonValue &s : o.value(QLatin1String("sites")).toArray())
            if (s[QLatin1String("up")].toInteger() > 0) sites[s[QLatin1String("host")].toString()] += s[QLatin1String("up")].toInteger();
    }
    QJsonArray docs, hosts;
    for (auto it = documents.begin(); it != documents.end(); ++it) docs.append(QJsonObject{{"path", it.key()}, {"last", it.value()}});
    qint64 sum = 0;
    for (auto it = sites.begin(); it != sites.end(); ++it) {
        hosts.append(QJsonObject{{"host", it.key()}, {"up", it.value()}});
        sum += it.value();
    }
    return {{"documents", docs}, {"sites", hosts}, {"up", sum}};
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-diary"));
    const mode_t umaskWas = ::umask(0077);
    std::signal(SIGPIPE, SIG_IGN);   // whoever watches may go; a putting back goes on
    QStringList args = app.arguments().mid(1);
    if (args.isEmpty()) return usage();
    const QString what = args.takeFirst();
    char **command = nullptr;
    if (what == QLatin1String("ready")) {   // what's after "--" is run as it came, byte for byte
        for (int i = 2; i < argc && !command; ++i)
            if (qstrcmp(argv[i], "--") == 0) command = argv + i + 1;
        if (const qsizetype at = args.indexOf(QLatin1String("--")); at >= 0) args = args.mid(0, at);
    }
    if (what == QLatin1String("inside")) return inside();

    const bool sample = qEnvironmentVariableIntValue("ZIRAH_DIARY_SAMPLE") > 0;
    const auto flag = [&args](const QString &name) { return args.removeAll(name) > 0; };
    const auto value = [&args](const QString &name) {
        const qsizetype i = args.indexOf(name);
        if (i < 0 || i + 1 >= args.size()) return QString();
        const QString v = args.at(i + 1);
        args.removeAt(i + 1);
        args.removeAt(i);
        return v;
    };
    const QString days = value(QStringLiteral("--days")), day = value(QStringLiteral("--day"));
    const bool crashed = what == QLatin1String("crashed"), first = crashed && flag(QStringLiteral("--first"));
    const auto moment = [&](const char *name) { return crashed ? value(QString::fromLatin1(name)).toLongLong() : 0; };
    const qint64 from = moment("--from"), gone = moment("--gone"), started = moment("--run");
    const bool quiet = what == QLatin1String("ready") && flag(QStringLiteral("--quiet"));
    const bool skip = flag(QStringLiteral("--skip-update")), noCheck = flag(QStringLiteral("--no-check"));
    // (a wish it doesn't know isn't passed over in silence; a file's name may begin with anything)
    if (what != QLatin1String("forget-ways") && what != QLatin1String("file"))
        for (const QString &a : std::as_const(args))
            if (a.startsWith(QLatin1String("--"))) return usage();
    if (sample)
        if (const int rc = sampleAnswer(what, args, day, say); rc >= 0) return rc;

    if (what == QLatin1String("week")) {
        const QJsonObject o = week(days.toInt() > 0 ? days.toInt() : 7);
        if (o.isEmpty()) return wrong(tr("The diary doesn’t answer."));
        say(o);
        return Done;
    }
    if (what == QLatin1String("key")) {
        if (const Key k = keyOfEntry(args.value(0)); k.valid()) std::printf("%s\n", qPrintable(k.text()));
        return Done;
    }
    if (what == QLatin1String("settings")) {
        QJsonObject o = askJson(QStringLiteral("Settings"), {});
        if (o.isEmpty()) return wrong(tr("The diary doesn’t answer."));
        // What the ways back take, and the names of what's left out
        QHash<QString, qint64> rooms;
        QHash<QString, int> counts;
        for (const Kept &k : allWays(&rooms)) ++counts[k.locker];
        QJsonArray room, out;
        qint64 sum = 0;
        for (auto it = rooms.begin(); it != rooms.end(); ++it) {
            sum += it.value();
            const Key k = parseKey(it.key().section(u'_', 0, 0) + u':' + it.key().section(u'_', 1));
            const About a = aboutApp(k);
            if (counts.value(it.key()) > 0) room.append(QJsonObject{{"key", k.text()}, {"name", a.name}, {"icon", a.icon}, {"bytes", it.value()}, {"ways", counts.value(it.key())}});
        }
        for (const QJsonValue &v : o.value(QLatin1String("leftOut")).toArray()) {
            const About a = aboutApp(parseKey(v.toString()));
            out.append(QJsonObject{{"key", v}, {"name", a.name.isEmpty() ? v.toString().section(u':', -1) : a.name}, {"icon", a.icon}});
        }
        o.insert(QLatin1String("room"), room);
        o.insert(QLatin1String("roomUsed"), sum);
        o.insert(QLatin1String("roomMost"), kMostRoom);
        o.insert(QLatin1String("leftOutNames"), out);
        say(o);
        return Done;
    }
    if (what == QLatin1String("file")) {   // handed to a Store app: src/common/diarytell.h
        const Key k = parseKey(args.value(0));
        if (k.kind != Kind::Flatpak || args.size() < 2) return usage();
        const About a = aboutApp(k);
        for (const QString &path : args.mid(1, 200)) report({{"type", "file"}, {"key", k.text()}, {"name", a.name}, {"icon", a.icon}, {"path", path}});
        return Done;
    }
    if (crashed) {   // (a Windows app's walls: src/windows/wall.cpp; the service asks whose child this is)
        const Key k = parseKey(args.value(0));
        if (k.kind != Kind::Windows || args.size() != 1 || from <= 0) return usage();
        const About a = aboutApp(k);
        if (!a.here) return Failed;
        if (!report({{"type", "crash"}, {"key", k.text()}, {"name", a.name}, {"icon", a.icon}, {"from", from}, {"gone", gone}, {"run", started}, {"first", first}})) return Failed;
        // The desktop may have something to offer now (it counts for itself)
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"), QStringLiteral("LockerAppStopped"));
        m.setAutoStartService(false);
        m << k.text();
        QDBusConnection::sessionBus().call(m, QDBus::Block, 2000);
        return Done;
    }
    if (what == QLatin1String("apps")) {   // everything that could be left out
        QJsonArray all;
        for (const QString &l : lockersHere()) {
            const Key k = parseKey(l);
            const About a = aboutApp(k);
            if (a.here) all.append(QJsonObject{{"key", l}, {"name", a.name}, {"icon", a.icon}, {"kind", kindName(k.kind)}, {"system", a.system}, {"shared", QJsonArray::fromStringList(a.shared)}});
        }
        say({{"apps", all}});
        return Done;
    }
    if (what == QLatin1String("set") || what == QLatin1String("clear")) {
        QString why;
        // (as long as someone thinks about their password)
        if (!ask(what == QLatin1String("set") ? QStringLiteral("Set") : QStringLiteral("Clear"), {args.value(0)}, nullptr, 5 * 60 * 1000, &why)) return wrong(why);
        if (what == QLatin1String("set")) {
            const Settings s = settings();
            QHash<QString, QStringList> gone;   // left out from now on: nothing is kept of it
            for (const Kept &k : allWays(nullptr))
                if (!s.writes(k.locker.section(u'_', 0, 0) + u':' + k.locker.section(u'_', 1))) gone[k.locker] << k.way.id;
            for (auto it = gone.begin(); it != gone.end(); ++it) forget(it.key(), it.value());   // (the change itself is made; what's left goes at night: tidy)
            makeRoom(s.wayDays);
        }
        say({{"done", true}});
        return Done;
    }
    if (what == QLatin1String("tidy") || (what == QLatin1String("recover") && args.isEmpty())) {
        // What a power cut left in the middle first; then a way back for each app
        // used since its last one (it was still open when the computer went off)
        // (one that fails doesn't keep the others waiting, and is what's said last)
        int rc = Done;
        QJsonObject bad;
        for (const QString &name : QDir(waysRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (!QFileInfo::exists(waysRoot() + u'/' + name + QStringLiteral("/doing.json"))) continue;
            Work w = dropping(name, {});
            w.what = QStringLiteral("recover");
            QJsonObject told;
            if (const int r = run(w, {}, &told); r != Done) rc = r, bad = told;
            else say(told);
        }
        if (what == QLatin1String("recover")) {
            if (rc != Done) say(bad);
            return rc;
        }
        const Settings s = settings();
        // What couldn't be removed earlier: an app left out keeps nothing, and half of a way is no way
        for (const QString &name : QDir(waysRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QStringList copies = Ways(waysRoot(), name).copies();
            const bool out = !s.writes(name.section(u'_', 0, 0) + u':' + name.section(u'_', 1));
            QStringList ids;
            for (const QString &c : copies)
                if (out && c.startsWith(QLatin1String("way-"))) ids << c.mid(4);
            if (!ids.isEmpty() || !copies.filter(QStringLiteral(".going-")).isEmpty()) forget(name, ids);
        }
        QSet<QString> used;
        for (const QJsonValue &v : askJson(QStringLiteral("Week"), {7}).value(QLatin1String("apps")).toArray())
            if (const Key k = parseKey(v[QLatin1String("key")].toString()); v[QLatin1String("total")].toObject().value(QLatin1String("minutes")).toInt() > 0) used.insert(k.locker());
        for (const QString &l : std::as_const(used)) {
            const Key k = parseKey(l);
            if (!inUse(k)) settle(k, {}, s, false);
        }
        if (!makeRoom(s.wayDays)) rc = rc == Done ? int(Failed) : rc, bad = {{"error", tr("Some ways back couldn’t be removed.")}};
        say(rc == Done ? QJsonObject{{"done", true}} : bad);
        return rc;
    }

    if (what == QLatin1String("forget-ways")) {
        // Travel mode: a locker that lies in a packed folder (or holds one) loses its ways back
        const bool all = flag(QStringLiteral("--all"));
        const QString share = QDir::homePath() + QStringLiteral("/.local/share/zirah/");
        QStringList left;
        for (const QString &name : QDir(waysRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString kind = name.section(u'_', 0, 0), id = name.section(u'_', 1);
            const QStringList places = kind == QLatin1String("windows") ? QStringList{share + QStringLiteral("windows/apps/") + id}
                : kind == QLatin1String("flatpak") ? QStringList{QDir::homePath() + QStringLiteral("/.var/app/") + id}
                                                   : QStringList{QDir::homePath() + QStringLiteral("/Linux files/") + id, share + QStringLiteral("boxes/") + id};
            bool goes = all;
            for (const QString &f : std::as_const(args)) {
                const QString folder = QDir::cleanPath(f) + u'/';
                for (const QString &p : places) goes = goes || (p + u'/').startsWith(folder) || folder.startsWith(p + u'/');
            }
            if (!goes) continue;
            // Every copy there is, also one that was left half made; then what's still there counts
            const Ways ways(waysRoot(), name);
            QStringList ids;
            for (const QString &c : ways.copies())
                if (c.startsWith(QLatin1String("way-"))) ids << c.mid(4);
            if (!ways.copies().isEmpty()) forget(name, ids);
            if (!ways.copies().isEmpty()) left << kind + u':' + id;
        }
        if (!left.isEmpty()) {
            say({{"error", tr("Some ways back couldn’t be removed.")}, {"left", QJsonArray::fromStringList(left)}});
            return Failed;
        }
        say({{"done", true}});
        return Done;
    }

    // ---- With an app
    const Key key = parseKey(args.value(0));
    if (!key.valid()) return usage();
    if (what == QLatin1String("ready")) {
        if (args.size() != 1) return usage();
        return readyToOpen(key, quiet, command, umaskWas);
    }
    if (what == QLatin1String("show")) {
        const QJsonObject o = show(key, day);
        if (o.isEmpty()) return wrong(tr("The diary doesn’t answer."));
        say(o);
        return Done;
    }
    if (what == QLatin1String("since")) {
        Way w;
        if (!Ways(waysRoot(), key.fileName()).find(args.value(1), &w)) return wrong(tr("That way back isn’t there any more."), NoSuchWay);
        say(since(key, w.at));
        return Done;
    }
    if (what == QLatin1String("settle")) {
        // The last window closed; the app itself may need a moment more
        for (int i = 0; i < 40 && inUse(key); ++i) QThread::sleep(i < 10 ? 1 : 5);
        if (inUse(key)) {
            say({{"done", true}, {"skipped", "running"}});
            return Done;
        }
        const Settings s = settings();
        const int rc = settle(key, {}, s, true);
        makeRoom(s.wayDays);
        return rc;
    }
    if (what == QLatin1String("noticed")) {   // Zirah's own updaters: something in it was just updated
        if (!settings().writes(key.text())) return Done;
        Work w;
        w.what = what;
        w.key = key.locker();
        QJsonObject told;
        const int rc = run(w, {}, &told);
        tellUpdates(key, told);
        say(told);
        return rc;
    }
    if (what == QLatin1String("way")) return args.value(1) == QLatin1String("update") ? settle(key, QStringLiteral("update"), settings(), true) : usage();

    Work w;
    w.what = what;
    w.key = key.text();
    if (what == QLatin1String("ways")) {
        QJsonObject told;
        if (const int rc = run(w, {}, &told); rc != Done) {
            say(told);
            return rc;
        }
        const About a = aboutApp(key);
        told.remove(QLatin1String("done"));
        told.insert(QLatin1String("key"), key.text());
        told.insert(QLatin1String("name"), a.name);
        told.insert(QLatin1String("icon"), a.icon);
        told.insert(QLatin1String("system"), a.system);
        told.insert(QLatin1String("letter"), a.letter);
        told.insert(QLatin1String("hue"), a.hue);
        told.insert(QLatin1String("shared"), QJsonArray::fromStringList(a.shared));
        // Skipping a version: Zirah updates Store apps and Debian boxes; a Windows app updates itself
        told.insert(QLatin1String("canSkip"), key.kind == Kind::Flatpak || (key.kind == Kind::Box && !key.id.isEmpty() && (a.system.contains(QLatin1String("debian"), Qt::CaseInsensitive) || a.system.contains(QLatin1String("ubuntu"), Qt::CaseInsensitive))));
        say(told);
        return Done;
    }
    if (what == QLatin1String("skip")) {
        w.skip = args.value(1) != QLatin1String("off");
        return run(w, say);
    }
    if (what == QLatin1String("put-back") || what == QLatin1String("undo") || what == QLatin1String("recover")) {
        w.way = args.value(1);
        w.skip = skip;
        w.check = !noCheck;
        if (what == QLatin1String("put-back") && w.way.isEmpty()) return usage();
        QJsonObject told;
        const int rc = run(w, say, &told);
        if (rc == Done && what != QLatin1String("recover"))
            report({{"type", "putBack"}, {"key", key.text()}, {"to", told.value(QLatin1String("day"))}, {"undo", what == QLatin1String("undo")}});
        return rc;
    }
    return usage();
}
