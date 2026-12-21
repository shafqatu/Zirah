// Zirah for Mac, the desktop's side: see maclink.h
#include "maclink.h"
#include "clipboard.h"
#include "clipwatch.h"
#include "notifications.h"
#include "shell.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QQmlEngine>
#include <QStandardPaths>
#include <QTimer>

#include <cmath>

static MacLink *s_instance = nullptr;
static const char SOCKET[] = "/run/zirah-mac/session.sock";
static const char DROPS[] = "/run/zirah-mac/drops";
static constexpr qint64 MAX_LINE = 48 << 20;

MacLink::MacLink(QObject *parent) : QObject(parent)
{
    s_instance = this;
    QFile f(QStringLiteral("/sys/class/dmi/id/product_name"));
    m_onMac = f.open(QIODevice::ReadOnly) && f.readAll().startsWith("Apple Virtualization");
    if (!m_onMac) return;
    m_retry = new QTimer(this);
    m_retry->setInterval(3000);
    connect(m_retry, &QTimer::timeout, this, &MacLink::connectNow);
    // The shell's settings (look, dark) are made beside this at start
    QTimer::singleShot(0, this, [this] {
        if (ShellController *c = ShellController::instance()) connect(c, &ShellController::settingsChanged, this, &MacLink::sendLook);
        connectNow();
    });
}

MacLink *MacLink::instance()
{
    if (!s_instance && QCoreApplication::instance()) new MacLink(QCoreApplication::instance());
    return s_instance;
}

MacLink *MacLink::create(QQmlEngine *, QJSEngine *)
{
    MacLink *m = instance();
    QQmlEngine::setObjectOwnership(m, QQmlEngine::CppOwnership);
    return m;
}

void MacLink::connectNow()
{
    if (m_socket) return;
    if (!QFileInfo::exists(QString::fromLatin1(SOCKET))) { m_retry->start(); return; }
    m_socket = new QLocalSocket(this);
    connect(m_socket, &QLocalSocket::connected, this, [this] {
        m_retry->stop();
        send(QJsonObject{{QStringLiteral("t"), QStringLiteral("hello")}});
        if (!m_watching) {
            ClipboardWatch *w = ClipboardWatch::instance();
            if (!w) w = new ClipboardWatch(QCoreApplication::instance());
            connect(w, &ClipboardWatch::copiedData, this, &MacLink::copiedHere);
            m_watching = true;
        }
    });
    connect(m_socket, &QLocalSocket::readyRead, this, [this] {
        while (m_socket && m_socket->canReadLine()) {
            const QJsonDocument d = QJsonDocument::fromJson(m_socket->readLine(MAX_LINE));
            if (d.isObject()) received(d.object());
        }
        if (m_socket && m_socket->bytesAvailable() > MAX_LINE) m_socket->abort();
    });
    const auto lost = [this] {
        if (!m_socket) return;
        m_socket->deleteLater();
        m_socket = nullptr;
        if (m_connected) { m_connected = false; emit changed(); }
        m_retry->start();   // zirah-mac restarted: find it again
    };
    connect(m_socket, &QLocalSocket::disconnected, this, lost);
    connect(m_socket, &QLocalSocket::errorOccurred, this, lost);
    m_socket->connectToServer(QString::fromLatin1(SOCKET));
}

void MacLink::send(const QJsonObject &o)
{
    if (m_socket && m_socket->state() == QLocalSocket::ConnectedState)
        m_socket->write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
}

void MacLink::request(const QString &what)
{
    // A moment later: the power menu that asked closes first (a pause would
    // otherwise keep its last picture, menu and all, until Zirah carries on)
    if (what == QLatin1String("pause") || what == QLatin1String("leaveFullScreen"))
        QTimer::singleShot(250, this, [this, what] { send(QJsonObject{{QStringLiteral("t"), what}}); });
}

void MacLink::received(const QJsonObject &o)
{
    const QString t = o.value(QLatin1String("t")).toString();
    if (t == QLatin1String("settings")) settings(o);
    else if (t == QLatin1String("window")) {
        const bool full = o.value(QLatin1String("fullScreen")).toBool();
        if (full != m_fullScreen) { m_fullScreen = full; emit changed(); }
        // The window changed size (full screen, or dragged): Apple's framework
        // has given the kernel its new size by now or soon; the screen takes
        // it (screens.h, kernelPreferred). Twice, for a late one.
        if (ShellController *c = ShellController::instance()) {
            QTimer::singleShot(600, c, &ShellController::applyDisplays);
            QTimer::singleShot(2000, c, &ShellController::applyDisplays);
        }
    } else if (t == QLatin1String("clip")) clipFromMac(o);
    else if (t == QLatin1String("drop")) dropped(o);
    else if (t == QLatin1String("host")) {
        const bool here = o.value(QLatin1String("connected")).toBool();
        if (here != m_connected) { m_connected = here; emit changed(); }
    }
}

void MacLink::settings(const QJsonObject &o)
{
    const bool here = o.value(QLatin1String("connected")).toBool();
    if (here != m_connected) { m_connected = here; emit changed(); }
    ShellController *c = ShellController::instance();
    // The window's sharpness: screens.h reads it from host.json; size the screens again
    const double scale = o.value(QLatin1String("scale")).toDouble();
    if (scale > 0 && std::abs(scale - m_scale) > 0.01) {
        const bool first = m_scale == 0;
        m_scale = scale;
        if (c && !first) c->applyDisplays();
        else if (c) QTimer::singleShot(0, c, &ShellController::applyDisplays);
    }
    // Light or dark, as the Mac is (when the app is set to follow it)
    if (c && o.value(QLatin1String("followDark")).toBool(false) && o.value(QLatin1String("dark")).isBool())
        c->setDark(o.value(QLatin1String("dark")).toBool());
    sendLook();
}

// Zirah's look, so the Mac app's own windows (Settings, the paused card) wear it
void MacLink::sendLook()
{
    ShellController *c = ShellController::instance();
    if (!c) return;
    const QString look = c->themeName() + (c->dark() ? QStringLiteral("|dark") : QString());
    if (look == m_lookSent || !m_socket) return;
    m_lookSent = look;
    send(QJsonObject{{QStringLiteral("t"), QStringLiteral("look")}, {QStringLiteral("name"), c->themeName()}, {QStringLiteral("dark"), c->dark()}});
}

// ---------------------------------------------------------------- clipboard

// Kinds that mean something on the Mac too (a Zirah file list doesn't)
static const QStringList kinds{QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("text/plain"),
                               QStringLiteral("text/html"), QStringLiteral("image/png")};

void MacLink::copiedHere(const QHash<QString, QByteArray> &data, bool secret)
{
    if (secret || !m_connected) return;
    QJsonObject out;
    for (const QString &k : kinds)
        if (data.contains(k) && !data.value(k).isEmpty()) out.insert(k, QString::fromLatin1(data.value(k).toBase64()));
    if (out.isEmpty()) return;
    send(QJsonObject{{QStringLiteral("t"), QStringLiteral("clip")}, {QStringLiteral("data"), out}});
}

void MacLink::clipFromMac(const QJsonObject &o)
{
    const QJsonObject in = o.value(QLatin1String("data")).toObject();
    QHash<QString, QByteArray> data;
    for (const QString &k : kinds)
        if (in.value(k).isString()) data.insert(k, QByteArray::fromBase64(in.value(k).toString().toLatin1()));
    if (data.contains(QStringLiteral("text/plain;charset=utf-8")) && !data.contains(QStringLiteral("text/plain")))
        data.insert(QStringLiteral("text/plain"), data.value(QStringLiteral("text/plain;charset=utf-8")));
    if (data.contains(QStringLiteral("text/plain")))
        data.insert(QStringLiteral("UTF8_STRING"), data.value(QStringLiteral("text/plain")));
    if (data.isEmpty()) return;
    ClipboardWatch *w = ClipboardWatch::instance();
    if (w && w->ready()) w->setData(data, QStringLiteral("mac"));
    // The shell's own copies are skipped by the watcher (so they never go back
    // to the Mac): clipboard history (Super+V) is told directly
    if (ClipboardHistory *h = ClipboardHistory::instance()) h->addFromMac(data);
}

// ---------------------------------------------------------------- Finder drops

// The Mac app copies the dropped files into the shared drops folder
// (/run/zirah-mac/drops/<id>/…, read only here) and names them; they're
// copied into Downloads under names not taken yet.
static QString freeName(const QDir &dir, const QString &name)
{
    if (!dir.exists(name)) return name;
    const QFileInfo fi(name);
    const QString base = fi.completeBaseName(), ext = fi.suffix().isEmpty() ? QString() : QLatin1Char('.') + fi.suffix();
    for (int i = 2; i < 1000; ++i) {
        const QString n = QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(ext);
        if (!dir.exists(n)) return n;
    }
    return {};
}

static bool copyTree(const QString &from, const QString &to)
{
    const QFileInfo fi(from);
    if (fi.isSymLink()) return false;
    if (fi.isDir()) {
        if (!QDir().mkpath(to)) return false;
        bool ok = true;
        for (const QFileInfo &c : QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
            ok = copyTree(c.filePath(), to + QLatin1Char('/') + c.fileName()) && ok;
        return ok;
    }
    return fi.isFile() && QFile::copy(from, to);
}

void MacLink::dropped(const QJsonObject &o)
{
    const QString root = QDir(QString::fromLatin1(DROPS)).canonicalPath();
    QDir downloads(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    if (root.isEmpty() || !downloads.mkpath(QStringLiteral("."))) return;
    QStringList names;
    for (const QJsonValue &v : o.value(QLatin1String("files")).toArray()) {
        // Only from inside the drops folder: no "..", no links out of it
        const QString rel = v.toObject().value(QLatin1String("path")).toString();
        const QString src = QFileInfo(root + QLatin1Char('/') + rel).canonicalFilePath();
        if (rel.isEmpty() || !src.startsWith(root + QLatin1Char('/'))) continue;
        const QString name = freeName(downloads, QFileInfo(src).fileName());
        if (name.isEmpty()) continue;
        if (copyTree(src, downloads.filePath(name))) names << name;
    }
    send(QJsonObject{{QStringLiteral("t"), QStringLiteral("dropped")}, {QStringLiteral("id"), o.value(QLatin1String("id"))},
                     {QStringLiteral("count"), int(names.size())}});
    if (names.isEmpty()) return;
    if (NotificationServer *n = NotificationServer::instance()) {
        const QString summary = names.size() == 1 ? tr("“%1” from your Mac is in Downloads").arg(names.first())
                                                  : tr("%n files from your Mac are in Downloads", nullptr, int(names.size()));
        n->notify(tr("Files"), 0, QStringLiteral("org.zirah.Files"), summary, QString(), {}, {}, 6000);
    }
}
