// zirah-lockers restore NAME COPY [--as NEW | --in-place] (copytool.h)
//
// Beside (the default): a new locker named after the copy's day
// (fedora-45-13dec), its apps "Emacs (13 Dec)"; the locker as it is now stays.
// In place: everything is fetched and made ready first; only then does the
// locker as it is now go (its home folder or folder to the Trash), and the
// copy takes its name. A locker that's no longer here comes back as it was.
#include "copytool.h"
#include "copyplan.h"
#include "vmconfig.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QHash>

#include <cstdio>
#include <unistd.h>

namespace lockers::copytool
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("LockersCopy", s); }

struct Failure
{
    QString why;
};

[[noreturn]] void fail(const QString &why) { throw Failure{why}; }

void stage(const QString &label)
{
    progress().set(QStringLiteral("stage"), label);
    progress().set(QStringLiteral("partRead"), 0);
    progress().set(QStringLiteral("partTotal"), 0);
    progress().write(true);
}

bool containerExists(const QString &name)
{
    return run(QStringLiteral("podman"), {QStringLiteral("container"), QStringLiteral("exists"), name}, 60000).code == 0;
}

// podman rm -f, checked: a container whose keeper is gone stops on the first
// try and goes on the second. Empty when it's gone, else why not.
QString takeOut(const QString &name)
{
    if (!containerExists(name)) return {};
    Ran r = run(QStringLiteral("podman"), {QStringLiteral("rm"), QStringLiteral("-f"), QStringLiteral("--time"), QStringLiteral("20"), name}, 300000);
    if (containerExists(name)) r = run(QStringLiteral("podman"), {QStringLiteral("rm"), QStringLiteral("-f"), name}, 300000);
    if (!containerExists(name)) return {};
    const QString why = r.lastError();
    return why.isEmpty() ? QStringLiteral("podman rm failed") : why;
}

bool volumeExists(const QString &name)
{
    return run(QStringLiteral("podman"), {QStringLiteral("volume"), QStringLiteral("exists"), name}, 60000).code == 0;
}

bool projectExists(const QString &name)
{
    const Ran r = run(QStringLiteral("podman"), {QStringLiteral("ps"), QStringLiteral("-a"), QStringLiteral("-q"), QStringLiteral("--filter"),
                                                 QStringLiteral("label=com.docker.compose.project=") + name}, 60000);
    return r.code == 0 && !r.out.trimmed().isEmpty();
}

bool lockerExists(const QString &kind, const QString &name)
{
    if (kind == QLatin1String("vm")) return QFileInfo::exists(vm::dirOf(name));
    if (kind == QLatin1String("project")) return projectExists(name);
    return containerExists(name);
}

QString runtimeDir()
{
    const QString r = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return r.isEmpty() ? QStringLiteral("/run/user/%1").arg(getuid()) : r;
}

// restic dump of a part's one file, into a program's standard input
void dumpInto(const copies::Part &p, const QString &program, const QStringList &args, const QString &label, QByteArray *output = nullptr)
{
    stage(label);
    QProcess dump, sink;
    dump.setStandardOutputProcess(&sink);
    sink.start(program, args);
    dump.start(QStringLiteral("zirah-backup"), {QStringLiteral("restic"), QStringLiteral("dump"), p.snapshot, p.paths.value(0)});
    if (!dump.waitForStarted(30000) || !sink.waitForStarted(30000)) fail(tr("%1 couldn’t be started").arg(program));
    progress().set(QStringLiteral("partTotal"), p.bytes);
    while (!sink.waitForFinished(1000)) {
        if (sink.state() == QProcess::NotRunning) break;
        dump.waitForFinished(0);
        progress().write();
    }
    dump.waitForFinished(-1);
    if (output) *output = sink.readAllStandardOutput();
    Ran d, s;
    d.code = dump.exitStatus() == QProcess::NormalExit ? dump.exitCode() : -1;
    d.err = dump.readAllStandardError();
    s.code = sink.exitStatus() == QProcess::NormalExit ? sink.exitCode() : -1;
    s.err = sink.readAllStandardError();
    if (d.code != 0) fail(tr("The copy couldn’t be read: %1").arg(d.lastError()));
    if (s.code != 0) fail(QStringLiteral("%1: %2").arg(label, s.lastError()));
}

// restic restore of a part's folders into a folder of its own (beside where they go)
QString restoreInto(const copies::Part &p, const QString &parent, const QString &label, bool sparse = false)
{
    stage(label);
    QDir().mkpath(parent);
    const QString target = parent + QStringLiteral("/.restoring-%1").arg(QCoreApplication::applicationPid());
    QDir(target).removeRecursively();
    QStringList a{QStringLiteral("restic"), QStringLiteral("restore"), p.snapshot, QStringLiteral("--target"), target};
    if (sparse) a << QStringLiteral("--sparse");
    const Ran r = run(QStringLiteral("zirah-backup"), a, 24 * 3600 * 1000);
    if (r.code != 0) {
        QDir(target).removeRecursively();
        fail(tr("The copy couldn’t be read: %1").arg(r.lastError()));
    }
    return target;
}

void moveOrFail(const QString &from, const QString &to)
{
    QDir().mkpath(QFileInfo(to).path());
    if (!QFileInfo::exists(from)) fail(tr("The copy doesn’t hold %1").arg(QFileInfo(to).fileName()));
    if (QFileInfo::exists(to)) fail(tr("%1 is there already").arg(to));
    if (!QDir().rename(from, to)) fail(tr("%1 couldn’t be put in place").arg(to));
}

void toTrash(const QString &path)
{
    if (!QFileInfo::exists(path)) return;
    if (!QFile::moveToTrash(path)) fail(tr("%1 couldn’t be moved to the Trash").arg(path));
}

// ---- Making a container again from its podman command -----------------------------

struct Rewrite
{
    QString oldName, newName, oldImage, newImage;
    QList<QPair<QString, QString>> paths;   // folder → folder (whole path components)
    QHash<QString, QString> volumes;         // saved data → saved data
};

QString rewritePath(const QString &p, const Rewrite &rw)
{
    for (const auto &[from, to] : rw.paths)
        if (p == from || p.startsWith(from + u'/')) return to + p.mid(from.size());
    return p;
}

QStringList makeAgain(const QStringList &cmdIn, const Rewrite &rw, QStringList *notes)
{
    QStringList cmd = cmdIn;
    if (!cmd.isEmpty() && QFileInfo(cmd.first()).fileName() == QLatin1String("podman")) cmd.removeFirst();
    if (!cmd.isEmpty() && cmd.first() == QLatin1String("container")) cmd.removeFirst();
    if (cmd.isEmpty() || (cmd.first() != QLatin1String("run") && cmd.first() != QLatin1String("create"))) fail(tr("Its podman command isn’t one Lockers knows"));
    cmd.first() = QStringLiteral("create");
    int imageAt = -1;
    for (int i = int(cmd.size()) - 1; i > 0; --i)
        if (cmd.at(i) == rw.oldImage) { imageAt = i; break; }
    if (imageAt < 0) fail(tr("Its image isn’t in its podman command"));
    QStringList out{cmd.first()};
    static const QSet<QString> valued{QStringLiteral("-v"), QStringLiteral("--volume"), QStringLiteral("--mount"), QStringLiteral("--name"),
                                      QStringLiteral("--hostname"), QStringLiteral("--label"), QStringLiteral("-l"), QStringLiteral("--device")};
    for (int i = 1; i < imageAt; ++i) {
        QString opt = cmd.at(i), value;
        bool hasValue = false, joined = false;
        if (opt.startsWith(QLatin1String("--")) && opt.contains(u'=')) {
            value = opt.section(u'=', 1);
            opt = opt.section(u'=', 0, 0);
            hasValue = joined = true;
        } else if (valued.contains(opt) && i + 1 < imageAt) {
            value = cmd.at(++i);
            hasValue = true;
        }
        // Started by run -d: made here, started after
        if (opt == QLatin1String("-d") || opt == QLatin1String("--detach")) continue;
        if (opt == QLatin1String("--replace")) continue;
        static const QRegularExpression shortFlags(QStringLiteral("^-[dit]+$"));
        if (shortFlags.match(opt).hasMatch() && opt.contains(u'd')) {
            opt.remove(u'd');
            if (opt.size() > 1) out << opt;
            continue;
        }
        if (!hasValue) {
            out << opt;
            continue;
        }
        if (opt == QLatin1String("--name")) value = rw.newName;
        else if (opt == QLatin1String("--hostname") && value == rw.oldName) value = rw.newName;
        else if (opt == QLatin1String("--label") || opt == QLatin1String("-l")) {
            const QString k = value.section(u'=', 0, 0), v = value.section(u'=', 1);
            value = k + u'=' + rewritePath(v, rw);
        } else if (opt == QLatin1String("-v") || opt == QLatin1String("--volume")) {
            const QString src = value.section(u':', 0, 0), rest = value.mid(src.size());
            if (src.startsWith(u'/')) {
                const QString to = rewritePath(src, rw);
                if (!QFileInfo::exists(to)) {
                    if (notes) *notes << tr("Left out %1: it isn’t on this computer").arg(src);
                    continue;
                }
                value = to + rest;
            } else if (rw.volumes.contains(src)) {
                value = rw.volumes.value(src) + rest;
            }
        } else if (opt == QLatin1String("--mount")) {
            QStringList kv = value.split(u',');
            for (QString &x : kv) {
                const QString k = x.section(u'=', 0, 0), v = x.section(u'=', 1);
                if ((k == QLatin1String("source") || k == QLatin1String("src")) && rw.volumes.contains(v)) x = k + u'=' + rw.volumes.value(v);
                else if (k == QLatin1String("source") || k == QLatin1String("src")) x = k + u'=' + rewritePath(v, rw);
            }
            value = kv.join(u',');
        } else if (opt == QLatin1String("--device")) {
            if (!QFileInfo::exists(value.section(u':', 0, 0))) {
                if (notes) *notes << tr("Left out the device %1: it isn’t on this computer").arg(value.section(u':', 0, 0));
                continue;
            }
        }
        if (joined) out << opt + u'=' + value;
        else out << opt << value;
    }
    out << rw.newImage;
    out << cmd.mid(imageAt + 1);
    return out;
}

// podman import --change … from the image's own settings
QStringList importChanges(const QJsonObject &cfg)
{
    QStringList a;
    const auto change = [&a](const QString &c) { a << QStringLiteral("--change") << c; };
    for (const QJsonValue &v : cfg.value(QLatin1String("Env")).toArray()) change(QStringLiteral("ENV ") + v.toString().section(u'=', 0, 0) + u'=' + v.toString().section(u'=', 1));
    const auto json = [](const QJsonValue &v) { return QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact)); };
    if (!cfg.value(QLatin1String("Entrypoint")).toArray().isEmpty()) change(QStringLiteral("ENTRYPOINT ") + json(cfg.value(QLatin1String("Entrypoint"))));
    if (!cfg.value(QLatin1String("Cmd")).toArray().isEmpty()) change(QStringLiteral("CMD ") + json(cfg.value(QLatin1String("Cmd"))));
    if (!cfg.value(QLatin1String("WorkingDir")).toString().isEmpty()) change(QStringLiteral("WORKDIR ") + cfg.value(QLatin1String("WorkingDir")).toString());
    if (!cfg.value(QLatin1String("User")).toString().isEmpty()) change(QStringLiteral("USER ") + cfg.value(QLatin1String("User")).toString());
    if (!cfg.value(QLatin1String("StopSignal")).toString().isEmpty()) change(QStringLiteral("STOPSIGNAL ") + cfg.value(QLatin1String("StopSignal")).toString());
    const QJsonObject ports = cfg.value(QLatin1String("ExposedPorts")).toObject();
    for (auto it = ports.begin(); it != ports.end(); ++it) change(QStringLiteral("EXPOSE ") + it.key());
    const QJsonObject vols = cfg.value(QLatin1String("Volumes")).toObject();
    for (auto it = vols.begin(); it != vols.end(); ++it) change(QStringLiteral("VOLUME ") + it.key());
    return a;
}

void setPinned(const QString &desktopId)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"), QStringLiteral("SetPinned"));
    m.setArguments({desktopId, true});
    QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
}

void writeText(const QString &path, const QString &text, bool executable = false)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(text.toUtf8());
    if (f.commit() && executable) QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther);
}

class PutBack
{
public:
    PutBack(const copies::Copy &c, const QJsonObject &m, const QString &as, bool inPlace, const QString &day)
        : m_c(c), m_m(m), m_new(as), m_inPlace(inPlace), m_day(day) {}
    QStringList notes;
    void go();

private:
    const copies::Part *part(const QString &name) const { return m_c.part(name); }
    QString newImageName() const
    {
        return QStringLiteral("localhost/zirah-copies/%1:%2").arg(m_new.toLower(), m_c.id.toLower());
    }
    QString importSystem(const QJsonObject &imageConfig);
    void box();
    void container();
    void project();
    void vmachine();
    void startOrSay(const QString &name, bool originalUsesPorts);

    copies::Copy m_c;
    QJsonObject m_m;
    QString m_new;
    bool m_inPlace;
    QString m_day;   // "13 Dec": beside copies' apps are named after it
};

QString PutBack::importSystem(const QJsonObject &imageConfig)
{
    const copies::Part *sys = part(QStringLiteral("system"));
    const QString image = newImageName();
    QByteArray out;
    dumpInto(*sys, QStringLiteral("podman"), QStringList{QStringLiteral("import")} + importChanges(imageConfig) + QStringList{QStringLiteral("-"), image},
             tr("Make it from the copy"), &out);
    return image;
}

void PutBack::startOrSay(const QString &name, bool originalUsesPorts)
{
    const Ran r = run(QStringLiteral("podman"), {QStringLiteral("start"), name}, 300000);
    if (r.code == 0) return;
    if (originalUsesPorts) notes << tr("%1 is made but not started: %2 uses the same ports").arg(name, m_c.locker);
    else notes << tr("%1 is made but didn’t start: %2").arg(name, r.lastError());
}

void PutBack::box()
{
    const QJsonObject inspect = m_m.value(QLatin1String("inspect")).toObject();
    const QString oldHome = m_m.value(QLatin1String("home")).toString();
    const QString newHome = home() + QStringLiteral("/Linux files/") + m_new;
    const QString oldIcons = home() + QStringLiteral("/.local/share/zirah/boxes/") + m_c.locker;
    // Where the backup has them (their real paths when they were copied)
    const QString homeInCopy = m_m.value(QLatin1String("homeInCopy")).toString(oldHome);
    const QString iconsInCopy = m_m.value(QLatin1String("iconsInCopy")).toString(oldIcons);
    const QString newIcons = home() + QStringLiteral("/.local/share/zirah/boxes/") + m_new;
    // 1. Its software, as an image of its own (nothing downloaded)
    const QString image = importSystem(m_m.value(QLatin1String("imageConfig")).toObject());
    // 2. Its home folder, ready beside where it goes
    QString restored;
    if (const copies::Part *h = part(QStringLiteral("home"))) restored = restoreInto(*h, home() + QStringLiteral("/Linux files"), tr("Put its home folder back"));
    // 3. In place: the box as it is now goes
    if (m_inPlace) {
        stage(tr("Take out %1 as it is now").arg(m_c.locker));
        if (const QString why = takeOut(m_c.locker); !why.isEmpty()) fail(tr("%1 couldn’t be taken out: %2").arg(m_c.locker, why));
        toTrash(newHome);
        QDir(newIcons).removeRecursively();
    }
    if (!restored.isEmpty()) {
        if (QFileInfo::exists(restored + homeInCopy)) moveOrFail(restored + homeInCopy, newHome);
        else QDir().mkpath(newHome);
        if (QFileInfo::exists(restored + iconsInCopy)) {
            QDir(newIcons).removeRecursively();
            QDir().mkpath(QFileInfo(newIcons).path());
            QDir().rename(restored + iconsInCopy, newIcons);
        }
        QDir(restored).removeRecursively();
    } else {
        QDir().mkpath(newHome);
    }
    // 4. The box, as it was made
    stage(tr("Make the box from it"));
    Rewrite rw;
    rw.oldName = m_c.locker;
    rw.newName = m_new;
    rw.oldImage = inspect.value(QLatin1String("ImageName")).toString();
    rw.newImage = image;
    rw.paths << qMakePair(oldHome, newHome);
    const QStringList args = makeAgain(inspect.value(QLatin1String("Config")).toObject().value(QLatin1String("CreateCommand")).toVariant().toStringList(), rw, &notes);
    const Ran made = run(QStringLiteral("podman"), args, 300000);
    if (made.code != 0) fail(tr("The box couldn’t be made: %1").arg(made.lastError()));
    const Ran started = run(QStringLiteral("podman"), {QStringLiteral("start"), m_new}, 300000);
    if (started.code == 0) {
        const QString uid = QString::number(getuid()), gid = QString::number(getgid());
        run(QStringLiteral("podman"), {QStringLiteral("exec"), QStringLiteral("--user"), QStringLiteral("root"), m_new, QStringLiteral("sh"), QStringLiteral("-c"),
                                       QStringLiteral("mkdir -p /run/user/%1 && chown %1:%2 /run/user/%1 && chmod 0700 /run/user/%1").arg(uid, gid)}, 120000);
    } else {
        notes << tr("%1 is made but didn’t start: %2").arg(m_new, started.lastError());
    }
    // 5. Its apps in search and on the dock, its commands, its switches
    stage(tr("Bring its apps back"));
    const bool beside = m_new != m_c.locker;
    const QString apps = home() + QStringLiteral("/.local/share/applications/");
    for (const QJsonValue &v : m_m.value(QLatin1String("apps")).toArray()) {
        const QJsonObject a = v.toObject();
        QString file = a.value(QLatin1String("file")).toString(), text = a.value(QLatin1String("text")).toString();
        if (!file.startsWith(QStringLiteral("zirah-box-") + m_c.locker + u'-') || file.contains(u'/')) continue;
        if (beside) {
            file = QStringLiteral("zirah-box-") + m_new + file.mid(QLatin1String("zirah-box-").size() + m_c.locker.size());
            QStringList lines = text.split(u'\n');
            for (QString &l : lines) {
                if (l.startsWith(QLatin1String("Name="))) l += QStringLiteral(" (%1)").arg(m_day);
                else if (l.startsWith(QStringLiteral("Exec=zirah-box run ") + m_c.locker + u' ')) l = QStringLiteral("Exec=zirah-box run ") + m_new + l.mid(QLatin1String("Exec=zirah-box run ").size() + m_c.locker.size());
                else if (l == QStringLiteral("X-Zirah-Box=") + m_c.locker) l = QStringLiteral("X-Zirah-Box=") + m_new;
                else if (l.startsWith(QLatin1String("Icon=")) && l.mid(5).startsWith(oldIcons + u'/')) l = QStringLiteral("Icon=") + newIcons + l.mid(5 + oldIcons.size());
            }
            text = lines.join(u'\n');
        }
        writeText(apps + file, text);
    }
    if (!beside) {
        // Its commands in the terminal (beside, they stay with the box as it is now)
        for (const QJsonValue &v : m_m.value(QLatin1String("commands")).toArray()) {
            const QJsonObject c = v.toObject();
            const QString file = c.value(QLatin1String("file")).toString();
            const QString path = home() + QStringLiteral("/.local/bin/") + file;
            if (file.isEmpty() || file.contains(u'/') || file.startsWith(u'.')) continue;
            if (QFileInfo::exists(path)) {
                QFile f(path);
                if (f.open(QIODevice::ReadOnly) && !f.read(4096).contains(("# zirah-box " + m_c.locker + '\n').toUtf8())) continue;
            }
            writeText(path, c.value(QLatin1String("text")).toString(), true);
        }
    }
    for (const QJsonValue &v : m_m.value(QLatin1String("pinned")).toArray()) {
        QString id = v.toString();
        if (beside) id = QStringLiteral("zirah-box-") + m_new + id.mid(QLatin1String("zirah-box-").size() + m_c.locker.size());
        setPinned(id);
    }
    const QString lk = home() + QStringLiteral("/.config/zirah/lockers/");
    if (m_m.value(QLatin1String("x11")).toBool()) {
        QFile f(lk + QStringLiteral("x11-boxes"));
        QStringList list;
        if (f.open(QIODevice::ReadOnly)) list = QString::fromUtf8(f.readAll()).split(u'\n', Qt::SkipEmptyParts);
        f.close();
        if (!list.contains(m_new)) writeText(lk + QStringLiteral("x11-boxes"), (list << m_new).join(u'\n') + u'\n');
    }
    if (!m_m.value(QLatin1String("idle")).isUndefined() && !m_m.value(QLatin1String("idle")).isNull()) {
        QJsonObject o = readJson(lk + QStringLiteral("box-idle.json"));
        QJsonObject boxes = o.value(QLatin1String("boxes")).toObject();
        boxes.insert(m_new, m_m.value(QLatin1String("idle")));
        o.insert(QStringLiteral("boxes"), boxes);
        writeJson(lk + QStringLiteral("box-idle.json"), o);
    }
    if (m_m.value(QLatin1String("devices")).isObject()) {
        QJsonObject o = readJson(lk + QStringLiteral("box-devices.json"));
        o.insert(m_new, m_m.value(QLatin1String("devices")));
        writeJson(lk + QStringLiteral("box-devices.json"), o);
    }
}

void PutBack::container()
{
    const QJsonObject inspect = m_m.value(QLatin1String("inspect")).toObject();
    const QJsonObject img = m_m.value(QLatin1String("image")).toObject();
    const bool beside = m_new != m_c.locker;
    const QString suffix = beside ? m_new.mid(m_c.locker.size()) : QString();   // "-13dec"
    // 1. Its image: made from the copy, loaded from it, here already, or fetched again by its digest
    QString image;
    if (part(QStringLiteral("system"))) {
        image = importSystem(m_m.value(QLatin1String("imageConfig")).toObject());
    } else {
        const QString id = img.value(QLatin1String("id")).toString(), ref = img.value(QLatin1String("ref")).toString();
        auto idOf = [](const QString &r) {
            const Ran x = run(QStringLiteral("podman"), {QStringLiteral("image"), QStringLiteral("inspect"), QStringLiteral("--format"), QStringLiteral("{{.Id}}"), r}, 60000);
            return x.code == 0 ? QString::fromUtf8(x.out).trimmed() : QString();
        };
        if (!ref.isEmpty() && idOf(ref) == id) image = ref;
        else if (!idOf(id).isEmpty()) image = id;
        else if (const copies::Part *ip = part(QStringLiteral("image"))) {
            dumpInto(*ip, QStringLiteral("podman"), {QStringLiteral("load")}, tr("Its image"));
            image = id;
        } else {
            const QJsonArray digests = img.value(QLatin1String("digests")).toArray();
            if (digests.isEmpty()) fail(tr("Its image isn’t on this computer and wasn’t kept in the copy"));
            stage(tr("Fetch its image"));
            const QString d = digests.first().toString();
            const Ran pulled = run(QStringLiteral("podman"), {QStringLiteral("pull"), QStringLiteral("--quiet"), d}, 3600 * 1000);
            if (pulled.code != 0) fail(tr("Its image couldn’t be fetched: %1").arg(pulled.lastError()));
            image = d;
        }
    }
    // 2. Its secrets, where they aren't here any more
    const QJsonObject secrets = m_m.value(QLatin1String("secrets")).toObject();
    for (auto it = secrets.begin(); it != secrets.end(); ++it)
        if (run(QStringLiteral("podman"), {QStringLiteral("secret"), QStringLiteral("exists"), it.key()}, 30000).code != 0)
            run(QStringLiteral("podman"), {QStringLiteral("secret"), QStringLiteral("create"), it.key(), QStringLiteral("-")}, 30000, it.value().toString().toUtf8());
    // 3. Its saved data
    Rewrite rw;
    rw.oldName = m_c.locker;
    rw.newName = m_new;
    rw.oldImage = inspect.value(QLatin1String("ImageName")).toString();
    rw.newImage = image;
    QList<QPair<QString, const copies::Part *>> data;
    for (const copies::Part &p : m_c.parts)
        if (p.part == QLatin1String("data")) {
            static const QRegularExpression re(QStringLiteral("\\.data-(.+)\\.tar$"));
            const auto mm = re.match(p.paths.value(0));
            if (mm.hasMatch()) data << qMakePair(mm.captured(1), &p);
        }
    for (const auto &[vol, p] : data) rw.volumes.insert(vol, vol + suffix);
    // In place: the container as it is now goes first (its saved data too, if nothing else uses it)
    const QString quadlet = m_m.value(QLatin1String("quadlet")).toString();
    if (m_inPlace) {
        stage(tr("Take out %1 as it is now").arg(m_c.locker));
        // What's used now, before anything goes: if its saved data can't go,
        // it's made again as it is, and nothing is lost
        for (const auto &[vol, p] : data) {
            if (!volumeExists(vol)) continue;
            const Ran users = run(QStringLiteral("podman"), {QStringLiteral("ps"), QStringLiteral("-a"), QStringLiteral("--filter"), QStringLiteral("volume=") + vol,
                                                             QStringLiteral("--format"), QStringLiteral("{{.Names}}")}, 60000);
            QStringList others = QString::fromUtf8(users.out).split(u'\n', Qt::SkipEmptyParts);
            others.removeAll(m_c.locker);
            if (!others.isEmpty())
                fail(tr("Its saved data %1 is used by %2 too, so it can’t be put back in place: put it back beside it").arg(vol, others.join(QStringLiteral(", "))));
        }
        if (!quadlet.isEmpty()) run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("stop"), m_c.locker + QStringLiteral(".service")}, 300000);
        if (const QString why = takeOut(m_c.locker); !why.isEmpty()) fail(tr("%1 couldn’t be taken out: %2").arg(m_c.locker, why));
        for (const auto &[vol, p] : data)
            if (volumeExists(vol)) {
                const Ran r = run(QStringLiteral("podman"), {QStringLiteral("volume"), QStringLiteral("rm"), vol}, 120000);
                if (r.code != 0) fail(tr("Its saved data %1 couldn’t be taken out: %2").arg(vol, r.lastError()));
            }
    }
    for (const auto &[vol, p] : data) {
        const QString to = rw.volumes.value(vol);
        if (volumeExists(to)) fail(tr("Saved data called %1 is here already").arg(to));
        const Ran c = run(QStringLiteral("podman"), {QStringLiteral("volume"), QStringLiteral("create"), to}, 120000);
        if (c.code != 0) fail(tr("Saved data %1 couldn’t be made: %2").arg(to, c.lastError()));
        dumpInto(*p, QStringLiteral("podman"), {QStringLiteral("volume"), QStringLiteral("import"), to, QStringLiteral("-")}, tr("Saved data: %1").arg(to));
    }
    // 4. The container
    stage(tr("Make the container from it"));
    const bool usesPorts = !inspect.value(QLatin1String("HostConfig")).toObject().value(QLatin1String("PortBindings")).toObject().isEmpty();
    const bool originalOn = beside && containerExists(m_c.locker)
                            && run(QStringLiteral("podman"), {QStringLiteral("container"), QStringLiteral("inspect"), QStringLiteral("--format"), QStringLiteral("{{.State.Running}}"), m_c.locker}, 60000).out.trimmed() == "true";
    if (!quadlet.isEmpty()) {
        QStringList lines = quadlet.split(u'\n');
        bool inInstall = false;
        QStringList out;
        for (QString l : lines) {
            if (l.startsWith(u'[')) inInstall = l.trimmed() == QLatin1String("[Install]");
            // A copy beside it doesn't start by itself at login (both would want the same ports)
            if (inInstall && beside) continue;
            if (l.startsWith(QLatin1String("ContainerName="))) l = QStringLiteral("ContainerName=") + m_new;
            else if (l.startsWith(QLatin1String("Image="))) l = QStringLiteral("Image=") + image;
            else if (l.startsWith(QLatin1String("Description="))) l = QStringLiteral("Description=%1 (Lockers)").arg(m_new);
            else if (l.startsWith(QLatin1String("Volume="))) {
                QString v = l.mid(7);
                const bool quoted = v.startsWith(u'"');
                if (quoted) v = v.mid(1);
                const QString src = v.section(u':', 0, 0);
                if (rw.volumes.contains(src)) l = QStringLiteral("Volume=") + (quoted ? QStringLiteral("\"") : QString()) + rw.volumes.value(src) + v.mid(src.size());
            }
            out << l;
        }
        const QString file = home() + QStringLiteral("/.config/containers/systemd/") + m_new + QStringLiteral(".container");
        if (QFileInfo::exists(file) && !m_inPlace) fail(tr("%1 is there already").arg(file));
        writeText(file, out.join(u'\n'));
        run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("daemon-reload")}, 120000);
        if (originalOn && usesPorts) notes << tr("%1 is made but not started: %2 uses the same ports").arg(m_new, m_c.locker);
        else {
            const Ran s = run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("start"), m_new + QStringLiteral(".service")}, 900000);
            if (s.code != 0) notes << tr("%1 didn’t start: %2").arg(m_new, s.lastError());
        }
        return;
    }
    const QStringList args = makeAgain(inspect.value(QLatin1String("Config")).toObject().value(QLatin1String("CreateCommand")).toVariant().toStringList(), rw, &notes);
    const Ran made = run(QStringLiteral("podman"), args, 600000);
    if (made.code != 0) fail(tr("The container couldn’t be made: %1").arg(made.lastError()));
    const bool wasOn = m_m.value(QLatin1String("running")).toBool(true);
    if (originalOn && usesPorts) notes << tr("%1 is made but not started: %2 uses the same ports").arg(m_new, m_c.locker);
    else if (wasOn) startOrSay(m_new, false);
}

void PutBack::project()
{
    const bool beside = m_new != m_c.locker;
    const QString oldDir = m_m.value(QLatin1String("folder")).toString();
    QString newDir = oldDir;
    if (beside || (QFileInfo::exists(oldDir) && !m_inPlace)) newDir = oldDir + QStringLiteral(" (%1)").arg(m_day);
    for (int i = 2; QFileInfo::exists(newDir) && !m_inPlace && i < 100; ++i) newDir = oldDir + QStringLiteral(" (%1, %2)").arg(m_day).arg(i);
    // 1. Its folder
    QString restored, inCopy;
    if (const copies::Part *f = part(QStringLiteral("files"))) {
        restored = restoreInto(*f, QFileInfo(oldDir).path(), tr("Put its folder back"));
        inCopy = f->paths.value(0);
    }
    // 2. In place: the project as it is now goes
    const QJsonObject volumes = m_m.value(QLatin1String("volumes")).toObject();
    const QProcessEnvironment env = [] {
        QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
        e.insert(QStringLiteral("DOCKER_HOST"), QStringLiteral("unix://") + runtimeDir() + QStringLiteral("/podman/podman.sock"));
        return e;
    }();
    if (m_inPlace) {
        stage(tr("Take out %1 as it is now").arg(m_c.locker));
        const Ran ids = run(QStringLiteral("podman"), {QStringLiteral("ps"), QStringLiteral("-a"), QStringLiteral("-q"), QStringLiteral("--filter"), QStringLiteral("label=com.docker.compose.project=") + m_c.locker}, 60000);
        const QStringList list = QString::fromUtf8(ids.out).split(u'\n', Qt::SkipEmptyParts);
        for (const QString &id : list)
            if (const QString why = takeOut(id); !why.isEmpty()) fail(tr("%1 couldn’t be taken out: %2").arg(m_c.locker, why));
        for (auto it = volumes.begin(); it != volumes.end(); ++it)
            if (volumeExists(it.key())) {
                const Ran r = run(QStringLiteral("podman"), {QStringLiteral("volume"), QStringLiteral("rm"), it.key()}, 120000);
                if (r.code != 0) fail(tr("Its saved data %1 couldn’t be taken out (another container uses it?): %2").arg(it.key(), r.lastError()));
            }
        if (!restored.isEmpty()) toTrash(newDir);
    }
    if (!restored.isEmpty()) {
        moveOrFail(restored + inCopy, newDir);
        QDir(restored).removeRecursively();
    }
    // 3. Its saved data, named as compose names it (PROJECT_VOLUME)
    for (const copies::Part &p : m_c.parts) {
        if (p.part != QLatin1String("data")) continue;
        static const QRegularExpression re(QStringLiteral("\\.data-(.+)\\.tar$"));
        const auto mm = re.match(p.paths.value(0));
        if (!mm.hasMatch()) continue;
        const QString old = mm.captured(1), inCompose = volumes.value(old).toString();
        const QString to = inCompose.isEmpty() ? old + (beside ? m_new.mid(m_c.locker.size()) : QString()) : m_new + u'_' + inCompose;
        if (volumeExists(to)) fail(tr("Saved data called %1 is here already").arg(to));
        QStringList a{QStringLiteral("volume"), QStringLiteral("create")};
        if (!inCompose.isEmpty()) a << QStringLiteral("--label") << QStringLiteral("com.docker.compose.project=") + m_new << QStringLiteral("--label") << QStringLiteral("com.docker.compose.volume=") + inCompose;
        const Ran c = run(QStringLiteral("podman"), a << to, 120000);
        if (c.code != 0) fail(tr("Saved data %1 couldn’t be made: %2").arg(to, c.lastError()));
        dumpInto(p, QStringLiteral("podman"), {QStringLiteral("volume"), QStringLiteral("import"), to, QStringLiteral("-")}, tr("Saved data: %1").arg(to));
    }
    // 4. Its containers, by compose (fetched again where they aren't here)
    stage(tr("Make its containers"));
    QStringList files;
    for (const QString &f : m_m.value(QLatin1String("files")).toString().split(u',', Qt::SkipEmptyParts))
        files << (f == oldDir || f.startsWith(oldDir + u'/') ? newDir + f.mid(oldDir.size()) : f);
    if (files.isEmpty() || !QFileInfo::exists(files.first())) {
        notes << tr("Its saved data is back; its compose file isn’t in the copy, so open the project in Lockers to start it");
        return;
    }
    QStringList a;
    for (const QString &f : files) a << QStringLiteral("-f") << f;
    a << QStringLiteral("-p") << m_new;
    const bool originalOn = beside && projectExists(m_c.locker);
    a << (originalOn || !m_m.value(QLatin1String("running")).toBool() ? QStringLiteral("create") : QStringLiteral("up")) ;
    if (a.last() == QLatin1String("up")) a << QStringLiteral("-d");
    QProcess p;
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(newDir);
    p.start(QStringLiteral("docker-compose"), a);
    p.waitForFinished(3600 * 1000);
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        Ran r;
        r.code = p.exitCode();
        r.err = p.readAllStandardError();
        notes << tr("Its containers weren’t all made: %1").arg(r.lastError());
    } else if (originalOn) {
        notes << tr("%1 is made but not started, as %2 is here too").arg(m_new, m_c.locker);
    }
    // Lockers lists it under Projects (its file, as Open project does)
    QJsonObject settings = readJson(home() + QStringLiteral("/.config/zirah/lockers.json"));
    QJsonObject projects = settings.value(QLatin1String("projects")).toObject();
    projects.insert(m_new, files.first());
    settings.insert(QStringLiteral("projects"), projects);
    writeJson(home() + QStringLiteral("/.config/zirah/lockers.json"), settings);
}

void PutBack::vmachine()
{
    const QString oldDir = m_m.value(QLatin1String("folder")).toString();
    const QString newDir = vm::dirOf(m_new);
    if (m_inPlace && run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("is-active"), QStringLiteral("--quiet"), QStringLiteral("zirah-vm@%1.service").arg(m_c.locker)}, 30000).code == 0)
        fail(tr("Stop %1 first: it can’t be put back in place while it runs").arg(m_c.locker));
    const copies::Part *files = part(QStringLiteral("files"));
    if (!files) fail(tr("The copy doesn’t hold its folder"));
    const QString restored = restoreInto(*files, vm::homeDir(), tr("Put its folder back"));
    QString rawDir;
    if (const copies::Part *disk = part(QStringLiteral("disk"))) rawDir = restoreInto(*disk, vm::homeDir() + QStringLiteral("/.restoring-disk"), tr("Put its disk back"), true);
    if (m_inPlace) {
        stage(tr("Take out %1 as it is now").arg(m_c.locker));
        toTrash(newDir);
    }
    moveOrFail(restored + files->paths.value(0, oldDir), newDir);
    QDir(restored).removeRecursively();
    if (!rawDir.isEmpty()) {
        stage(tr("Make its disk from the copy"));
        const QString raw = rawDir + u'/' + m_c.locker + QStringLiteral(".disk.raw");
        const Ran c = run(vm::qemuImg(), {QStringLiteral("convert"), QStringLiteral("-q"), QStringLiteral("-f"), QStringLiteral("raw"), QStringLiteral("-O"), QStringLiteral("qcow2"),
                                          raw, newDir + QStringLiteral("/disk.qcow2")}, 24 * 3600 * 1000);
        QDir(QFileInfo(rawDir).path()).removeRecursively();
        if (c.code != 0) fail(tr("Its disk couldn’t be made: %1").arg(c.lastError()));
    }
    // vm.json: its name, and the snapshots its disk still holds
    QJsonObject cfg = vm::load(m_new);
    cfg.insert(QStringLiteral("name"), m_new);
    cfg.remove(QStringLiteral("lastError"));
    cfg.remove(QStringLiteral("loadOnStart"));
    if (!m_m.value(QLatin1String("snapshotsKept")).toBool(true)) {
        cfg.insert(QStringLiteral("snapshots"), QJsonArray());
        QDir(newDir + QStringLiteral("/snapshots")).removeRecursively();
        QDir().mkpath(newDir + QStringLiteral("/snapshots"));
    }
    vm::save(m_new, cfg);
    QFile::remove(newDir + QStringLiteral("/.passt.sock"));
}

void PutBack::go()
{
    progress().set(QStringLiteral("what"), QStringLiteral("restore"));
    progress().set(QStringLiteral("name"), m_c.locker);
    progress().set(QStringLiteral("as"), m_new);
    progress().set(QStringLiteral("copy"), m_c.id);
    const QString kind = m_m.value(QLatin1String("kind")).toString();
    if (kind == QLatin1String("box")) box();
    else if (kind == QLatin1String("container")) container();
    else if (kind == QLatin1String("project")) project();
    else if (kind == QLatin1String("vm")) vmachine();
    else fail(tr("Lockers doesn’t know this kind of copy"));
}

// The copy's day: "13dec" for names, "13 Dec" for words (with the year if it isn't this year's)
QPair<QString, QString> dayOf(const QDateTime &utc)
{
    const QDateTime t = utc.toLocalTime();
    const QLocale c = QLocale::c();
    const bool thisYear = t.date().year() == QDate::currentDate().year();
    const QString name = c.toString(t.date(), thisYear ? QStringLiteral("dMMM") : QStringLiteral("dMMMyyyy")).toLower();
    const QString words = QLocale().toString(t.date(), thisYear ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
    return {name, words};
}
}   // namespace

int restoreMain(const QStringList &args)
{
    QString name, copy, as;
    bool inPlace = false;
    for (int i = 0; i < args.size(); ++i) {
        if (args.at(i) == QLatin1String("--in-place")) inPlace = true;
        else if (args.at(i) == QLatin1String("--as") && i + 1 < args.size()) as = args.at(++i);
        else if (name.isEmpty()) name = args.at(i);
        else if (copy.isEmpty()) copy = args.at(i);
    }
    if (!validName(name) || copy.isEmpty() || (!as.isEmpty() && !validName(as)) || (inPlace && !as.isEmpty())) {
        std::fprintf(stderr, "usage: zirah-lockers restore NAME COPY [--as NEW | --in-place]\n");
        return 2;
    }
    const Ran listed = run(QStringLiteral("zirah-backup"), {QStringLiteral("locker"), QStringLiteral("snapshots")}, 600000);
    if (listed.code != 0) {
        say(name, listed.code == DriveMissing ? tr("The backup drive isn’t plugged in") : tr("The backup couldn’t be opened: %1").arg(listed.lastError()));
        return 1;
    }
    copies::Copy found;
    for (const copies::Copy &c : copies::group(copies::parseSnapshots(listed.out)))
        if (c.locker == name && c.id == copy && c.complete()) found = c;
    if (found.id.isEmpty()) {
        say(name, tr("There’s no such copy"));
        return 1;
    }
    const copies::Part *s = found.part(QStringLiteral("settings"));
    const Ran dumped = run(QStringLiteral("zirah-backup"), {QStringLiteral("restic"), QStringLiteral("dump"), s->snapshot, s->paths.value(0)}, 600000);
    const QJsonObject manifest = QJsonDocument::fromJson(dumped.out).object();
    const QString kind = manifest.value(QLatin1String("kind")).toString();
    if (dumped.code != 0 || manifest.value(QLatin1String("name")).toString() != name) {
        say(name, tr("The copy’s settings couldn’t be read"));
        return 1;
    }
    if (kind == QLatin1String("vm") && manifest.value(QLatin1String("arch")).toString() != vm::hostArch())
        say(name, tr("Made on a computer with another kind of chip: it comes back, but starts only on one like it"));
    const auto [dayName, dayWords] = dayOf(found.time);
    const bool here = lockerExists(kind, name);
    if (inPlace && !here) inPlace = false;   // nothing to take the place of: it comes back as it was
    if (as.isEmpty()) {
        if (inPlace || !here) as = name;
        else {
            as = name + u'-' + dayName;
            for (int i = 2; lockerExists(kind, as) && i < 100; ++i) as = name + u'-' + dayName + u'-' + QString::number(i);
        }
    }
    if (kind == QLatin1String("vm") && !vm::validName(as)) as = as.toLower();
    if (as != name && lockerExists(kind, as)) {
        say(name, tr("%1 is here already").arg(as));
        return 1;
    }
    say(name, inPlace ? tr("putting back the copy of %1 in its place").arg(dayWords) : as == name ? tr("bringing back the copy of %1").arg(dayWords)
                                                                                                  : tr("putting back the copy of %1 as %2").arg(dayWords, as));
    PutBack pb(found, manifest, as, inPlace, dayWords);
    QJsonObject state = readJson(stateFile());
    QJsonObject last{{"name", name}, {"copy", copy}, {"as", as}, {"inPlace", inPlace}, {"kind", kind}};
    int code = 0;
    try {
        pb.go();
        last.insert(QStringLiteral("result"), QStringLiteral("ok"));
        for (const QString &n : std::as_const(pb.notes)) say(as, n);
        say(as, tr("is back"));
    } catch (const Failure &f) {
        last.insert(QStringLiteral("result"), QStringLiteral("failed"));
        last.insert(QStringLiteral("why"), f.why);
        say(as, f.why);
        code = 1;
    }
    last.insert(QStringLiteral("notes"), QJsonArray::fromStringList(pb.notes));
    last.insert(QStringLiteral("end"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    state.insert(QStringLiteral("lastRestore"), last);
    writeJson(stateFile(), state);
    progress().clear();
    return code;
}
}
