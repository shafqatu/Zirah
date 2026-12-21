// zirah-lockers backup / copies / copy-settings (copytool.h)
#include "copytool.h"
#include "copyplan.h"
#include "guestagent.h"
#include "nbd.h"
#include "qmp.h"
#include "vmconfig.h"
#include "backupcore.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QSet>
#include <QThread>
#include <QTimer>

#include <csignal>
#include <cstdio>
#include <memory>
#include <optional>
#include <sys/resource.h>
#include <unistd.h>

namespace fb = zirah::backup;

namespace lockers::copytool
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("LockersCopy", s); }

constexpr int kExitSkipped = 75;   // Zirah Jobs: skipped (the drive is away), not failed

// ---- What a locker is ----------------------------------------------------------

struct Locker
{
    QString name, kind;   // box, container, project, vm
    QJsonObject inspect;  // a box's or container's podman inspect
};

QJsonObject podmanInspect(const QString &name)
{
    const Ran r = run(QStringLiteral("podman"), {QStringLiteral("container"), QStringLiteral("inspect"), QStringLiteral("--format"), QStringLiteral("json"), name}, 60000);
    return r.code == 0 ? QJsonDocument::fromJson(r.out).array().first().toObject() : QJsonObject();
}

QJsonArray projectContainers(const QString &project)
{
    const Ran r = run(QStringLiteral("podman"), {QStringLiteral("ps"), QStringLiteral("-a"), QStringLiteral("--format"), QStringLiteral("json"),
                                                 QStringLiteral("--filter"), QStringLiteral("label=com.docker.compose.project=") + project}, 60000);
    return r.code == 0 ? QJsonDocument::fromJson(r.out).array() : QJsonArray();
}

bool vmRunning(const QString &name)
{
    return run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("is-active"), QStringLiteral("--quiet"),
                                              QStringLiteral("zirah-vm@%1.service").arg(name)}, 30000).code == 0;
}

Locker resolve(QString name)
{
    Locker l;
    if (name.startsWith(QLatin1String("project:"))) {
        l.name = name.mid(8);
        if (validName(l.name) && !projectContainers(l.name).isEmpty()) l.kind = QStringLiteral("project");
        return l;
    }
    l.name = name;
    if (!validName(name)) return l;
    if (vm::validName(name) && QFileInfo(vm::dirOf(name) + QStringLiteral("/vm.json")).isFile()) {
        l.kind = QStringLiteral("vm");
        return l;
    }
    l.inspect = podmanInspect(name);
    if (!l.inspect.isEmpty()) {
        const QJsonObject labels = l.inspect.value(QLatin1String("Config")).toObject().value(QLatin1String("Labels")).toObject();
        l.kind = labels.value(QLatin1String("org.zirah.box")).toString() == QLatin1String("1") ? QStringLiteral("box") : QStringLiteral("container");
        return l;
    }
    if (!projectContainers(name).isEmpty()) l.kind = QStringLiteral("project");
    return l;
}

bool running(const QJsonObject &inspect) { return inspect.value(QLatin1String("State")).toObject().value(QLatin1String("Running")).toBool(); }

QStringList createCommand(const QJsonObject &inspect)
{
    QStringList out;
    for (const QJsonValue &v : inspect.value(QLatin1String("Config")).toObject().value(QLatin1String("CreateCommand")).toArray()) out << v.toString();
    return out;
}

QJsonObject imageInspect(const QString &image)
{
    const Ran r = run(QStringLiteral("podman"), {QStringLiteral("image"), QStringLiteral("inspect"), QStringLiteral("--format"), QStringLiteral("json"), image}, 60000);
    return r.code == 0 ? QJsonDocument::fromJson(r.out).array().first().toObject() : QJsonObject();
}

// What podman import needs to make the image's settings again (ENV, CMD…)
QJsonObject imageConfig(const QJsonObject &image)
{
    const QJsonObject c = image.value(QLatin1String("Config")).toObject();
    QJsonObject o;
    for (const char *k : {"Env", "Cmd", "Entrypoint", "WorkingDir", "User", "Labels", "StopSignal", "ExposedPorts", "Volumes"})
        if (c.contains(QLatin1String(k))) o.insert(QLatin1String(k), c.value(QLatin1String(k)));
    return o;
}

QStringList secretsOf(const QStringList &create, const QString &quadlet)
{
    QStringList names;
    for (int i = 0; i + 1 < create.size(); ++i)
        if (create.at(i) == QLatin1String("--secret")) names << create.at(i + 1).section(u',', 0, 0);
    for (const QString &arg : create)
        if (arg.startsWith(QLatin1String("--secret="))) names << arg.mid(9).section(u',', 0, 0);
    for (const QString &line : quadlet.split(u'\n'))
        if (line.startsWith(QLatin1String("Secret="))) names << line.mid(7).trimmed().section(u',', 0, 0);
    names.removeDuplicates();
    return names;
}

// Its value, kept in the copy (in the encrypted backup), so the container can come back on another computer
QString secretValue(const QString &name)
{
    const Ran r = run(QStringLiteral("podman"), {QStringLiteral("secret"), QStringLiteral("inspect"), QStringLiteral("--showsecret"),
                                                 QStringLiteral("--format"), QStringLiteral("{{.SecretData}}"), name}, 30000);
    return r.code == 0 ? QString::fromUtf8(r.out.chopped(r.out.endsWith('\n') ? 1 : 0)) : QString();
}

QString quadletFile(const QString &name) { return home() + QStringLiteral("/.config/containers/systemd/") + name + QStringLiteral(".container"); }

QString readText(const QString &path, qint64 max = 1 << 20)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(max)) : QString();
}

QJsonObject perLocker(const QString &name)
{
    return readJson(settingsFile()).value(QLatin1String("lockers")).toObject().value(name).toObject();
}

// ---- One copy ------------------------------------------------------------------

struct Result
{
    QString name, kind, result = QStringLiteral("failed"), why;
    qint64 seconds = 0, added = 0, read = 0;
    bool busy = false;   // a box where apt or dnf is installing: tried again at the end
};

class CopyRun
{
public:
    CopyRun(const Locker &l, const QString &copy) : m_l(l), m_copy(copy) {}
    Result go();
    QString howWords() const;

private:
    bool putSettings();
    bool putProducer(const QString &part, const QString &file, const QStringList &podmanArgs, const QString &label);
    bool putPaths(const QString &part, const QStringList &paths, const QStringList &excludes, const QString &label);
    bool exportVolumes(const QStringList &volumes);
    bool box();
    bool container();
    bool project();
    bool vmachine();
    bool vmDiskWhileRunning();
    void stage(const QString &label);

    Locker m_l;
    QString m_copy;
    QJsonObject m_manifest;
    QJsonObject m_parts;   // part (or data:VOLUME) → snapshot
    Result m_r;
};

void CopyRun::stage(const QString &label)
{
    progress().set(QStringLiteral("stage"), label);
    progress().set(QStringLiteral("partRead"), 0);
    progress().set(QStringLiteral("partTotal"), 0);
    progress().write(true);
}

bool CopyRun::putProducer(const QString &part, const QString &file, const QStringList &podmanArgs, const QString &label)
{
    stage(label);
    Upload up(m_l.name, part, m_copy, m_l.kind);
    if (!up.startStdin(file)) {
        m_r.why = up.why();
        return false;
    }
    QProcess producer;
    producer.start(QStringLiteral("podman"), podmanArgs);
    if (!producer.waitForStarted(30000)) {
        up.abort();
        m_r.why = tr("podman couldn’t be started");
        return false;
    }
    if (!up.relay(producer) || !up.finish()) {
        m_r.why = label + QStringLiteral(": ") + up.why();
        return false;
    }
    m_parts.insert(part == QLatin1String("data") ? QStringLiteral("data:") + file.chopped(4).mid(5) : part, up.snapshot());
    m_r.added += up.added();
    m_r.read += up.bytes();
    return true;
}

bool CopyRun::putPaths(const QString &part, const QStringList &paths, const QStringList &excludes, const QString &label)
{
    stage(label);
    Upload up(m_l.name, part, m_copy, m_l.kind);
    if (!up.startPaths(paths, excludes) || !up.finish()) {
        m_r.why = label + QStringLiteral(": ") + up.why();
        return false;
    }
    m_parts.insert(part, up.snapshot());
    m_r.added += up.added();
    m_r.read += up.bytes();
    return true;
}

bool CopyRun::putSettings()
{
    stage(tr("Settings"));
    m_manifest.insert(QStringLiteral("format"), 1);
    m_manifest.insert(QStringLiteral("name"), m_l.name);
    m_manifest.insert(QStringLiteral("kind"), m_l.kind);
    m_manifest.insert(QStringLiteral("copy"), m_copy);
    m_manifest.insert(QStringLiteral("made"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    m_manifest.insert(QStringLiteral("computer"), QHostInfo::localHostName());
    m_manifest.insert(QStringLiteral("arch"), vm::hostArch());
    m_manifest.insert(QStringLiteral("parts"), m_parts);
    Upload up(m_l.name, QStringLiteral("settings"), m_copy, m_l.kind);
    if (!up.startStdin(QStringLiteral("settings.json")) || !up.write(QJsonDocument(m_manifest).toJson(QJsonDocument::Indented)) || !up.finish()) {
        m_r.why = tr("Settings: ") + up.why();
        return false;
    }
    m_r.added += up.added();
    return true;
}

bool CopyRun::exportVolumes(const QStringList &volumes)
{
    for (const QString &v : volumes)
        if (!putProducer(QStringLiteral("data"), QStringLiteral("data-") + v + QStringLiteral(".tar"), {QStringLiteral("volume"), QStringLiteral("export"), v}, tr("Saved data: %1").arg(v)))
            return false;
    return true;
}

const QStringList &packageManagers()
{
    static const QStringList pm{QStringLiteral("apt"), QStringLiteral("apt-get"), QStringLiteral("dpkg"), QStringLiteral("dnf"), QStringLiteral("dnf5"),
                                QStringLiteral("rpm"), QStringLiteral("yum"), QStringLiteral("pacman"), QStringLiteral("zypper"), QStringLiteral("apk"),
                                QStringLiteral("unattended-upgr"), QStringLiteral("packagekitd")};
    return pm;
}

QString installing(const QString &box)
{
    const Ran r = run(QStringLiteral("podman"), {QStringLiteral("top"), box, QStringLiteral("comm")}, 30000);
    if (r.code != 0) return {};
    for (const QString &line : QString::fromUtf8(r.out).split(u'\n').mid(1))
        if (packageManagers().contains(line.trimmed())) return line.trimmed();
    return {};
}

bool CopyRun::box()
{
    const QJsonObject cfg = m_l.inspect.value(QLatin1String("Config")).toObject();
    const QJsonObject labels = cfg.value(QLatin1String("Labels")).toObject();
    const bool on = running(m_l.inspect);
    if (on) {
        const QString pm = installing(m_l.name);
        if (!pm.isEmpty()) {
            m_r.busy = true;
            m_r.why = tr("Busy: %1 is installing in it").arg(pm);
            return false;
        }
    }
    const QString boxHome = labels.value(QLatin1String("org.zirah.box.home")).toString(home() + QStringLiteral("/Linux files/") + m_l.name);
    QJsonObject image = imageInspect(m_l.inspect.value(QLatin1String("Image")).toString());
    m_manifest.insert(QStringLiteral("inspect"), m_l.inspect);
    m_manifest.insert(QStringLiteral("imageConfig"), imageConfig(image));
    m_manifest.insert(QStringLiteral("running"), on);
    m_manifest.insert(QStringLiteral("home"), boxHome);
    // Its apps in search and on the dock, and its commands in the terminal
    QJsonArray apps, commands;
    for (const QFileInfo &fi : QDir(home() + QStringLiteral("/.local/share/applications")).entryInfoList({QStringLiteral("zirah-box-") + m_l.name + QStringLiteral("-*.desktop")}, QDir::Files)) {
        const QString text = readText(fi.filePath(), 65536);
        if (text.contains(QStringLiteral("\nX-Zirah-Box=") + m_l.name + u'\n')) apps << QJsonObject{{"file", fi.fileName()}, {"text", text}};
    }
    for (const QFileInfo &fi : QDir(home() + QStringLiteral("/.local/bin")).entryInfoList(QDir::Files)) {
        if (fi.size() > 4096) continue;
        const QString text = readText(fi.filePath(), 4096);
        if (text.contains(QStringLiteral("# zirah-box ") + m_l.name + u'\n')) commands << QJsonObject{{"file", fi.fileName()}, {"text", text}};
    }
    m_manifest.insert(QStringLiteral("apps"), apps);
    m_manifest.insert(QStringLiteral("commands"), commands);
    // Pinned to the dock (the shell's list)
    const QString shell = readText(home() + QStringLiteral("/.config/zirah/shell.json"));
    QJsonArray pinned;
    for (const QJsonValue &v : QJsonDocument::fromJson(shell.toUtf8()).object().value(QLatin1String("pinned")).toArray())
        if (v.toString().startsWith(QStringLiteral("zirah-box-") + m_l.name + u'-')) pinned << v;
    m_manifest.insert(QStringLiteral("pinned"), pinned);
    // Its switches in Lockers: X11, when to stop, devices
    const QString lk = home() + QStringLiteral("/.config/zirah/lockers/");
    m_manifest.insert(QStringLiteral("x11"), readText(lk + QStringLiteral("x11-boxes")).split(u'\n').contains(m_l.name));
    m_manifest.insert(QStringLiteral("idle"), readJson(lk + QStringLiteral("box-idle.json")).value(QLatin1String("boxes")).toObject().value(m_l.name));
    m_manifest.insert(QStringLiteral("devices"), readJson(lk + QStringLiteral("box-devices.json")).value(m_l.name));

    if (!putProducer(QStringLiteral("system"), QStringLiteral("system.tar"), {QStringLiteral("export"), m_l.name}, tr("Software inside")))
        return false;
    // As their real paths (zirah-backup takes only those)
    QStringList paths;
    const QString homeReal = QFileInfo(boxHome).canonicalFilePath();
    const QString iconsReal = QFileInfo(home() + QStringLiteral("/.local/share/zirah/boxes/") + m_l.name).canonicalFilePath();
    if (!homeReal.isEmpty()) paths << homeReal;
    if (!iconsReal.isEmpty()) paths << iconsReal;
    m_manifest.insert(QStringLiteral("homeInCopy"), homeReal);
    m_manifest.insert(QStringLiteral("iconsInCopy"), iconsReal);
    if (!paths.isEmpty() && !putPaths(QStringLiteral("home"), paths, {homeReal + QStringLiteral("/.cache")}, tr("Home folder")))
        return false;
    return true;
}

QStringList volumesOf(const QJsonObject &inspect)
{
    QStringList out;
    for (const QJsonValue &v : inspect.value(QLatin1String("Mounts")).toArray()) {
        const QJsonObject m = v.toObject();
        if (m.value(QLatin1String("Type")).toString() == QLatin1String("volume")) out << m.value(QLatin1String("Name")).toString();
    }
    out.removeDuplicates();
    return out;
}

// Paused, running or stopped while its saved data is read
struct Hold
{
    QStringList paused;
    QStringList stopped;   // name, or name.service for a Quadlet one
    ~Hold() { release(); }
    void release()
    {
        for (const QString &n : std::as_const(paused)) run(QStringLiteral("podman"), {QStringLiteral("unpause"), n}, 120000);
        for (const QString &n : std::as_const(stopped)) {
            if (n.endsWith(QLatin1String(".service"))) run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("start"), n}, 300000);
            else run(QStringLiteral("podman"), {QStringLiteral("start"), n}, 300000);
        }
        paused.clear();
        stopped.clear();
    }
};

bool CopyRun::container()
{
    const QJsonObject set = perLocker(m_l.name);
    const QString how = set.value(QLatin1String("how")).toString(QStringLiteral("pause"));
    const bool keepChanges = set.value(QLatin1String("changes")).toBool(false);
    const QString imageId = m_l.inspect.value(QLatin1String("Image")).toString();
    const QJsonObject image = imageInspect(imageId);
    QStringList digests;
    for (const QJsonValue &v : image.value(QLatin1String("RepoDigests")).toArray()) digests << v.toString();
    // Built on this computer (nothing to pull it from), or asked for
    const bool keepImage = !keepChanges && (digests.isEmpty() || set.value(QLatin1String("image")).toBool(false));
    const QString quadlet = readText(quadletFile(m_l.name));
    const QStringList create = createCommand(m_l.inspect);
    if (create.isEmpty() && quadlet.isEmpty()) {
        m_r.why = tr("It wasn’t made by Lockers or podman: there’s no command to make it again");
        return false;
    }
    QJsonObject secrets;
    for (const QString &s : secretsOf(create, quadlet)) secrets.insert(s, secretValue(s));
    QStringList volumes = volumesOf(m_l.inspect);
    for (const QJsonValue &v : set.value(QLatin1String("leaveOut")).toArray()) volumes.removeAll(v.toString());

    m_manifest.insert(QStringLiteral("inspect"), m_l.inspect);
    m_manifest.insert(QStringLiteral("imageConfig"), imageConfig(image));
    m_manifest.insert(QStringLiteral("image"), QJsonObject{{"ref", m_l.inspect.value(QLatin1String("ImageName")).toString()}, {"id", imageId},
                                                           {"digests", QJsonArray::fromStringList(digests)}, {"kept", keepImage}});
    m_manifest.insert(QStringLiteral("quadlet"), quadlet);
    m_manifest.insert(QStringLiteral("secrets"), secrets);
    m_manifest.insert(QStringLiteral("volumes"), QJsonArray::fromStringList(volumes));
    m_manifest.insert(QStringLiteral("running"), running(m_l.inspect));
    m_manifest.insert(QStringLiteral("how"), how);

    Hold hold;
    QElapsedTimer held;
    if (running(m_l.inspect) && (!volumes.isEmpty() || keepChanges)) {
        // From the moment it's asked to stop: a program that doesn't answer
        // the stop signal is out of service for podman's 10 s wait too
        held.start();
        if (how == QLatin1String("stop")) {
            const bool q = !quadlet.isEmpty();
            const Ran r = q ? run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("stop"), m_l.name + QStringLiteral(".service")}, 300000)
                            : run(QStringLiteral("podman"), {QStringLiteral("stop"), m_l.name}, 300000);
            if (r.code == 0) hold.stopped << (q ? m_l.name + QStringLiteral(".service") : m_l.name);
        } else if (how != QLatin1String("running")) {
            if (run(QStringLiteral("podman"), {QStringLiteral("pause"), m_l.name}, 60000).code == 0) hold.paused << m_l.name;
        }
    }
    if (!exportVolumes(volumes)) return false;
    if (keepChanges && !putProducer(QStringLiteral("system"), QStringLiteral("system.tar"), {QStringLiteral("export"), m_l.name}, tr("Changes inside it")))
        return false;
    const bool wasHeld = !hold.paused.isEmpty() || !hold.stopped.isEmpty();
    const QString heldHow = !hold.paused.isEmpty() ? tr("paused") : tr("stopped");
    hold.release();
    if (wasHeld) {
        const qint64 secs = qMax<qint64>(1, held.elapsed() / 1000);
        m_manifest.insert(QStringLiteral("heldSeconds"), secs);
        say(m_l.name, tr("%1 for %2 while its saved data was read").arg(heldHow, secondsWords(secs)));
    }
    if (keepImage && !putProducer(QStringLiteral("image"), QStringLiteral("image.tar"), {QStringLiteral("save"), QStringLiteral("--format"), QStringLiteral("oci-archive"), imageId}, tr("Its image")))
        return false;
    return true;
}

bool CopyRun::project()
{
    const QJsonArray containers = projectContainers(m_l.name);
    QString dir, files;
    QJsonArray list;
    QStringList runningOnes;
    for (const QJsonValue &v : containers) {
        const QJsonObject c = v.toObject();
        const QJsonObject labels = c.value(QLatin1String("Labels")).toObject();
        if (dir.isEmpty()) dir = labels.value(QLatin1String("com.docker.compose.project.working_dir")).toString();
        if (files.isEmpty()) files = labels.value(QLatin1String("com.docker.compose.project.config_files")).toString();
        const QString n = c.value(QLatin1String("Names")).toArray().first().toString();
        list << QJsonObject{{"name", n}, {"image", c.value(QLatin1String("Image")).toString()}, {"imageId", c.value(QLatin1String("ImageID")).toString()},
                            {"service", labels.value(QLatin1String("com.docker.compose.service")).toString()}, {"state", c.value(QLatin1String("State")).toString()}};
        if (c.value(QLatin1String("State")).toString() == QLatin1String("running")) runningOnes << n;
    }
    const Ran vr = run(QStringLiteral("podman"), {QStringLiteral("volume"), QStringLiteral("ls"), QStringLiteral("--format"), QStringLiteral("json"),
                                                  QStringLiteral("--filter"), QStringLiteral("label=com.docker.compose.project=") + m_l.name}, 60000);
    QStringList volumes;
    QJsonObject volumeNames;   // the full name → the name in the compose file
    for (const QJsonValue &v : QJsonDocument::fromJson(vr.out).array()) {
        const QJsonObject o = v.toObject();
        const QString n = o.value(QLatin1String("Name")).toString();
        volumes << n;
        volumeNames.insert(n, o.value(QLatin1String("Labels")).toObject().value(QLatin1String("com.docker.compose.volume")).toString());
    }
    for (const QJsonValue &v : perLocker(m_l.name).value(QLatin1String("leaveOut")).toArray()) volumes.removeAll(v.toString());
    m_manifest.insert(QStringLiteral("folder"), dir);
    m_manifest.insert(QStringLiteral("files"), files);
    m_manifest.insert(QStringLiteral("containers"), list);
    m_manifest.insert(QStringLiteral("volumes"), volumeNames);
    m_manifest.insert(QStringLiteral("running"), !runningOnes.isEmpty());
    const QString h = home() + u'/';
    if (!dir.isEmpty() && dir.startsWith(h) && QFileInfo(dir).isDir()) {
        if (!putPaths(QStringLiteral("files"), {QFileInfo(dir).canonicalFilePath()}, {}, tr("Its folder"))) return false;
    } else if (!dir.isEmpty()) {
        say(m_l.name, tr("Its folder %1 isn’t in your home folder: only its saved data is kept").arg(dir));
    }
    Hold hold;
    QElapsedTimer held;
    if (!volumes.isEmpty()) {
        for (const QString &n : std::as_const(runningOnes))
            if (run(QStringLiteral("podman"), {QStringLiteral("pause"), n}, 60000).code == 0) hold.paused << n;
        held.start();
    }
    if (!exportVolumes(volumes)) return false;
    const bool wasHeld = !hold.paused.isEmpty();
    hold.release();
    if (wasHeld) {
        const qint64 secs = qMax<qint64>(1, held.elapsed() / 1000);
        m_manifest.insert(QStringLiteral("heldSeconds"), secs);
        say(m_l.name, tr("paused for %1 while its saved data was read").arg(secondsWords(secs)));
    }
    return true;
}

// ---- A VM ---------------------------------------------------------------------------

bool qmpWait(Qmp &q, int waitMs, QString *why)
{
    QEventLoop loop;
    bool done = false, ok = false;
    QObject::connect(&q, &Qmp::ready, &loop, [&] { done = ok = true; loop.quit(); });
    QObject::connect(&q, &Qmp::failed, &loop, [&](const QString &w) { done = true; *why = w; loop.quit(); });
    QTimer::singleShot(waitMs, &loop, &QEventLoop::quit);
    q.open();
    if (!done) loop.exec();
    return ok;
}

QJsonValue qmp(Qmp &q, const QString &command, const QJsonObject &args, QString *why, int waitMs = 60000)
{
    QEventLoop loop;
    bool done = false;
    QJsonValue result;
    QString err;
    q.call(command, args, [&](const QJsonValue &ret, const QString &e) {
        done = true;
        result = ret;
        err = e;
        loop.quit();
    });
    if (!done) {
        QTimer::singleShot(waitMs, &loop, &QEventLoop::quit);
        loop.exec();
    }
    if (!done) err = QStringLiteral("QEMU didn’t answer %1").arg(command);
    if (why) *why = err;
    return err.isEmpty() ? result : QJsonValue(QJsonValue::Undefined);
}

constexpr char kFleeceNode[] = "copy-fleece";
constexpr char kFleeceJob[] = "copy-fleece-job";
constexpr char kExport[] = "copy-export";

QString fleeceFile(const QString &vmName) { return vm::dirOf(vmName) + QStringLiteral("/.copy-fleece.qcow2"); }

// Takes down the still picture (and its NBD export): what's there, quietly
void dropFleece(Qmp &q, const QString &vmName)
{
    QString why;
    qmp(q, QStringLiteral("block-export-del"), {{"id", kExport}, {"mode", "hard"}}, &why, 15000);
    for (int i = 0; i < 50; ++i) {
        bool there = false;
        for (const QJsonValue &v : qmp(q, QStringLiteral("query-block-exports"), {}, &why, 15000).toArray())
            if (v.toObject().value(QLatin1String("id")).toString() == QLatin1String(kExport)) there = true;
        if (!there) break;
        QThread::msleep(100);
    }
    qmp(q, QStringLiteral("nbd-server-stop"), {}, &why, 15000);
    qmp(q, QStringLiteral("block-job-cancel"), {{"device", kFleeceJob}, {"force", true}}, &why, 15000);
    for (int i = 0; i < 300; ++i) {
        bool there = false;
        for (const QJsonValue &v : qmp(q, QStringLiteral("query-block-jobs"), {}, &why, 15000).toArray())
            if (v.toObject().value(QLatin1String("device")).toString() == QLatin1String(kFleeceJob)) there = true;
        if (!there) break;
        QCoreApplication::processEvents();
        QThread::msleep(100);
    }
    qmp(q, QStringLiteral("blockdev-del"), {{"node-name", kFleeceNode}}, &why, 15000);
    QFile::remove(fleeceFile(vmName));
    QFile::remove(vm::runDir(vmName) + QStringLiteral("/copy-nbd.sock"));
}

bool CopyRun::vmDiskWhileRunning()
{
    const QString rt = vm::runDir(m_l.name);
    QString why;
    // Its own control socket for copies; a VM started before there was one: Lockers' (free when Lockers' window isn't open)
    auto q = std::make_unique<Qmp>(rt + QStringLiteral("/qmp-copy.sock"));
    if (!QFileInfo::exists(rt + QStringLiteral("/qmp-copy.sock")) || !qmpWait(*q, 8000, &why)) {
        q = std::make_unique<Qmp>(rt + QStringLiteral("/qmp-app.sock"));
        if (!qmpWait(*q, 8000, &why)) {
            m_r.why = tr("QEMU didn’t answer. Restart %1 once, and its copies are made while it runs").arg(m_l.name);
            return false;
        }
    }
    // A picture an earlier copy left (it stopped half way)
    bool leftover = false;
    qint64 size = 0;
    for (const QJsonValue &v : qmp(*q, QStringLiteral("query-named-block-nodes"), {{"flat", true}}, &why).toArray()) {
        const QJsonObject n = v.toObject();
        const QString node = n.value(QLatin1String("node-name")).toString();
        if (node == QLatin1String(kFleeceNode)) leftover = true;
        if (node == QLatin1String("disk")) size = n.value(QLatin1String("image")).toObject().value(QLatin1String("virtual-size")).toInteger();
    }
    if (leftover) dropFleece(*q, m_l.name);
    if (size <= 0) {
        m_r.why = tr("QEMU didn’t say how big its disk is");
        return false;
    }
    m_manifest.insert(QStringLiteral("diskBytes"), size);
    QFile::remove(fleeceFile(m_l.name));
    const Ran img = run(vm::qemuImg(), {QStringLiteral("create"), QStringLiteral("-q"), QStringLiteral("-f"), QStringLiteral("qcow2"), fleeceFile(m_l.name), QString::number(size)}, 60000);
    if (img.code != 0) {
        m_r.why = tr("The still picture couldn’t be made: %1").arg(img.lastError());
        return false;
    }

    stage(tr("Still picture of its disk"));
    // The system inside finishes writing and holds still for the moment the picture takes
    GuestAgent agent;
    QString agentWhy;
    const bool helper = agent.open(rt + QStringLiteral("/qga.sock"), 3000, &agentWhy);
    bool frozen = false;
    std::unique_ptr<ThawGuard> guard;
    sigset_t block, old;
    sigemptyset(&block);
    sigaddset(&block, SIGTERM);
    sigaddset(&block, SIGINT);
    sigaddset(&block, SIGHUP);
    if (helper) {
        guard = std::make_unique<ThawGuard>(rt + QStringLiteral("/qga.sock"));
        sigprocmask(SIG_BLOCK, &block, &old);
        QJsonValue ret;
        frozen = agent.call(QStringLiteral("guest-fsfreeze-freeze"), {}, 60000, &ret, &agentWhy);
        if (!frozen) {
            // Some systems can't hold still (a file system that can't): a copy like after a power cut
            say(m_l.name, tr("the system inside couldn’t hold still (%1)").arg(agentWhy));
            agent.call(QStringLiteral("guest-fsfreeze-thaw"), {}, 30000, nullptr, &agentWhy);
        }
    }
    bool ok = !qmp(*q, QStringLiteral("blockdev-add"), {{"driver", "qcow2"}, {"node-name", kFleeceNode},
                                                         {"file", QJsonObject{{"driver", "file"}, {"filename", fleeceFile(m_l.name)}}}, {"backing", "disk"}}, &why).isUndefined();
    if (ok) ok = !qmp(*q, QStringLiteral("blockdev-backup"), {{"job-id", kFleeceJob}, {"device", "disk"}, {"target", kFleeceNode}, {"sync", "none"}}, &why).isUndefined();
    if (helper) {
        if (frozen) agent.call(QStringLiteral("guest-fsfreeze-thaw"), {}, 60000, nullptr, &agentWhy);
        guard.reset();
        sigprocmask(SIG_SETMASK, &old, nullptr);
    }
    agent.close();
    m_manifest.insert(QStringLiteral("helper"), frozen ? QStringLiteral("clean") : helper ? QStringLiteral("couldn't") : QStringLiteral("none"));
    const QString sock = rt + QStringLiteral("/copy-nbd.sock");
    if (ok) ok = !qmp(*q, QStringLiteral("nbd-server-start"), {{"addr", QJsonObject{{"type", "unix"}, {"data", QJsonObject{{"path", sock}}}}}}, &why).isUndefined();
    if (ok) ok = !qmp(*q, QStringLiteral("block-export-add"), {{"type", "nbd"}, {"id", kExport}, {"node-name", kFleeceNode}, {"name", "disk"}}, &why).isUndefined();
    if (!ok) {
        dropFleece(*q, m_l.name);
        m_r.why = tr("QEMU couldn’t hold a still picture of its disk: %1").arg(why);
        return false;
    }

    stage(tr("Disk"));
    NbdReader nbd;
    Upload up(m_l.name, QStringLiteral("disk"), m_copy, m_l.kind);
    bool read = nbd.open(sock, "disk", &why) && up.startStdin(QStringLiteral("disk.raw"));
    if (read) {
        const qint64 total = nbd.size();
        progress().set(QStringLiteral("partTotal"), total);
        constexpr quint32 kChunk = 4 << 20;
        QByteArray buf(kChunk, Qt::Uninitialized);
        for (qint64 at = 0; at < total && read; at += kChunk) {
            const quint32 n = quint32(qMin<qint64>(kChunk, total - at));
            read = nbd.read(at, n, buf.data(), &why) && up.write(buf.constData(), n);
            if (!read && why.isEmpty()) why = up.why();
            progress().set(QStringLiteral("partRead"), at + n);
            progress().write();
        }
    }
    nbd.close();
    if (read) read = up.finish();
    else up.abort();
    if (read && why.isEmpty()) why = up.why();
    dropFleece(*q, m_l.name);
    if (!read) {
        m_r.why = tr("Disk: %1").arg(why.isEmpty() ? up.why() : why);
        return false;
    }
    m_parts.insert(QStringLiteral("disk"), up.snapshot());
    m_r.added += up.added();
    m_r.read += up.bytes();
    say(m_l.name, frozen ? tr("from a still picture of its disk, while it ran; the system inside helped")
                         : tr("from a still picture of its disk, while it ran (no helper inside: like after a power cut)"));
    return true;
}

bool CopyRun::vmachine()
{
    const QString dir = vm::dirOf(m_l.name);
    const bool on = vmRunning(m_l.name);
    m_manifest.insert(QStringLiteral("vm"), vm::load(m_l.name));
    m_manifest.insert(QStringLiteral("running"), on);
    m_manifest.insert(QStringLiteral("folder"), dir);
    QStringList excludes{dir + QStringLiteral("/.passt.sock"), dir + QStringLiteral("/.copy-fleece.qcow2")};
    if (on) {
        // Its snapshots live inside its disk: a copy made while it runs holds the disk as it is now
        m_manifest.insert(QStringLiteral("snapshotsKept"), false);
        if (!vmDiskWhileRunning()) return false;
        excludes << dir + QStringLiteral("/disk.qcow2");
    } else {
        m_manifest.insert(QStringLiteral("snapshotsKept"), true);
    }
    return putPaths(QStringLiteral("files"), {QFileInfo(dir).canonicalFilePath()}, excludes, on ? tr("Its folder") : tr("Its disk and folder"));
}

Result CopyRun::go()
{
    m_r.name = m_l.name;
    m_r.kind = m_l.kind;
    QElapsedTimer t;
    t.start();
    progress().set(QStringLiteral("name"), m_l.name);
    progress().set(QStringLiteral("kind"), m_l.kind);
    bool ok = false;
    if (m_l.kind == QLatin1String("box")) ok = box();
    else if (m_l.kind == QLatin1String("container")) ok = container();
    else if (m_l.kind == QLatin1String("project")) ok = project();
    else if (m_l.kind == QLatin1String("vm")) ok = vmachine();
    if (ok) ok = putSettings();
    m_r.seconds = t.elapsed() / 1000;
    if (ok) {
        m_r.result = QStringLiteral("ok");
        m_r.why = howWords();   // for a kept one: how it was copied, for Zirah Jobs' page
    }
    return m_r;
}

// A kept locker in a few words: what went in, and how it was read
QString CopyRun::howWords() const
{
    const bool running = m_manifest.value(QLatin1String("running")).toBool();
    QStringList data;
    for (auto it = m_parts.begin(); it != m_parts.end(); ++it)
        if (it.key().startsWith(QLatin1String("data:"))) data << it.key().mid(5);
    const int held = m_manifest.value(QLatin1String("heldSeconds")).toInt();
    if (m_l.kind == QLatin1String("box"))
        return running ? tr("Home and software, while it ran") : tr("Home and software");
    if (m_l.kind == QLatin1String("vm")) {
        if (!m_parts.contains(QStringLiteral("disk"))) return tr("Its folder and disk, while it was stopped");
        return m_manifest.value(QLatin1String("helper")).toString() == QLatin1String("clean")
            ? tr("From a still picture of its disk, while it ran; the system inside helped")
            : tr("From a still picture of its disk, while it ran");
    }
    const QString what = data.isEmpty() ? QString() : (data.size() == 1 ? data.first() : QCoreApplication::translate("LockersCopy", "%n saved data", nullptr, int(data.size())));
    if (m_l.kind == QLatin1String("project"))
        return held > 0 ? tr("Compose file and %1; paused for %2 s").arg(what.isEmpty() ? tr("settings") : what).arg(held)
                        : (what.isEmpty() ? tr("Compose file") : tr("Compose file and %1").arg(what));
    if (held > 0 && !what.isEmpty()) return tr("Paused for %1 s while %2 was read").arg(held).arg(what);
    if (!what.isEmpty()) return running ? tr("%1, while it ran").arg(what) : tr("%1").arg(what);
    return tr("Its settings: nothing saved in it");
}

// ---- The backup's state --------------------------------------------------------------

// zirah-backup locker snapshots
bool listParts(QList<copies::Part> *parts, int *code, QString *why)
{
    const Ran r = run(QStringLiteral("zirah-backup"), {QStringLiteral("locker"), QStringLiteral("snapshots")}, 600000);
    *code = r.code;
    if (r.code != 0) {
        *why = r.lastError();
        return false;
    }
    *parts = copies::parseSnapshots(r.out);
    return true;
}

QString whereWords()
{
    const fb::Config c = fb::readConfig();
    if (c.kind == QLatin1String("sftp")) return fb::serverName(c.sftp);
    return c.driveLabel.isEmpty() ? tr("the backup drive") : c.driveLabel;
}

void thinOut(const QStringList &lockers)
{
    QList<copies::Part> parts;
    int code = 0;
    QString why;
    if (!listParts(&parts, &code, &why)) return;
    const copies::Thinning t = copies::thin(copies::group(parts), QDateTime::currentDateTimeUtc(), lockers);
    if (t.forget.isEmpty()) return;
    // Zirah Backup prunes once a day (src/backup/runner.cpp), which frees
    // what these used too; if it hasn't for a week (its hourly backups are
    // off), prune here
    const QDateTime lastPrune = fb::parseTime(fb::readStatus().value(QLatin1String("lastPrune")).toString());
    const bool prune = !lastPrune.isValid() || lastPrune.daysTo(QDateTime::currentDateTimeUtc()) >= 7;
    QStringList a{QStringLiteral("locker"), QStringLiteral("forget")};
    if (prune) a << QStringLiteral("--prune");
    const Ran r = run(QStringLiteral("zirah-backup"), a + t.forget, 4 * 3600 * 1000);
    if (r.code == 0) {
        say({}, QCoreApplication::translate("LockersCopy", "%n older copies let go", nullptr, int(t.dropped.size())));
        if (prune) {
            QJsonObject s = fb::readStatus();
            s.insert(QStringLiteral("lastPrune"), fb::isoTime(QDateTime::currentDateTimeUtc()));
            fb::writeStatus(s);
        }
    } else {
        say({}, tr("Older copies couldn’t be let go: %1").arg(r.lastError()));
    }
}

void remember(const QList<Result> &rows, const QDateTime &start, const QString &by)
{
    QJsonObject state = readJson(stateFile());
    QJsonObject lockers = state.value(QLatin1String("lockers")).toObject();
    QJsonArray out;
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    for (const Result &r : rows) {
        QJsonObject l = lockers.value(r.name).toObject();
        l.insert(QStringLiteral("kind"), r.kind);
        l.insert(QStringLiteral("lastTry"), now);
        l.insert(QStringLiteral("lastResult"), r.result);
        l.insert(QStringLiteral("why"), r.why);
        if (r.result == QLatin1String("ok")) l.insert(QStringLiteral("lastKept"), now);
        lockers.insert(r.name, l);
        out << QJsonObject{{"name", r.name}, {"kind", r.kind}, {"result", r.result}, {"why", r.why}, {"seconds", r.seconds}, {"added", r.added}, {"read", r.read}};
    }
    state.insert(QStringLiteral("lockers"), lockers);
    state.insert(QStringLiteral("lastRun"), QJsonObject{{"start", start.toString(Qt::ISODate)}, {"end", now}, {"by", by}, {"rows", out}});
    writeJson(stateFile(), state);
}

// The drive is away: run the job again when it's back (zirah-lockers-wait.timer)
void waitForDrive(const QString &job)
{
    static const QRegularExpression jobId(QStringLiteral("^[a-z0-9-]{1,64}$"));
    if (!jobId.match(job).hasMatch()) return;
    QJsonObject state = readJson(stateFile());
    QJsonArray waiting = state.value(QLatin1String("waiting")).toArray();
    bool there = false;
    for (const QJsonValue &v : waiting) there = there || v.toObject().value(QLatin1String("job")).toString() == job;
    if (!there) waiting << QJsonObject{{"job", job}, {"since", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    state.insert(QStringLiteral("waiting"), waiting);
    writeJson(stateFile(), state);
    run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("start"), QStringLiteral("zirah-lockers-wait.timer")}, 30000);
}

int driveBack()
{
    QJsonObject state = readJson(stateFile());
    const QJsonArray waiting = state.value(QLatin1String("waiting")).toArray();
    const auto stopTimer = [] { run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("stop"), QStringLiteral("zirah-lockers-wait.timer")}, 30000); };
    if (waiting.isEmpty()) {
        stopTimer();
        return 0;
    }
    int code = 0;
    if (fb::repository(fb::readConfig(), &code).isEmpty()) return 0;   // still away
    for (const QJsonValue &v : waiting) {
        const QString job = v.toObject().value(QLatin1String("job")).toString();
        // Only if it's still a job (and runs as it was made)
        if (!QFileInfo::exists(home() + QStringLiteral("/.config/systemd/user/zirah-job-%1.service").arg(job))) continue;
        run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("start"), QStringLiteral("--no-block"), QStringLiteral("zirah-job-%1.service").arg(job)}, 30000);
    }
    state.remove(QStringLiteral("waiting"));
    writeJson(stateFile(), state);
    stopTimer();
    return 0;
}

volatile sig_atomic_t g_stop = 0;
void onStop(int) { g_stop = 1; }
}   // namespace

int backupMain(const QStringList &argsIn)
{
    QStringList args = argsIn;
    if (args.contains(QStringLiteral("--drive-back"))) return driveBack();
    QString by = QStringLiteral("now");
    QString job = qEnvironmentVariable("ZIRAH_JOB_ID");
    if (!job.isEmpty()) by = QStringLiteral("job");
    // A night's copies shouldn't slow what the person does in the morning
    ::setpriority(PRIO_PROCESS, 0, 10);
    std::signal(SIGTERM, onStop);
    std::signal(SIGINT, onStop);

    QStringList names;
    for (const QString &a : args)
        if (!a.startsWith(QLatin1String("--"))) names << a;
    names.removeDuplicates();
    if (names.isEmpty()) {
        std::fprintf(stderr, "%s\n", qPrintable(tr("Which lockers? zirah-lockers backup NAME…")));
        return 2;
    }

    const QDateTime start = QDateTime::currentDateTimeUtc();
    // Is the backup there? (Lists the copies, for thinning later)
    QList<copies::Part> before;
    int code = 0;
    QString why;
    if (!listParts(&before, &code, &why)) {
        if (code == DriveMissing) {
            say({}, tr("%1 isn’t plugged in: the copies are made when it’s back").arg(whereWords()));
            if (!job.isEmpty()) waitForDrive(job);
            return kExitSkipped;
        }
        if (code == NotSetUp) say({}, tr("Zirah Backup isn’t set up: choose where to back up in Control Panel › Backup"));
        else say({}, tr("The backup couldn’t be opened: %1").arg(why));
        return 1;
    }

    progress().set(QStringLiteral("what"), QStringLiteral("backup"));
    progress().set(QStringLiteral("names"), QJsonArray::fromStringList(names));
    QList<Result> rows;
    QList<Locker> todo, busy;
    for (const QString &n : std::as_const(names)) {
        Locker l = resolve(n);
        if (l.kind.isEmpty()) {
            Result r;
            r.name = l.name;
            r.why = tr("Isn’t on this computer any more");
            say(l.name, r.why);
            rows << r;
            continue;
        }
        todo << l;
    }
    const QString copy = copies::idFor(start);
    auto once = [&](const Locker &l, bool lastTry) -> std::optional<Result> {
        QLockFile lock(fb::lockPath());
        lock.setStaleLockTime(0);
        // Zirah Backup's hourly backup: copies wait for it (and it for them)
        if (!lock.tryLock(2 * 3600 * 1000)) {
            Result r;
            r.name = l.name;
            r.kind = l.kind;
            r.why = tr("Zirah Backup was busy for two hours");
            return r;
        }
        progress().set(QStringLiteral("index"), int(rows.size()));
        Result r = CopyRun(l, copy).go();
        if (r.busy && !lastTry) return std::nullopt;
        if (r.result == QLatin1String("ok")) say(l.name, tr("kept: %1 read, %2 new, in %3").arg(sizeWords(r.read), sizeWords(r.added), secondsWords(r.seconds)));
        else say(l.name, r.why);
        return r;
    };
    for (const Locker &l : std::as_const(todo)) {
        if (g_stop) break;
        if (auto r = once(l, false)) rows << *r;
        else {
            say(l.name, tr("busy: installing software; trying again at the end"));
            busy << l;
        }
    }
    // Boxes where apt or dnf was installing: up to 30 minutes, looking every 30 s
    QElapsedTimer waited;
    waited.start();
    while (!busy.isEmpty() && !g_stop) {
        const bool last = waited.elapsed() > 30 * 60 * 1000;
        QList<Locker> still;
        for (const Locker &l : std::as_const(busy)) {
            Locker fresh = resolve(l.name);
            if (fresh.kind.isEmpty()) fresh = l;
            if (auto r = once(fresh, last)) {
                if (r->busy) r->why = tr("Busy: software was installing in it for all 30 minutes Lockers waited");
                rows << *r;
            } else still << l;
        }
        busy = still;
        for (int i = 0; i < 30 && !busy.isEmpty() && !g_stop; ++i) QThread::sleep(1);
    }
    if (g_stop) say({}, tr("Stopped"));
    remember(rows, start, by);
    QStringList kept;
    for (const Result &r : std::as_const(rows))
        if (r.result == QLatin1String("ok")) kept << r.name;
    if (!kept.isEmpty() && !g_stop) {
        QLockFile lock(fb::lockPath());
        lock.setStaleLockTime(0);
        if (lock.tryLock(3600 * 1000)) thinOut(kept);
    }
    progress().clear();
    qint64 added = 0;
    for (const Result &r : std::as_const(rows)) added += r.added;
    const int ok = int(kept.size());
    say({}, ok == rows.size() ? tr("%1 of %2 kept · %3 new").arg(ok).arg(rows.size()).arg(sizeWords(added))
                              : tr("%1 of %2 kept · %3 new · see Lockers › Copies").arg(ok).arg(rows.size()).arg(sizeWords(added)));
    return ok == rows.size() && !g_stop ? 0 : 1;
}

int copiesMain(const QStringList &args)
{
    QList<copies::Part> parts;
    int code = 0;
    QString why;
    QJsonObject o;
    if (!listParts(&parts, &code, &why)) {
        o.insert(QStringLiteral("problem"), code == DriveMissing ? QStringLiteral("away") : code == NotSetUp ? QStringLiteral("notSetUp") : QStringLiteral("failed"));
        o.insert(QStringLiteral("why"), why);
        o.insert(QStringLiteral("where"), whereWords());
    } else {
        o = copies::toJson(copies::group(parts));
        o.insert(QStringLiteral("where"), whereWords());
    }
    o.insert(QStringLiteral("state"), readJson(stateFile()));
    if (args.contains(QStringLiteral("--json"))) {
        std::fputs(QJsonDocument(o).toJson(QJsonDocument::Compact).constData(), stdout);
        std::fputc('\n', stdout);
        return o.contains(QLatin1String("problem")) ? 1 : 0;
    }
    if (o.contains(QLatin1String("problem"))) {
        std::fprintf(stderr, "%s\n", qPrintable(why));
        return 1;
    }
    for (const QJsonValue &lv : o.value(QLatin1String("lockers")).toArray()) {
        const QJsonObject l = lv.toObject();
        std::printf("%s (%s)\n", qPrintable(l.value(QLatin1String("name")).toString()), qPrintable(l.value(QLatin1String("kind")).toString()));
        for (const QJsonValue &cv : l.value(QLatin1String("copies")).toArray()) {
            const QJsonObject c = cv.toObject();
            const QDateTime t = QDateTime::fromString(c.value(QLatin1String("time")).toString(), Qt::ISODate).toLocalTime();
            std::printf("  %s  %s  %s%s\n", qPrintable(c.value(QLatin1String("id")).toString()), qPrintable(t.toString(QStringLiteral("ddd d MMM yyyy HH:mm"))),
                        qPrintable(sizeWords(c.value(QLatin1String("bytes")).toInteger())), c.value(QLatin1String("complete")).toBool() ? "" : "  (didn't finish)");
        }
    }
    return 0;
}

int settingsMain(const QStringList &args)
{
    if (args.size() != 2 || !validName(args.at(0))) {
        std::fprintf(stderr, "usage: zirah-lockers copy-settings NAME COPY\n");
        return 2;
    }
    QList<copies::Part> parts;
    int code = 0;
    QString why;
    if (!listParts(&parts, &code, &why)) {
        std::fprintf(stderr, "%s\n", qPrintable(why));
        return 1;
    }
    for (const copies::Copy &c : copies::group(parts)) {
        if (c.locker != args.at(0) || c.id != args.at(1) || !c.complete()) continue;
        const copies::Part *s = c.part(QStringLiteral("settings"));
        const Ran r = run(QStringLiteral("zirah-backup"), {QStringLiteral("restic"), QStringLiteral("dump"), s->snapshot, s->paths.value(0)}, 600000);
        std::fwrite(r.out.constData(), 1, size_t(r.out.size()), stdout);
        return r.code;
    }
    std::fprintf(stderr, "%s\n", qPrintable(tr("There’s no such copy.")));
    return 1;
}
}
