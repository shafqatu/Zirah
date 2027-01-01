// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine.h"

#include "accountsfile.h"
#include "backupcore.h"
#include "erase.h"
#include "keyringclient.h"
#include "protectedcaller.h"
#include "secrets.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>

#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

using namespace travel;

namespace
{
QString compact(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }

QByteArray one(const QString &path) { return readFile(QFile::encodeName(path), nullptr, 4096).trimmed(); }

/** The disk the home folder is on: an SSD, an encrypted one? */
QJsonObject diskFacts(const QByteArray &home)
{
    struct stat st;
    if (::stat(home.constData(), &st) != 0) return {};
    const QString dev = QStringLiteral("/sys/dev/block/%1:%2").arg(major(st.st_dev)).arg(minor(st.st_dev));
    const bool spins = one(dev + QStringLiteral("/queue/rotational")) == "1" || one(dev + QStringLiteral("/../queue/rotational")) == "1";
    const QJsonObject lock = QJsonDocument::fromJson(readFile("/run/zirah/disk.json", nullptr, 65536)).object();
    return {{"ssd", !spins}, {"encrypted", lock.value("encrypted").toBool()}, {"chip", lock.value("chip").toBool()}, {"hasPin", lock.value("hasPin").toBool()},
            {"hasPassword", lock.value("hasPassword").toBool()}, {"emptyKey", lock.value("emptyKey").toBool()}};
}

struct Sorted { const char *key; QStringList words; };
/** What a saved password may be for on the way, by words in its site and title. */
QString usedFor(const QString &text)
{
    static const QList<Sorted> kinds{
        {"ticket", {"rail", "train", "flight", "fly", "airline", "airways", "air.", "ferry", "bus", "coach", "ticket", "bahn"}},
        {"hotel", {"hotel", "hostel", "booking", "lodge", "resort", "bnb", "rooms", "stay", "inn."}},
        {"bank", {"bank", "pay", "card", "credit", "exchange"}},
        {"mail", {"mail", "outlook", "proton"}},
        {"way", {"map", "taxi", "ride", "cab", "parking", "car-", "cars", "rental", "metro", "transit"}},
        {"phone", {"mobile", "telecom", "phone", "esim", "sim.", "cellular"}},
        {"papers", {"visa", "passport", "insur", "embassy", "gov.", ".gov", "health", "clinic"}},
    };
    const QString t = text.toLower();
    for (const Sorted &k : kinds)
        for (const QString &w : k.words) if (t.contains(w)) return QLatin1String(k.key);
    return {};
}
}

Engine::Engine(QObject *parent)
    : QObject(parent), m_home(QDir::homePath().toLocal8Bit()),
      m_base((QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/travel")).toLocal8Bit()), m_helpers(m_home), m_trip(m_home, m_base, &m_helpers)
{
    m_trip.load();
    // job.json as it's written, from the trip's thread
    m_trip.onJob = [this] { writeState(); QMetaObject::invokeMethod(this, [this] { publish(true); }); };
    m_trip.onProgress = [this](const Progress &p) {
        QMetaObject::invokeMethod(this, [this, p] {
            if (p.step != m_progress.step) { m_stepTime.start(); m_stepFrom = p.done; }
            m_progress = p;
            publish();
        });
    };
    m_publish.setSingleShot(true);
    m_publish.setInterval(250);
    connect(&m_publish, &QTimer::timeout, this, [this] { emit Changed(State()); });
    m_quit.setSingleShot(true);
    m_quit.setInterval(120 * 1000);
    connect(&m_quit, &QTimer::timeout, this, [this] { if (!m_worker && !m_sizer && m_packed.isEmpty()) QCoreApplication::quit(); else m_quit.start(); });
    m_again.setInterval(60 * 1000);
    connect(&m_again, &QTimer::timeout, this, [this] { if (!m_worker) m_helpers.clearTraces(m_packed); });
    m_quit.start();
    writeState();
}

Engine::~Engine()
{
    if (!m_packed.isEmpty() && m_trip.job.phase == QLatin1String("away")) m_helpers.clearTraces(m_packed);
    m_trip.onJob = {};
    m_trip.onProgress = {};
}

void Engine::publish(bool now)
{
    m_quit.start();
    if (now) { m_publish.stop(); emit Changed(State()); }
    else if (!m_publish.isActive()) m_publish.start();
}

// ---- what the rest of Zirah reads ------------------------------------------------------------------

void Engine::writeState()
{
    const Job &j = m_trip.job;
    zirah::travel::State s = zirah::travel::readState();
    const bool hidden = s.hidden && s.id == j.id;
    s = {};
    s.phase = j.phase == QLatin1String("sweeping") ? QStringLiteral("away") : j.phase;
    if (!s.phase.isEmpty()) {
        s.id = j.id;
        s.left = j.left;
        s.leftAt = j.extra.value("leftAt").toInteger();
        s.back = j.back;
        s.placeKind = j.place.kind;
        s.place = j.place.label;
        s.driveUuid = j.place.driveUuid;
        s.secondUuid = j.extra.value("second").toObject().value("driveUuid").toString();
        s.folders = j.folders;
        s.bytes = j.bytes;
        s.files = j.files;
        s.passwordsHome = j.passwordsHome;
        s.passwordsHere = j.passwordsHere;
        s.accounts = j.accounts;
        s.hidden = hidden;
        s.keepUntil = j.keepUntil;
    }
    const QByteArray path = QFile::encodeName(zirah::travel::statePath());
    if (s.phase.isEmpty()) { ::unlink(path.constData()); return; }
    makeFolders(folderOf(path));
    writeFile(path, QJsonDocument(s.toJson()).toJson());
}

QString Engine::State()
{
    const Job &j = m_trip.job;
    QJsonObject o{{"state", zirah::travel::readState().toJson()}, {"phase", j.phase}, {"step", m_worker ? m_progress.step : j.step}, {"working", m_worker != nullptr}, {"name", j.name},
                  {"done", m_progress.done}, {"total", m_progress.total}, {"filesDone", m_progress.filesDone}, {"files", m_progress.files}, {"report", j.report},
                  {"disk", diskFacts(m_home)}, {"needsPassword", !m_worker && (j.phase == QLatin1String("packing") || j.phase == QLatin1String("arriving"))},
                  {"elsewhere", j.extra.value("elsewhere")}, {"sites", j.accountKeys.contains(QLatin1String("sites"))}, {"second", j.extra.value("second").toObject().value("label")}, {"unswept", j.extra.value("unswept").toBool()}, {"notCleared", j.extra.value("notCleared")}};
    // Seconds left at the pace so far, once it says something
    if (m_worker && m_stepTime.isValid() && m_stepTime.elapsed() > 4000 && m_progress.done > m_stepFrom && m_progress.total > m_progress.done)
        o.insert("secondsLeft", qint64(double(m_progress.total - m_progress.done) / double(m_progress.done - m_stepFrom) * double(m_stepTime.elapsed()) / 1000));
    if (!m_outcome.ok) o.insert("error", QJsonObject{{"kind", m_outcome.kind}, {"words", m_outcome.words}, {"names", QJsonArray::fromStringList(m_outcome.names)}});
    if (!m_worker && j.phase == QLatin1String("packing")) {
        QJsonArray folders;
        for (const Item &i : j.items) if (i.yours) folders.append(QString::fromUtf8(i.path));
        o.insert("plan", QJsonObject{{"name", j.name}, {"back", j.back.toString(Qt::ISODate)}, {"folders", folders}, {"accounts", QJsonArray::fromStringList(j.accountKeys)},
                                     {"come", QJsonArray::fromStringList(j.come)}, {"place", j.place.toJson()}, {"second", j.extra.value("second")}});
    }
    return compact(o);
}

// ---- who may ask ------------------------------------------------------------------------------------

bool Engine::ours()
{
    if (!calledFromDBus()) return true;
    m_quit.start();
#ifdef ZIRAH_TRAVEL_ANY_CALLER
    return true;
#endif
    // One answer from the bus for every check below; a caller it can't name
    // (gone already) is nobody, refused, never a pid 0 to look at
    const zirah::BusCaller caller = zirah::busCaller(connection(), message());
    if (caller.known()) {
        for (const char *p : {"/usr/bin/zirah-travel", "/usr/bin/zirah-control-panel"})
            if (zirah_trust::runs(pid_t(caller.pid), p) && zirah_trust::distrust(pid_t(caller.pid), p).empty()) return true;
        if (zirah::callerIsProtected(caller, zirah_trust::protected_program::shell)) return true;
    }
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah's own windows may do this."));
    return false;
}

QByteArray Engine::readPassword(const QDBusUnixFileDescriptor &fd) const
{
    QByteArray out;
    if (!fd.isValid()) return out;
    char buffer[1024];
    for (int round = 0; round < 50 && out.size() < 1024; ++round) {
        struct pollfd p = {fd.fileDescriptor(), POLLIN, 0};
        if (::poll(&p, 1, 3000) <= 0) break;
        const ssize_t n = ::read(fd.fileDescriptor(), buffer, sizeof buffer);
        if (n <= 0) break;
        out.append(buffer, n);
    }
    ::explicit_bzero(buffer, sizeof buffer);
    while (out.endsWith('\n')) out.chop(1);
    return out;
}

QString Engine::blocked() const { return m_worker ? tr("Zirah is still busy with the trip. Wait until it’s done.") : QString(); }

void Engine::work(const std::function<Outcome()> &what, const std::function<void(const Outcome &)> &then)
{
    m_outcome = Outcome::good();
    m_progress = {};
    m_stepTime.invalidate();
    m_trip.stopped = false;
    auto result = std::make_shared<Outcome>();
    m_worker = QThread::create([what, result] { *result = what(); });
    connect(m_worker, &QThread::finished, this, [this, result, then] {
        m_worker->deleteLater();
        m_worker = nullptr;
        m_outcome = *result;
        if (then) then(*result);
        publish(true);
    });
    m_worker->start(QThread::LowPriority);
    publish(true);
}

void Engine::locks(bool on)
{
    QDBusInterface security(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"), QDBusConnection::systemBus());
    security.call(QStringLiteral("SetTravel"), on);
}

// ---- what there is ----------------------------------------------------------------------------------

QString Engine::Look()
{
    if (!ours()) return {};
    const QString home = QDir::homePath();
    QJsonObject out{{"home", home}};
    // The folders programs look for: emptied, not taken away
    QHash<QString, QString> standard;
    for (const auto &[where, name] : {std::pair<QStandardPaths::StandardLocation, const char *>{QStandardPaths::DesktopLocation, "desktop"}, {QStandardPaths::DocumentsLocation, "documents"},
                                      {QStandardPaths::DownloadLocation, "downloads"}, {QStandardPaths::MusicLocation, "music"}, {QStandardPaths::PicturesLocation, "pictures"},
                                      {QStandardPaths::MoviesLocation, "videos"}, {QStandardPaths::TemplatesLocation, "templates"}, {QStandardPaths::PublicShareLocation, "public"}}) {
        const QString p = QStandardPaths::writableLocation(where);
        if (p != home && p.startsWith(home + u'/')) standard.insert(p.mid(home.size() + 1), QLatin1String(name));
    }
    QJsonArray folders;
    QStringList all;
    for (const QFileInfo &f : QDir(home).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase | QDir::LocaleAware)) {
        const QString name = f.fileName();
        if (name == QLatin1String("Clouds") || QStorageInfo(f.filePath()).device() != QStorageInfo(home).device()) continue;
        QJsonArray inside;
        for (const QFileInfo &s : QDir(f.filePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase | QDir::LocaleAware)) {
            if (inside.size() >= 60) break;
            inside.append(name + u'/' + s.fileName());
            all << name + u'/' + s.fileName();
        }
        folders.append(QJsonObject{{"path", name}, {"name", name}, {"standard", standard.value(name)}, {"inside", inside}});
        all << name;
    }
    out.insert("folders", folders);

    QJsonArray accounts;
    bool files = false;
    for (const QJsonValue &v : pim::readAccounts()) {
        const QJsonObject a = v.toObject();
        const QString kind = a.value("kind").toString();
        files = files || a.contains("files");
        if (kind == QLatin1String("local") || kind == QLatin1String("holidays") || kind == QLatin1String("webcal")) continue;
        if (!a.contains("mail") && !a.contains("calendar") && !a.contains("contacts")) continue;
        const QString label = a.value("mail").toObject().value("label").toString();
        accounts.append(QJsonObject{{"key", QString(QStringLiteral("mail:") + a.value("id").toString())}, {"kind", "mail"}, {"label", label.isEmpty() ? pim::accountLabel(a) : label}, {"detail", a.value("email")}});
    }
    if (files || QFileInfo::exists(home + QStringLiteral("/.config/zirah/clouds/drives.json")))
        accounts.append(QJsonObject{{"key", "clouds"}, {"kind", "clouds"}, {"label", tr("Cloud drives")}, {"detail", ""}});
    if (!firefoxProfiles(m_home).isEmpty()) accounts.append(QJsonObject{{"key", "sites"}, {"kind", "sites"}, {"label", tr("Signed-in sites")}, {"detail", "Firefox"}});
    out.insert("accounts", accounts);

    const zirah::backup::Config backup = zirah::backup::readConfig();
    out.insert("drives", drives());
    QJsonArray clouds;
    for (const QJsonValue &v : QJsonDocument::fromJson(readFile(m_home + "/.config/zirah/clouds/drives.json")).object().value("drives").toArray()) {
        const QJsonObject d = v.toObject();
        if (d.value("on").toBool(true)) clouds.append(QJsonObject{{"id", d.value("id")}, {"label", d.value("name")}, {"detail", d.value("email")}});
    }
    out.insert("clouds", clouds);
    out.insert("ssh", backup.kind == QLatin1String("sftp") ? QString(backup.sftp).remove(QRegularExpression(QStringLiteral("^sftp:|:.*$"))) : QString());
    out.insert("backup", QJsonObject{{"ready", backup.ready}, {"kind", backup.kind}, {"drive", backup.driveLabel}, {"last", zirah::backup::readStatus().value("lastSuccess")}});
    out.insert("disk", diskFacts(m_home));
    out.insert("mailHere", int(accounts.size()));

    // How big each is: counted beside, told as it's known
    if (!m_sizer) {
        m_sizer = QThread::create([this, all, home = m_home] {
            QJsonObject sizes;
            QElapsedTimer t;
            t.start();
            for (const QString &f : all) {
                if (f.contains(u'/')) continue;               // counted with the folder it's in
                Manifest m;
                QList<WalkProblem> p;
                walk(home, f.toLocal8Bit(), &m, &p);
                QHash<QByteArray, QPair<qint64, qint64>> by;
                for (const Entry &e : m.entries) {
                    if (e.type != 'f') continue;
                    const QByteArray top = e.path.left(e.path.indexOf('/'));
                    const qsizetype second = e.path.indexOf('/', top.size() + 1);
                    for (const QByteArray &k : {top, second > 0 ? e.path.left(second) : QByteArray()})
                        if (!k.isEmpty()) { by[k].first += e.size; ++by[k].second; }
                }
                by[f.toLocal8Bit()];
                for (auto it = by.cbegin(); it != by.cend(); ++it) sizes.insert(QString::fromUtf8(it.key()), QJsonObject{{"bytes", it->first}, {"files", it->second}});
                if (t.elapsed() > 400) { t.restart(); const QString s = compact(sizes); QMetaObject::invokeMethod(this, [this, s] { emit Sizes(s); }); }
            }
            const QString s = compact(sizes);
            QMetaObject::invokeMethod(this, [this, s] { emit Sizes(s); });
        });
        connect(m_sizer, &QThread::finished, this, [this] { m_sizer->deleteLater(); m_sizer = nullptr; });
        m_sizer->start(QThread::LowPriority);
    }
    return compact(out);
}

QJsonArray Engine::drives() const
{
    QJsonArray out;
    const zirah::backup::Config backup = zirah::backup::readConfig();
    for (const zirah::backup::Drive &d : zirah::backup::removableDrives()) {
        if (d.readOnly) continue;
        out.append(QJsonObject{{"uuid", d.uuid}, {"label", d.label}, {"free", d.free}, {"size", d.size}, {"usb", d.usb}, {"backup", backup.kind == QLatin1String("drive") && backup.driveUuid == d.uuid}});
    }
    return out;
}

QString Engine::Drives() { return ours() ? QString::fromUtf8(QJsonDocument(drives()).toJson(QJsonDocument::Compact)) : QString(); }

QString Engine::Passwords()
{
    if (!ours()) return {};
    setDelayedReply(true);
    const QDBusMessage call = message();
    const QDBusConnection bus = connection();
    auto *client = new zirah::keyring::Client(this);
    auto answer = [call, bus, client](const QJsonObject &o) { bus.send(call.createReply(compact(o))); client->deleteLater(); };
    client->unlock(QStringLiteral("open"), {}, [client, answer](bool ok, zirah::keyring::Error e) {
        if (!ok) { answer({{"error", e.ok() || e.cancelled() ? tr("Your passwords stay locked.") : e.message}}); return; }
        client->list(zirah::keyring::Group::All, {}, [client, answer](QList<zirah::keyring::Entry> all, zirah::keyring::Error) {
            client->list(zirah::keyring::Group::Passkeys, {}, [client, answer, all](QList<zirah::keyring::Entry> keys, zirah::keyring::Error) {
                QJsonArray out;
                const QDateTime lately = QDateTime::currentDateTime().addDays(-90);
                for (const zirah::keyring::Entry &e : all + keys) {
                    const QString use = usedFor(e.title + u' ' + e.sites.join(u' '));
                    // Tickets, hotels and the bank card used lately come along by themselves; everything else is a click away
                    const bool suggested = (use == QLatin1String("ticket") || use == QLatin1String("hotel") || use == QLatin1String("bank") || use == QLatin1String("way") || use == QLatin1String("papers")
                                            || use == QLatin1String("phone")) && e.lastUsed.isValid() && e.lastUsed > lately;
                    out.append(QJsonObject{{"id", e.id}, {"title", e.title}, {"username", e.username}, {"site", e.sites.value(0)}, {"kind", e.kind}, {"use", use}, {"suggested", suggested},
                                           {"lastUsed", e.lastUsed.isValid() ? e.lastUsed.toSecsSinceEpoch() : 0}});
                }
                answer({{"passwords", out}});
            });
        });
    });
    return {};
}

// ---- where it waits ---------------------------------------------------------------------------------

Store Engine::storeOf(const Place &p, QString *why) const
{
    Store s;
    if (p.kind == QLatin1String("drive")) {
        const zirah::backup::Drive d = zirah::backup::driveByUuid(p.driveUuid);
        if (d.mount.isEmpty()) { *why = tr("Plug in “%1”.").arg(p.label); return {}; }
        s.folder = QFile::encodeName(d.mount + u'/' + p.driveFolder);
        s.repository = d.mount + u'/' + p.driveFolder;
    } else if (p.kind == QLatin1String("ssh")) {
        s.repository = p.target;
        s.options << QStringLiteral("sftp.args=-oBatchMode=yes -oConnectTimeout=15");
    } else if (p.kind == QLatin1String("cloud")) {
        s.repository = p.target;
        s.options << QStringLiteral("rclone.program=/usr/libexec/zirah/zirah-rclone");
        s.env.insert(QStringLiteral("RCLONE_CONFIG"), QString::fromLocal8Bit(m_home) + QStringLiteral("/.config/zirah/clouds/rclone.conf"));
        const QByteArray key = mail::SecretStore::instance().read(QStringLiteral("rclone"), QStringLiteral("key"));
        if (key.isEmpty()) { *why = tr("Your cloud drive’s key isn’t in the keyring."); return {}; }
        s.env.insert(QStringLiteral("RCLONE_CONFIG_PASS"), QString::fromUtf8(key));
    }
    if (s.repository.isEmpty()) *why = tr("Choose where it should wait first.");
    return s;
}

Store Engine::tripStore(QString *why)
{
    const Place second = Place::fromJson(m_trip.job.extra.value("second").toObject());
    QString none;
    m_trip.second = second.kind.isEmpty() ? Store() : storeOf(second, &none);
    const Store s = storeOf(m_trip.job.place, why);
    if (!s.repository.isEmpty() || m_trip.second.repository.isEmpty()) return s;
    const Store only = m_trip.second;
    m_trip.second = {};
    why->clear();
    return only;
}

QString Engine::Pack(const QString &text, const QDBusUnixFileDescriptor &fd)
{
    if (!ours()) return {};
    if (const QString b = blocked(); !b.isEmpty()) return b;
    Job &j = m_trip.job;
    if (!j.phase.isEmpty() && j.phase != QLatin1String("packing") && j.phase != QLatin1String("home")) return tr("There’s a trip already.");
    auto password = std::make_shared<QByteArray>(readPassword(fd));
    if (password->size() < 8) return tr("The trip password is too short.");
    const QJsonObject plan = QJsonDocument::fromJson(text.toUtf8()).object();
    QSet<QString> standard;
    for (const auto where : {QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation, QStandardPaths::DownloadLocation, QStandardPaths::MusicLocation, QStandardPaths::PicturesLocation,
                             QStandardPaths::MoviesLocation, QStandardPaths::TemplatesLocation, QStandardPaths::PublicShareLocation})
        standard.insert(QStandardPaths::writableLocation(where));
    QList<Item> items;
    QStringList keys, come;
    for (const QJsonValue &v : plan.value("folders").toArray()) items << Item{v.toString().toUtf8(), true, standard.contains(QDir::homePath() + u'/' + v.toString())};
    for (const QJsonValue &v : plan.value("accounts").toArray()) keys << v.toString();
    for (const QJsonValue &v : plan.value("come").toArray()) come << v.toString();
    if (items.isEmpty() && keys.isEmpty()) return tr("Put something in the house first.");
    const Outcome ok = m_trip.check(items);
    if (!ok.ok) return ok.words;

    const bool again = j.phase == QLatin1String("packing");
    const Job was = j;
    if (!again) j = {};
    j.name = plan.value("name").toString().left(80);
    j.back = QDate::fromString(plan.value("back").toString(), Qt::ISODate);
    j.items = items;
    j.folders = int(items.size());
    j.accountKeys = keys;
    j.come = come;
    Place p = Place::fromJson(plan.value("place").toObject());
    if (again && was.place.kind == p.kind && was.place.driveUuid == p.driveUuid && (p.kind != QLatin1String("ssh") || was.place.target.startsWith(QStringLiteral("sftp:%1:").arg(p.target)))) {
        p = was.place;
    } else {
        if (p.kind == QLatin1String("drive")) {
            j.id.clear();
            QString id;
            while (id.size() < 12) id += QString::number(QRandomGenerator::system()->generate(), 36);
            j.id = id.left(12);
            p.driveFolder = QLatin1String(kDriveFolder) + u'/' + j.id;
            p.target.clear();
        } else {
            QString id;
            while (id.size() < 12) id += QString::number(QRandomGenerator::system()->generate(), 36);
            j.id = id.left(12);
            if (p.kind == QLatin1String("ssh")) {
                static const QRegularExpression who(QStringLiteral("^[A-Za-z0-9._-]+@[A-Za-z0-9.:\\[\\]_-]+$"));
                if (!who.match(p.target).hasMatch()) { j = was; return tr("Write the other computer as name@computer, for example ana@desk."); }
                p.label = p.target.section(u'@', 1);
                p.target = QStringLiteral("sftp:%1:zirah-travel-%2").arg(p.target, j.id);
            } else {
                static const QRegularExpression id2(QStringLiteral("^[A-Za-z0-9_-]+$"));
                if (!id2.match(p.target).hasMatch()) { j = was; return tr("Choose where it should wait first."); }
                if (keys.contains(QLatin1String("clouds"))) { j = was; return tr("Your cloud drive can’t stay at home when your things wait in it. Put it back in the suitcase, or choose a drive."); }
                p.target = QStringLiteral("rclone:fxc-%1:Zirah Travel/%2").arg(p.target, j.id);
            }
        }
    }
    j.place = p;
    QString why;
    if (storeOf(p, &why).repository.isEmpty()) { j = was; return why; }
    j.extra.remove("second");
    if (Place two = Place::fromJson(plan.value("second").toObject()); p.kind == QLatin1String("drive") && !two.driveUuid.isEmpty() && two.driveUuid != p.driveUuid) {
        two.kind = QStringLiteral("drive");
        two.driveFolder = p.driveFolder;
        if (storeOf(two, &why).repository.isEmpty()) { j = was; return why; }
        j.extra.insert("second", two.toJson());
    }
    remember();
    work([this, password, p] {
        QString why;
        Outcome o = m_helpers.prepare(&m_trip.job);
        if (o.ok) {
            const Store s = storeOf(p, &why);
            const QJsonObject two = m_trip.job.extra.value("second").toObject();
            m_trip.second = two.isEmpty() || !why.isEmpty() ? Store() : storeOf(Place::fromJson(two), &why);
            o = !why.isEmpty() || s.repository.isEmpty() ? Outcome::bad(QStringLiteral("missing"), why) : m_trip.pack(s, *password);
        }
        ::explicit_bzero(password->data(), size_t(password->size()));
        if (!o.ok && (m_trip.job.phase.isEmpty() || m_trip.job.phase == QLatin1String("packing"))) m_helpers.release();
        return o;
    }, [this](const Outcome &o) { finished(o); });
    return {};
}

void Engine::remember()
{
    m_packed.clear();
    for (const Item &i : std::as_const(m_trip.job.items)) if (i.yours) m_packed << QString::fromUtf8(m_home + '/' + i.path);
}

void Engine::finished(const Outcome &o)
{
    Q_UNUSED(o)
    const QString phase = m_trip.job.phase;
    if (phase == QLatin1String("away")) {
        locks(true);
        m_again.start();
    } else if (phase != QLatin1String("leaving") && phase != QLatin1String("sweeping")) {
        m_packed.clear();
        m_again.stop();
    }
    if (phase == QLatin1String("home")) locks(false);
}

void Engine::Stop()
{
    if (!ours()) return;
    m_trip.stopped = true;
}

QString Engine::GiveUp()
{
    if (!ours()) return {};
    if (const QString b = blocked(); !b.isEmpty()) return b;
    if (m_trip.job.phase != QLatin1String("packing")) return tr("There’s nothing to give up.");
    const Place p = m_trip.job.place;
    work([this, p] {
        QString why;
        for (const Place &at : {p, Place::fromJson(m_trip.job.extra.value("second").toObject())}) {
            const Store s = at.kind.isEmpty() ? Store() : storeOf(at, &why);
            if (s.local() && s.folder.contains("/Zirah Travel/")) removeStore(s.folder, &why);
        }
        m_trip.forget();
        m_helpers.release();
        return Outcome::good();
    });
    return {};
}

QString Engine::GoOn()
{
    if (!ours()) return {};
    if (const QString b = blocked(); !b.isEmpty()) return b;
    if (m_trip.job.phase != QLatin1String("leaving") && m_trip.job.phase != QLatin1String("sweeping")) return {};
    remember();
    work([this] { return m_trip.goOn(); }, [this](const Outcome &o) { finished(o); });
    return {};
}

void Engine::SignIn()
{
    if (m_worker) return;
    const QString phase = m_trip.job.phase;
    if (phase == QLatin1String("leaving") || phase == QLatin1String("sweeping")) {
        remember();
        work([this] { return m_trip.goOn(); }, [this](const Outcome &o) { finished(o); });
    } else if (phase == QLatin1String("away")) {
        locks(true);
        // The day you said you'd be back: told once, and nothing happens by itself
        if (m_trip.job.back.isValid() && m_trip.job.back <= QDate::currentDate() && !m_trip.job.extra.value("told").toBool()) {
            say(tr("Home again?"), m_trip.job.place.kind == QLatin1String("drive") ? tr("Plug in “%1”, and everything goes back to its place.").arg(m_trip.job.place.label) : tr("Open Travel, and everything goes back to its place."));
            m_trip.job.extra.insert("told", true);
            m_trip.save();
        }
        if (m_trip.job.extra.value("unswept").toBool()) {
            work([this] {
                if (m_helpers.sweep([this](qint64 d, qint64 t) { if (m_trip.onProgress) m_trip.onProgress({QStringLiteral("sweeping"), d, t, 0, 0}); }, [] { return false; })) {
                    m_trip.job.extra.remove("unswept");
                    m_trip.save();
                }
                return Outcome::good();
            });
        }
    } else if (phase == QLatin1String("home") && m_trip.job.keepUntil.isValid() && m_trip.job.keepUntil <= QDate::currentDate()) {
        remind();
    }
}

void Engine::say(const QString &title, const QString &body, const QStringList &actions) const
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                    QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    m << tr("Travel") << uint(0) << QStringLiteral("org.zirah.Travel") << title << body << actions << QVariantMap{{"desktop-entry", "org.zirah.Travel"}} << 0;
    QDBusConnection::sessionBus().asyncCall(m);
}

// Thirty days at home: may the drive's copy go? Asked, never done by itself
void Engine::remind()
{
    say(tr("You’ve been home for a while"), m_trip.job.place.kind == QLatin1String("drive") ? tr("“%1” still has the sealed copy from your trip. Plug it in and open Travel to empty it, or keep it.").arg(m_trip.job.place.label)
                                                                                           : tr("“%1” still has the sealed copy from your trip. Open Travel to empty it, or keep it.").arg(m_trip.job.place.label));
}

QString Engine::Unpack(const QString &where, const QDBusUnixFileDescriptor &fd)
{
    if (!ours()) return {};
    if (const QString b = blocked(); !b.isEmpty()) return b;
    Job &j = m_trip.job;
    auto password = std::make_shared<QByteArray>(readPassword(fd));
    const QJsonObject from = QJsonDocument::fromJson(where.toUtf8()).object();
    const Job was = j;
    // This trip once more, from its other drive: the first one couldn't give everything back
    const bool again = j.phase == QLatin1String("home") && from.value("folder").toString() == j.place.driveFolder;
    if (!from.isEmpty() && (again || from.value("folder").toString() != j.place.driveFolder)) {
        // A copy from another computer (or from this one, set up anew)
        if (!j.phase.isEmpty() && j.phase != QLatin1String("home")) return tr("Finish the trip on this computer first.");
        static const QRegularExpression folder(QStringLiteral("^Zirah Travel/[a-z0-9]{1,20}$"));
        if (!folder.match(from.value("folder").toString()).hasMatch()) return tr("That isn’t a trip’s copy.");
        j = {};
        j.place = {QStringLiteral("drive"), from.value("label").toString().left(80), from.value("driveUuid").toString(), from.value("folder").toString(), {}};
    } else if (j.phase != QLatin1String("away") && j.phase != QLatin1String("arriving")) {
        return tr("There’s nothing to unpack now.");
    }
    QString why;
    if (tripStore(&why).repository.isEmpty()) { j = was; return why; }
    work([this, password, was, again] {
        QString why, none;
        const Store s = tripStore(&why);
        // Only one of two drives is here: which one, for the window, if it can't give everything back
        const Place other = Place::fromJson(m_trip.job.extra.value("second").toObject());
        const QString only = s.repository.isEmpty() || !m_trip.second.repository.isEmpty() ? QString()
                             : storeOf(m_trip.job.place, &none).repository.isEmpty() ? other.driveUuid : m_trip.job.place.driveUuid;
        const Outcome o = s.repository.isEmpty() ? Outcome::bad(QStringLiteral("missing"), why) : m_trip.unpack(s, *password);
        ::explicit_bzero(password->data(), size_t(password->size()));
        if (o.ok && !only.isEmpty()) {
            m_trip.job.report.insert("from", only);
            m_trip.save(&why);
        }
        // Nothing came of it: what was known before counts (home stays home)
        if (!o.ok && (m_trip.job.phase.isEmpty() || (again && m_trip.job.phase == QLatin1String("away")))) {
            m_trip.job = was;
            if (again) m_trip.save(&why);
        }
        return o;
    }, [this](const Outcome &o) { finished(o); });
    return {};
}

void Engine::SetHidden(bool hidden)
{
    if (!ours()) return;
    zirah::travel::State s = zirah::travel::readState();
    if (s.phase.isEmpty()) return;
    s.hidden = hidden;
    writeFile(QFile::encodeName(zirah::travel::statePath()), QJsonDocument(s.toJson()).toJson());
    publish(true);
}

QString Engine::List(const QDBusUnixFileDescriptor &fd)
{
    if (!ours()) return {};
    if (const QString b = blocked(); !b.isEmpty()) return b;
    QString why;
    const Store s = tripStore(&why);
    if (s.repository.isEmpty()) return why;
    auto password = std::make_shared<QByteArray>(readPassword(fd));
    auto files = std::make_shared<QJsonArray>();
    work([this, s, password, files] {
        Manifest m;
        const Outcome o = m_trip.list(s, *password, &m);
        ::explicit_bzero(password->data(), size_t(password->size()));
        for (const Entry &e : m.entries) if (files->size() < 100000) files->append(QJsonObject{{"path", QString::fromUtf8(e.path)}, {"size", e.size}});
        return o;
    }, [this, files](const Outcome &o) { if (o.ok) emit Fetched(compact({{"files", *files}})); });
    return {};
}

QString Engine::Fetch(const QString &path, const QDBusUnixFileDescriptor &fd)
{
    if (!ours()) return {};
    if (const QString b = blocked(); !b.isEmpty()) return b;
    QString why;
    const Store s = tripStore(&why);
    if (s.repository.isEmpty()) return why;
    auto password = std::make_shared<QByteArray>(readPassword(fd));
    auto made = std::make_shared<QByteArray>();
    const QByteArray into = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation).toLocal8Bit();
    work([this, s, password, made, into, path] {
        const Outcome o = m_trip.fetch(s, *password, path.toUtf8(), into, made.get());
        ::explicit_bzero(password->data(), size_t(password->size()));
        return o;
    }, [this, made](const Outcome &o) { if (o.ok) emit Fetched(compact({{"made", QString::fromUtf8(*made)}})); });
    return {};
}

QString Engine::Empty()
{
    if (!ours()) return {};
    if (const QString b = blocked(); !b.isEmpty()) return b;
    if (m_trip.job.phase != QLatin1String("home")) return tr("There’s no copy to empty.");
    const Place p = m_trip.job.place;
    if (p.kind != QLatin1String("drive")) {
        // Its folder there is named after the trip: said, so it can be deleted by hand too
        const QString folder = p.target.section(u':', 2);
        m_trip.forget();
        writeState();
        publish(true);
        return tr("Delete the folder “%1” on %2 yourself: Zirah doesn’t delete anything on other computers.").arg(folder, p.label);
    }
    QList<QByteArray> folders;
    for (const Place &at : {p, Place::fromJson(m_trip.job.extra.value("second").toObject())}) {
        if (at.kind.isEmpty()) continue;
        QString why;
        const Store s = storeOf(at, &why);
        if (s.repository.isEmpty()) return why;
        folders << s.folder;
    }
    work([this, folders] {
        QString why;
        for (const QByteArray &f : folders)
            if (!removeStore(f, &why)) return Outcome::bad(QStringLiteral("other"), tr("The copy couldn’t be taken off the drive: %1").arg(why));
        m_trip.forget();
        return Outcome::good();
    });
    return {};
}

QString Engine::Eject()
{
    if (!ours()) return {};
    if (const QString b = blocked(); !b.isEmpty()) return b;
    for (const QString &uuid : {m_trip.job.place.driveUuid, m_trip.job.extra.value("second").toObject().value("driveUuid").toString()}) {
        if (uuid.isEmpty()) continue;
        const zirah::backup::Drive d = zirah::backup::driveByUuid(uuid);
        if (d.mount.isEmpty()) continue;
        const QString name = QFileInfo(d.device).canonicalFilePath().section(u'/', -1).replace(u'-', QLatin1String("_2d"));
        const QString block = QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + name;
        QDBusConnection bus = QDBusConnection::systemBus();
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UDisks2"), block, QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Unmount"));
        m << QVariantMap{};
        const QDBusMessage r = bus.call(m, QDBus::Block, 60000);
        if (r.type() == QDBusMessage::ErrorMessage) return tr("“%1” is still in use: %2").arg(d.label, r.errorMessage());
        QDBusInterface b(QStringLiteral("org.freedesktop.UDisks2"), block, QStringLiteral("org.freedesktop.UDisks2.Block"), bus);
        const QString drive = b.property("Drive").value<QDBusObjectPath>().path();
        QDBusMessage off = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UDisks2"), drive, QStringLiteral("org.freedesktop.UDisks2.Drive"), QStringLiteral("PowerOff"));
        off << QVariantMap{};
        bus.call(off, QDBus::Block, 30000);              // (some can't be switched off: unmounted is enough)
    }
    return {};
}

QString Engine::Found()
{
    if (!ours()) return {};
    QJsonArray out;
    for (const zirah::backup::Drive &d : zirah::backup::removableDrives())
        for (const travel::Found &f : storesOn(QFile::encodeName(d.mount)))
            out.append(QJsonObject{{"id", f.id}, {"sealed", f.sealed.toString(Qt::ISODate)}, {"label", d.label}, {"driveUuid", d.uuid}, {"folder", QString(QLatin1String(kDriveFolder) + u'/' + f.id)},
                                   {"mine", f.id == m_trip.job.id}});
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}
