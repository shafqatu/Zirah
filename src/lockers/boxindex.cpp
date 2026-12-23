#include "boxindex.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace lockers::answers
{
namespace
{
// Where commands are, in a box. (Not /usr/sbin: those are for its administrator.)
const char *const kFolders[] = {"/usr/local/bin", "/usr/bin", "/usr/local/games", "/usr/games"};
// The same in its own home, where its language tools put theirs
const char *const kHomeFolders[] = {"/.local/bin", "/bin", "/.cargo/bin", "/go/bin"};

// Opens a path inside `root` as the box would see it: its links stay inside
int openIn(int root, const QByteArray &path, int flags)
{
    struct open_how how {};
    how.flags = __u64(flags | O_CLOEXEC);
    how.resolve = RESOLVE_IN_ROOT | RESOLVE_NO_MAGICLINKS;
    return int(syscall(SYS_openat2, root, path.constData(), &how, sizeof how));
}

QString stampOf(int root, const QString &home)
{
    QString s;
    auto add = [&s, root](const QByteArray &dir) {
        const int fd = openIn(root, dir, O_PATH | O_DIRECTORY);
        struct stat st;
        if (fd >= 0 && fstat(fd, &st) == 0) s += QStringLiteral("%1.%2;").arg(qint64(st.st_mtim.tv_sec)).arg(qint64(st.st_mtim.tv_nsec));
        else s += QLatin1Char(';');
        if (fd >= 0) close(fd);
    };
    for (const char *f : kFolders) add(f);
    for (const char *f : kHomeFolders) add(QFile::encodeName(home) + f);
    return s;
}

void list(int root, const QByteArray &dir, QStringList *out)
{
    const int fd = openIn(root, dir, O_RDONLY | O_DIRECTORY);
    if (fd < 0) return;
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return; }
    while (const dirent *e = readdir(d)) {
        const QByteArray name(e->d_name);
        if (name.startsWith('.')) continue;
        const int f = openIn(root, dir + '/' + name, O_PATH);
        if (f < 0) continue;                         // a link to nothing
        struct stat st;
        if (fstat(f, &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & 0111)) out->append(QFile::decodeName(name));
        close(f);
    }
    closedir(d);
}

// The file a command really is (/usr/bin/cc → /etc/alternatives/cc →
// /usr/bin/gcc → …): every step, since a package may own any of them
QStringList steps(int root, const QString &path)
{
    QStringList out;
    QString at = path;
    for (int i = 0; i < 12; ++i) {
        out << at;
        const QString dir = at.section('/', 0, -2), name = at.section('/', -1);
        const int d = openIn(root, QFile::encodeName(dir), O_PATH | O_DIRECTORY);
        if (d < 0) break;
        char to[4096];
        const ssize_t n = readlinkat(d, QFile::encodeName(name).constData(), to, sizeof to);
        close(d);
        if (n <= 0) break;
        const QString target = QFile::decodeName(QByteArray(to, int(n)));
        at = QDir::cleanPath(target.startsWith('/') ? target : dir + '/' + target);
    }
    return out;
}

// What the script in readDetails() says, put beside each command
void addDetails(int root, const QString &said, Box *box)
{
    QHash<QString, Command> packages;
    QHash<QString, QString> owner;
    for (const QString &l : said.split('\n')) {
        if (l.startsWith(QLatin1String("@P "))) {
            const QStringList f = l.mid(3).split('\t');
            packages.insert(f.value(0), {f.value(0), shortVersion(f.value(1)), f.value(2).left(120)});
        } else if (l.startsWith(QLatin1String("@F "))) {
            QString path = l.mid(3).section('\t', 0, 0);
            if (path.startsWith(QLatin1String("/bin/"))) path.prepend(QStringLiteral("/usr"));
            owner.insert(path, l.section('\t', 1));
        } else if (l.startsWith(QLatin1String("@L "))) {
            box->libc = l.mid(3).section(' ', 1, 1);
        }
    }
    for (auto it = box->commands.begin(); it != box->commands.end(); ++it) {
        it.value() = {};
        for (const char *f : kFolders) {
            const QString path = QLatin1String(f) + '/' + it.key();
            const QStringList chain = root >= 0 ? steps(root, path) : QStringList{path};
            // The deepest file a package has: cc is gcc's, not the link's
            for (auto s = chain.crbegin(); s != chain.crend(); ++s) {
                QString at = *s;
                if (at.startsWith(QLatin1String("/bin/"))) at.prepend(QStringLiteral("/usr"));
                if (const QString p = owner.value(at); !p.isEmpty()) { it.value() = packages.value(p); break; }
            }
            if (!it.value().package.isEmpty()) break;
        }
    }
    box->details = true;
}

int rootOf(const Live &live)
{
    return live.pid > 1 ? open(QByteArray("/proc/" + QByteArray::number(int(live.pid)) + "/root").constData(), O_PATH | O_DIRECTORY | O_CLOEXEC) : -1;
}

void base(const Live &live, Box *box)
{
    if (box->id != live.id) *box = Box();
    box->name = live.name;
    box->id = live.id;
    box->system = live.system;
    box->home = live.home;
    const Tile t = tileFor(live.system.isEmpty() ? live.name : live.system.toLower());
    box->letter = t.letter;
    box->hue = t.hue;
}

void setNames(Box *box, const QStringList &names)
{
    QHash<QString, Command> now;
    now.reserve(names.size());
    for (const QString &n : names) now.insert(n, box->commands.value(n));
    box->commands = now;
}
}   // namespace

QByteArray output(const QStringList &command, int *status, int seconds)
{
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"), QString::fromLatin1(kSystemPath));
    // Podman leaves a box's keeper in a systemd service's group when this is set (zirah-box)
    env.remove(QStringLiteral("INVOCATION_ID"));
    p.setProcessEnvironment(env);
    p.setStandardInputFile(QProcess::nullDevice());
    p.start(command.first(), command.mid(1));
    const bool done = p.waitForFinished(seconds * 1000);
    if (!done) { p.kill(); p.waitForFinished(2000); }
    if (status) *status = done && p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    return p.readAllStandardOutput();
}

QString pathInBox(const QString &home)
{
    QStringList path;
    for (const char *f : kHomeFolders) path << home + QLatin1String(f);
    path << QStringLiteral("/usr/local/sbin") << QStringLiteral("/usr/local/bin") << QStringLiteral("/usr/sbin") << QStringLiteral("/usr/bin")
         << QStringLiteral("/sbin") << QStringLiteral("/bin") << QStringLiteral("/usr/local/games") << QStringLiteral("/usr/games");
    return path.join(':');
}

QList<Live> liveBoxes(bool *ok)
{
    int status = 0;
    const QByteArray out = output({QStringLiteral("podman"), QStringLiteral("ps"), QStringLiteral("--all"), QStringLiteral("--no-trunc"), QStringLiteral("--filter"),
                                   QStringLiteral("label=org.zirah.box=1"), QStringLiteral("--format"), QStringLiteral("json")}, &status);
    if (ok) *ok = status == 0;
    QList<Live> boxes;
    for (const QJsonValue &v : QJsonDocument::fromJson(out).array()) {
        const QJsonObject c = v.toObject(), labels = c.value("Labels").toObject();
        // The shop's box is Terminal's (src/terminal/shopbox.cpp): none of its commands here
        if (labels.value("org.zirah.box.shop").toString() == QLatin1String("1")) continue;
        Live b;
        b.name = c.value("Names").toArray().first().toString();
        b.id = c.value("Id").toString();
        b.system = labels.value("org.zirah.box.system").toString();
        b.home = labels.value("org.zirah.box.home").toString();
        b.apps = labels.value("org.zirah.box.apps").toString();
        b.running = c.value("State").toString() == QLatin1String("running");
        b.pid = b.running ? pid_t(c.value("Pid").toInt()) : 0;
        b.startedAt = c.value("StartedAt").toInteger();
        if (!b.name.isEmpty() && !b.name.contains('/') && !b.name.startsWith('.')) boxes << b;
    }
    return boxes;
}

QList<Live> answering(const QList<Live> &all)
{
    QList<Live> out;
    for (const Live &b : all)
        if (b.apps.isEmpty()) out << b;
    return out;
}

QStringList namesUnder(const QString &root, const QString &home)
{
    QStringList names;
    const int fd = open(QFile::encodeName(root).constData(), O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return names;
    for (const char *f : kFolders) list(fd, f, &names);
    for (const char *f : kHomeFolders) list(fd, QFile::encodeName(home) + f, &names);
    close(fd);
    names.removeDuplicates();
    return names;
}

bool readNames(const Live &live, Box *box)
{
    const int root = rootOf(live);
    if (root < 0) return false;
    const QString stamp = stampOf(root, QDir::homePath());
    const bool same = box->id == live.id && box->stamp == stamp && !box->commands.isEmpty();
    if (!same) {
        base(live, box);
        QStringList names;
        for (const char *f : kFolders) list(root, f, &names);
        for (const char *f : kHomeFolders) list(root, QFile::encodeName(QDir::homePath()) + f, &names);
        names.removeDuplicates();
        setNames(box, names);
        box->stamp = stamp;
        box->details = false;
        box->pm.clear();
        for (const char *pm : {"apt-get", "dnf", "pacman", "zypper", "apk"}) {
            const int f = openIn(root, QByteArray("/usr/bin/") + pm, O_PATH);
            const int g = f < 0 ? openIn(root, QByteArray("/sbin/") + pm, O_PATH) : -1;   // Alpine's
            if (f < 0 && g < 0) continue;
            close(f < 0 ? g : f);
            box->pm = QString::fromLatin1(pm);
            break;
        }
    }
    close(root);
    return !same;
}

// FILE lines: "@F path<TAB>package"; PACKAGE lines: "@P package<TAB>version<TAB>about"
static const QString kPackages = QStringLiteral(
    "t=$(printf '\\t')\n"
    "if command -v dpkg-query >/dev/null 2>&1; then\n"
    "  dpkg-query -W -f '@P ${Package}\\t${Version}\\t${binary:Summary}\\n' 2>/dev/null\n"
    "  cd /var/lib/dpkg/info && grep -E '^(/usr)?(/local)?/(bin|games)/[^/]+$' ./*.list | sed -n \"s|^\\./\\([^:]*\\)\\(:[a-z0-9]*\\)\\{0,1\\}\\.list:\\(.*\\)\\$|@F \\3$t\\1|p\"\n"
    "elif command -v rpm >/dev/null 2>&1; then\n"
    "  rpm -qa --qf '@P %{NAME}\\t%{VERSION}\\t%{SUMMARY}\\n' 2>/dev/null\n"
    "  rpm -qa --qf '[@F %{FILENAMES}\\t%{=NAME}\\n]' 2>/dev/null | grep -E \"^@F (/usr)?(/local)?/(bin|games)/[^/$t]+$t\"\n"
    "elif command -v pacman >/dev/null 2>&1; then\n"
    "  pacman -Qi 2>/dev/null | sed -n 's/^Name *: /N /p;s/^Version *: /V /p;s/^Description *: /D /p' | while read -r k v; do\n"
    "    case $k in N) n=$v ;; V) w=$v ;; D) printf '@P %s\\t%s\\t%s\\n' \"$n\" \"$w\" \"$v\" ;; esac; done\n"
    "  pacman -Ql 2>/dev/null | sed -n \"s|^\\([^ ]*\\) \\(/usr/\\(local/\\)\\{0,1\\}bin/[^/]*\\)\\$|@F \\2$t\\1|p\"\n"
    "elif command -v apk >/dev/null 2>&1; then\n"
    "  for db in /lib/apk/db/installed /usr/lib/apk/db/installed; do [ -f $db ] && break; done\n"
    "  awk -F: '/^P:/{p=substr($0,3)} /^V:/{v=substr($0,3)} /^T:/{printf \"@P %s\\t%s\\t%s\\n\", p, v, substr($0,3)} /^F:/{d=substr($0,3)}\n"
    "           /^R:/{ if (d ~ /^(usr\\/)?(local\\/)?bin$/) printf \"@F /%s/%s\\t%s\\n\", d, substr($0,3), p}' $db\n"
    "fi\n"
    "echo \"@L $(getconf GNU_LIBC_VERSION 2>/dev/null)\"\n");

bool readDetails(const Live &live, Box *box)
{
    if (!live.running) return false;
    int status = 0;
    const QByteArray out = output({QStringLiteral("podman"), QStringLiteral("exec"), QStringLiteral("--user"), QStringLiteral("root"), live.name, QStringLiteral("sh"),
                                   QStringLiteral("-c"), kPackages}, &status, 120);
    if (status != 0) return false;
    const int root = rootOf(live);
    addDetails(root, QString::fromUtf8(out), box);
    if (root >= 0) close(root);
    return true;
}

void refreshZirah()
{
    const int root = open("/", O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) return;
    const QString stamp = stampOf(root, QString());
    Box zirah = readZirah();
    if (zirah.stamp != stamp) {
        zirah = {};
        zirah.name = QStringLiteral("Zirah");
        zirah.stamp = stamp;
        QStringList names;
        for (const char *f : kFolders) list(root, f, &names);
        names.removeDuplicates();
        setNames(&zirah, names);
        addDetails(root, QString::fromUtf8(output({QStringLiteral("sh"), QStringLiteral("-c"), kPackages})), &zirah);
        writeZirah(zirah);
    }
    close(root);
}

QList<Box> refresh(const QList<Live> &live, bool details, const QString &only)
{
    // One at a time: the links and the lists belong together
    const int turn = open(QFile::encodeName(runtimeDir() + QStringLiteral("/commands.turn")).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (turn >= 0)
        while (flock(turn, LOCK_EX) != 0 && errno == EINTR) {}
    QList<Box> boxes = readBoxes();
    QStringList names;
    bool changed = false;
    for (const Live &l : live) {
        names << l.name;
        if (!only.isEmpty() && l.name != only) continue;
        Box *box = nullptr;
        for (Box &b : boxes)
            if (b.name == l.name) box = &b;
        if (!box) { boxes.append(Box()); box = &boxes.last(); }
        bool now = false;
        if (l.running) {
            now = readNames(l, box);
        } else if (box->id != l.id || box->commands.isEmpty()) {
            // Never read, and stopped: its files, without starting it
            base(l, box);
            const QByteArray out = output({QStringLiteral("podman"), QStringLiteral("unshare"), QStringLiteral("sh"), QStringLiteral("-c"),
                                           QStringLiteral("m=$(podman mount \"$1\") || exit 1; \"$2\" names \"$m\"; podman unmount \"$1\" >/dev/null 2>&1"),
                                           QStringLiteral("sh"), l.name, kProgram});
            QStringList found = QString::fromUtf8(out).split('\n', Qt::SkipEmptyParts);
            // Its own home is an ordinary folder here
            for (const char *f : kHomeFolders)
                for (const QFileInfo &fi : QDir(l.home + QLatin1String(f)).entryInfoList(QDir::Files | QDir::System))
                    if (fi.isSymLink() || fi.isExecutable()) found << fi.fileName();
            found.removeDuplicates();
            for (const char *pm : {"apt-get", "dnf", "pacman", "zypper", "apk"})
                if (box->pm.isEmpty() && found.contains(QLatin1String(pm))) box->pm = QString::fromLatin1(pm);
            setNames(box, found);
            now = true;
        }
        if (details && l.running && !box->details && readDetails(l, box)) now = true;
        if (now) { writeBox(*box); changed = true; }
    }
    if (keepOnly(names)) changed = true;
    if (changed) {
        boxes = readBoxes();
        writeLinks(boxes);
    } else if (!boxes.isEmpty() && !QFileInfo::exists(linksDir())) {
        writeLinks(boxes);
    }
    if (turn >= 0) close(turn);
    return boxes;
}
}
