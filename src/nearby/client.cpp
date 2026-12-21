#include "client.h"

#include "opener.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QLocale>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

namespace
{
const QString kService = QStringLiteral("org.zirah.Nearby");
const QString kPath = QStringLiteral("/org/zirah/Nearby");
const QString kInterface = QStringLiteral("org.zirah.Nearby1");
NearbyClient *s_instance = nullptr;

QString pathOf(const QVariant &v)
{
    const QString s = v.toString();
    if (s.startsWith(QLatin1String("file:"))) return QUrl(s).toLocalFile();
    return s;
}
}

NearbyClient::NearbyClient(QObject *parent) : QObject(parent)
{
    s_instance = this;
    const QString sample = qEnvironmentVariable("ZIRAH_NEARBY_SAMPLE");
    if (!sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            const QVariantMap all = QJsonDocument::fromJson(f.readAll()).toVariant().toMap();
            m_status = all.value(QStringLiteral("status")).toMap();
            m_code = all.value(QStringLiteral("code")).toString();
            m_link = all.value(QStringLiteral("link")).toMap();
            m_pending = all.value(QStringLiteral("pending")).toList();
            if (all.contains(QStringLiteral("page"))) m_page = all.value(QStringLiteral("page")).toString();
            if (!qEnvironmentVariable("ZIRAH_NEARBY_PAGE").isEmpty()) m_page = qEnvironmentVariable("ZIRAH_NEARBY_PAGE");
        }
        m_sample = true;
        m_running = true;
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(refresh()));
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(100);
    connect(&m_refresh, &QTimer::timeout, this, &NearbyClient::refresh);
    // Countdowns and "seen 2 min ago" move on even when nothing changes
    m_poll.setInterval(15000);
    connect(&m_poll, &QTimer::timeout, this, &NearbyClient::refresh);
    m_poll.start();
    // Starts the service if it isn't running (D-Bus activation), and keeps it while the window is open
    callAsync(QStringLiteral("Watch"));
    QTimer::singleShot(0, this, &NearbyClient::refresh);
}

NearbyClient *NearbyClient::instance() { return s_instance; }

QVariantMap NearbyClient::call(const QString &method, const QVariantList &args, int timeout)
{
    if (m_sample) return {};
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, timeout);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return {{QStringLiteral("value"), r.arguments().first()}};
}

void NearbyClient::callAsync(const QString &method, const QVariantList &args)
{
    if (m_sample) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(m, 30000);
}

void NearbyClient::refresh()
{
    if (m_sample) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) {
            m_running = false;
            emit changed();
            return;
        }
        m_running = true;
        m_status = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).toVariant().toMap();
        // The code shows while everyone may send, or on a network opened for a while
        const bool codeShown = m_status.value(QStringLiteral("mode")).toString() == QLatin1String("everyone")
                               || m_status.value(QStringLiteral("hereUntil")).toLongLong() > 0;
        m_code = codeShown ? call(QStringLiteral("Code")).value(QStringLiteral("value")).toString() : QString();
        const bool linkOpen = m_status.value(QStringLiteral("link")).toMap().value(QStringLiteral("open")).toBool();
        m_link = linkOpen ? QJsonDocument::fromJson(call(QStringLiteral("Link")).value(QStringLiteral("value")).toString().toUtf8()).toVariant().toMap() : QVariantMap();
        emit changed();
    });
}

void NearbyClient::setPage(const QString &page)
{
    if (page == m_page) return;
    m_page = page;
    emit pageChanged();
    setLooking(page == QLatin1String("send"));
}

void NearbyClient::show(const QString &page, const QStringList &files)
{
    if (!page.isEmpty()) setPage(page);
    if (!files.isEmpty()) {
        QVariantList v;
        for (const QString &f : files) v << f;
        addFiles(v);
        setPage(QStringLiteral("send"));
    }
    emit showRequested();
}

void NearbyClient::composeNextHere()
{
    m_composeHere = true;
    // Only for the link the bridge sends right after starting the window
    QTimer::singleShot(30000, this, [this] { m_composeHere = false; });
}

void NearbyClient::compose(const QString &text, const QString &title)
{
    const bool here = m_composeHere;
    m_composeHere = false;
    if (here) {
        setPage(QStringLiteral("send"));
        emit showRequested();
    }
    emit composeRequested(text.left(64 * 1024), title.simplified().left(300), here);
}

void NearbyClient::setMode(const QString &mode) { callAsync(QStringLiteral("SetMode"), {mode}); }
void NearbyClient::useHere() { callAsync(QStringLiteral("UseHere"), {600}); }
void NearbyClient::setLooking(bool on) { if (on != m_looking) { m_looking = on; callAsync(QStringLiteral("SetLooking"), {on}); } }
void NearbyClient::lookHarder() { callAsync(QStringLiteral("LookHarder")); }
QString NearbyClient::addAddress(const QString &host) { return call(QStringLiteral("AddAddress"), {host}).value(QStringLiteral("value")).toString(); }
void NearbyClient::setName(const QString &name) { callAsync(QStringLiteral("SetName"), {name}); }
void NearbyClient::setSaveDir(const QString &dir) { callAsync(QStringLiteral("SetSaveDir"), {dir}); }
void NearbyClient::clearHistory() { callAsync(QStringLiteral("ClearHistory")); }
void NearbyClient::keep(const QString &fp) { callAsync(QStringLiteral("Keep"), {fp}); }
void NearbyClient::forget(const QString &fp) { callAsync(QStringLiteral("Forget"), {fp}); }
void NearbyClient::setAutoAccept(const QString &fp, bool on) { callAsync(QStringLiteral("SetAutoAccept"), {fp, on}); }
void NearbyClient::rename(const QString &fp, const QString &name) { callAsync(QStringLiteral("RenameDevice"), {fp, name}); }
void NearbyClient::cancel(const QString &job) { callAsync(QStringLiteral("Cancel"), {job}); }
void NearbyClient::giveCode(const QString &job, const QString &code) { callAsync(QStringLiteral("GiveCode"), {job, code}); }
void NearbyClient::stopLink() { callAsync(QStringLiteral("StopLink")); }

QString NearbyClient::shareLink()
{
    QStringList paths;
    for (const QVariant &p : std::as_const(m_pending)) paths << p.toMap().value(QStringLiteral("path")).toString();
    if (m_sample) return {};
    const QString why = call(QStringLiteral("ShareLink"), {paths}).value(QStringLiteral("value")).toString();
    refresh();
    return why;
}

void NearbyClient::addFiles(const QVariantList &urlsOrPaths)
{
    QMimeDatabase mimes;
    for (const QVariant &v : urlsOrPaths) {
        const QFileInfo fi(pathOf(v));
        if (!fi.exists()) continue;
        bool have = false;
        for (const QVariant &p : std::as_const(m_pending)) have = have || p.toMap().value(QStringLiteral("path")).toString() == fi.absoluteFilePath();
        if (have) continue;
        const QString mime = fi.isDir() ? QStringLiteral("inode/directory") : mimes.mimeTypeForFile(fi).name();
        m_pending.append(QVariantMap{{"path", fi.absoluteFilePath()}, {"name", fi.fileName()}, {"size", fi.isDir() ? 0.0 : double(fi.size())},
                                     {"mime", mime}, {"image", mime.startsWith(QLatin1String("image/"))}, {"dir", fi.isDir()}});
    }
    emit pendingChanged();
}

void NearbyClient::removePending(int index)
{
    if (index >= 0 && index < m_pending.size()) m_pending.removeAt(index);
    emit pendingChanged();
}

void NearbyClient::clearPending()
{
    m_pending.clear();
    emit pendingChanged();
}

QString NearbyClient::send(const QString &peerId, const QString &text)
{
    QStringList paths;
    for (const QVariant &p : std::as_const(m_pending)) paths << p.toMap().value(QStringLiteral("path")).toString();
    if (paths.isEmpty() && text.trimmed().isEmpty()) return {};
    return call(QStringLiteral("Send"), {peerId, paths, text}).value(QStringLiteral("value")).toString();
}

QString NearbyClient::sendFiles(const QString &peerId, const QVariantList &urlsOrPaths)
{
    QStringList paths;
    for (const QVariant &v : urlsOrPaths) if (QFileInfo::exists(pathOf(v))) paths << QFileInfo(pathOf(v)).absoluteFilePath();
    if (paths.isEmpty()) return {};
    return call(QStringLiteral("Send"), {peerId, paths, QString()}).value(QStringLiteral("value")).toString();
}

QVariantList NearbyClient::places() const
{
    QVariantList out;
    const auto add = [&](const QString &name, QStandardPaths::StandardLocation loc, const QString &icon) {
        const QString p = QStandardPaths::writableLocation(loc);
        if (!p.isEmpty() && QFileInfo(p).isDir()) out.append(QVariantMap{{"name", name}, {"path", p}, {"icon", icon}});
    };
    out.append(QVariantMap{{"name", tr("Home")}, {"path", QDir::homePath()}, {"icon", "home"}});
    add(tr("Desktop"), QStandardPaths::DesktopLocation, QStringLiteral("desktop"));
    add(tr("Documents"), QStandardPaths::DocumentsLocation, QStringLiteral("documents"));
    add(tr("Pictures"), QStandardPaths::PicturesLocation, QStringLiteral("pictures"));
    add(tr("Downloads"), QStandardPaths::DownloadLocation, QStringLiteral("downloads"));
    add(tr("Music"), QStandardPaths::MusicLocation, QStringLiteral("music"));
    add(tr("Videos"), QStandardPaths::MoviesLocation, QStringLiteral("videos"));
    return out;
}

QVariantList NearbyClient::listFolder(const QString &path) const
{
    QVariantList out;
    QMimeDatabase mimes;
    const QDir d(path);
    for (const QFileInfo &fi : d.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase)) {
        if (out.size() > 2000) break;
        const QString mime = fi.isDir() ? QStringLiteral("inode/directory") : mimes.mimeTypeForFile(fi, QMimeDatabase::MatchExtension).name();
        out.append(QVariantMap{{"name", fi.fileName()}, {"path", fi.absoluteFilePath()}, {"dir", fi.isDir()},
                               {"size", fi.isDir() ? 0.0 : double(fi.size())}, {"mime", mime}, {"image", mime.startsWith(QLatin1String("image/"))}});
    }
    return out;
}

void NearbyClient::openFile(const QString &path) { zirah::openDocument(path); }

void NearbyClient::showInFiles(const QString &path)
{
    const QFileInfo fi(path);
    zirah::launchApp(QStringLiteral("org.zirah.Files"), {fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath()});
}

void NearbyClient::openLink(const QString &url)
{
    const QUrl u(url, QUrl::StrictMode);
    if (!u.isValid() || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http"))) return;
    QString app = zirah::defaultAppForType(QStringLiteral("x-scheme-handler/https"));
    if (app.isEmpty()) app = QStringLiteral("firefox-esr");
    const QStringList argv = zirah::appCommand(app, u.toString(QUrl::FullyEncoded));
    if (!argv.isEmpty()) zirah::launchDetached(argv, app);
}

bool NearbyClient::trash(const QString &path) { return QFile::moveToTrash(path); }
bool NearbyClient::exists(const QString &path) const { return QFileInfo::exists(path); }

QString NearbyClient::linkIn(const QString &text) const
{
    static const QRegularExpression link(QStringLiteral("https?://[^\\s<>\"]+"));
    const auto m = link.match(text);
    return m.hasMatch() ? m.captured(0) : QString();
}

// As Files words sizes (FolderModel::sizeText): SI units, one decimal under 10
QString NearbyClient::sizeWords(double b) const
{
    if (b < 1000) return b == 1 ? tr("1 byte") : tr("%1 bytes").arg(qint64(b));
    static const char *units[] = {"kB", "MB", "GB", "TB"};
    int unit = -1;
    while (b >= 999.5 && unit < 3) { b /= 1000; ++unit; }
    return QStringLiteral("%1 %2").arg(QLocale().toString(b, 'f', b < 9.95 ? 1 : 0), QLatin1String(units[unit]));
}

QString NearbyClient::homeRelative(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path.startsWith(home + u'/')) return path.mid(home.size() + 1).replace(u'/', QStringLiteral(" › "));
    return path;
}
