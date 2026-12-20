#include "netextras.h"
#include "opener.h"
#include "passwordwait.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace {
const QString kService = QStringLiteral("org.ferrix.Security");
const QString kPath = QStringLiteral("/org/ferrix/Security");
const QString kIface = QStringLiteral("org.ferrix.Security1");
NetExtras *s_instance = nullptr;

QVariantMap parse(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap(); }
QString compact(const QVariantMap &m) { return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Compact)); }

QString downloadsSettings()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/ferrix/downloads.json");
}

// Wi-Fi QR codes escape these with a backslash
QString qrEscape(QString s)
{
    for (const char c : {'\\', ';', ',', ':', '"'}) s.replace(QLatin1Char(c), QStringLiteral("\\") + QLatin1Char(c));
    return s;
}

// Plain words for what the service said no with
QString words(const QDBusError &e)
{
    if (e.type() == QDBusError::AccessDenied) return QObject::tr("That needs someone at this computer (or an administrator’s password).");
    if (e.type() == QDBusError::ServiceUnknown) return QObject::tr("Ferrix’s security service isn’t running.");
    if (e.type() == QDBusError::NoReply || e.type() == QDBusError::Timeout) return QObject::tr("Ferrix’s security service didn’t answer in time.");
    return e.message();
}
}   // namespace

NetExtras *NetExtras::instance() { return s_instance; }

NetExtras::NetExtras(QObject *parent) : QObject(parent)
{
    s_instance = this;
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(150);
    connect(&m_debounce, &QTimer::timeout, this, &NetExtras::refresh);
    // Pictures without the service (headless renders of the pages): the
    // state from a file, and changes ask nothing
    if (!qEnvironmentVariableIsEmpty("FERRIX_NET_SAMPLE")) { refresh(); return; }
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(kService, kPath, kIface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    bus.connect(kService, kPath, kIface, QStringLiteral("VpnAsk"), this, SLOT(onVpnAsk(QString,QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("VpnAskDone"), this, SLOT(onVpnAskDone(QString)));
    bus.connect(kService, kPath, kIface, QStringLiteral("NetNote"), this, SLOT(onNote(QString,QString)));
    bus.connect(QStringLiteral("org.ferrix.Updates"), QStringLiteral("/org/ferrix/Updates"), QStringLiteral("org.ferrix.Updates1"),
                QStringLiteral("Changed"), this, SLOT(onChanged()));
    auto *watcher = new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &NetExtras::refresh);
    refresh();
}

void NetExtras::onChanged() { m_debounce.start(); }

void NetExtras::refresh()
{
    if (!qEnvironmentVariableIsEmpty("FERRIX_NET_SAMPLE")) {
        QFile f(qEnvironmentVariable("FERRIX_NET_SAMPLE"));
        const QVariantMap all = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().toVariantMap() : QVariantMap();
        m_present = true;
        m_vpn = all.value(QStringLiteral("vpn")).toMap();
        m_hotspot = all.value(QStringLiteral("hotspot")).toMap();
        m_network = all.value(QStringLiteral("network")).toMap();
        m_tailscale = all.value(QStringLiteral("tailscale")).toMap();
        m_tsAddon = all.value(QStringLiteral("tailscaleAddon")).toMap();
        m_level = all.value(QStringLiteral("level")).toString();
        emit changed();
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Net"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            if (m_present) { m_present = false; emit changed(); }
            return;
        }
        const QVariantMap all = parse(r.value());
        m_present = true;
        m_vpn = all.value(QStringLiteral("vpn")).toMap();
        m_hotspot = all.value(QStringLiteral("hotspot")).toMap();
        m_network = all.value(QStringLiteral("network")).toMap();
        m_tailscale = all.value(QStringLiteral("tailscale")).toMap();
        m_level = all.value(QStringLiteral("level")).toString();
        readUpdates();
        readAddon();
        // Downloads keeps its own switch (~/.config/ferrix/downloads.json)
        QFile f(downloadsSettings());
        if (f.open(QIODevice::ReadOnly))
            m_downloadsWait = QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("metered")).toString(QStringLiteral("pause")) != QLatin1String("go");
        emit changed();
    });
}

void NetExtras::readUpdates()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.ferrix.Updates"), QStringLiteral("/org/ferrix/Updates"),
                                                    QStringLiteral("org.ferrix.Updates1"), QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) return;
        const bool wait = parse(r.value()).value(QStringLiteral("WaitOnMetered"), true).toBool();
        if (wait != m_updatesWait) { m_updatesWait = wait; emit changed(); }
    });
}

// The Tailscale add-on as ferrix-updated sees it (sealed Ferrix): there, its
// size before it's fetched, and how far a download is
void NetExtras::readAddon()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.ferrix.Updates"), QStringLiteral("/org/ferrix/Updates"),
                                                    QStringLiteral("org.ferrix.Updates1"), QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        QVariantMap out{{"available", false}};
        if (!r.isError()) {
            const QJsonDocument doc = QJsonDocument::fromJson(r.value().toUtf8());
            const QJsonArray list = doc.isArray() ? doc.array() : doc.object().value(QLatin1String("addons")).toArray();
            for (const QJsonValue &v : list) {
                const QJsonObject a = v.toObject();
                if (a.value(QLatin1String("name")).toString() != QLatin1String("tailscale")) continue;
                // Offered only once the channel has it for this version (or it's here already)
                const bool offered = a.value(QLatin1String("published")).toBool() || a.value(QLatin1String("installed")).toBool()
                                     || a.value(QLatin1String("merged")).toBool();
                // In the page's words: downloading, failed (and why), else the
                // service's own (it says "installing", and "none" again with
                // an error for one that didn't come)
                const QString error = a.value(QLatin1String("error")).toString(), was = a.value(QLatin1String("state")).toString();
                const QString state = was == QLatin1String("installing") ? QStringLiteral("downloading")
                                    : was != QLatin1String("on") && !error.isEmpty() ? QStringLiteral("failed") : was;
                out = QVariantMap{{"available", offered}, {"state", state},
                                  // Not offered (yet) because: asking, unreachable, none
                                  {"offer", a.value(QLatin1String("offer")).toString()},
                                  // Ferrix's own update is being written: it comes after that
                                  {"behind", a.value(QLatin1String("job")).toObject().value(QLatin1String("behind")).toBool()},
                                  {"progress", a.value(QLatin1String("job")).toObject().value(QLatin1String("progress")).toInt()},
                                  {"size", a.value(QLatin1String("downloadSize")).toVariant()}, {"installedSize", a.value(QLatin1String("installedSize")).toVariant()},
                                  {"error", error},
                                  // Tailscale's own version (the add-on's "driver"), once the channel told it
                                  {"version", a.value(QLatin1String("driver")).toString()}};
            }
        }
        if (out != m_tsAddon) { m_tsAddon = out; emit changed(); }
    });
}

QVariantMap NetExtras::waits() const
{
    const QVariantMap w = m_network.value(QStringLiteral("waits")).toMap();
    return QVariantMap{{"updates", m_updatesWait}, {"downloads", m_downloadsWait},
                       {"backup", w.value(QStringLiteral("backup"), true)}, {"ask", w.value(QStringLiteral("ask"), true)}};
}

void NetExtras::setBusy(const QString &b)
{
    if (b == m_busy) return;
    m_busy = b;
    emit busyChanged();
}

void NetExtras::setError(const QString &e)
{
    if (e == m_error) return;
    m_error = e;
    emit errorChanged();
}

void NetExtras::clearError() { setError({}); }

void NetExtras::call(const QString &method, const QVariantList &args, const QString &busy, std::function<void(const QVariant &)> done)
{
    if (!qEnvironmentVariableIsEmpty("FERRIX_NET_SAMPLE")) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, method);
    m.setArguments(args);
    m.setInteractiveAuthorizationAllowed(true);   // Strict: an administrator's password for some
    if (!busy.isEmpty()) setBusy(busy);
    setError({});
    // A password may take a while (passwordwait.h: the service gives up first)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, FerrixPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, busy, done](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (!busy.isEmpty() && m_busy == busy) setBusy({});
        if (reply.type() == QDBusMessage::ErrorMessage) {
            setError(words(QDBusError(reply)));
            return;
        }
        if (done) done(reply.arguments().value(0));
        refresh();
    });
}

// ---- VPN ------------------------------------------------------------------------

// An OpenVPN file names its certificates and keys next to it: put them inside
QString NetExtras::withFiles(const QString &text, const std::function<QByteArray(const QString &)> &file)
{
    static const QRegularExpression fileLine(QStringLiteral("^[ \\t]*(ca|cert|key|tls-auth|tls-crypt|tls-crypt-v2|extra-certs|dh|crl-verify)[ \\t]+(?:\"([^\"\\n]+)\"|(\\S+))([ \\t]+(\\d))?[ \\t]*\\r?$"),
                                             QRegularExpression::MultilineOption);
    QString out;
    qsizetype last = 0;
    auto it = fileLine.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString name = m.captured(2).isEmpty() ? m.captured(3) : m.captured(2), tag = m.captured(1);
        if (name == QLatin1String("[inline]")) continue;
        const QByteArray part = file(name);
        if (part.isEmpty()) continue;   // the service names it as missing
        out += text.mid(last, m.capturedStart() - last);
        out += QStringLiteral("<%1>\n%2\n</%1>").arg(tag, QString::fromUtf8(part).trimmed());
        if (tag == QLatin1String("tls-auth") && !m.captured(5).isEmpty()) out += QStringLiteral("\nkey-direction ") + m.captured(5);
        last = m.capturedEnd();
    }
    return out + text.mid(last);
}

QVariantMap NetExtras::readVpnFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 512 * 1024)
        return QVariantMap{{"error", tr("Couldn’t read %1.").arg(QFileInfo(path).fileName())}};
    QString text = QString::fromUtf8(f.readAll());
    const QFileInfo info(path);
    if (path.endsWith(QLatin1String(".ovpn"), Qt::CaseInsensitive) || path.endsWith(QLatin1String(".conf"), Qt::CaseInsensitive))
        text = withFiles(text, [&info](const QString &name) {
            QFile part(info.dir().filePath(name));
            return part.size() > 256 * 1024 || !part.open(QIODevice::ReadOnly) ? QByteArray() : part.readAll();
        });
    QVariantMap r = readVpnText(text, info.fileName());
    r.insert(QStringLiteral("fileName"), info.fileName());
    return r;
}

QVariantMap NetExtras::readVpnText(const QString &text, const QString &source)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("VpnRead"));
    m << text << source;
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 8000);
    if (r.type() == QDBusMessage::ErrorMessage) return QVariantMap{{"text", text}, {"fileName", source}, {"error", words(QDBusError(r))}};
    const QVariantMap preview = parse(r.arguments().value(0).toString());
    return QVariantMap{{"text", text}, {"fileName", source}, {"preview", preview}, {"error", preview.value(QStringLiteral("error"))}};
}

void NetExtras::addVpn(const QString &text, const QString &fileName, const QString &name, bool connectNow)
{
    call(QStringLiteral("VpnAdd"), {text, fileName, name}, QStringLiteral("vpn-add"), [this, connectNow](const QVariant &id) {
        emit vpnAdded(id.toString());
        if (connectNow && !id.toString().isEmpty()) connectVpn(id.toString());
    });
}

QVariantMap NetExtras::newVpnKey()
{
    const QDBusMessage r = QDBusConnection::systemBus().call(QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("VpnKey")), QDBus::Block, 8000);
    if (r.type() == QDBusMessage::ErrorMessage) return QVariantMap{{"error", words(QDBusError(r))}};
    return parse(r.arguments().value(0).toString());
}

void NetExtras::createVpn(const QVariantMap &vpn, bool connectNow)
{
    call(QStringLiteral("VpnCreate"), {compact(vpn)}, QStringLiteral("vpn-add"), [this, connectNow](const QVariant &id) {
        emit vpnAdded(id.toString());
        if (connectNow && !id.toString().isEmpty()) connectVpn(id.toString());
    });
}

void NetExtras::connectVpn(const QString &id) { call(QStringLiteral("VpnConnect"), {id}, QStringLiteral("vpn-connect")); }
void NetExtras::disconnectVpn() { call(QStringLiteral("VpnDisconnect"), {}, QStringLiteral("vpn-disconnect")); }
void NetExtras::removeVpn(const QString &id) { call(QStringLiteral("VpnRemove"), {id}, QStringLiteral("vpn-remove")); }
void NetExtras::setVpn(const QString &id, const QVariantMap &changes) { call(QStringLiteral("VpnSet"), {id, compact(changes)}, {}); }
void NetExtras::answerVpn(const QString &askId, const QVariantMap &answer) { call(QStringLiteral("VpnAnswer"), {askId, compact(answer)}, {}); }

void NetExtras::openVpnPage(const QString &askId, const QString &url)
{
    const QUrl u(url, QUrl::StrictMode);
    if (!u.isValid() || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http"))) return;
    call(QStringLiteral("VpnAnswer"), {askId, compact({{"open", true}})}, {}, [u](const QVariant &) {
        QString app = ferrix::defaultAppForType(QStringLiteral("x-scheme-handler/https"));
        if (app.isEmpty()) app = QStringLiteral("firefox-esr");
        const QStringList argv = ferrix::appCommand(app, u.toString(QUrl::FullyEncoded));
        if (!argv.isEmpty()) ferrix::launchDetached(argv, app);
    });
}

void NetExtras::askVpnAgain() { call(QStringLiteral("VpnAskAgain"), {}, {}); }

QVariantList NetExtras::vpnPlaces(const QString &id)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("VpnPlaces"));
    m << id;
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 8000);
    return r.type() == QDBusMessage::ErrorMessage ? QVariantList() : QJsonDocument::fromJson(r.arguments().value(0).toString().toUtf8()).array().toVariantList();
}

void NetExtras::setVpnPlace(const QString &id, int index) { call(QStringLiteral("VpnPlace"), {id, index}, QStringLiteral("vpn-connect")); }

void NetExtras::onVpnAsk(const QString &id, const QString &json) { emit vpnAsk(id, parse(json)); }
void NetExtras::onVpnAskDone(const QString &id) { emit vpnAskDone(id); }
void NetExtras::onNote(const QString &kind, const QString &json) { emit note(kind, parse(json)); }

// ---- Post-quantum keys (Rosenpass) --------------------------------------------------

namespace {
// A Rosenpass public key: Classic McEliece 460896's, raw
constexpr qint64 kPqKeySize = 524160;

QString pqPrint(const QByteArray &key)
{
    const QByteArray h = QCryptographicHash::hash(key, QCryptographicHash::Sha256).left(8).toHex().toUpper();
    return QString::fromLatin1(h.left(4) + ' ' + h.mid(4, 4) + ' ' + h.mid(8, 4) + ' ' + h.mid(12, 4));
}

// The key in a file or an rp folder (its pqpk), or why not
QByteArray pqKeyAt(const QString &path, QString *why)
{
    QString file = path;
    if (QFileInfo(path).isDir()) {
        file = QDir(path).filePath(QStringLiteral("pqpk"));
        if (!QFileInfo::exists(file)) { *why = QObject::tr("That folder has no Rosenpass public key (pqpk) in it."); return {}; }
    }
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) { *why = QObject::tr("Couldn’t read %1.").arg(QFileInfo(file).fileName()); return {}; }
    if (f.size() != kPqKeySize) {
        *why = f.size() == 13568 ? QObject::tr("That’s a secret key: the server keeps it. Ask for its public key instead.")
                                 : QObject::tr("That isn’t a Rosenpass public key (they are exactly 524,160 bytes).");
        return {};
    }
    return f.readAll();
}
}   // namespace

void NetExtras::makePqKeys(const QString &id, bool again) { call(QStringLiteral("VpnPqKeys"), {id, again}, QStringLiteral("pq-keys")); }

bool NetExtras::savePqKey(const QString &id, const QString &path)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("VpnPqPublic"));
    m << id;
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 8000);
    if (r.type() == QDBusMessage::ErrorMessage) { setError(words(QDBusError(r))); return false; }
    const QByteArray key = r.arguments().value(0).toByteArray();
    if (key.size() != kPqKeySize) { setError(tr("This computer has no Rosenpass key for that VPN yet.")); return false; }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(key) != key.size() || !out.commit()) {
        setError(tr("Couldn’t save %1.").arg(QFileInfo(path).fileName()));
        return false;
    }
    return true;
}

QVariantMap NetExtras::readPqKey(const QString &path)
{
    QString why;
    const QByteArray key = pqKeyAt(path, &why);
    if (key.isEmpty()) return QVariantMap{{"ok", false}, {"error", why}};
    return QVariantMap{{"ok", true}, {"print", pqPrint(key)}, {"size", key.size()}, {"error", QString()}};
}

void NetExtras::openPqKey(const QString &id, const QString &path)
{
    QString why;
    const QByteArray key = pqKeyAt(path, &why);
    if (key.isEmpty()) { setError(why); return; }
    call(QStringLiteral("VpnPqPeer"), {id, key}, QStringLiteral("pq-peer"));
}

void NetExtras::setPq(const QString &id, const QVariantMap &changes)
{
    QVariantMap o;
    for (auto it = changes.begin(); it != changes.end(); ++it) o.insert(QStringLiteral("pq") + it.key().left(1).toUpper() + it.key().mid(1), it.value());
    call(QStringLiteral("VpnSet"), {id, compact(o)}, QStringLiteral("pq-set"));
}

void NetExtras::retryPq() { call(QStringLiteral("VpnPqRetry"), {}, QStringLiteral("pq-retry")); }

// ---- Tailscale ----------------------------------------------------------------------

void NetExtras::installTailscale()
{
    if (!qEnvironmentVariableIsEmpty("FERRIX_NET_SAMPLE")) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.ferrix.Updates"), QStringLiteral("/org/ferrix/Updates"),
                                                    QStringLiteral("org.ferrix.Updates1"), QStringLiteral("InstallAddon"));
    m << QStringLiteral("tailscale");
    m.setInteractiveAuthorizationAllowed(true);
    setBusy(QStringLiteral("ts-install"));
    setError({});
    // (what the last try ended with isn't this one's)
    if (m_tsAddon.value(QStringLiteral("state")).toString() == QLatin1String("failed")) {
        m_tsAddon[QStringLiteral("state")] = QStringLiteral("none");
        m_tsAddon[QStringLiteral("error")] = QString();
        emit changed();
    }
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, FerrixPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (m_busy == QLatin1String("ts-install")) setBusy({});
        if (w->isError()) setError(words(w->error()));
        refresh();
    });
}

void NetExtras::tailscaleUp(const QVariantMap &how) { call(QStringLiteral("TsUp"), {compact(how)}, QStringLiteral("ts-up")); }
void NetExtras::tailscaleDown() { call(QStringLiteral("TsDown"), {}, QStringLiteral("ts-down")); }
void NetExtras::tailscaleLogout() { call(QStringLiteral("TsLogout"), {}, QStringLiteral("ts-logout")); }
void NetExtras::setTailscale(const QVariantMap &changes) { call(QStringLiteral("TsSet"), {compact(changes)}, QStringLiteral("ts-set")); }

// ---- Hotspot ------------------------------------------------------------------------

void NetExtras::hotspotOn() { call(QStringLiteral("HotspotOn"), {}, QStringLiteral("hotspot-on")); }
void NetExtras::hotspotOff() { call(QStringLiteral("HotspotOff"), {}, QStringLiteral("hotspot-off")); }
void NetExtras::setHotspot(const QVariantMap &changes) { call(QStringLiteral("HotspotSet"), {compact(changes)}, QStringLiteral("hotspot-set")); }
void NetExtras::blockDevice(const QString &mac, bool block) { call(QStringLiteral("HotspotBlock"), {mac, block}, {}); }

QString NetExtras::newHotspotPassword()
{
    const QDBusMessage r = QDBusConnection::systemBus().call(QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("HotspotPassword")), QDBus::Block, 5000);
    return r.type() == QDBusMessage::ReplyMessage ? r.arguments().value(0).toString() : QString();
}

QString NetExtras::joinCode() const
{
    return QStringLiteral("WIFI:T:WPA;S:%1;P:%2;;").arg(qrEscape(m_hotspot.value(QStringLiteral("ssid")).toString()),
                                                         qrEscape(m_hotspot.value(QStringLiteral("password")).toString()));
}

// ---- Metered networks ---------------------------------------------------------------------

void NetExtras::setMetered(const QString &networkId, const QString &choice) { call(QStringLiteral("SetMetered"), {networkId, choice}, {}); }
void NetExtras::setPlan(const QString &networkId, const QVariantMap &plan) { call(QStringLiteral("SetPlan"), {networkId, compact(plan)}, {}); }

void NetExtras::setWait(const QString &what, bool on)
{
    if (what == QLatin1String("updates")) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.ferrix.Updates"), QStringLiteral("/org/ferrix/Updates"),
                                                        QStringLiteral("org.ferrix.Updates1"), QStringLiteral("SetWaitOnMetered"));
        m << on;
        m.setInteractiveAuthorizationAllowed(true);
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, FerrixPassword::kCallerWaitMs), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            if (w->isError()) setError(words(w->error()));
            readUpdates();
        });
        m_updatesWait = on;
        emit changed();
    } else if (what == QLatin1String("downloads")) {
        // Downloads' own settings file (it notices the change)
        const QString path = downloadsSettings();
        QFile f(path);
        QJsonObject o;
        if (f.open(QIODevice::ReadOnly)) { o = QJsonDocument::fromJson(f.readAll()).object(); f.close(); }
        o.insert(QStringLiteral("metered"), on ? QStringLiteral("pause") : QStringLiteral("go"));
        QDir().mkpath(QFileInfo(path).path());
        QSaveFile out(path);
        if (out.open(QIODevice::WriteOnly)) { out.write(QJsonDocument(o).toJson()); out.commit(); }
        m_downloadsWait = on;
        emit changed();
    } else {
        call(QStringLiteral("SetMeteredWaits"), {compact(QVariantMap{{what, on}})}, {});
    }
}

QVariantMap NetExtras::dataUse()
{
    if (!qEnvironmentVariableIsEmpty("FERRIX_NET_SAMPLE")) {
        QFile f(qEnvironmentVariable("FERRIX_NET_SAMPLE"));
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("data")).toObject().toVariantMap() : QVariantMap();
    }
    const QDBusMessage r = QDBusConnection::systemBus().call(QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("NetData")), QDBus::Block, 8000);
    return r.type() == QDBusMessage::ReplyMessage ? parse(r.arguments().value(0).toString()) : QVariantMap();
}
