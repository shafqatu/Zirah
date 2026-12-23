#include "service.h"
#include "appactivation.h"
#include "app.h"
#include "engine.h"
#include "httputil.h"
#include "opener.h"
#include "settings.h"
#include "peer.h"   // src/browser-helpers: which browser is at the other end of a socket

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QNetworkCookie>
#include <QTimer>

#include <functional>
#include <memory>

namespace
{
const QString kService = QStringLiteral("org.zirah.Downloads");
const QString kPath = QStringLiteral("/org/zirah/Downloads");
const QString kBridge = QStringLiteral("/usr/libexec/zirah/zirah-downloads-bridge");
const QStringList kFirefox{QStringLiteral("/usr/lib/firefox-esr/firefox-esr"), QStringLiteral("/usr/lib/firefox/firefox")};

QString exeOf(uint pid)
{
    QString exe = QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget();
    // A program updated while it runs reads as "<path> (deleted)"
    if (exe.endsWith(QLatin1String(" (deleted)"))) exe.chop(10);
    return exe;
}

// Zirah Workflows' agent (src/workflows/agent), when it runs: it starts the
// workflows that wait for a finished download. The signal goes to its
// connection alone, so no other program on the bus learns the path.
void tellWorkflows(const QString &path)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusConnectionInterface *i = bus.interface();
    if (!i) return;
    const QDBusReply<QString> owner = i->serviceOwner(QStringLiteral("org.zirah.WorkflowsAgent"));
    if (!owner.isValid() || owner.value().isEmpty()) return;
    const QDBusReply<uint> pid = i->servicePid(owner.value());
    if (!pid.isValid() || !pid.value() || exeOf(pid.value()) != QLatin1String("/usr/libexec/zirah-workflows-agent")) return;
    QDBusMessage m = QDBusMessage::createTargetedSignal(owner.value(), kPath, QStringLiteral("org.zirah.Downloads"), QStringLiteral("Finished"));
    m << path;
    bus.send(m);
}

uint parentOf(uint pid)
{
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QByteArray stat = f.readAll();
    const int close = stat.lastIndexOf(')');   // the name in brackets may hold spaces
    if (close < 0) return 0;
    const QList<QByteArray> fields = stat.mid(close + 2).split(' ');
    return fields.size() > 1 ? fields.at(1).toUInt() : 0;
}

QVariantMap plain(const QVariant &v)
{
    if (v.canConvert<QDBusArgument>()) {
        QVariantMap m;
        v.value<QDBusArgument>() >> m;
        return m;
    }
    return v.toMap();
}

QList<QVariantMap> listOfMaps(const QVariant &v)
{
    QList<QVariantMap> out;
    if (v.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            QVariantMap m;
            arg >> m;
            out << m;
        }
        arg.endArray();
        return out;
    }
    for (const QVariant &e : v.toList()) out << plain(e);
    return out;
}
}

Service::Service(App *app, Engine *engine, DownloadSettings *settings, QObject *parent)
    : QObject(parent), m_app(app), m_engine(engine), m_settings(settings)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_speakerWatch.setConnection(bus);
    m_speakerWatch.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_speakerWatch, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &name) {
        m_speakerWatch.removeWatchedService(name);
        m_speakers.remove(name);
    });
    bus.connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("ActionInvoked"), this, SLOT(onAction(uint, QString)));
    bus.connect(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint, uint)));

    connect(engine, &Engine::ticked, this, &Service::updateDock);
    connect(engine, &Engine::changed, this, &Service::updateDock);
    connect(engine, &Engine::finishedOne, this, [this](const QString &id) {
        const Download *d = m_engine->find(id);
        // A workflow waiting for a finished download (only one whose checksum, if any, matched)
        if (d && d->state == Download::Done && !d->finalPath.isEmpty()) tellWorkflows(d->finalPath);
        if (!d || m_app->windowShown() || d->watched) return;   // another app's: that app says it's done
        QStringList body{dl::size(d->size)};
        if (d->sumResult == QLatin1String("match")) body << (d->sumAlgo == QLatin1String("sha512") ? tr("SHA-512 matches") : tr("SHA-256 matches"));
        const uint n = notify(tr("%1 is downloaded").arg(d->name), body.join(QStringLiteral(" · ")), {QStringLiteral("files"), tr("Show in Files")}, 1);
        if (n) m_about.insert(n, id);
    });
    connect(engine, &Engine::mismatch, this, [this](const QString &id) {
        const Download *d = m_engine->find(id);
        if (!d) return;
        const QString body = d->watched
            ? tr("%1 downloaded it, but its checksum didn’t match what %2 published, so Zirah keeps it locked until you decide.").arg(d->appName, d->url.host())
            : tr("Its checksum didn’t match what %1 published, so Zirah keeps it locked until you decide.").arg(d->url.host());
        const uint n = notify(tr("%1 isn’t the file the site described").arg(d->name), body, {QStringLiteral("show"), tr("Show")}, 1);
        if (n) m_about.insert(n, id);
    });
    connect(engine, &Engine::failedOne, this, [this](const QString &id) {
        const Download *d = m_engine->find(id);
        if (!d || d->watched) return;
        const uint n = notify(tr("%1 stopped").arg(d->name), d->error, {QStringLiteral("show"), tr("Show")}, 1);
        if (n) m_about.insert(n, id);
    });
    connect(engine, &Engine::startedOver, this, [this](const QString &id) {
        const Download *d = m_engine->find(id);
        if (!d) return;
        notify(tr("%1 starts over").arg(d->name), tr("It changed on %1 since it began, so Downloads fetches the new one rather than mix two versions.").arg(d->url.host()), {}, 1);
    });
}

bool Service::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    // org.freedesktop.Application too: whoever opens Downloads hands over the
    // person's activation token first, so the window comes forward (src/common/activation.h)
    new zirah::AppActivation(this);
    if (!bus.registerObject(kPath, this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAdaptors)) return false;
    if (!bus.registerService(kService)) {
        bus.unregisterObject(kPath);
        return false;
    }
    return true;
}

// ---- Methods --------------------------------------------------------------------------------

void Service::Show() { m_app->show(); }

void Service::ShowLinks(const QStringList &links) { m_app->show(links); }

void Service::Resume(bool atLogin)
{
    if (!atLogin || !m_engine->anyWork()) return;
    int files = 0;
    for (const Download *d : m_engine->downloads())
        if (d->hasWork()) ++files;
    const qint64 left = m_engine->bytesLeft();
    QString body = files == 1 ? tr("1 file carries on from where it stopped before the restart.")
                              : tr("%1 files carry on from where they stopped before the restart.").arg(files);
    if (left > 0) body += u' ' + tr("%1 left in all.").arg(dl::size(left));
    // At login the desktop's notifications may not be up yet: wait for them (a minute at most)
    auto tries = std::make_shared<int>(0);
    auto say = std::make_shared<std::function<void()>>();
    *say = [this, body, tries, say] {
        QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
        if (bus && !bus->isServiceRegistered(QStringLiteral("org.freedesktop.Notifications")) && ++*tries < 60) {
            QTimer::singleShot(1000, this, [say] { (*say)(); });
            return;
        }
        m_carriedOn = notify(tr("Downloads carried on"), body, {QStringLiteral("show"), tr("Show"), QStringLiteral("pause"), tr("Pause all")}, 1);
    };
    QTimer::singleShot(*tries == 0 ? 1500 : 0, this, [say] { (*say)(); });
}

// The bridge for a Chrome-type browser's extension (zirah-browser-host
// started it, so its parent isn't Firefox) hands over its connection to the
// browser before each call; Downloads reads the browser itself.
void Service::SpeakFor(const QDBusUnixFileDescriptor &socket)
{
    const QString owner = calledFromDBus() ? message().service() : QString();
    const uint pid = callerPid();
    if (owner.isEmpty() || !pid || exeOf(pid) != kBridge || !socket.isValid()) {
        sendErrorReply(QDBusError::AccessDenied, tr("Only Zirah’s browser bridge may say which browser it speaks for"));
        return;
    }
    const char *why = "";
    const zirah_browser *browser = zirah_browser_peer(socket.fileDescriptor(), &why);
    if (!browser) {
        m_speakers.remove(owner);
        qWarning("zirah-downloads: the bridge's browser wasn't one Downloads takes hand-overs from (%s)", why);
        sendErrorReply(QDBusError::AccessDenied, tr("Downloads takes hand-overs only from the browsers Zirah supports"));
        return;
    }
    m_speakers.insert(owner, QString::fromUtf8(browser->id));
    m_speakerWatch.addWatchedService(owner);
}

QVariantMap Service::FirefoxSettings()
{
    return {{QStringLiteral("enabled"), m_settings->firefox()}, {QStringLiteral("minBytes"), m_settings->firefoxMinBytes()}};
}

QString Service::HandOver(const QVariantMap &item, QString &id)
{
    id.clear();
    if (!m_settings->firefox()) return QStringLiteral("declined");
    // Firefox's bridge, or the bridge speaking for a Chrome-type browser
    const QString browser = callerBrowser();
    if (browser.isEmpty() && !callerIsFirefoxBridge()) {
        qWarning("zirah-downloads: a hand-over came from something other than a browser's bridge; refused");
        return QStringLiteral("declined");
    }
    // Sent before Downloads finished starting, and given up on by the bridge
    // (Firefox kept its own copy): too late to take it
    if (const qint64 deadline = item.value(QStringLiteral("deadline")).toLongLong(); deadline > 0 && QDateTime::currentMSecsSinceEpoch() > deadline)
        return QStringLiteral("declined");
    const QUrl url(item.value(QStringLiteral("url")).toString());
    if (!url.isValid() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))) return QStringLiteral("error");
    Engine::NewDownload n;
    n.url = url;
    n.name = item.value(QStringLiteral("filename")).toString();
    n.via = browser.isEmpty() ? QStringLiteral("firefox") : QStringLiteral("browser:") + browser;
    if (!browser.isEmpty()) n.viaName = zirah::appName(browser);
    n.page = item.value(QStringLiteral("page")).toString();
    n.referrer = item.value(QStringLiteral("referrer")).toString();
    n.mime = item.value(QStringLiteral("mime")).toString();
    n.userAgent = item.value(QStringLiteral("userAgent")).toString().toUtf8();
    n.size = item.value(QStringLiteral("size")).toLongLong();
    if (n.size <= 0) n.size = -1;
    n.checksum = item.value(QStringLiteral("checksum")).toString();
    n.checksumSource = item.value(QStringLiteral("checksumSource")).toString();
    if (n.checksumSource.isEmpty()) n.checksumSource = QStringLiteral("page");
    for (const QVariantMap &c : listOfMaps(item.value(QStringLiteral("cookies")))) {
        QNetworkCookie cookie(c.value(QStringLiteral("name")).toString().toUtf8(), c.value(QStringLiteral("value")).toString().toUtf8());
        QString domain = c.value(QStringLiteral("domain")).toString();
        const bool hostOnly = c.value(QStringLiteral("hostOnly")).toBool();
        if (hostOnly) {
            while (domain.startsWith(u'.')) domain.remove(0, 1);
        } else if (!domain.startsWith(u'.')) {
            domain.prepend(u'.');
        }
        cookie.setDomain(domain);
        cookie.setPath(c.value(QStringLiteral("path")).toString().isEmpty() ? QStringLiteral("/") : c.value(QStringLiteral("path")).toString());
        cookie.setSecure(c.value(QStringLiteral("secure")).toBool());
        cookie.setHttpOnly(c.value(QStringLiteral("httpOnly")).toBool());
        const qint64 expires = c.value(QStringLiteral("expires")).toLongLong();
        if (expires > 0) cookie.setExpirationDate(QDateTime::fromSecsSinceEpoch(expires));
        n.cookies << cookie;
    }
    id = m_engine->add(n);
    return id.isEmpty() ? QStringLiteral("error") : QStringLiteral("accepted");
}

void Service::ShowFile(const QString &path)
{
    if (const Download *d = m_engine->findByFile(path)) m_app->select(d->id);
    m_app->show();
}

QVariantMap Service::About(const QString &path)
{
    // Only for Zirah's own Files and Installer: what Downloads knows of a file
    // it marked, when the file itself can't say (locked files can't be read)
    const uint pid = callerPid();
    const QString exe = pid ? exeOf(pid) : QString();
    if (exe != QLatin1String("/usr/bin/zirah-installer") && exe != QLatin1String("/usr/bin/zirah-files")) return {};
    const Download *d = m_engine->findByFile(path);
    if (!d) return {};
    QString host = (d->finalUrl.isEmpty() ? d->url : d->finalUrl).host();
    if (host.startsWith(QLatin1String("www."))) host = host.mid(4);
    return {{QStringLiteral("site"), host},
            {QStringLiteral("via"), d->via},
            {QStringLiteral("app"), d->watched ? d->appName : QString()},
            {QStringLiteral("home"), d->watched ? d->appHome : QString()},
            {QStringLiteral("downloaded"), (d->finished.isValid() ? d->finished : d->added).toUTC().toString(Qt::ISODate)},
            {QStringLiteral("checksum"), d->sumResult.isEmpty() ? QString() : d->sumAlgo + u' ' + d->sumResult},
            {QStringLiteral("locked"), d->state == Download::Mismatch}};
}

bool Service::TakeBack(const QString &id)
{
    const Download *d = m_engine->find(id);
    if (!d) return false;
    // Only the browser that handed it over
    const QString browser = callerBrowser();
    const bool same = browser.isEmpty() ? d->via == QLatin1String("firefox") && callerIsFirefoxBridge()
                                        : d->via == QStringLiteral("browser:") + browser;
    if (!same) return false;
    m_engine->remove(id, false);
    return true;
}

QString Service::Request(const QString &url, const QString &name)
{
    const QUrl u(url);
    if (!u.isValid() || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http"))) return QStringLiteral("error");
    const QString app = callerAppName();
    // An app that keeps asking: at most three questions waiting at once
    if (m_askedBy.value(app) >= 3) return QStringLiteral("declined");
    const QString file = dl::safeName(name.isEmpty() ? dl::nameFromUrl(u) : name);
    const uint n = notify(tr("%1 wants to download a file").arg(app),
                          tr("%1 from %2. Apps can hand downloads to Zirah Downloads, but only you say what it fetches.").arg(file, u.host()),
                          {QStringLiteral("download"), tr("Download"), QStringLiteral("decline"), tr("Don’t download")}, 2);
    if (!n) return QStringLiteral("error");
    m_requests.insert(n, {url, file, app});
    m_askedBy[app] += 1;
    return QStringLiteral("asked");
}

// ---- Answers from notifications -------------------------------------------------------------

void Service::onAction(uint id, const QString &key)
{
    if (m_requests.contains(id) || id == m_carriedOn || m_about.contains(id)) {
        // Answered: the card goes (the shell keeps resident ones otherwise)
        QDBusMessage close = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                            QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("CloseNotification"));
        close << id;
        QDBusConnection::sessionBus().send(close);
    }
    if (m_requests.contains(id)) {
        const Asked a = m_requests.take(id);
        m_askedBy[a.app] = qMax(0, m_askedBy.value(a.app) - 1);
        if (key == QLatin1String("download")) {
            Engine::NewDownload n;
            n.url = QUrl(a.url);
            n.name = a.name;
            n.via = a.app;
            m_engine->add(n);
        }
        return;
    }
    if (id == m_carriedOn) {
        if (key == QLatin1String("pause")) m_engine->pauseAll();
        else m_app->show();
        return;
    }
    if (m_about.contains(id)) {
        const QString download = m_about.take(id);
        if (key == QLatin1String("files")) m_app->showInFiles(download);
        else {
            m_app->select(download);
            m_app->show();
        }
    }
}

void Service::onClosed(uint id, uint)
{
    if (m_requests.contains(id)) {
        const Asked a = m_requests.take(id);   // dismissed: not downloaded
        m_askedBy[a.app] = qMax(0, m_askedBy.value(a.app) - 1);
    }
    m_about.remove(id);
}

// ---- Who's calling --------------------------------------------------------------------------

uint Service::callerPid() const
{
    if (!calledFromDBus()) return 0;
    const QDBusReply<uint> pid = connection().interface()->servicePid(message().service());
    return pid.isValid() ? pid.value() : 0;
}

bool Service::callerIsFirefoxBridge() const
{
    const uint pid = callerPid();
    if (!pid || exeOf(pid) != kBridge) return false;
    const uint parent = parentOf(pid);
    return parent && kFirefox.contains(exeOf(parent));
}

QString Service::callerBrowser() const
{
    if (!calledFromDBus()) return {};
    const auto it = m_speakers.constFind(message().service());
    if (it == m_speakers.cend()) return {};
    // A bus name is one process's for as long as it is on the bus; check its program anyway
    const uint pid = callerPid();
    return pid && exeOf(pid) == kBridge ? *it : QString();
}

QString Service::callerAppName() const
{
    const uint pid = callerPid();
    const QString exe = pid ? exeOf(pid) : QString();
    if (exe.isEmpty()) return tr("An app");
    const QString id = zirah::appForProgram(exe);
    if (!id.isEmpty()) return zirah::appName(id);
    return QFileInfo(exe).fileName();
}

// ---- Notifications and the dock -------------------------------------------------------------

uint Service::notify(const QString &summary, const QString &body, const QStringList &actions, int urgency, uint replaces)
{
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                       QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    QVariantMap hints{{QStringLiteral("urgency"), QVariant::fromValue(uchar(urgency))},
                      {QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Downloads")}};
    call << QStringLiteral("Downloads") << replaces << QStringLiteral("org.zirah.Downloads") << summary << body << actions
         << hints << int(urgency == 2 ? 0 : -1);
    const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 3000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return 0;
    return reply.arguments().first().toUInt();
}

void Service::updateDock()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool work = m_engine->anyWork();
    if (work && now - m_lastDock < 900) return;
    if (!work && !m_dockShown) return;
    m_lastDock = now;
    m_dockShown = work;
    int count = 0;
    for (const Download *d : m_engine->downloads())
        if (d->hasWork() && !d->watched) ++count;   // other apps' downloads are theirs, not Downloads' work
    QDBusMessage signal = QDBusMessage::createSignal(QStringLiteral("/org/zirah/Downloads/launcher"),
                                                     QStringLiteral("com.canonical.Unity.LauncherEntry"), QStringLiteral("Update"));
    signal << QStringLiteral("application://org.zirah.Downloads.desktop")
           << QVariantMap{{QStringLiteral("progress"), m_engine->overallFraction()},
                          {QStringLiteral("progress-visible"), work},
                          {QStringLiteral("count"), qint64(count)},
                          {QStringLiteral("count-visible"), count > 0}};
    QDBusConnection::sessionBus().send(signal);
}
