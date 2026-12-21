#include "who.h"

#include "../core/keys.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <cerrno>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace diary
{
namespace
{
qint64 steady()
{
    timespec t{};
    ::clock_gettime(CLOCK_MONOTONIC, &t);
    return qint64(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

QByteArray proc(int pid, const char *what)
{
    // (readAll: files in /proc say they're empty)
    QFile f(QStringLiteral("/proc/%1/%2").arg(pid).arg(QLatin1String(what)));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// When it started and what started it (/proc/<pid>/stat: fields 22 and 4)
QString bornAt(int pid, int *parent = nullptr)
{
    const QByteArray st = proc(pid, "stat");
    const QList<QByteArray> f = st.mid(st.lastIndexOf(')') + 2).split(' ');
    if (parent) *parent = f.value(1).toInt();
    return QString::fromLatin1(f.value(19));
}

QString containerOf(int pid)
{
    static const QRegularExpression scope(QStringLiteral("/libpod-([0-9a-f]{64})\\.scope"));
    const QRegularExpressionMatch m = scope.match(QString::fromUtf8(proc(pid, "cgroup").left(8192)));
    return m.hasMatch() ? m.captured(1) : QString();
}

// Most processes are none of the diary's: told by their unit, without more
bool maybe(int pid)
{
    const QByteArray cg = proc(pid, "cgroup").left(8192);
    if (cg.contains("/libpod-") || cg.contains("/app-flatpak-") || cg.contains("zirah-windows")) return true;
    return ::access(QStringLiteral("/proc/%1/root/.flatpak-info").arg(pid).toLatin1().constData(), F_OK) == 0;
}

QString baseName(const QString &path) { return path.mid(path.lastIndexOf(u'/') + 1); }
}

QHash<QString, QString> WhoIs::entry(const QString &path, uint uid)
{
    QHash<QString, QString> kv;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st{};
    QFile f;
    if (fd < 0) return kv;
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != uid || st.st_size > (64 << 10) || !f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        if (!f.isOpen()) ::close(fd);
        return kv;
    }
    bool main = false;
    for (const QByteArray &raw : f.read(64 << 10).split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith('[')) {
            main = line == "[Desktop Entry]";
            continue;
        }
        const qsizetype eq = line.indexOf('=');
        if (main && eq > 0 && !line.startsWith('#')) kv.insert(QString::fromUtf8(line.left(eq)).trimmed(), QString::fromUtf8(line.mid(eq + 1)).trimmed());
    }
    return kv;
}

const WhoIs::Apps &WhoIs::apps(uint uid)
{
    Apps &a = m_apps[uid];
    const qint64 now = steady();
    if (a.until > now) return a;
    a.until = now + 20000;
    a.byBox.clear();
    const QString dir = Identities::homeOf(uid) + QStringLiteral("/.local/share/applications");
    for (const QString &file : QDir(dir).entryList({QStringLiteral("*.desktop")}, QDir::Files | QDir::NoSymLinks).mid(0, 3000)) {
        const QHash<QString, QString> kv = entry(dir + u'/' + file, uid);
        const QString box = kv.value(QStringLiteral("X-Zirah-Box"));
        if (box.isEmpty()) continue;
        // Exec=zirah-box run BOX PROGRAM …
        static const QRegularExpression space(QStringLiteral("\\s+"));
        const QStringList words = kv.value(QStringLiteral("Exec")).split(space, Qt::SkipEmptyParts);
        QString program;
        for (qsizetype i = 0; i + 1 < words.size(); ++i)
            if (words.at(i) == box || words.at(i) == u'"' + box + u'"') {
                program = words.at(i + 1);
                break;
            }
        program.remove(u'"');
        if (program.isEmpty()) program = baseName(kv.value(QStringLiteral("X-Zirah-Box-App")));
        a.byBox[box] << App{file.chopped(8), kv.value(QStringLiteral("Name")), kv.value(QStringLiteral("Icon")), baseName(program)};
    }
    return a;
}

bool WhoIs::isBox(uint uid, const QString &name)
{
    if (apps(uid).byBox.contains(name)) return true;
    const QFileInfo f(Identities::homeOf(uid) + QStringLiteral("/Linux files/") + name);
    return f.isDir() && !f.isSymLink();
}

void WhoIs::boxApp(int pid, const QString &box, Who *who)
{
    who->key = QStringLiteral("box:") + box;
    who->name = box;
    who->icon = QStringLiteral("org.zirah.Lockers");
    const QList<App> &list = apps(who->uid).byBox.value(box);
    if (list.isEmpty()) return;
    // Up from the program to the first one that was started in the box: the
    // topmost that's one of its apps names them all
    const QString container = containerOf(pid);
    // Told by zirah-box, as the desktop named the app's service: an app often
    // starts as a script that becomes another program. It only ever chooses
    // between the apps of this box.
    for (const QByteArray &v : proc(pid, "environ").split('\0')) {
        if (!v.startsWith("ZIRAH_BOX_APP=")) continue;
        static const QRegularExpression other(QStringLiteral("[^A-Za-z0-9_.-]"));
        const QString told = QString::fromUtf8(v.mid(QByteArrayView("ZIRAH_BOX_APP=").size()));
        for (const App &a : list) {
            const Key k = parseKey(QStringLiteral("box:") + box + u':' + a.id);
            if (!k.valid() || QString(a.id).replace(other, QStringLiteral("-")) != told) continue;
            who->key = k.text();
            who->name = a.name;
            who->icon = a.icon;
            return;
        }
        break;
    }
    for (int hop = 0; pid > 1 && hop < 24; ++hop) {
        if (container.isEmpty() || containerOf(pid) != container) break;
        int parent = 0;
        bornAt(pid, &parent);
        QStringList names{baseName(QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid)))};
        const QList<QByteArray> args = proc(pid, "cmdline").split('\0');
        for (int i = 0; i < 3 && i < args.size(); ++i)
            if (!args.at(i).isEmpty() && !args.at(i).startsWith('-')) names << baseName(QString::fromUtf8(args.at(i)));
        for (const App &a : list)
            if (!a.program.isEmpty() && names.contains(a.program)) {
                const Key k = parseKey(QStringLiteral("box:") + box + u':' + a.id);
                if (!k.valid()) continue;
                who->key = k.text();
                who->name = a.name;
                who->icon = a.icon;
                break;
            }
        pid = parent;
    }
}

Who WhoIs::of(int pid)
{
    if (pid <= 1 || pid == ::getpid()) return {};
    const qint64 now = steady();
    // (before anything in it is pointed at)
    if (m_seen.size() > 4000) m_seen.removeIf([now](QHash<int, Seen>::iterator i) { return i->until <= now; });
    const auto it = m_seen.find(pid);
    if (it != m_seen.end() && it->until > now) return it->who;
    const QString born = bornAt(pid);
    // Gone already: what a closing app closes last is heard of after its end,
    // and the number was still its own when that was written down
    if (born.isEmpty()) return it != m_seen.end() ? it->who : Who{};
    if (it != m_seen.end() && it->born == born && it->who.here()) {   // still the same one
        it->until = now + 10000;
        return it->who;
    }
    Seen s;
    s.born = born;
    s.until = now + 3000;
    if (maybe(pid)) {
        const Identity id = m_identities.identifyPid(uint(pid));
        if (id.uid >= 1000 && id.uid < 60000) {
            s.who.uid = id.uid;
            if (id.key.startsWith(QLatin1String("windows:")) || id.key.startsWith(QLatin1String("flatpak:"))) {
                s.who.key = parseKey(id.key).text();
                s.who.name = id.name;
                s.who.icon = id.icon;
            } else if (id.kind == QLatin1String("container") && id.box && parseKey(QStringLiteral("box:") + id.name).valid()) {
                boxApp(pid, id.name, &s.who);
            }
        }
        s.until = now + 10000;
    } else if (QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid)).endsWith(QLatin1String("/xdg-document-portal"))) {
        struct stat st{};
        if (::stat(QStringLiteral("/proc/%1").arg(pid).toLatin1().constData(), &st) == 0) {
            s.who.uid = uint(st.st_uid);
            s.who.portal = true;
        }
        s.until = now + 10000;
    }
    // (asked again: one that ended meanwhile could have left its number to another)
    if (bornAt(pid) != born) return {};
    m_seen.insert(pid, s);
    return s.who;
}
}
