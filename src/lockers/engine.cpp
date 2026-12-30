#include "engine.h"
#include "lent.h"
#include "boxanswers.h"
#include "unixhttp.h"
#include "../common/diarytell.h"
#include "../common/sysfacts.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QUrlQuery>

#include <unistd.h>

namespace lockers
{
static const QString kApi = QStringLiteral("/v5.0.0/libpod");
static const char kLockerStart[] = "/usr/libexec/zirah/zirah-locker-start";

static const QStringList itemRoles{
    "key", "name", "kind", "image", "project", "service", "state", "running", "since", "error", "exitCode",
    "cpu", "cpuText", "cpuHistory", "mem", "memText", "memFrac", "ports", "reach", "letter", "hue", "system",
    "unit", "atLogin", "boxHome", "created", "appsBox", "uses"};
static const QStringList imageRoles{"key", "id", "name", "repo", "tag", "registry", "size", "sizeText", "created", "createdText",
                                    "usedBy", "inUse", "box", "letter", "hue", "newer", "pulling"};
static const QStringList projectRoles{"key", "name", "file", "dir", "services", "running", "total", "known"};
static const QStringList resultRoles{"key", "name", "ref", "description", "official", "registry", "letter", "hue",
                                     "checked", "fits", "arches", "size", "sizeText", "error", "here"};

Engine *Engine::instance()
{
    static Engine *e = new Engine(nullptr);
    return e;
}

Engine::Engine(QObject *parent)
    : QObject(parent),
      m_items(new zirah::RowsModel(itemRoles, this)),
      m_images(new zirah::RowsModel(imageRoles, this)),
      m_projects(new zirah::RowsModel(projectRoles, this)),
      m_results(new zirah::RowsModel(resultRoles, this)),
      m_volumes(new zirah::RowsModel({"key", "name", "size", "sizeText", "usedBy", "project", "created", "createdText"}, this))
{
    loadSettings();
    m_diskEncrypted = zirah::rootIsEncrypted();
    m_refresh.setSingleShot(true);
    connect(&m_refresh, &QTimer::timeout, this, &Engine::refresh);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, [this] {
        if (m_status != "ok") { connectSocket(0); return; }
        if (!m_statsStream && m_watching) startStats();
        if (!m_eventStream) startEvents();
    });
    // Made-up containers for pictures and tests without Podman (ZIRAH_LOCKERS_SAMPLE=file.json):
    // { containers, images, df, volumes } in Podman's own API formats, and stats: { ID: { cpu, mem } }
    if (const QString sample = qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            for (const auto &v : o.value("containers").toArray()) m_raw << v.toObject();
            for (const auto &v : o.value("images").toArray()) m_rawImages << v.toObject();
            const QJsonObject stats = o.value("stats").toObject();
            for (auto it = stats.begin(); it != stats.end(); ++it) {
                const QJsonObject st = it.value().toObject();
                m_stats.insert(it.key(), {{"cpu", st.value("cpu").toDouble()}, {"mem", st.value("mem").toDouble()}});
                QVariantList hist;
                for (int i = 0; i < 30; ++i) hist << st.value("cpu").toDouble() * (0.6 + 0.4 * ((i * 7919 + it.key().size() * 31) % 13) / 12.0);
                m_cpuHistory.insert(it.key(), hist);
            }
            for (int i = 0; i < 60; ++i) m_totalHistory << 40.0 * (0.55 + 0.45 * ((i * 104729) % 17) / 16.0);
            m_version = QStringLiteral("5.4.2");
            m_status = QStringLiteral("ok");
            rebuildItems();
            rebuildProjects();
            rebuildImages();
            rebuildTotals();
            applyDisk(o.value("df").toObject());
            applyVolumes(o.value("df").toObject(), o.value("volumes").toArray());
            m_sample = true;
        }
        return;
    }
    if (QStandardPaths::findExecutable("podman").isEmpty()) {
        setStatus("missing", tr("Podman isn't on this computer, so containers and Linux boxes can't run here."));
        return;
    }
    run("podman", {"version", "--format", "{{.Client.Version}}"}, [this](int code, QByteArray out, QByteArray) {
        if (code == 0) m_version = QString::fromUtf8(out).trimmed();
        emit statusChanged();
    });
    connectSocket(0);
}

QString Engine::socketPath()
{
    QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty()) runtime = "/run/user/" + QString::number(getuid());
    return runtime + "/podman/podman.sock";
}

void Engine::setStatus(const QString &status, const QString &text)
{
    if (m_status == status && m_statusText == text) return;
    m_status = status;
    m_statusText = text;
    emit statusChanged();
}

void Engine::connectSocket(int attempt)
{
    // podman.socket is on in every session (Zirah enables it); if it was
    // stopped, start it once and try again
    auto *probe = new UnixHttp(socketPath(), this);
    connect(probe, &UnixHttp::finished, this, [this](int status, const QByteArray &) {
        if (status != 200) { setStatus("error", tr("Podman answered with an error (%1).").arg(status)); m_retry.start(5000); return; }
        setStatus("ok", {});
        refresh();
        startEvents();
        if (m_watching) startStats();
    });
    connect(probe, &UnixHttp::failed, this, [this, attempt](const QString &) {
        if (attempt == 0) {
            run("systemctl", {"--user", "start", "podman.socket"}, [this](int, QByteArray, QByteArray) {
                QTimer::singleShot(400, this, [this] { connectSocket(1); });
            });
            return;
        }
        setStatus("error", tr("Podman's service isn't answering. Lockers keeps trying."));
        m_retry.start(5000);
    });
    probe->get(kApi + "/_ping");
}

void Engine::run(const QString &program, const QStringList &args, std::function<void(int, QByteArray, QByteArray)> done,
                 const QByteArray &input, const QMap<QString, QString> &env)
{
    auto *p = new QProcess(this);
    if (!env.isEmpty()) {
        QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
        for (auto it = env.begin(); it != env.end(); ++it) e.insert(it.key(), it.value());
        p->setProcessEnvironment(e);
    }
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus st) {
        const QByteArray out = p->readAllStandardOutput(), err = p->readAllStandardError();
        p->deleteLater();
        if (done) done(st == QProcess::NormalExit ? code : -1, out, err);
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        if (done) done(-1, {}, QByteArrayLiteral("could not start"));
    });
    p->start(program, args);
    if (!input.isEmpty()) p->write(input);
    p->closeWriteChannel();
}

void Engine::api(const QString &path, std::function<void(int, QJsonDocument)> done)
{
    auto *h = new UnixHttp(socketPath(), this);
    connect(h, &UnixHttp::finished, this, [done](int status, const QByteArray &body) { done(status, QJsonDocument::fromJson(body)); });
    connect(h, &UnixHttp::failed, this, [done](const QString &) { done(-1, {}); });
    h->get(path);
}

void Engine::setWatching(bool on)
{
    if (m_watching == on) return;
    m_watching = on;
    emit watchingChanged();
    if (!on && m_statsStream) m_statsStream->abort();
    if (on && m_status == "ok") { startStats(); refresh(); }
}

void Engine::scheduleRefresh(int ms)
{
    if (!m_refresh.isActive()) m_refresh.start(ms);
}

void Engine::refresh()
{
    if (m_status != "ok") return;
    listContainers();
    listImages();
    readDisk();
}

// ---------------------------------------------------------------- reading

void Engine::listContainers()
{
    api(kApi + "/containers/json?all=true", [this](int status, QJsonDocument doc) {
        if (status != 200) return;
        m_raw.clear();
        for (const auto &v : doc.array()) m_raw << v.toObject();
        rebuildItems();
        rebuildProjects();
        rebuildImages();
        rebuildTotals();
        emit itemsUpdated();
    });
}

void Engine::listImages()
{
    api(kApi + "/images/json", [this](int status, QJsonDocument doc) {
        if (status != 200) return;
        m_rawImages.clear();
        for (const auto &v : doc.array()) m_rawImages << v.toObject();
        rebuildImages();
    });
}

void Engine::readDisk()
{
    api(kApi + "/system/df", [this](int status, QJsonDocument doc) {
        if (status != 200) return;
        applyDisk(doc.object());
        listVolumes(doc.object());
    });
}

void Engine::applyDisk(const QJsonObject &o)
{
    {
        // Which images and containers belong to boxes
        QSet<QString> boxIds, boxImages;
        for (const QJsonObject &c : std::as_const(m_raw))
            if (c.value("Labels").toObject().value("org.zirah.box").toString() == "1") {
                boxIds << c.value("Id").toString();
                boxImages << c.value("ImageID").toString();
            }
        double used = 0, unused = 0, boxes = 0, data = 0;
        for (const auto &v : o.value("Images").toArray()) {
            const QJsonObject i = v.toObject();
            const double size = i.value("Size").toDouble();
            if (boxImages.contains(i.value("ImageID").toString())) boxes += size;
            else if (i.value("Containers").toInt() > 0) used += size;
            else unused += size;
        }
        for (const auto &v : o.value("Containers").toArray()) {
            const QJsonObject c = v.toObject();
            const double rw = c.value("RWSize").toDouble();
            if (boxIds.contains(c.value("ContainerID").toString())) boxes += rw;
            else used += rw;
        }
        for (const auto &v : o.value("Volumes").toArray()) data += v.toObject().value("Size").toDouble();
        const QString store = QDir::homePath() + "/.local/share/containers";
        QStorageInfo si(QFileInfo::exists(store) ? store : QDir::homePath());
        const QVariantList parts{
            QVariantMap{{"key", "used"}, {"label", tr("Images in use")}, {"bytes", used}},
            QVariantMap{{"key", "unused"}, {"label", tr("Unused images")}, {"bytes", unused}},
            QVariantMap{{"key", "boxes"}, {"label", tr("Linux boxes")}, {"bytes", boxes}},
            QVariantMap{{"key", "data"}, {"label", tr("Saved data")}, {"bytes", data}}};
        m_disk = {{"total", used + unused + boxes + data}, {"free", double(si.bytesAvailable())}, {"unused", unused}, {"parts", parts}};
        emit diskChanged();
    }
}

void Engine::startStats()
{
    if (m_statsStream) return;
    auto *h = new UnixHttp(socketPath(), this);
    m_statsStream = h;
    connect(h, &UnixHttp::line, this, [this](const QByteArray &line) {
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        const QJsonArray stats = o.value("Stats").toArray();
        QSet<QString> seen;
        for (const auto &v : stats) {
            const QJsonObject s = v.toObject();
            const QString id = s.value("ContainerID").toString();
            seen << id;
            const double cpu = s.value("CPU").toDouble();
            QVariantList &hist = m_cpuHistory[id];
            hist << cpu;
            while (hist.size() > 30) hist.removeFirst();
            m_stats.insert(id, {{"cpu", cpu}, {"mem", s.value("MemUsage").toDouble()}, {"memLimit", s.value("MemLimit").toDouble()}});
        }
        for (auto it = m_stats.begin(); it != m_stats.end();) {
            if (!seen.contains(it.key())) { m_cpuHistory.remove(it.key()); it = m_stats.erase(it); }
            else ++it;
        }
        rebuildItems();
        // (a project's services are copies of these rows: without this they kept the figures of the
        // last container list, so a project started a moment ago showed "—" and flat lines)
        rebuildProjects();
        rebuildTotals(true);
    });
    auto again = [this] { m_retry.start(3000); };
    connect(h, &UnixHttp::finished, this, again);
    connect(h, &UnixHttp::failed, this, again);
    h->get(kApi + "/containers/stats?stream=true&interval=1");
}

void Engine::startEvents()
{
    if (m_eventStream) return;
    auto *h = new UnixHttp(socketPath(), this);
    m_eventStream = h;
    connect(h, &UnixHttp::line, this, [this](const QByteArray &line) {
        const QJsonObject e = QJsonDocument::fromJson(line).object();
        const QString type = e.value("Type").toString();
        if (type == "container" || type == "image" || type == "volume" || type == "pod") {
            scheduleRefresh(300);
            // A container that starts makes the stats stream (which may have ended with none running) needed
            if (type == "container" && m_watching && !m_statsStream) startStats();
        }
    });
    auto again = [this] { m_retry.start(3000); };
    connect(h, &UnixHttp::finished, this, again);
    connect(h, &UnixHttp::failed, this, again);
    h->get(kApi + "/events?stream=true");
}

// ---------------------------------------------------------------- rows

static QString firstName(const QJsonObject &c)
{
    const QJsonArray names = c.value("Names").toArray();
    return names.isEmpty() ? c.value("Id").toString().left(12) : names.at(0).toString();
}

static QString ago(qint64 secs)
{
    if (secs <= 0) return {};
    const qint64 now = QDateTime::currentSecsSinceEpoch(), d = qMax<qint64>(0, now - secs);
    if (d < 120) return Engine::tr("a minute");
    if (d < 3600) return Engine::tr("%1 minutes").arg(d / 60);
    if (d < 2 * 3600) return Engine::tr("an hour");
    if (d < 86400) return Engine::tr("%1 hours").arg(d / 3600);
    const QDateTime t = QDateTime::fromSecsSinceEpoch(secs);
    if (d < 6 * 86400) return QLocale().dayName(t.date().dayOfWeek());
    return QLocale().toString(t.date(), QLocale::ShortFormat);
}

QString Engine::niceSize(double b) const
{
    if (b < 0) return QStringLiteral("—");
    if (b < 1000) return tr("%1 B").arg(qint64(b));
    if (b < 1000 * 1000) return tr("%1 KB").arg(qRound(b / 1000));
    if (b < 1000.0 * 1000 * 1000) return tr("%1 MB").arg(qRound(b / 1e6));
    return tr("%1 GB").arg(QLocale().toString(b / 1e9, 'f', 1));
}

QVariantMap Engine::metered() const
{
    // ZIRAH_NET_FILE: another file, for trying it out
    QFile f(qEnvironmentVariable("ZIRAH_NET_FILE", QStringLiteral("/run/zirah-net/network.json")));
    if (!f.open(QIODevice::ReadOnly)) return {{"ask", false}, {"name", QString()}};   // no word: not metered
    const QJsonObject o = QJsonDocument::fromJson(f.read(64 * 1024)).object();
    const bool metered = o.value("metered").toBool(false);
    const bool ask = metered && o.value("waits").toObject().value("ask").toBool(true);
    const QString name = o.value("name").toString();
    return {{"ask", ask}, {"name", name.isEmpty() ? tr("This network") : name}};
}

bool Engine::hasImage(const QString &ref) const
{
    const QString want = ImageRef::parse(ref.trimmed()).full();
    for (const QJsonObject &img : m_rawImages)
        for (const auto &t : img.value("RepoTags").toArray())
            if (ImageRef::parse(t.toString()).full() == want) return true;
    return false;
}

QVariantMap Engine::tileFor(const QString &name) const
{
    const answers::Tile t = answers::tileFor(name);
    return {{"letter", t.letter}, {"hue", t.hue}};
}

void Engine::rebuildItems()
{
    QVariantList rows;
    const double cores = qMax(1, QThread::idealThreadCount());
    for (const QJsonObject &c : std::as_const(m_raw)) {
        const QString id = c.value("Id").toString();
        const QString name = firstName(c);
        const QJsonObject labels = c.value("Labels").toObject();
        if (lockers::isShopBox(labels)) continue;   // Terminal's, while lent to a repair shop (src/terminal/shopbox.cpp)
        const bool box = labels.value("org.zirah.box").toString() == "1";
        const QString state = c.value("State").toString();
        const bool running = state == "running";
        const int exitCode = c.value("ExitCode").toInt();
        const bool error = !running && state == "exited" && exitCode != 0 && exitCode != 137 && exitCode != 143;
        QString since;
        if (running) since = ago(qint64(c.value("StartedAt").toDouble()));
        else if (state == "exited") since = error ? tr("error %1, %2").arg(exitCode).arg(ago(qint64(c.value("ExitedAt").toDouble())))
                                                  : ago(qint64(c.value("ExitedAt").toDouble()));
        else if (state == "created") since = tr("not started yet");
        QVariantList ports;
        QString reach;
        for (const auto &pv : c.value("Ports").toArray()) {
            const QJsonObject p = pv.toObject();
            const int host = p.value("host_port").toInt(), inside = p.value("container_port").toInt();
            if (!host) continue;
            const QString ip = p.value("host_ip").toString();
            const bool local = ip == "127.0.0.1" || ip == "::1" || ip == "localhost";
            ports << QVariantMap{{"host", host}, {"inside", inside}, {"ip", ip}, {"local", local}, {"proto", p.value("protocol").toString("tcp")}};
            if (reach.isEmpty()) reach = local ? tr("%1 · this computer").arg(host) : tr("%1 · your network").arg(host);
        }
        const QVariantMap st = m_stats.value(id);
        const double cpu = st.value("cpu").toDouble() / cores;
        const double mem = st.value("mem").toDouble();
        const QString image = c.value("Image").toString();
        const QString system = labels.value("org.zirah.box.system").toString();
        const QVariantMap tile = tileFor(box ? (system.isEmpty() ? image : system.toLower()) : image);
        rows << QVariantMap{
            {"key", id}, {"name", name}, {"kind", box ? "box" : "container"}, {"image", image},
            {"project", labels.value("com.docker.compose.project").toString()},
            {"service", labels.value("com.docker.compose.service").toString()},
            {"state", state}, {"running", running}, {"since", since}, {"startedAt", running ? c.value("StartedAt").toDouble() : 0.0}, {"error", error}, {"exitCode", exitCode},
            {"cpu", running ? cpu : -1.0}, {"cpuText", running && !st.isEmpty() ? QLocale().toString(cpu, 'f', 1) + "%" : QString("—")},
            {"cpuHistory", m_cpuHistory.value(id)},
            {"mem", running ? mem : -1.0}, {"memText", running && !st.isEmpty() ? niceSize(mem) : QString("—")}, {"memFrac", 0.0},
            {"ports", ports}, {"reach", reach}, {"letter", tile.value("letter")}, {"hue", tile.value("hue")}, {"system", system},
            {"unit", labels.value("PODMAN_SYSTEMD_UNIT").toString()}, {"atLogin", !labels.value("PODMAN_SYSTEMD_UNIT").toString().isEmpty()},
            {"boxHome", labels.value("org.zirah.box.home").toString()},
            // The Debian apps box and the Fedora box (packages install into them; appsbox.cpp)
            {"appsBox", labels.value("org.zirah.box.apps").toString()},
            {"uses", labels.value("org.zirah.box.uses").toString().split(',', Qt::SkipEmptyParts)},
            {"created", c.value("Created").toVariant()}};
    }
    // Running first, then by name; memory bars relative to the biggest
    double maxMem = 1;
    for (const QVariant &r : std::as_const(rows)) maxMem = qMax(maxMem, r.toMap().value("mem").toDouble());
    for (QVariant &r : rows) {
        QVariantMap m = r.toMap();
        m.insert("memFrac", qMax(0.0, m.value("mem").toDouble()) / maxMem);
        r = m;
    }
    std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("running").toBool() != y.value("running").toBool()) return x.value("running").toBool();
        const QString px = x.value("project").toString(), py = y.value("project").toString();
        if (px != py) return (px.isEmpty() ? "￿" : px) < (py.isEmpty() ? "￿" : py);
        return x.value("name").toString().localeAwareCompare(y.value("name").toString()) < 0;
    });
    m_items->setRows(rows);
}

void Engine::rebuildTotals(bool sample)
{
    const double cores = qMax(1, QThread::idealThreadCount());
    int running = 0, stopped = 0, boxes = 0, containers = 0;
    double cpu = 0, mem = 0;
    QVariantList parts;
    QSet<QString> projects;
    for (int i = 0; i < m_items->count(); ++i) {
        const QVariantMap r = m_items->get(i);
        if (r.value("kind") == "box") ++boxes; else ++containers;
        if (!r.value("project").toString().isEmpty()) projects << r.value("project").toString();
        if (r.value("running").toBool()) {
            ++running;
            cpu += qMax(0.0, r.value("cpu").toDouble());
            const double m = qMax(0.0, r.value("mem").toDouble());
            mem += m;
            if (m > 0) parts << QVariantMap{{"name", r.value("name")}, {"bytes", m}, {"text", niceSize(m)}, {"hue", r.value("hue")}};
        } else ++stopped;
    }
    std::sort(parts.begin(), parts.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value("bytes").toDouble() > b.toMap().value("bytes").toDouble(); });
    if (parts.size() > 5) {
        double rest = 0;
        for (int i = 4; i < parts.size(); ++i) rest += parts[i].toMap().value("bytes").toDouble();
        parts = parts.mid(0, 4);
        parts << QVariantMap{{"name", tr("Others")}, {"bytes", rest}, {"text", niceSize(rest)}, {"hue", "#94A3B8"}};
    }
    for (const auto &p : m_projectFiles.keys()) projects << p;
    static double memTotal = [] {
        QFile f("/proc/meminfo");
        if (!f.open(QIODevice::ReadOnly)) return 0.0;
        const QString first = QString::fromUtf8(f.readLine());
        return first.section(QRegularExpression("\\s+"), 1, 1).toDouble() * 1024;
    }();
    if (sample) {
        m_totalHistory << cpu;
        while (m_totalHistory.size() > 60) m_totalHistory.removeFirst();
    }
    m_totals = {{"running", running}, {"stopped", stopped}, {"boxes", boxes}, {"containers", containers},
                {"projectCount", int(projects.size())}, {"cpu", cpu}, {"cores", int(cores)}, {"cpuHistory", m_totalHistory},
                {"memUsed", mem}, {"memTotal", memTotal}, {"memParts", parts}, {"all", running + stopped}};
    emit totalsChanged();
}

void Engine::rebuildImages()
{
    QHash<QString, QStringList> usedBy;
    QHash<QString, QString> boxOf;
    for (const QJsonObject &c : std::as_const(m_raw)) {
        const QString img = c.value("ImageID").toString();
        const QString name = firstName(c);
        usedBy[img] << name;
        if (c.value("Labels").toObject().value("org.zirah.box").toString() == "1") boxOf[img] = name;
    }
    QVariantList rows;
    for (const Pull &p : std::as_const(m_pulls)) {
        if (p.finished && p.error.isEmpty()) continue;
        const ImageRef r = ImageRef::parse(p.ref);
        const QVariantMap tile = tileFor(r.repo);
        rows << QVariantMap{{"key", "pull:" + p.ref}, {"id", QString()}, {"name", r.repo.section('/', -1) + ':' + r.tag}, {"repo", r.repo},
                            {"tag", r.tag}, {"registry", r.registry}, {"size", double(p.total)}, {"sizeText", p.total ? niceSize(p.total) : QString("—")},
                            {"created", 0}, {"createdText", r.registry + '/' + r.repo}, {"usedBy", QStringList{}}, {"inUse", false}, {"box", QString()},
                            {"letter", tile.value("letter")}, {"hue", tile.value("hue")}, {"newer", QString()},
                            {"pulling", p.error.isEmpty() ? (p.total ? int(100.0 * p.current / p.total) : 0) : -1}};
    }
    for (const QJsonObject &i : std::as_const(m_rawImages)) {
        const QString id = i.value("Id").toString();
        const QJsonArray tags = i.value("RepoTags").toArray();
        QString full = tags.isEmpty() ? QString() : tags.first().toString();
        const ImageRef r = ImageRef::parse(full.isEmpty() ? QStringLiteral("<none>") : full);
        const QString shortName = full.isEmpty() ? tr("Unnamed image %1").arg(id.left(12)) : r.repo.section('/', -1) + ':' + r.tag;
        const QStringList users = usedBy.value(id);
        const QVariantMap tile = tileFor(r.repo);
        const qint64 created = qint64(i.value("Created").toDouble());
        rows << QVariantMap{{"key", id}, {"id", id}, {"name", shortName}, {"repo", r.repo}, {"tag", r.tag}, {"registry", r.registry},
                            {"size", i.value("Size").toDouble()}, {"sizeText", niceSize(i.value("Size").toDouble())},
                            {"created", created}, {"createdText", full.isEmpty() ? QString() : r.registry + '/' + r.repo},
                            {"usedBy", users}, {"inUse", !users.isEmpty()}, {"box", boxOf.value(id)},
                            {"letter", tile.value("letter")}, {"hue", tile.value("hue")}, {"newer", m_newer.value(id)}, {"pulling", -2}};
    }
    m_images->setRows(rows);
    // Search results: "Use" once their image is here
    QSet<QString> here;
    for (const QJsonObject &img : std::as_const(m_rawImages))
        for (const auto &t : img.value("RepoTags").toArray()) {
            const ImageRef r = ImageRef::parse(t.toString());
            here << r.registry + '/' + r.repo << r.full();
        }
    bool changed = false;
    QVariantList results;
    for (int i = 0; i < m_results->count(); ++i) {
        QVariantMap r = m_results->get(i);
        const bool h = here.contains(r.value("key").toString()) || here.contains(ImageRef::parse(r.value("ref").toString()).full());
        if (r.value("here").toBool() != h) { r["here"] = h; changed = true; }
        results << r;
    }
    if (changed) m_results->setRows(results);
}

void Engine::rebuildProjects()
{
    QMap<QString, QVariantMap> byName;
    for (auto it = m_projectFiles.begin(); it != m_projectFiles.end(); ++it)
        byName[it.key()] = {{"key", it.key()}, {"name", it.key()}, {"file", it.value()}, {"dir", QFileInfo(it.value()).absolutePath()},
                            {"services", QVariantList{}}, {"running", 0}, {"total", 0}, {"known", true}};
    for (int i = 0; i < m_items->count(); ++i) {
        const QVariantMap r = m_items->get(i);
        const QString p = r.value("project").toString();
        if (p.isEmpty()) continue;
        QVariantMap &proj = byName[p];
        if (proj.isEmpty()) proj = {{"key", p}, {"name", p}, {"file", QString()}, {"dir", QString()}, {"services", QVariantList{}},
                                    {"running", 0}, {"total", 0}, {"known", false}};
        // Where the compose file is: from the label compose puts on each container
        for (const QJsonObject &c : std::as_const(m_raw)) {
            if (c.value("Id").toString() != r.value("key").toString()) continue;
            const QJsonObject l = c.value("Labels").toObject();
            if (proj.value("file").toString().isEmpty()) {
                const QString files = l.value("com.docker.compose.project.config_files").toString().section(',', 0, 0);
                if (!files.isEmpty()) proj["file"] = files;
                proj["dir"] = l.value("com.docker.compose.project.working_dir").toString();
            }
        }
        QVariantList svc = proj.value("services").toList();
        svc << r;
        proj["services"] = svc;
        proj["total"] = proj.value("total").toInt() + 1;
        if (r.value("running").toBool()) proj["running"] = proj.value("running").toInt() + 1;
    }
    QVariantList rows;
    for (const QVariantMap &p : std::as_const(byName)) rows << p;
    m_projects->setRows(rows);
}

QVariantMap Engine::item(const QString &name) const
{
    for (int i = 0; i < m_items->count(); ++i) {
        const QVariantMap r = m_items->get(i);
        if (r.value("name").toString() == name || r.value("key").toString() == name) return r;
    }
    return {};
}

// ---------------------------------------------------------------- changes

QString Engine::unitOf(const QString &name) const
{
    return item(name).value("unit").toString();
}

void Engine::action(const QString &what, const QString &name, const QStringList &args)
{
    // A start in a unit of its own: what Podman leaves running for it (its network) lives as
    // long as it does, not as long as Lockers (zirah-locker-start)
    const bool starts = what == QLatin1String("start") || what == QLatin1String("restart");
    const QString named = item(name).value("name").toString();
    run(starts ? QString::fromLatin1(kLockerStart) : QStringLiteral("podman"), starts ? QStringList{named.isEmpty() ? name : named} + args : args,
        [this, what, name](int code, QByteArray, QByteArray err) {
        const bool ok = code == 0;
        const QString why = QString::fromUtf8(err).trimmed().section('\n', -1);
        // (whole sentences, so each language can put the verb where it goes)
        const QString text = what == QLatin1String("start") ? tr("Couldn't start %1: %2").arg(name, why)
                           : what == QLatin1String("stop") ? tr("Couldn't stop %1: %2").arg(name, why)
                           : what == QLatin1String("restart") ? tr("Couldn't restart %1: %2").arg(name, why)
                           : what == QLatin1String("remove") ? tr("Couldn't remove %1: %2").arg(name, why)
                           : tr("Couldn't %1 %2: %3").arg(what, name, why);
        emit done(what, ok, ok ? QString() : text);
        refresh();
    });
}

void Engine::start(const QString &name)
{
    const QString unit = unitOf(name);
    if (!unit.isEmpty()) {
        run("systemctl", {"--user", "start", unit}, [this, name](int code, QByteArray, QByteArray err) {
            emit done("start", code == 0, code == 0 ? QString() : QString::fromUtf8(err).trimmed());
            refresh();
        });
        return;
    }
    // A box being put back to an earlier day: that's finished first, or it stays closed (src/diary)
    if (zirah::putBackLeft(QStringLiteral("box_") + name)) {
        run("/usr/bin/zirah-diary", {"ready", "box:" + name, "--quiet"}, [this, name](int code, QByteArray, QByteArray err) {
            if (code == 0) return action("start", name, {"start", name});
            emit done("start", false, QString::fromUtf8(err).trimmed().section('\n', -1));
            refresh();
        });
        return;
    }
    action("start", name, {"start", name});
}

void Engine::stop(const QString &name)
{
    const QString unit = unitOf(name);
    if (!unit.isEmpty()) {
        run("systemctl", {"--user", "stop", unit}, [this](int code, QByteArray, QByteArray err) {
            emit done("stop", code == 0, code == 0 ? QString() : QString::fromUtf8(err).trimmed());
            refresh();
        });
        return;
    }
    action("stop", name, {"stop", "--time", "10", name});
}

void Engine::restart(const QString &name)
{
    const QString unit = unitOf(name);
    if (!unit.isEmpty()) {
        run("systemctl", {"--user", "restart", unit}, [this](int code, QByteArray, QByteArray) { emit done("restart", code == 0, {}); refresh(); });
        return;
    }
    action("restart", name, {"restart", "--time", "10", name});
}

void Engine::remove(const QString &name)
{
    const QString unit = unitOf(name);
    auto rm = [this, name] { action("remove", name, {"rm", "--force", "--time", "10", name}); };
    if (unit.isEmpty()) { rm(); return; }
    // Made to start at login: its Quadlet file goes too
    run("systemctl", {"--user", "stop", unit}, [this, unit, rm](int, QByteArray, QByteArray) {
        const QString file = QDir::homePath() + "/.config/containers/systemd/" + QString(unit).replace(QRegularExpression("\\.service$"), ".container");
        QFile::remove(file);
        run("systemctl", {"--user", "daemon-reload"}, [rm](int, QByteArray, QByteArray) { rm(); });
    });
}

void Engine::walls(const QString &name)
{
    api(kApi + "/containers/" + name + "/json", [this, name](int status, QJsonDocument doc) {
        if (status != 200) return;
        const QJsonObject o = doc.object();
        const QJsonObject host = o.value("HostConfig").toObject();
        QVariantList files;
        for (const auto &v : o.value("Mounts").toArray()) {
            const QJsonObject m = v.toObject();
            const QString type = m.value("Type").toString();
            if (type != "bind" && type != "volume") continue;
            QString src = m.value("Source").toString();
            if (src.startsWith(QDir::homePath() + '/')) src = src.mid(QDir::homePath().size() + 1);
            if (src.startsWith("/run/user/") || src.startsWith("/dev") || src == "/usr/share/fonts") continue;
            files << QVariantMap{{"source", type == "volume" ? tr("saved data “%1”").arg(m.value("Name").toString()) : src},
                                 {"inside", m.value("Destination").toString()}, {"write", m.value("RW").toBool()}, {"kind", type}};
        }
        QVariantList ports;
        const QJsonObject pb = o.value("NetworkSettings").toObject().value("Ports").toObject();
        for (auto it = pb.begin(); it != pb.end(); ++it)
            for (const auto &b : it.value().toArray()) {
                const QJsonObject x = b.toObject();
                const QString ip = x.value("HostIp").toString();
                ports << QVariantMap{{"host", x.value("HostPort").toString()}, {"inside", it.key()},
                                     {"local", ip == "127.0.0.1" || ip == "::1"}};
            }
        const QString net = host.value("NetworkMode").toString();
        emit wallsReady(name, {{"files", files}, {"ports", ports}, {"online", net != "none"}, {"network", net},
                               {"privileged", host.value("Privileged").toBool()},
                               {"devices", host.value("Devices").toArray().size()},
                               {"box", o.value("Config").toObject().value("Labels").toObject().value("org.zirah.box").toString() == "1"}});
    });
}

// ---------------------------------------------------------------- images

void Engine::search(const QString &textIn)
{
    const QString text = textIn.trimmed();
    const int serial = ++m_searchSerial;
    m_results->clear();
    m_searchNote.clear();
    if (text.isEmpty()) { m_searching = 0; emit resultsChanged(); return; }
    // A full name (with its registry): that one image
    const QString first = text.section('/', 0, 0);
    const bool fullName = (text.contains('/') && (first.contains('.') || first.contains(':') || first == "localhost"))
                          || text.contains(':') || text.contains('@');
    if (fullName) {
        const ImageRef r = ImageRef::parse(text);
        const QVariantMap tile = tileFor(r.repo);
        m_results->setRows({QVariantMap{{"key", r.full()}, {"name", r.repo.section('/', -1)}, {"ref", r.full()}, {"description", QString()},
                                        {"official", r.registry == "docker.io" && r.repo.startsWith("library/")}, {"registry", r.registry},
                                        {"letter", tile.value("letter")}, {"hue", tile.value("hue")}, {"checked", false}, {"fits", true},
                                        {"arches", QStringList{}}, {"size", 0}, {"sizeText", QString()}, {"error", QString()}, {"here", false}}});
        emit resultsChanged();
        check(r.full());
        return;
    }
    m_searching = 2;
    emit resultsChanged();
    const QStringList terms{text, "quay.io/" + text};
    for (const QString &term : terms) {
        QUrlQuery q;
        q.addQueryItem("term", term);
        q.addQueryItem("limit", "8");
        api(kApi + "/images/search?" + q.toString(QUrl::FullyEncoded), [this, serial, term](int status, QJsonDocument doc) {
            if (serial != m_searchSerial) return;
            --m_searching;
            if (status != 200 && term.startsWith("quay.io/") == false)
                m_searchNote = tr("Docker Hub didn't answer. Is this computer online?");
            QVariantList rows;
            for (int i = 0; i < m_results->count(); ++i) rows << m_results->get(i);
            QSet<QString> here;
            for (const QJsonObject &img : std::as_const(m_rawImages))
                for (const auto &t : img.value("RepoTags").toArray()) here << ImageRef::parse(t.toString()).registry + '/' + ImageRef::parse(t.toString()).repo;
            int n = 0;
            for (const auto &v : doc.array()) {
                const QJsonObject o = v.toObject();
                const ImageRef r = ImageRef::parse(o.value("Name").toString());
                const QString key = r.registry + '/' + r.repo;
                const QVariantMap tile = tileFor(r.repo);
                rows << QVariantMap{{"key", key}, {"name", r.registry == "docker.io" && r.repo.startsWith("library/") ? r.repo.mid(8) : r.repo},
                                    {"ref", key + ":latest"}, {"description", o.value("Description").toString().simplified()},
                                    {"official", !o.value("Official").toString().isEmpty() || r.repo.startsWith("library/")},
                                    {"registry", r.registry}, {"letter", tile.value("letter")}, {"hue", tile.value("hue")}, {"checked", false},
                                    {"fits", true}, {"arches", QStringList{}}, {"size", 0}, {"sizeText", QString()}, {"error", QString()},
                                    {"here", here.contains(key)}};
                if (++n >= 8) break;
            }
            // Official images first, then Docker Hub's order, then Quay's
            std::stable_sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
                return a.toMap().value("official").toBool() && !b.toMap().value("official").toBool();
            });
            m_results->setRows(rows);
            emit resultsChanged();
            // Whether the first few fit this computer, and their size
            for (int i = 0; i < qMin(4, int(rows.size())); ++i) check(rows[i].toMap().value("ref").toString());
        });
    }
}

void Engine::check(const QString &ref)
{
    m_registry.check(ref, [this, ref](QVariantMap facts) {
        const int i = m_results->indexOf(ImageRef::parse(ref).registry + '/' + ImageRef::parse(ref).repo);
        const int j = i >= 0 ? i : m_results->indexOf(ImageRef::parse(ref).full());
        if (j >= 0) {
            QVariantList rows;
            for (int k = 0; k < m_results->count(); ++k) rows << m_results->get(k);
            QVariantMap r = rows[j].toMap();
            r["checked"] = true;
            r["fits"] = facts.value("fits", true);
            r["arches"] = facts.value("arches");
            r["size"] = facts.value("size");
            r["sizeText"] = facts.value("size").toDouble() > 0 ? niceSize(facts.value("size").toDouble()) : QString();
            r["error"] = facts.value("error").toString();
            rows[j] = r;
            m_results->setRows(rows);
        }
        emit checked(ref, facts);
    });
}

QVariantList Engine::pulls() const
{
    QVariantList out;
    for (const Pull &p : m_pulls)
        out << QVariantMap{{"ref", p.ref}, {"current", double(p.current)}, {"total", double(p.total)}, {"parts", int(p.parts.size())},
                           {"partsDone", int(p.doneParts.size())}, {"status", p.status}, {"error", p.error}, {"finished", p.finished},
                           {"text", p.total ? tr("%1 of %2 · %3 of %4 parts").arg(niceSize(p.current), niceSize(p.total)).arg(p.doneParts.size()).arg(p.parts.size())
                                            : p.status}};
    return out;
}

void Engine::pull(const QString &refIn)
{
    if (lockers::noInstalls()) { emit done("pull", false, lockers::noInstallsText()); return; }   // (src/lend)
    const ImageRef r = ImageRef::parse(refIn);
    const QString ref = r.full();
    for (const Pull &p : std::as_const(m_pulls)) if (p.ref == ref && !p.finished) return;
    m_pulls.erase(std::remove_if(m_pulls.begin(), m_pulls.end(), [&](const Pull &p) { return p.ref == ref; }), m_pulls.end());
    Pull p;
    p.ref = ref;
    p.status = tr("Starting…");
    m_pulls << p;
    emit pullsChanged();
    rebuildImages();
    // Docker's create-image call reports each part's bytes as they arrive
    QUrlQuery q;
    q.addQueryItem("fromImage", r.registry + '/' + r.repo);
    q.addQueryItem("tag", r.tag);
    auto *h = new UnixHttp(socketPath(), this);
    auto find = [this, ref]() -> Pull * {
        for (Pull &x : m_pulls) if (x.ref == ref) return &x;
        return nullptr;
    };
    connect(h, &UnixHttp::line, this, [this, find](const QByteArray &line) {
        Pull *p = find();
        if (!p) return;
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.contains("error")) { p->error = o.value("error").toString(); emit pullsChanged(); return; }
        const QString status = o.value("status").toString(), id = o.value("id").toString();
        const QJsonObject d = o.value("progressDetail").toObject();
        if (!id.isEmpty() && id.size() >= 8) {
            auto &part = p->parts[id];
            if (d.contains("total")) part.second = qint64(d.value("total").toDouble());
            if (d.contains("current")) part.first = qint64(d.value("current").toDouble());
            if (status.contains("complete", Qt::CaseInsensitive) || status.contains("exists", Qt::CaseInsensitive)) {
                p->doneParts << id;
                if (part.second) part.first = part.second;
            }
        }
        p->current = p->total = 0;
        for (auto it = p->parts.begin(); it != p->parts.end(); ++it) { p->current += it->first; p->total += it->second; }
        p->status = status;
        emit pullsChanged();
        rebuildImages();
    });
    connect(h, &UnixHttp::finished, this, [this, find, ref](int status, const QByteArray &body) {
        Pull *p = find();
        if (!p) return;
        p->finished = true;
        if (status != 200 && p->error.isEmpty()) p->error = QString::fromUtf8(body).trimmed().left(200);
        emit pullsChanged();
        emit done("pull", p->error.isEmpty(), p->error.isEmpty() ? tr("%1 is here.").arg(ref) : tr("Couldn't get %1: %2").arg(ref, p->error));
        refresh();
    });
    connect(h, &UnixHttp::failed, this, [this, find, ref](const QString &why) {
        Pull *p = find();
        if (!p) return;
        p->finished = true;
        p->error = why;
        emit pullsChanged();
        emit done("pull", false, tr("Couldn't get %1: %2").arg(ref, why));
        rebuildImages();
    });
    h->post("/images/create?" + q.toString(QUrl::FullyEncoded));
}

void Engine::dismissPull(const QString &ref)
{
    m_pulls.erase(std::remove_if(m_pulls.begin(), m_pulls.end(), [&](const Pull &p) { return p.ref == ref && p.finished; }), m_pulls.end());
    emit pullsChanged();
    rebuildImages();
}

void Engine::removeImage(const QString &id)
{
    run("podman", {"rmi", id}, [this](int code, QByteArray, QByteArray err) {
        emit done("removeImage", code == 0, code == 0 ? tr("Image removed.") : QString::fromUtf8(err).trimmed().section('\n', -1));
        refresh();
    });
}

void Engine::cleanUp()
{
    // Only images no container or box uses; saved data and stopped containers stay
    run("podman", {"image", "prune", "--all", "--force"}, [this](int code, QByteArray out, QByteArray err) {
        const int n = QString::fromUtf8(out).split('\n', Qt::SkipEmptyParts).size();
        emit done("cleanUp", code == 0, code == 0 ? tr("Removed %n unused image(s).", nullptr, n) : QString::fromUtf8(err).trimmed());
        refresh();
    });
}

void Engine::checkForNewer()
{
    for (const QJsonObject &i : std::as_const(m_rawImages)) {
        const QJsonArray tags = i.value("RepoTags").toArray();
        if (tags.isEmpty()) continue;
        const QString id = i.value("Id").toString();
        QStringList digests;
        for (const auto &d : i.value("RepoDigests").toArray()) digests << d.toString().section('@', 1);
        m_registry.check(tags.first().toString(), [this, id, digests](QVariantMap facts) {
            const QString remote = facts.value("digest").toString();
            if (!facts.value("ok").toBool() || remote.isEmpty()) return;
            m_newer[id] = digests.contains(remote) ? QStringLiteral("current") : QStringLiteral("newer");
            rebuildImages();
        });
    }
}

void Engine::imageDefaults(const QString &ref)
{
    run("podman", {"image", "inspect", ref}, [this, ref](int code, QByteArray out, QByteArray) {
        QVariantMap facts;
        if (code == 0) {
            const QJsonObject cfg = QJsonDocument::fromJson(out).array().first().toObject().value("Config").toObject();
            QVariantList ports, volumes, env;
            for (const QString &p : cfg.value("ExposedPorts").toObject().keys())
                ports << QVariantMap{{"inside", p.section('/', 0, 0).toInt()}, {"proto", p.section('/', 1, 1)}};
            for (const QString &v : cfg.value("Volumes").toObject().keys()) volumes << v;
            for (const auto &e : cfg.value("Env").toArray()) {
                const QString s = e.toString();
                const QString k = s.section('=', 0, 0);
                if (k == "PATH" || k.startsWith("LANG") || k.endsWith("_VERSION") || k.endsWith("_SHA256") || k == "GOSU_VERSION") continue;
                env << QVariantMap{{"key", k}, {"value", s.section('=', 1)}};
            }
            facts = {{"ports", ports}, {"volumes", volumes}, {"env", env}, {"here", true}};
        } else facts = {{"here", false}};
        emit defaults(ref, facts);
    });
}

// ---------------------------------------------------------------- making a container

static bool validName(const QString &n)
{
    static const QRegularExpression re("^[a-zA-Z0-9][a-zA-Z0-9_.-]*$");
    return re.match(n).hasMatch();
}

QString Engine::suggestName(const QString &image) const
{
    QString base = ImageRef::parse(image).repo.section('/', -1).toLower();
    base.replace(QRegularExpression("[^a-z0-9_.-]"), "-");
    if (base.isEmpty()) base = "container";
    QString name = base;
    for (int n = 2; !item(name).isEmpty(); ++n) name = base + '-' + QString::number(n);
    return name;
}

QString Engine::problemWith(const QVariantMap &spec) const
{
    const QString name = spec.value("name").toString();
    if (spec.value("image").toString().trimmed().isEmpty()) return tr("Pick an image first.");
    if (!validName(name)) return tr("A name can have letters, digits, dots, dashes and underscores, and starts with a letter or digit.");
    if (!item(name).isEmpty()) return tr("Something here is already called %1.").arg(name);
    QSet<int> hostPorts;
    for (const QVariant &v : spec.value("ports").toList()) {
        const QVariantMap p = v.toMap();
        const int h = p.value("host").toInt(), i = p.value("inside").toInt();
        if (h < 1024 || h > 65535) return tr("Ports on this computer go from 1024 to 65535 (lower ones need admin rights).");
        if (i < 1 || i > 65535) return tr("A port inside goes from 1 to 65535.");
        if (hostPorts.contains(h)) return tr("Port %1 is used twice.").arg(h);
        hostPorts << h;
        for (int k = 0; k < m_items->count(); ++k)
            for (const QVariant &q : m_items->get(k).value("ports").toList())
                if (q.toMap().value("host").toInt() == h) return tr("Port %1 is already used by %2.").arg(h).arg(m_items->get(k).value("name").toString());
    }
    for (const QVariant &v : spec.value("folders").toList()) {
        const QVariantMap f = v.toMap();
        if (!QFileInfo(f.value("host").toString()).isDir()) return tr("The folder %1 isn't there.").arg(f.value("host").toString());
        if (!f.value("inside").toString().startsWith('/')) return tr("A folder inside starts with / (like /data).");
    }
    for (const QVariant &v : spec.value("env").toList()) {
        const QString k = v.toMap().value("key").toString();
        if (!k.isEmpty() && !QRegularExpression("^[A-Za-z_][A-Za-z0-9_]*$").match(k).hasMatch()) return tr("A setting's name has letters, digits and underscores: %1").arg(k);
    }
    return {};
}

static QString secretName(const QString &container, const QString &key)
{
    return container + "-" + key.toLower().replace('_', '-');
}

// The arguments shared by "podman run" and the Quadlet file
struct Parts {
    QStringList ports, volumes, env, secrets;
};
static Parts partsOf(const QVariantMap &spec)
{
    Parts p;
    const bool network = spec.value("reach").toString() == "network";
    for (const QVariant &v : spec.value("ports").toList()) {
        const QVariantMap m = v.toMap();
        const QString proto = m.value("proto").toString() == "udp" ? "/udp" : QString();
        p.ports << (network ? QString() : QStringLiteral("127.0.0.1:")) + QString::number(m.value("host").toInt()) + ':' + QString::number(m.value("inside").toInt()) + proto;
    }
    for (const QVariant &v : spec.value("folders").toList()) {
        const QVariantMap m = v.toMap();
        p.volumes << m.value("host").toString() + ':' + m.value("inside").toString() + (m.value("readOnly").toBool() ? ":ro" : "");
    }
    const QString name = spec.value("name").toString();
    for (const QVariant &v : spec.value("env").toList()) {
        const QVariantMap m = v.toMap();
        const QString k = m.value("key").toString().trimmed();
        if (k.isEmpty()) continue;
        if (m.value("secret").toBool()) p.secrets << secretName(name, k) + ",type=env,target=" + k;
        else p.env << k + '=' + m.value("value").toString();
    }
    return p;
}

QString Engine::commandFor(const QVariantMap &spec) const
{
    const Parts p = partsOf(spec);
    QStringList lines{"podman run -d --name " + spec.value("name").toString()};
    for (const QString &s : p.ports) lines << "  -p " + s;
    const QString home = QDir::homePath();
    for (QString s : p.volumes) { if (s.startsWith(home)) s = "~" + s.mid(home.size()); lines << "  -v " + s; }
    for (const QString &s : p.secrets) lines << "  --secret " + s;
    for (const QString &s : p.env) lines << "  -e " + (s.contains(' ') ? '"' + s + '"' : s);
    QString last;
    if (spec.value("memoryMB").toInt() > 0) last += "--memory " + QString::number(spec.value("memoryMB").toInt()) + "m ";
    if (spec.value("restart").toBool() && !spec.value("atLogin").toBool()) last += "--restart on-failure ";
    lines << "  " + last + spec.value("image").toString();
    return lines.join('\n');
}

static QString quadletValue(QString v)
{
    // systemd unit syntax: quote values with spaces, escape quotes and backslashes
    if (!v.contains(' ') && !v.contains('"') && !v.contains('\\') && !v.contains('%')) return v;
    v.replace('\\', "\\\\").replace('"', "\\\"").replace('%', "%%");
    return '"' + v + '"';
}

void Engine::create(const QVariantMap &spec)
{
    if (lockers::noInstalls()) { emit done("create", false, lockers::noInstallsText()); return; }   // (src/lend)
    const QString problem = problemWith(spec);
    if (!problem.isEmpty()) { emit done("create", false, problem); return; }
    const QString name = spec.value("name").toString(), image = spec.value("image").toString();
    // Secrets first (podman secret create NAME -, the value on its standard input)
    QList<QPair<QString, QString>> secrets;
    for (const QVariant &v : spec.value("env").toList()) {
        const QVariantMap m = v.toMap();
        if (m.value("secret").toBool() && !m.value("key").toString().trimmed().isEmpty())
            secrets << qMakePair(secretName(name, m.value("key").toString().trimmed()), m.value("value").toString());
    }
    auto afterSecrets = std::make_shared<std::function<void()>>();
    *afterSecrets = [this, spec, name, image] {
        const Parts p = partsOf(spec);
        if (spec.value("atLogin").toBool()) {
            // A Quadlet file: systemd starts it with the session (default.target)
            QStringList unit{"# Made by Lockers (Zirah). Edit here or in Lockers.", "[Unit]", "Description=" + name + " (Lockers)", "",
                             "[Container]", "ContainerName=" + name, "Image=" + image, "Label=org.zirah.lockers=1"};
            for (const QString &s : p.ports) unit << "PublishPort=" + s;
            for (const QString &s : p.volumes) unit << "Volume=" + quadletValue(s);
            for (const QString &s : p.env) unit << "Environment=" + quadletValue(s);
            for (const QString &s : p.secrets) unit << "Secret=" + s;
            if (spec.value("memoryMB").toInt() > 0) unit << "PodmanArgs=--memory " + QString::number(spec.value("memoryMB").toInt()) + "m";
            unit << "" << "[Service]" << (spec.value("restart").toBool() ? "Restart=on-failure" : "Restart=no") << "TimeoutStartSec=900"
                 << "" << "[Install]" << "WantedBy=default.target" << "";
            const QString dir = QDir::homePath() + "/.config/containers/systemd";
            QDir().mkpath(dir);
            QSaveFile f(dir + '/' + name + ".container");
            if (!f.open(QIODevice::WriteOnly) || f.write(unit.join('\n').toUtf8()) < 0 || !f.commit()) {
                emit done("create", false, tr("Couldn't write %1.").arg(f.fileName()));
                return;
            }
            run("systemctl", {"--user", "daemon-reload"}, [this, name](int, QByteArray, QByteArray) {
                run("systemctl", {"--user", "start", name + ".service"}, [this, name](int code, QByteArray, QByteArray err) {
                    emit done("create", code == 0, code == 0 ? tr("%1 is running, and starts when you log in.").arg(name)
                                                             : tr("%1 didn't start: %2").arg(name, QString::fromUtf8(err).trimmed()));
                    if (code == 0) emit created(name);
                    refresh();
                });
            });
            return;
        }
        QStringList args{"run", "-d", "--name", name, "--label", "org.zirah.lockers=1"};
        for (const QString &s : p.ports) args << "-p" << s;
        for (const QString &s : p.volumes) args << "-v" << s;
        for (const QString &s : p.secrets) args << "--secret" << s;
        for (const QString &s : p.env) args << "-e" << s;
        if (spec.value("memoryMB").toInt() > 0) args << "--memory" << QString::number(spec.value("memoryMB").toInt()) + "m";
        if (spec.value("restart").toBool()) args << "--restart" << "on-failure";
        args << image;
        run(QString::fromLatin1(kLockerStart), QStringList{name} + args, [this, name](int code, QByteArray, QByteArray err) {
            emit done("create", code == 0, code == 0 ? tr("%1 is running.").arg(name)
                                                     : tr("%1 didn't start: %2").arg(name, QString::fromUtf8(err).trimmed().section('\n', -1)));
            if (code == 0) emit created(name);
            refresh();
        });
    };
    if (secrets.isEmpty()) { (*afterSecrets)(); return; }
    auto left = std::make_shared<int>(secrets.size());
    auto failed = std::make_shared<bool>(false);
    for (const auto &s : secrets) {
        run("podman", {"secret", "create", "--replace", s.first, "-"}, [this, left, failed, afterSecrets](int code, QByteArray, QByteArray err) {
            if (code != 0 && !*failed) { *failed = true; emit done("create", false, tr("Couldn't keep a secret: %1").arg(QString::fromUtf8(err).trimmed())); }
            if (--*left == 0 && !*failed) (*afterSecrets)();
        }, s.second.toUtf8());
    }
}

// ---------------------------------------------------------------- projects

void Engine::loadSettings()
{
    QFile f(QDir::homePath() + "/.config/zirah/lockers.json");
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonObject p = o.value("projects").toObject();
    for (auto it = p.begin(); it != p.end(); ++it) m_projectFiles.insert(it.key(), it.value().toString());
}

void Engine::saveSettings() const
{
    QJsonObject p;
    for (auto it = m_projectFiles.begin(); it != m_projectFiles.end(); ++it) p.insert(it.key(), it.value());
    QDir().mkpath(QDir::homePath() + "/.config/zirah");
    QSaveFile f(QDir::homePath() + "/.config/zirah/lockers.json");
    if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(QJsonObject{{"projects", p}}).toJson()); f.commit(); }
}

QStringList Engine::composeArgs(const QString &name) const
{
    QString file = m_projectFiles.value(name);
    for (int i = 0; file.isEmpty() && i < m_projects->count(); ++i)
        if (m_projects->get(i).value("name").toString() == name) file = m_projects->get(i).value("file").toString();
    QStringList args{"-p", name};
    if (!file.isEmpty()) args = QStringList{"-f", file} + args;
    return args;
}

void Engine::compose(const QString &what, const QString &name, const QStringList &args)
{
    const QStringList base = composeArgs(name);
    QString dir;
    if (base.first() == "-f") dir = QFileInfo(base.at(1)).absolutePath();
    auto *p = new QProcess(this);
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    e.insert("DOCKER_HOST", "unix://" + socketPath());
    p->setProcessEnvironment(e);
    if (!dir.isEmpty()) p->setWorkingDirectory(dir);
    connect(p, &QProcess::finished, this, [this, p, what, name](int code, QProcess::ExitStatus) {
        const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        p->deleteLater();
        emit done(what, code == 0, code == 0 ? QString() : tr("%1: %2").arg(name, err.section('\n', -1)));
        refresh();
    });
    p->start("docker-compose", base + args);
}

void Engine::openProject(const QString &fileIn)
{
    QString file = fileIn;
    if (file.startsWith("file://")) file = QUrl(file).toLocalFile();
    QFileInfo fi(file);
    if (fi.isDir()) {
        for (const QString &n : {"compose.yaml", "compose.yml", "docker-compose.yml", "docker-compose.yaml"})
            if (QFileInfo::exists(fi.absoluteFilePath() + '/' + n)) { fi = QFileInfo(fi.absoluteFilePath() + '/' + n); break; }
    }
    if (!fi.isFile()) { emit done("openProject", false, tr("There's no compose file there.")); return; }
    // Compose names a project after its folder, in lower case, with only letters, digits, - and _
    QString name = fi.absoluteDir().dirName().toLower();
    name.replace(QRegularExpression("[^a-z0-9_-]"), "");
    if (name.isEmpty()) name = "project";
    m_projectFiles.insert(name, fi.absoluteFilePath());
    saveSettings();
    rebuildProjects();
    rebuildTotals();
    emit done("openProject", true, name);
}

void Engine::projectUp(const QString &name) { compose("projectUp", name, {"up", "-d"}); }
void Engine::projectStop(const QString &name) { compose("projectStop", name, {"stop"}); }

void Engine::projectUpdate(const QString &name)
{
    const QStringList base = composeArgs(name);
    QString dir;
    if (base.first() == "-f") dir = QFileInfo(base.at(1)).absolutePath();
    auto *p = new QProcess(this);
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    e.insert("DOCKER_HOST", "unix://" + socketPath());
    p->setProcessEnvironment(e);
    if (!dir.isEmpty()) p->setWorkingDirectory(dir);
    connect(p, &QProcess::finished, this, [this, p, name](int code, QProcess::ExitStatus) {
        p->deleteLater();
        if (code != 0) { emit done("projectUpdate", false, tr("%1: couldn't get newer images.").arg(name)); return; }
        compose("projectUpdate", name, {"up", "-d"});
    });
    p->start("docker-compose", base + QStringList{"pull"});
}

void Engine::forgetProject(const QString &name)
{
    m_projectFiles.remove(name);
    saveSettings();
    rebuildProjects();
}

QString Engine::projectFile(const QString &name) const
{
    const QStringList base = composeArgs(name);
    if (base.first() != "-f") return {};
    QFile f(base.at(1));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 512 * 1024) return {};
    return QString::fromUtf8(f.readAll());
}

QStringList Engine::homeFolders() const
{
    QStringList out;
    for (const QFileInfo &fi : QDir(QDir::homePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        out << fi.fileName();
    return out;
}

QString Engine::homePath() const { return QDir::homePath(); }

void Engine::openTerminal(const QStringList &command, const QString &note) const
{
    // The window closes when its shell ends. One that couldn't start (a container
    // without any shell) has said why: the window waits for Enter, so it can be read.
    static const QString run = QStringLiteral(
        "[ -z \"$1\" ] || printf '\\033[2m%s\\033[0m\\n' \"$1\"; shift; t=$(date +%s); \"$@\"; s=$?; "
        "if [ $s -ge 125 ] && [ $s -le 127 ] && [ $(($(date +%s) - t)) -lt 3 ]; then read -r _; fi; exit $s");
    QStringList args;
    if (!command.isEmpty()) args = QStringList{"--working-directory", QDir::homePath(), "-e", "sh", "-c", run, "sh", note} + command;
    QProcess::startDetached("zirah-terminal", args);
}

QStringList Engine::composeFiles() const
{
    QStringList out;
    const QStringList names{"compose.yaml", "compose.yml", "docker-compose.yml", "docker-compose.yaml"};
    std::function<void(const QString &, int)> walk = [&](const QString &dir, int depth) {
        for (const QString &n : names)
            if (QFileInfo(dir + '/' + n).isFile()) { out << dir + '/' + n; break; }
        if (depth == 0 || out.size() > 40) return;
        for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (fi.fileName() == "Linux files" || fi.isSymLink()) continue;
            walk(fi.absoluteFilePath(), depth - 1);
        }
    };
    walk(QDir::homePath(), 3);
    return out;
}

void Engine::listVolumes(const QJsonObject &df)
{
    api(kApi + "/volumes/json", [this, df](int status, QJsonDocument doc) {
        if (status == 200) applyVolumes(df, doc.array());
    });
}

void Engine::applyVolumes(const QJsonObject &df, const QJsonArray &list)
{
    {
        QHash<QString, double> sizes;
        QHash<QString, int> links;
        for (const auto &v : df.value("Volumes").toArray()) {
            sizes.insert(v.toObject().value("VolumeName").toString(), v.toObject().value("Size").toDouble());
            links.insert(v.toObject().value("VolumeName").toString(), v.toObject().value("Links").toInt());
        }
        QVariantList rows;
        for (const auto &v : list) {
            const QJsonObject o = v.toObject();
            const QString name = o.value("Name").toString();
            const QJsonObject labels = o.value("Labels").toObject();
            const QDateTime created = QDateTime::fromString(o.value("CreatedAt").toString(), Qt::ISODateWithMs);
            rows << QVariantMap{{"key", name}, {"name", labels.value("com.docker.compose.volume").toString(name)}, {"size", sizes.value(name)},
                                {"sizeText", niceSize(sizes.value(name))}, {"usedBy", links.value(name)},
                                {"project", labels.value("com.docker.compose.project").toString()},
                                {"created", created.toSecsSinceEpoch()}, {"createdText", created.isValid() ? QLocale().toString(created.date(), QLocale::ShortFormat) : QString()},
                                {"id", name}};
        }
        m_volumes->setRows(rows);
    }
}

void Engine::removeVolume(const QString &name)
{
    run("podman", {"volume", "rm", name}, [this](int code, QByteArray, QByteArray err) {
        emit done("removeVolume", code == 0, code == 0 ? tr("Saved data removed.") : QString::fromUtf8(err).trimmed().section('\n', -1));
        refresh();
    });
}
}
