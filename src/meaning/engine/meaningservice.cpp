// SPDX-License-Identifier: GPL-3.0-or-later
#include "meaningservice.h"

#include <QDBusArgument>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QThread>

#include <sys/stat.h>

namespace zirah::meaning
{
namespace
{
const QString kModelList = QStringLiteral("/usr/share/zirah/ai/meaning-model.json");
const QString kModels = QStringLiteral("/var/lib/zirah-ai/models");
const QString kMark = QStringLiteral("/var/lib/zirah-ai/meaning-waiting");   // what was still to fetch: "words" or "pictures"
const QString kEnv = QStringLiteral("/run/zirah-ai/meaning.env");
const QString kSocket = QStringLiteral("/run/zirah-ai-meaning/engine.sock");
const QString kUnit = QStringLiteral("zirah-ai-meaning.service");
constexpr qint64 kMB = 1024 * 1024;
// Measured 18 Dec 2026 (docs/design.md): 640 MB with words only, 1.3 GB with the pictures part
constexpr qint64 kWordsMB = 700, kEyesMB = 1400;
constexpr int kIdleSeconds = 120;
constexpr int kStartLimit = 120;          // seconds, from a slow disk
constexpr int kMostItems = 32;
constexpr int kMostLetters = 2400;        // in one text
constexpr qsizetype kMostRequest = 6 * 1024 * 1024;

bool writeFile(const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    if (!f.commit()) return false;
    ::chmod(QFile::encodeName(path).constData(), 0644);
    return true;
}

QDBusInterface systemd() { return QDBusInterface(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                 QStringLiteral("org.freedesktop.systemd1.Manager"), QDBusConnection::systemBus()); }

QString unitState()
{
    QDBusInterface mgr = systemd();
    QDBusReply<QDBusObjectPath> path = mgr.call(QStringLiteral("GetUnit"), kUnit);
    if (!path.isValid()) return {};
    QDBusInterface props(QStringLiteral("org.freedesktop.systemd1"), path.value().path(), QStringLiteral("org.freedesktop.DBus.Properties"), QDBusConnection::systemBus());
    QDBusReply<QDBusVariant> v = props.call(QStringLiteral("Get"), QStringLiteral("org.freedesktop.systemd1.Unit"), QStringLiteral("ActiveState"));
    return v.isValid() ? v.value().variant().toString() : QString();
}

qint64 meminfo(const char *key)
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    for (const QByteArray &l : f.readAll().split('\n'))
        if (l.startsWith(key)) return l.simplified().split(' ').value(1).toLongLong() * 1024;
    return 0;
}

// The download that isn't done yet: the pictures part too?
bool wantsPictures()
{
    QFile f(kMark);
    return f.open(QIODevice::ReadOnly) && f.readAll().startsWith("pictures");
}

bool metered()
{
    QFile f(QStringLiteral("/run/zirah-net/network.json"));
    return f.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("metered")).toBool();
}
}

MeaningService::MeaningService(QObject *parent) : QObject(parent), m_fetcher(kModels), m_engine(kSocket)
{
    QFile f(kModelList);
    if (f.open(QIODevice::ReadOnly)) m_model = QJsonDocument::fromJson(f.readAll()).object();
    m_fetcher.setMetered(&metered);
    connect(&m_fetcher, &Fetcher::changed, this, &MeaningService::Changed);
    // (the words part works already while the pictures part is on its way)
    connect(&m_fetcher, &Fetcher::arrived, this, &MeaningService::Changed);
    connect(&m_fetcher, &Fetcher::finished, this, [this] {
        QFile::remove(kMark);
        emit Changed();
    });
    m_startPoll.setInterval(150);
    connect(&m_startPoll, &QTimer::timeout, this, &MeaningService::pollStart);
    m_idle.setSingleShot(true);
    m_idle.setInterval(kIdleSeconds * 1000);
    connect(&m_idle, &QTimer::timeout, this, [this] {
        if (m_jobs.isEmpty()) stopEngine();
    });
}

PinnedFile MeaningService::file(const char *part) const
{
    const QJsonObject o = m_model.value(QLatin1String(part)).toObject();
    const QString name = o.value(QLatin1String("file")).toString();
    PinnedFile f;
    f.id = QLatin1String(part);
    f.name = name;
    f.from = QUrl(QStringLiteral("https://huggingface.co/%1/resolve/%2/%3").arg(m_model.value(QLatin1String("repo")).toString(),
                                                                               m_model.value(QLatin1String("revision")).toString(), name));
    f.bytes = qint64(o.value(QLatin1String("bytes")).toDouble());
    f.sha256 = o.value(QLatin1String("sha256")).toString().toLatin1();
    return f;
}

bool MeaningService::waiting() { return QFileInfo::exists(kMark); }

bool MeaningService::start()
{
    if (!QDBusConnection::systemBus().registerObject(QStringLiteral("/org/zirah/AI/Meaning"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
        return false;
    // Left running by an earlier run of this service
    stopEngine();
    // A download that a restart stopped goes on
    if (waiting()) {
        const bool pictures = wantsPictures();
        QTimer::singleShot(5000, this, [this, pictures] { m_fetcher.want(pictures ? QList<PinnedFile>{file("words"), file("pictures")} : QList<PinnedFile>{file("words")}); });
    }
    return true;
}

void MeaningService::stop()
{
    m_fetcher.stop();
    stopEngine();
}

QString MeaningService::engineState() const
{
    return m_phase == Ready ? QStringLiteral("ready") : m_phase == Starting ? QStringLiteral("starting") : m_broken.isEmpty() ? QStringLiteral("asleep") : QStringLiteral("broken");
}

QString MeaningService::Status()
{
    const PinnedFile words = file("words"), pictures = file("pictures");
    // What the one progress line is about: everything still to come, and what's here of it
    qint64 total = 0, done = 0;
    if (m_fetcher.busy()) {
        const bool both = !m_fetcher.have(pictures) && wantsPictures();
        if (!m_fetcher.have(words)) total += words.bytes;
        else if (both && m_fetcher.current() == QLatin1String("pictures")) { total += words.bytes; done += words.bytes; }
        if (both) total += pictures.bytes;
        done += m_fetcher.done();
    }
    const QJsonObject out{{"words", QJsonObject{{"here", m_fetcher.have(words)}, {"bytes", double(words.bytes)}}},
                          {"pictures", QJsonObject{{"here", m_fetcher.have(pictures)}, {"bytes", double(pictures.bytes)}}},
                          {"state", m_fetcher.state()},
                          {"fetching", m_fetcher.current()},
                          {"why", m_fetcher.why()},
                          {"needs", double(m_fetcher.needs())},
                          {"done", double(done)},
                          {"total", double(total)},
                          {"perSecond", double(m_fetcher.perSecond())},
                          {"engine", engineState()},
                          {"engineWhy", m_broken},
                          {"memoryMB", double(meminfo("MemTotal:") / kMB)},
                          {"version", m_model.value(QLatin1String("version"))},
                          {"name", m_model.value(QLatin1String("name"))},
                          {"by", m_model.value(QLatin1String("by"))},
                          {"license", m_model.value(QLatin1String("license"))}};
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

// ---- who may ---------------------------------------------------------------------------------

void MeaningService::allowed(const QString &action, bool ask, const std::function<void(QDBusConnection, QDBusMessage)> &yes)
{
    if (!calledFromDBus()) return;
    setDelayedReply(true);
    const QDBusMessage msg = message();
    QDBusConnection conn = connection();
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                       QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CheckAuthorization"));
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name");
    subject.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QDBusVariant>());
    subject.beginMapEntry();
    subject << QStringLiteral("name") << QDBusVariant(msg.service());
    subject.endMapEntry();
    subject.endMap();
    subject.endStructure();
    QDBusArgument details;
    details.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    details.endMap();
    call << QVariant::fromValue(subject) << action << QVariant::fromValue(details) << uint(ask ? 1 : 0) << QString();
    auto *watcher = new QDBusPendingCallWatcher(conn.asyncCall(call, ask ? 5 * 60 * 1000 : 30 * 1000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [msg, conn, yes](QDBusPendingCallWatcher *w) mutable {
        w->deleteLater();
        bool authorized = false;
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
            const QDBusArgument arg = r.arguments().first().value<QDBusArgument>();
            arg.beginStructure();
            arg >> authorized;
            arg.endStructure();
        }
        if (authorized) yes(conn, msg);
        else conn.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("denied")));
    });
}

// ---- the files -------------------------------------------------------------------------------

void MeaningService::Get(bool pictures)
{
    allowed(QStringLiteral("org.zirah.ai.use"), false, [this, pictures](QDBusConnection conn, const QDBusMessage &msg) {
        writeFile(kMark, pictures ? "pictures\n" : "words\n");
        m_fetcher.want(pictures ? QList<PinnedFile>{file("words"), file("pictures")} : QList<PinnedFile>{file("words")});
        if (!m_fetcher.busy()) QFile::remove(kMark);   // all here already
        conn.send(msg.createReply());
        emit Changed();
    });
}

void MeaningService::Cancel()
{
    allowed(QStringLiteral("org.zirah.ai.use"), false, [this](QDBusConnection conn, const QDBusMessage &msg) {
        m_fetcher.cancel();
        QFile::remove(kMark);
        conn.send(msg.createReply());
        emit Changed();
    });
}

void MeaningService::Remove(const QString &what)
{
    if (what != QLatin1String("all") && what != QLatin1String("pictures")) {
        if (calledFromDBus()) sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("all or pictures"));
        return;
    }
    allowed(QStringLiteral("org.zirah.ai.admin"), true, [this, what](QDBusConnection conn, const QDBusMessage &msg) {
        m_fetcher.cancel();
        QFile::remove(kMark);
        failAll(QStringLiteral("gone"));
        stopEngine();
        QFile::remove(kModels + QLatin1Char('/') + file("pictures").name);
        if (what == QLatin1String("all")) QFile::remove(kModels + QLatin1Char('/') + file("words").name);
        conn.send(msg.createReply());
        emit Changed();
    });
}

// ---- asking ----------------------------------------------------------------------------------

void MeaningService::Warm()
{
    allowed(QStringLiteral("org.zirah.ai.use"), false, [this](QDBusConnection conn, const QDBusMessage &msg) {
        conn.send(msg.createReply());
        if (!m_fetcher.have(file("words"))) return;
        m_idle.start();
        if (m_phase == Asleep && room(false, true)) startEngine(false);
    });
}

void MeaningService::Rest()
{
    allowed(QStringLiteral("org.zirah.ai.use"), false, [this](QDBusConnection conn, const QDBusMessage &msg) {
        conn.send(msg.createReply());
        if (m_jobs.isEmpty()) return;
        if (m_running && !m_jobs.first().hurry) {
            m_engine.abort();
            m_running = false;
        }
        QList<Job> stay, go;
        for (const Job &j : std::as_const(m_jobs)) (j.hurry ? stay : go) << j;
        m_jobs = stay;
        for (const Job &j : std::as_const(go)) j.then(QStringLiteral("rest"), {});
        if (m_jobs.isEmpty() && m_phase == Ready) m_idle.start();
        run();
    });
}

QString MeaningService::Embed(const QString &request)
{
    if (request.size() > kMostRequest) {
        if (calledFromDBus()) sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("too much"));
        return {};
    }
    allowed(QStringLiteral("org.zirah.ai.use"), false, [this, request](QDBusConnection conn, const QDBusMessage &msg) {
        const QJsonObject o = QJsonDocument::fromJson(request.toUtf8()).object();
        Job job;
        job.hurry = o.value(QLatin1String("hurry")).toBool();
        job.then = [conn, msg](const QString &why, const QString &json) mutable {
            conn.send(why.isEmpty() ? msg.createReply(json) : msg.createErrorReply(QDBusError::Failed, why));
        };
        for (const QJsonValue &v : o.value(QLatin1String("items")).toArray()) {
            if (v.isString()) {
                // The picture's mark means something to the engine: never from a text
                job.items.append(v.toString().left(kMostLetters).remove(QLatin1String(EmbedClient::kMarker)));
            } else {
                const QJsonObject i = v.toObject();
                const QString jpeg = i.value(QLatin1String("jpeg")).toString();
                // Search's own small copy of the picture (360 points), never the picture itself
                if (!QByteArray::fromBase64(jpeg.left(8).toLatin1()).startsWith("\xff\xd8") || jpeg.size() > 400 * 1024) { job.then(QStringLiteral("not a picture"), {}); return; }
                job.items.append(QJsonObject{{"jpeg", jpeg}, {"words", i.value(QLatin1String("words")).toString().left(kMostLetters).remove(QLatin1String(EmbedClient::kMarker))}});
                job.eyes = true;
            }
        }
        if (job.items.isEmpty() || job.items.size() > kMostItems) { job.then(QStringLiteral("nothing to do"), {}); return; }
        if (!m_fetcher.have(file("words")) || (job.eyes && !m_fetcher.have(file("pictures")))) { job.then(QStringLiteral("no model"), {}); return; }
        if (m_jobs.size() >= 12) { job.then(QStringLiteral("busy"), {}); return; }
        if (!(m_phase != Asleep && (m_eyes || !job.eyes)) && !room(job.eyes, job.hurry)) { job.then(QStringLiteral("memory"), {}); return; }
        job.since.start();
        qsizetype at = m_jobs.size();
        if (job.hurry) {
            at = 0;
            while (at < m_jobs.size() && m_jobs[at].hurry) ++at;
            // Someone's waiting at the search box: reading files goes on after it
            if (m_running && at == 0) {
                m_engine.abort();
                m_running = false;
            }
        }
        m_jobs.insert(at, job);
        run();
    });
    return {};
}

void MeaningService::run()
{
    if (m_running || m_jobs.isEmpty()) return;
    m_idle.stop();
    const Job &first = m_jobs.first();
    if (m_phase == Starting) return;
    if (m_phase == Asleep) { startEngine(first.eyes); return; }
    if (first.eyes && !m_eyes) { stopEngine(); startEngine(true); return; }
    m_running = true;
    m_engine.embed(first.items, [this](int status, const QList<QList<float>> &numbers) {
        m_running = false;
        if (m_jobs.isEmpty()) return;
        Job job = m_jobs.takeFirst();
        if (status == 200) {
            give(job, numbers);
        } else if (status == 0) {
            // The engine went away or got stuck: once more with a fresh one, then say so
            stopEngine();
            if (++job.tries < 2) m_jobs.prepend(job);
            else job.then(QStringLiteral("engine"), {});
        } else if (job.items.size() > 1) {
            oneByOne(job);      // one of them was too much for it: the others needn't suffer
            return;
        } else {
            job.then({}, QStringLiteral("{\"numbers\":[\"\"]}"));
        }
        if (m_jobs.isEmpty()) m_idle.start();
        run();
    });
}

void MeaningService::oneByOne(Job job)
{
    struct All
    {
        QList<QList<float>> numbers;
        int left;
    };
    auto all = std::make_shared<All>();
    all->numbers.resize(job.items.size());
    all->left = int(job.items.size());
    QList<Job> singles;
    for (qsizetype i = 0; i < job.items.size(); ++i) {
        Job one = job;
        one.items = QJsonArray{job.items.at(i)};
        one.then = [this, all, i, job](const QString &, const QString &json) {
            const QByteArray raw = QByteArray::fromBase64(QJsonDocument::fromJson(json.toUtf8()).object().value(QLatin1String("numbers")).toArray().at(0).toString().toLatin1());
            all->numbers[i].resize(raw.size() / qsizetype(sizeof(float)));
            memcpy(all->numbers[i].data(), raw.constData(), size_t(all->numbers[i].size()) * sizeof(float));
            if (--all->left == 0) give(job, all->numbers);
        };
        singles << one;
    }
    m_jobs = singles + m_jobs;
    run();
}

void MeaningService::give(const Job &job, const QList<QList<float>> &numbers)
{
    QJsonArray out;
    for (const QList<float> &n : numbers) {
        // The first 256 are all search keeps
        const qsizetype count = qMin<qsizetype>(256, n.size());
        out.append(count < 256 ? QString() : QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(n.constData()), count * qsizetype(sizeof(float))).toBase64()));
    }
    job.then({}, QString::fromUtf8(QJsonDocument(QJsonObject{{"numbers", out}}).toJson(QJsonDocument::Compact)));
}

void MeaningService::failAll(const QString &why)
{
    m_engine.abort();
    m_running = false;
    const QList<Job> jobs = std::exchange(m_jobs, {});
    for (const Job &j : jobs) j.then(why, {});
}

// ---- the engine --------------------------------------------------------------------------------

// Never at the cost of what the person is doing: room for it, and some to spare
bool MeaningService::room(bool eyes, bool hurry) const
{
    return meminfo("MemAvailable:") > ((eyes ? kEyesMB : kWordsMB) + (hurry ? 300 : 800)) * kMB;
}

void MeaningService::startEngine(bool eyes)
{
    m_eyes = eyes;
    m_phase = Starting;
    m_broken.clear();
    const int threads = qBound(1, QThread::idealThreadCount() - 1, 6);
    QByteArray env = "ZIRAH_MEANING_MODEL=" + QFile::encodeName(kModels + QLatin1Char('/') + file("words").name) + '\n'
                     + "ZIRAH_MEANING_THREADS=" + QByteArray::number(threads) + '\n';
    // (the unit takes it apart into words: none without the pictures part)
    env += "ZIRAH_MEANING_EYES=" + (eyes ? "--mmproj " + QFile::encodeName(kModels + QLatin1Char('/') + file("pictures").name) : QByteArray("--no-mmproj")) + '\n';
    QDir().mkpath(QFileInfo(kEnv).absolutePath());
    writeFile(kEnv, env);
    QDBusInterface mgr = systemd();
    mgr.call(QStringLiteral("ResetFailedUnit"), kUnit);
    const QDBusMessage reply = mgr.call(QStringLiteral("StartUnit"), kUnit, QStringLiteral("replace"));
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning("zirah-aid: %s didn't start: %s", qPrintable(kUnit), qPrintable(reply.errorMessage()));
        m_phase = Asleep;
        m_broken = QStringLiteral("start");
        failAll(QStringLiteral("engine"));
        emit Changed();
        return;
    }
    m_startClock.start();
    m_startPoll.start();
}

void MeaningService::pollStart()
{
    if (m_phase != Starting) { m_startPoll.stop(); return; }
    if (m_engine.busy()) return;
    const QString st = unitState();
    // Its wall check (zirah-ai-wallcheck) refuses the start when anything gets out
    if (st == QLatin1String("failed") || (st == QLatin1String("inactive") && m_startClock.elapsed() > 3000) || m_startClock.elapsed() > kStartLimit * 1000) {
        stopEngine();
        m_broken = QStringLiteral("start");
        failAll(QStringLiteral("engine"));
        emit Changed();
        return;
    }
    if (st != QLatin1String("active")) return;
    m_engine.ready([this](bool ok) {
        if (!ok || m_phase != Starting) return;
        m_phase = Ready;
        m_startPoll.stop();
        if (m_jobs.isEmpty()) m_idle.start();
        run();
    });
}

void MeaningService::stopEngine()
{
    m_idle.stop();
    m_startPoll.stop();
    m_engine.abort();
    m_running = false;
    m_phase = Asleep;
    const QString st = unitState();
    if (st == QLatin1String("active") || st == QLatin1String("activating")) systemd().call(QStringLiteral("StopUnit"), kUnit, QStringLiteral("replace"));
}
}
