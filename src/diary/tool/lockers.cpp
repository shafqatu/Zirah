#include "lockers.h"

#include "../../lockers/boxuse.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace diary
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("diary::Tool", s); }
QString home() { return QDir::homePath(); }
QString entriesDir() { return home() + QStringLiteral("/.local/share/applications"); }
QString runDir() { return qEnvironmentVariable("XDG_RUNTIME_DIR", QStringLiteral("/run/user/%1").arg(::getuid())); }
QString boxData(const QString &box) { return home() + QStringLiteral("/.local/share/zirah/boxes/") + box; }
QString boxHome(const QString &box) { return home() + QStringLiteral("/Linux files/") + box; }
QString flatpakData(const QString &id) { return home() + QStringLiteral("/.var/app/") + id; }
QString flatpakDir(const QString &id)
{
    for (const QString &base : {QStringLiteral("/var/lib/flatpak/app/"), home() + QStringLiteral("/.local/share/flatpak/app/")})
        if (QFileInfo::exists(base + id + QStringLiteral("/current/active"))) return base + id + QStringLiteral("/current/active");
    return {};
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(8 << 20)).object() : QJsonObject();
}

QHash<QString, QString> readEntry(const QString &path)
{
    QHash<QString, QString> kv;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return kv;
    bool main = false;
    for (const QByteArray &raw : f.read(256 << 10).split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(u'[')) {
            main = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        const qsizetype eq = line.indexOf(u'=');
        if (main && eq > 0 && !line.startsWith(u'#') && !kv.contains(line.left(eq).trimmed())) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}

// The entries of one box's apps: file name → its lines
QMap<QString, QHash<QString, QString>> boxEntries(const QString &box)
{
    QMap<QString, QHash<QString, QString>> out;
    for (const QString &f : QDir(entriesDir()).entryList({QStringLiteral("*.desktop")}, QDir::Files)) {
        const QHash<QString, QString> kv = readEntry(entriesDir() + u'/' + f);
        if (kv.value(QStringLiteral("X-Zirah-Box")) == box) out.insert(f.chopped(8), kv);
    }
    return out;
}

QJsonObject lastLine(const QByteArray &out)
{
    const QList<QByteArray> lines = out.trimmed().split('\n');
    return QJsonDocument::fromJson(lines.value(lines.size() - 1)).object();
}

QJsonObject windowsState(const QString &id) { return lastLine(output({QStringLiteral("/usr/bin/zirah-windows"), QStringLiteral("state"), id})); }

// "Version" of a package in dpkg's own list
QHash<QString, QString> debVersions(const QString &root)
{
    QHash<QString, QString> out;
    QFile f(root + QStringLiteral("/var/lib/dpkg/status"));
    if (!f.open(QIODevice::ReadOnly)) return out;
    QString package;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.startsWith("Package: ")) package = QString::fromUtf8(line.mid(9)).trimmed();
        else if (line.startsWith("Version: ") && !package.isEmpty()) out.insert(package, QString::fromUtf8(line.mid(9)).trimmed());
    }
    return out;
}

// "1:2.4-1+b1" → "2.4"
QString plainVersion(QString v)
{
    v = v.section(u':', -1);
    const qsizetype dash = v.lastIndexOf(u'-');
    if (dash > 0) v.truncate(dash);
    return v;
}

// ---- A Windows app ----------------------------------------------------------------

class WindowsLocker : public Locker
{
  public:
    WindowsLocker(const Key &key, const QJsonObject &state) : m_key(key), m_state(state) {}

    QList<Part> parts() override
    {
        Part drive{QStringLiteral("drive"), m_state.value(QLatin1String("drive")).toString(), {}};
        // Big files an app only reads (a game's) aren't copied while they stay as
        // they are for a day; everything else is
        drive.rules.share = [](const QByteArray &, qint64 size) { return size >= 64LL << 20; };
        drive.rules.shareAge = 24 * 60 * 60;
        drive.rules.skip = [](const QByteArray &path, bool folder) {
            const QByteArray p = path.toLower();
            return folder && (p == "drive_c/windows/temp" || (p.startsWith("drive_c/users/") && (p.endsWith("/temp") || p.endsWith("/appdata/local/crashdumps") || p.endsWith("/appdata/local/microsoft/windows/inetcache"))));
        };
        return {drive};
    }

    QJsonObject state() override
    {
        const QJsonObject s = windowsState(m_key.id);
        return {{"version", s.value(QLatin1String("version"))}, {"app", s.value(QLatin1String("app"))}};
    }

    bool close(QString *why) override { return m_hold.close(m_key, why); }

    void finish(const QJsonObject &to) override
    {
        output({QStringLiteral("/usr/bin/zirah-windows"), QStringLiteral("restored"), m_key.id}, nullptr, 30000, QJsonDocument(to.value(QLatin1String("app")).toObject()).toJson(QJsonDocument::Compact));
    }

    bool starts(QString *why) override
    {
        m_hold.letGo();
        return startsWell(m_key, why);
    }

  private:
    Key m_key;
    QJsonObject m_state;
    Hold m_hold;
};

// ---- A Zirah Store app -------------------------------------------------------------

class StoreLocker : public Locker
{
  public:
    explicit StoreLocker(const Key &key) : m_key(key) {}

    QList<Part> parts() override
    {
        Part data{QStringLiteral("data"), flatpakData(m_key.id), {}};
        data.rules.share = [](const QByteArray &, qint64 size) { return size >= 64LL << 20; };
        data.rules.shareAge = 24 * 60 * 60;
        data.rules.skip = [](const QByteArray &path, bool folder) { return folder && path == "cache"; };
        return {data};
    }

    QJsonObject state() override { return {{"version", aboutApp(m_key).version}, {"commit", commit()}}; }
    bool close(QString *why) override { return m_hold.close(m_key, why); }
    void wishes(const QJsonObject &extra) override { m_skip = extra.value(QLatin1String("skip")).toBool(); }

    bool program(const QJsonObject &to, QString *why) override
    {
        const QString wanted = to.value(QLatin1String("commit")).toString();
        if (wanted.isEmpty() || wanted == commit()) return true;
        QStringList run{QStringLiteral("/usr/bin/pkexec"), QStringLiteral("/usr/libexec/zirah-store-helper"), QStringLiteral("backto"), m_key.id, wanted};
        if (m_skip) run << QStringLiteral("--skip");
        bool ok = false;
        const QByteArray out = output(run, &ok, 60 * 60 * 1000);
        if (ok && commit() == wanted) return true;
        *why = tr("Its version of that day couldn’t be brought back. That needs the internet.");
        std::fprintf(stderr, "zirah-diary: %s\n", out.right(600).constData());
        return false;
    }

    bool skips(bool on) override
    {
        QStringList run{QStringLiteral("/usr/bin/pkexec"), QStringLiteral("/usr/libexec/zirah-store-helper"), QStringLiteral("backto"), m_key.id, commit()};
        if (on) run << QStringLiteral("--skip");
        bool ok = false;
        output(run, &ok, 5 * 60 * 1000);
        return ok;
    }

    // (one started while its folders changed places still has the old ones)
    void finish(const QJsonObject &) override
    {
        QString ignored;
        m_hold.close(m_key, &ignored);
    }

    bool starts(QString *why) override
    {
        m_hold.letGo();
        return startsWell(m_key, why);
    }

  private:
    QString commit() const { return QFileInfo(QFileInfo(flatpakDir(m_key.id)).symLinkTarget()).fileName(); }
    Key m_key;
    Hold m_hold;
    bool m_skip = false;
};

// ---- A Linux box ------------------------------------------------------------------------

class BoxLocker : public Locker
{
  public:
    BoxLocker(const Key &key, Ways *ways, const QJsonObject &facts, const Ask &ask) : m_key(key), m_ways(ways), m_facts(facts), m_ask(ask) {}

    QList<Part> parts() override
    {
        QList<Part> out;
        Part system{QStringLiteral("system"), m_facts.value(QLatin1String("upper")).toString(), {}};
        // Programs, which the box's package manager puts in place whole
        system.rules.share = [](const QByteArray &path, qint64) {
            for (const char *dir : {"usr/", "opt/", "lib/", "bin/", "sbin/", "lib64/"})
                if (path.startsWith(dir)) return true;
            return false;
        };
        system.rules.skip = [](const QByteArray &path, bool folder) {
            return folder && (path == "tmp" || path == "run" || path == "var/tmp" || path == "var/cache/apt/archives" || path == "var/cache/dnf" || path == "var/cache/libdnf5" || path == "var/cache/pacman/pkg");
        };
        out << system << Part{QStringLiteral("notes"), boxData(m_key.box), {}};
        // Its apps' settings: the hidden folders of its home, each by itself.
        // Files in plain sight there are the person's, and stay.
        QStringList names;
        for (const QFileInfo &f : QDir(boxHome(m_key.box)).entryInfoList({QStringLiteral(".*")}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks)) names << f.fileName();
        for (const QString &p : m_ways->partNames())
            if (p.startsWith(QLatin1String("home.")) && !names.contains(p.mid(4))) names << p.mid(4);
        for (const QString &n : std::as_const(names)) {
            if (n == QLatin1String(".cache") || n.contains(u'/')) continue;
            Part p{QStringLiteral("home") + n, boxHome(m_key.box) + u'/' + n, {}};
            p.rules.share = [](const QByteArray &, qint64 size) { return size >= 64LL << 20; };
            p.rules.shareAge = 24 * 60 * 60;
            p.rules.skip = [](const QByteArray &path, bool folder) { return folder && (path == "share/Trash" || path.endsWith("/Cache") || path.endsWith("/cache2")); };
            out << p;
        }
        return out;
    }

    QJsonObject state() override
    {
        QJsonObject entries, versions = m_facts.value(QLatin1String("versions")).toObject();
        const QHash<QString, QString> debs = debVersions(m_facts.value(QLatin1String("upper")).toString());
        const auto all = boxEntries(m_key.box);
        for (auto it = all.begin(); it != all.end(); ++it) {
            QFile f(entriesDir() + u'/' + it.key() + QStringLiteral(".desktop"));
            if (f.open(QIODevice::ReadOnly)) entries.insert(it.key(), QString::fromUtf8(f.read(256 << 10)));
            const QString package = packageOf(it.key(), it.value());
            if (debs.contains(package)) versions.insert(it.key(), plainVersion(debs.value(package)));
        }
        return {{"base", m_facts.value(QLatin1String("base"))}, {"versions", versions}, {"version", versions.value(m_key.id)}, {"entries", entries}};
    }

    bool close(QString *why) override { return m_ask(QStringLiteral("close"), why); }
    void wishes(const QJsonObject &extra) override { m_skip = extra.value(QLatin1String("skip")).toBool(); }

    bool program(const QJsonObject &to, QString *why) override
    {
        // Made again from another image since (Lockers does, when its walls change):
        // the layer of then doesn't fit on it
        if (to.value(QLatin1String("base")).toString() == m_facts.value(QLatin1String("base")).toString()) return true;
        *why = tr("The box was made again since then, so that day doesn’t fit it any more.");
        return false;
    }

    void finish(const QJsonObject &to) override
    {
        const QHash<QString, QString> was = m_skip ? debVersions(m_ways->folder() + QStringLiteral("/ready/system")) : QHash<QString, QString>();
        const QJsonObject entries = to.value(QLatin1String("entries")).toObject();
        for (const QString &id : boxEntries(m_key.box).keys())
            if (!entries.contains(id)) QFile::remove(entriesDir() + u'/' + id + QStringLiteral(".desktop"));
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if (it.key().contains(u'/')) continue;
            QSaveFile f(entriesDir() + u'/' + it.key() + QStringLiteral(".desktop"));
            if (!f.open(QIODevice::WriteOnly)) continue;
            f.write(it.value().toString().toUtf8());
            f.commit();
        }
        const QString upper = m_facts.value(QLatin1String("upper")).toString();
        const QString package = packageOf(m_key.id, readEntry(entriesDir() + u'/' + m_key.id + QStringLiteral(".desktop")));
        static const QRegularExpression plain(QStringLiteral("^[a-z0-9][a-z0-9+.-]+$")), number(QStringLiteral("^[A-Za-z0-9.+:~-]+$"));
        if (!m_skip) {
            // Left out once, and back by choice now: no longer left out
            if (!plain.match(package).hasMatch()) return;
            const QString now = debVersions(upper).value(package);
            QFile f(upper + QStringLiteral("/etc/apt/preferences.d/zirah-skip-") + QString(package).replace(u'.', u'-'));
            if (now.isEmpty() || !f.open(QIODevice::ReadOnly) || !f.read(4096).contains("\nPin: version " + now.toUtf8() + '\n')) return;
            f.remove();
            return;
        }
        // The version just left isn't taken again: apt skips it, and only it
        if (!plain.match(package).hasMatch() || !number.match(was.value(package)).hasMatch()) return;
        // (the box's administrator's, like dpkg's own lists: the box numbers its accounts in its own way)
        struct stat root{};
        if (::lstat(QFile::encodeName(upper + QStringLiteral("/var/lib/dpkg/status")).constData(), &root) != 0) return;
        for (const char *d : {"/etc", "/etc/apt", "/etc/apt/preferences.d"}) {
            const QByteArray folder = QFile::encodeName(upper + QLatin1String(d));
            if (::mkdir(folder.constData(), 0755) != 0) continue;
            ::chmod(folder.constData(), 0755);
            if (::lchown(folder.constData(), root.st_uid, root.st_gid) != 0) return;
        }
        QSaveFile f(upper + QStringLiteral("/etc/apt/preferences.d/zirah-skip-") + QString(package).replace(u'.', u'-'));
        if (!f.open(QIODevice::WriteOnly)) return;
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
        f.write(QStringLiteral("# Put back by its diary: this version isn't taken again, a newer one is\nPackage: %1\nPin: version %2\nPin-Priority: -1\n").arg(package, was.value(package)).toUtf8());
        if (f.commit() && ::lchown(QFile::encodeName(f.fileName()).constData(), root.st_uid, root.st_gid) != 0) QFile::remove(f.fileName());
    }

    bool starts(QString *why) override { return m_ask(QStringLiteral("start"), why); }

    bool skips(bool on) override
    {
        const QString package = packageOf(m_key.id, readEntry(entriesDir() + u'/' + m_key.id + QStringLiteral(".desktop")));
        static const QRegularExpression plain(QStringLiteral("^[a-z0-9][a-z0-9+.-]+$"));
        if (!plain.match(package).hasMatch()) return false;
        // (a name apt passes over without a word)
        const QByteArray on_ = QFile::encodeName(m_facts.value(QLatin1String("upper")).toString() + QStringLiteral("/etc/apt/preferences.d/zirah-skip-") + QString(package).replace(u'.', u'-'));
        const QByteArray off = on_ + ".disabled";
        return ::rename((on ? off : on_).constData(), (on ? on_ : off).constData()) == 0 || ::access((on ? on_ : off).constData(), F_OK) == 0;
    }

  private:
    // The package an app came with: as its entry says, or by dpkg's lists of files
    QString packageOf(const QString &desktop, const QHash<QString, QString> &kv)
    {
        if (const QString p = kv.value(QStringLiteral("X-Zirah-Box-Package")); !p.isEmpty()) return p;
        if (const auto it = m_packages.constFind(desktop); it != m_packages.constEnd()) return *it;
        QString found;
        const QByteArray line = "/usr/share/applications/" + kv.value(QStringLiteral("X-Zirah-Box-App")).toUtf8() + ".desktop\n";
        QDir info(m_facts.value(QLatin1String("upper")).toString() + QStringLiteral("/var/lib/dpkg/info"));
        for (const QString &f : info.entryList({QStringLiteral("*.list")}, QDir::Files)) {
            QFile l(info.filePath(f));
            if (l.open(QIODevice::ReadOnly) && l.readAll().contains(line)) {
                found = f.chopped(5).section(u':', 0, 0);
                break;
            }
        }
        m_packages.insert(desktop, found);
        return found;
    }

    Key m_key;
    Ways *m_ways;
    QJsonObject m_facts;
    Ask m_ask;
    bool m_skip = false;
    QHash<QString, QString> m_packages;
};
}

QString waysRoot() { return home() + QStringLiteral("/.local/share/zirah/ways"); }

QByteArray output(const QStringList &command, bool *ok, int ms, const QByteArray &in)
{
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    env.remove(QStringLiteral("INVOCATION_ID"));   // (zirah-box: what Podman leaves running isn't this service's)
    p.setProcessEnvironment(env);
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p.start(command.first(), command.mid(1));
    if (ok) *ok = false;
    if (!p.waitForStarted(5000)) return {};
    if (!in.isEmpty()) p.write(in);
    p.closeWriteChannel();
    if (!p.waitForFinished(ms)) {
        p.kill();
        p.waitForFinished(2000);
        return {};
    }
    if (ok) *ok = p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    return p.readAllStandardOutput();
}

About aboutApp(const Key &key)
{
    About a;
    if (key.kind == Kind::Windows) {
        const QJsonObject s = windowsState(key.id);
        a.here = s.value(QLatin1String("done")).toBool();
        a.name = s.value(QLatin1String("name")).toString();
        a.icon = s.value(QLatin1String("icon")).toString();
        a.version = s.value(QLatin1String("version")).toString();
        a.since = QDateTime::fromString(s.value(QLatin1String("made")).toString(), Qt::ISODate).toSecsSinceEpoch();
        a.start = {QStringLiteral("/usr/bin/zirah-windows"), QStringLiteral("run"), key.id};
    } else if (key.kind == Kind::Flatpak) {
        const QString dir = flatpakDir(key.id);
        a.here = !dir.isEmpty();
        const QString exported = QFileInfo(dir).path() + QStringLiteral("/active/export/share/applications/") + key.id + QStringLiteral(".desktop");
        const QHash<QString, QString> kv = readEntry(exported);
        a.name = kv.value(QStringLiteral("Name"), key.id.section(u'.', -1));
        a.icon = kv.value(QStringLiteral("Icon"), key.id);
        // Its version, from what its makers say about it
        if (a.here) {
            for (const QByteArray &line : output({QStringLiteral("/usr/bin/flatpak"), QStringLiteral("info"), key.id}).split('\n'))
                if (const QByteArray t = line.trimmed(); t.startsWith("Version:")) a.version = QString::fromUtf8(t.mid(8)).trimmed();
            const QJsonArray history = readJson(QStringLiteral("/var/lib/zirah-store/history.json")).value(key.id).toArray();
            for (const QJsonValue &v : history)
                if (v[QLatin1String("kind")].toString() == QLatin1String("install")) a.since = qint64(v[QLatin1String("when")].toDouble());
        }
        a.start = {QStringLiteral("/usr/bin/flatpak"), QStringLiteral("run"), key.id};
    } else if (key.kind == Kind::Box) {
        const auto all = boxEntries(key.box);
        a.here = QFileInfo::exists(boxHome(key.box));
        // (the two that Zirah itself puts apps in, by the names it shows everywhere)
        a.name = key.box == QLatin1String("debian-apps") ? tr("Debian apps box") : key.box == QLatin1String("fedora-apps") ? tr("Fedora box") : key.box;
        a.icon = QStringLiteral("org.zirah.Lockers");
        a.start = {QStringLiteral("/usr/bin/zirah-box"), QStringLiteral("start"), key.box};
        for (auto it = all.begin(); it != all.end(); ++it) {
            a.system = it->value(QStringLiteral("X-Zirah-Box-System"));
            a.letter = it->value(QStringLiteral("X-Zirah-Box-Letter")).left(1);
            a.hue = it->value(QStringLiteral("X-Zirah-Box-Hue"));
            if (it.key() != key.id) {
                a.shared << it->value(QStringLiteral("Name"));
                continue;
            }
            a.name = it->value(QStringLiteral("Name"));
            a.icon = it->value(QStringLiteral("Icon"));
            a.since = QFileInfo(entriesDir() + u'/' + it.key() + QStringLiteral(".desktop")).birthTime().toSecsSinceEpoch();
            a.start = {QStringLiteral("/usr/bin/zirah-box"), QStringLiteral("run"), key.box};
            for (QString w : QProcess::splitCommand(it->value(QStringLiteral("Exec"))).mid(3))
                if (!w.startsWith(u'%')) a.start << w.replace(QLatin1String("%%"), QLatin1String("%"));
        }
        if (!key.id.isEmpty() && !all.contains(key.id)) a.here = false;
        a.shared.removeDuplicates();
    }
    return a;
}

Key keyOfEntry(const QString &desktopId)
{
    QString id = desktopId;
    if (id.endsWith(QLatin1String(".desktop"))) id.chop(8);
    if (id.isEmpty() || id.contains(u'/')) return {};
    if (const QHash<QString, QString> kv = readEntry(entriesDir() + u'/' + id + QStringLiteral(".desktop")); !kv.isEmpty()) {
        if (kv.contains(QStringLiteral("X-Zirah-Windows"))) return parseKey(QStringLiteral("windows:") + kv.value(QStringLiteral("X-Zirah-Windows")));
        if (kv.contains(QStringLiteral("X-Zirah-Box"))) return parseKey(QStringLiteral("box:") + kv.value(QStringLiteral("X-Zirah-Box")) + u':' + id);
    }
    for (const QString &base : {QStringLiteral("/var/lib/flatpak"), home() + QStringLiteral("/.local/share/flatpak")}) {
        const QString app = readEntry(base + QStringLiteral("/exports/share/applications/") + id + QStringLiteral(".desktop")).value(QStringLiteral("X-Flatpak"));
        if (!app.isEmpty()) return parseKey(QStringLiteral("flatpak:") + app);
    }
    return {};
}

bool inUse(const Key &key)
{
    if (key.kind == Kind::Windows) return windowsState(key.id).value(QLatin1String("running")).toBool();
    if (key.kind == Kind::Flatpak) {
        for (const QByteArray &line : output({QStringLiteral("/usr/bin/flatpak"), QStringLiteral("ps"), QStringLiteral("--columns=application")}).split('\n'))
            if (line.trimmed() == key.id.toUtf8()) return true;
        return false;
    }
    if (key.kind == Kind::Box) {
        const QByteArray id = output({QStringLiteral("/usr/bin/podman"), QStringLiteral("container"), QStringLiteral("inspect"), QStringLiteral("--format"), QStringLiteral("{{.Id}}"), key.box}).trimmed();
        return !id.isEmpty() && lockers::boxUse(QString::fromLatin1(id)).any();
    }
    return false;
}

QStringList lockersHere()
{
    QStringList out;
    const QString apps = home() + QStringLiteral("/.local/share/zirah/windows/apps");
    for (const QString &id : QDir(apps).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (QFileInfo::exists(apps + u'/' + id + QStringLiteral("/app.json"))) out << QStringLiteral("windows:") + id;
    for (const QString &base : {QStringLiteral("/var/lib/flatpak/app"), home() + QStringLiteral("/.local/share/flatpak/app")})
        for (const QString &id : QDir(base).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) out << QStringLiteral("flatpak:") + id;
    for (const QString &box : QDir(home() + QStringLiteral("/Linux files")).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) out << QStringLiteral("box:") + box;
    out.removeIf([](const QString &k) { return !parseKey(k).valid(); });
    out.removeDuplicates();
    return out;
}

QJsonObject boxFacts(const QString &box)
{
    bool ok = false;
    const QByteArray out = output({QStringLiteral("/usr/bin/podman"), QStringLiteral("container"), QStringLiteral("inspect"), box}, &ok);
    const QJsonObject c = QJsonDocument::fromJson(out).array().at(0).toObject();
    const QJsonObject driver = c.value(QLatin1String("GraphDriver")).toObject(), data = driver.value(QLatin1String("Data")).toObject();
    const QJsonObject labels = c.value(QLatin1String("Config")).toObject().value(QLatin1String("Labels")).toObject();
    const QString upper = data.value(QLatin1String("UpperDir")).toString();
    if (!ok || driver.value(QLatin1String("Name")).toString() != QLatin1String("overlay") || labels.value(QLatin1String("org.zirah.box")).toString() != QLatin1String("1")) return {};
    // (only Podman's own folder in this home: what's put back there changes places with a copy)
    if (!upper.startsWith(home() + QStringLiteral("/.local/share/containers/storage/overlay/")) || upper.contains(QLatin1String("/../"))) return {};
    const bool running = c.value(QLatin1String("State")).toObject().value(QLatin1String("Running")).toBool();
    QJsonObject versions;
    if (running) {
        // Debian's are read from its files (BoxLocker::state); rpm is asked
        const auto all = boxEntries(box);
        for (auto it = all.begin(); it != all.end(); ++it) {
            const QString package = it->value(QStringLiteral("X-Zirah-Box-Package"));
            if (package.isEmpty() || !it->value(QStringLiteral("X-Zirah-Installed")).startsWith(QLatin1String("rpm"))) continue;
            const QByteArray v = output({QStringLiteral("/usr/bin/podman"), QStringLiteral("exec"), box, QStringLiteral("rpm"), QStringLiteral("-q"), QStringLiteral("--qf"), QStringLiteral("%{VERSION}"), package}, &ok).trimmed();
            if (ok && v.size() < 60) versions.insert(it.key(), QString::fromUtf8(v));
        }
    }
    return {{"box", box}, {"id", c.value(QLatin1String("Id"))}, {"upper", upper}, {"base", data.value(QLatin1String("LowerDir"))}, {"running", running}, {"versions", versions}};
}

std::unique_ptr<Locker> openLocker(const Key &key, Ways *ways, const QJsonObject &box, const Ask &ask)
{
    if (key.kind == Kind::Windows) {
        const QJsonObject s = windowsState(key.id);
        if (s.value(QLatin1String("drive")).toString().isEmpty()) return {};
        return std::make_unique<WindowsLocker>(key, s);
    }
    if (key.kind == Kind::Flatpak) return flatpakDir(key.id).isEmpty() ? nullptr : std::make_unique<StoreLocker>(key);
    if (key.kind == Kind::Box && !box.isEmpty()) return std::make_unique<BoxLocker>(key, ways, box, ask);
    return {};
}

// ---- Closing and starting ------------------------------------------------------------------

Hold::~Hold() { letGo(); }

void Hold::letGo()
{
    if (!m_busy.isEmpty()) QFile::remove(m_busy);
    m_busy.clear();
    if (m_fd >= 0) ::close(m_fd);
    m_fd = -1;
}

bool Hold::close(const Key &key, QString *why)
{
    const auto take = [this](const QString &path, int ms) {
        if (m_fd >= 0) return true;
        QDir().mkpath(QFileInfo(path).path());
        const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return false;
        for (int waited = 0; ::flock(fd, LOCK_EX | LOCK_NB) != 0; waited += 100) {
            if (waited >= ms) {
                ::close(fd);
                return false;
            }
            QThread::msleep(100);
        }
        m_fd = fd;
        return true;
    };
    bool ok = false;
    if (key.kind == Kind::Windows) {
        const QJsonObject r = lastLine(output({QStringLiteral("/usr/bin/zirah-windows"), QStringLiteral("stop"), key.id}, &ok));
        // Its door's lock: a start waits there until this is done (src/windows/wall.cpp)
        if (ok && take(runDir() + QStringLiteral("/zirah-windows/") + key.id + QStringLiteral(".lock"), 10000) && !inUse(key)) return true;
        *why = r.value(QLatin1String("error")).toString(tr("It didn’t close."));
        return false;
    }
    if (key.kind == Kind::Flatpak) {
        for (int i = 0; i < 20; ++i) {
            if (!inUse(key)) return true;
            output({QStringLiteral("/usr/bin/flatpak"), QStringLiteral("kill"), key.id});
            QThread::msleep(i < 4 ? 300 : 1000);
        }
        *why = tr("It didn’t close.");
        return false;
    }
    if (key.kind == Kind::Box) {
        // The box's lock: zirah-box waits for it before it starts anything there
        if (!take(runDir() + QStringLiteral("/zirah-lockers/") + key.box + QStringLiteral(".lock"), 60000)) {
            *why = tr("Something else is being done with this box.");
            return false;
        }
        output({QStringLiteral("/usr/bin/podman"), QStringLiteral("stop"), QStringLiteral("--time"), QStringLiteral("10"), key.box}, &ok, 60000);
        if (ok && !boxFacts(key.box).value(QLatin1String("running")).toBool(true)) {
            // (zirah-box waits longer than its minute while this is here)
            m_busy = runDir() + QStringLiteral("/zirah-lockers/") + key.box + QStringLiteral(".putback");
            QFile busy(m_busy);
            if (busy.open(QIODevice::WriteOnly)) busy.close();
            return true;
        }
        *why = tr("The box didn’t stop.");
        return false;
    }
    return false;
}

bool startsWell(const Key &key, QString *why)
{
    // Without a desktop (a putting back finished at sign-in) there's nothing to start it on
    if (!output({QStringLiteral("/usr/bin/systemctl"), QStringLiteral("--user"), QStringLiteral("show-environment")}).contains("WAYLAND_DISPLAY=")) return true;
    const About a = aboutApp(key);
    if (a.start.isEmpty()) return true;
    const QString unit = QStringLiteral("app-zirah-diary-%1").arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'));
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p.start(QStringLiteral("/usr/bin/systemd-run"), QStringList{QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"), QStringLiteral("--wait"), QStringLiteral("--slice=app.slice"),
                                                                QStringLiteral("--unit=") + unit, QStringLiteral("--setenv=ZIRAH_DIARY_CHECKING=1"), QStringLiteral("--")} + a.start);
    if (!p.waitForStarted(5000)) return true;
    // A Windows app takes longer to be up, so it has longer to fall over
    const bool ended = p.waitForFinished(key.kind == Kind::Windows ? 15000 : 8000);
    if (!ended) {   // up and running: it stays, only the waiting ends
        p.terminate();
        p.waitForFinished(2000);
        return true;
    }
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) return true;   // (it handed over to a copy of itself, or had nothing to show)
    *why = tr("It didn’t start that way either.");
    return false;
}
}
