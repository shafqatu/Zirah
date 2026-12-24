#include "cloudsclient.h"
#include "cloudswire.h"
#include "askopener.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QUrl>

#include <sys/stat.h>

namespace
{
CloudsClient *g_instance = nullptr;
}

CloudsClient::CloudsClient(bool watch, QObject *parent) : QObject(parent), m_watch(watch)
{
    if (!g_instance) g_instance = this;
    connect(&m_socket, &QLocalSocket::connected, this, [this] {
        m_ready = true;
        if (m_watch) m_socket.write(clouds::frame({{"op", "watch"}, {"id", 0}}));
        for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it)
            if (!it->sent) {
                m_socket.write(clouds::frame(it->request));
                it->sent = true;
            }
        emit connectedChanged();
    });
    connect(&m_socket, &QLocalSocket::readyRead, this, [this] {
        m_buffer += m_socket.readAll();
        if (!clouds::takeFrames(m_buffer, [this](const QJsonObject &o) { onFrame(o); })) m_socket.abort();
    });
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        const bool was = m_ready;
        m_ready = false;
        m_buffer.clear();
        for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it) it->sent = false;
        if (was) emit connectedChanged();
        m_retry.start(1500);
    });
    connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (m_socket.state() != QLocalSocket::ConnectedState) m_retry.start(m_drives.isEmpty() ? 5000 : 2000);
    });
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &CloudsClient::connectNow);
    m_expire.setInterval(5000);
    connect(&m_expire, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QList<qint64> old;
        for (auto it = m_waiting.cbegin(); it != m_waiting.cend(); ++it)
            if (now - it->since > (it->sent ? 600 : 30)) old << it.key();
        for (qint64 id : old) {
            Waiting w = m_waiting.take(id);
            if (w.answer) w.answer({{"error", tr("Cloud drives’ service isn’t answering.")}});
        }
    });
    m_expire.start();
    // Pictures of the pages (tests): a made-up state from a file, no service
    if (const QString sample = qEnvironmentVariable("ZIRAH_CLOUDS_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) setState(QJsonDocument::fromJson(f.readAll()).object());
        return;
    }
    connectNow();
}

CloudsClient::~CloudsClient()
{
    if (g_instance == this) g_instance = nullptr;
    // Nothing of ours runs while it goes (its callers may be gone already)
    m_socket.disconnect();
    m_socket.abort();
}

CloudsClient *CloudsClient::instance() { return g_instance; }

QString CloudsClient::mountRoot() const { return clouds::mountRoot(); }

void CloudsClient::connectNow()
{
    if (m_socket.state() != QLocalSocket::UnconnectedState) return;
    m_socket.connectToServer(clouds::socketPath());
}

void CloudsClient::wake()
{
    if (connected()) return;
    // The socket unit starts the service on connection; without systemd's
    // socket (a test session) start the unit
    connectNow();
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("start"), QStringLiteral("zirah-clouds.socket")});
}

void CloudsClient::ask(const QString &op, const QJsonObject &args, Answer answer)
{
    QJsonObject req = args;
    const qint64 id = m_nextId++;
    req[QStringLiteral("op")] = op;
    req[QStringLiteral("id")] = double(id);
    Waiting w;
    w.answer = std::move(answer);
    w.since = QDateTime::currentSecsSinceEpoch();
    w.request = req;
    if (connected()) {
        m_socket.write(clouds::frame(req));
        w.sent = true;
    } else wake();
    m_waiting.insert(id, w);
}

void CloudsClient::ask(const QString &op, const QVariantMap &args, const QJSValue &callback)
{
    QPointer<CloudsClient> self(this);
    QJSValue cb = callback;
    ask(op, QJsonObject::fromVariantMap(args), [self, cb](const QJsonObject &answer) mutable {
        if (!self || !cb.isCallable()) return;
        QJSEngine *engine = qjsEngine(self);
        if (!engine) return;
        cb.call({engine->toScriptValue(answer.toVariantMap())});
    });
}

void CloudsClient::onFrame(const QJsonObject &o)
{
    const QString push = o.value(QLatin1String("push")).toString();
    if (push == QLatin1String("state")) { setState(o.value(QLatin1String("state")).toObject()); return; }
    if (push == QLatin1String("signin")) { emit signin(o.toVariantMap()); return; }
    const qint64 id = o.value(QLatin1String("id")).toInteger();
    if (id == 0) {
        // The answer to "watch": the state as it is
        if (o.contains(QLatin1String("state"))) setState(o.value(QLatin1String("state")).toObject());
        return;
    }
    Waiting w = m_waiting.take(id);
    if (w.answer) w.answer(o);
}

void CloudsClient::setState(const QJsonObject &s)
{
    m_state = s.toVariantMap();
    m_drives = m_state.value(QStringLiteral("drives")).toList();
    m_driveList.clear();
    for (const QVariant &v : std::as_const(m_drives)) m_driveList << v.toMap();
    m_queued.clear();
    m_conflicted.clear();
    for (const QJsonValue &v : s.value(QLatin1String("drives")).toArray()) {
        const QJsonObject d = v.toObject();
        const QString id = d.value(QLatin1String("id")).toString();
        QSet<QString> &q = m_queued[id];
        for (const QJsonValue &e : d.value(QLatin1String("queue")).toArray()) q.insert(e.toObject().value(QLatin1String("name")).toString());
        QSet<QString> &c = m_conflicted[id];
        for (const QJsonValue &e : d.value(QLatin1String("conflicts")).toArray()) {
            const QJsonObject x = e.toObject();
            c.insert(x.value(QLatin1String("path")).toString());
            c.insert(x.value(QLatin1String("mine")).toString());
            c.insert(x.value(QLatin1String("theirs")).toString());
        }
    }
    emit changed();
}

const QVariantMap *CloudsClient::driveMap(const QString &path, QString *rel) const
{
    const QString clean = QDir::cleanPath(path);
    for (const QVariantMap &m : m_driveList) {
        const QVariantMap *d = &m;
        const QString mp = d->value(QStringLiteral("mount")).toString();
        if (mp.isEmpty()) continue;
        if (clean == mp || clean.startsWith(mp + u'/')) {
            if (rel) *rel = clean.mid(mp.size() + 1);
            return d;
        }
    }
    return nullptr;
}

bool CloudsClient::isCloud(const QString &path) const
{
    if (driveMap(path, nullptr)) return true;
    const QString clean = QDir::cleanPath(path);
    return clean.startsWith(clouds::mountRoot() + u'/');
}

bool CloudsClient::isDriveTop(const QString &path) const
{
    QString rel;
    return driveMap(path, &rel) && rel.isEmpty();
}

QVariantMap CloudsClient::driveFor(const QString &path) const
{
    const QVariantMap *d = driveMap(path, nullptr);
    return d ? *d : QVariantMap();
}

QVariantMap CloudsClient::keptFor(const QString &path) const
{
    QString rel;
    const QVariantMap *d = driveMap(path, &rel);
    if (!d || rel.isEmpty()) return {};
    for (const QVariant &k : d->value(QStringLiteral("kept")).toList()) {
        const QVariantMap m = k.toMap();
        const QString p = m.value(QStringLiteral("path")).toString();
        if (rel == p || rel.startsWith(p + u'/')) return m;
    }
    return {};
}

QVariantMap CloudsClient::conflictFor(const QString &path) const
{
    QString rel;
    const QVariantMap *d = driveMap(path, &rel);
    if (!d) return {};
    const QString clean = QDir::cleanPath(path);
    for (const QVariant &c : d->value(QStringLiteral("conflicts")).toList()) {
        const QVariantMap m = c.toMap();
        if (m.value(QStringLiteral("path")).toString() == clean || m.value(QStringLiteral("mine")).toString() == clean
            || m.value(QStringLiteral("theirs")).toString() == clean)
            return m;
    }
    return {};
}

QVariantMap CloudsClient::uploadFor(const QString &path) const
{
    QString rel;
    const QVariantMap *d = driveMap(path, &rel);
    if (!d) return {};
    for (const QVariant &q : d->value(QStringLiteral("queue")).toList())
        if (q.toMap().value(QStringLiteral("name")).toString() == rel) return q.toMap();
    return {};
}

QString CloudsClient::stateOf(const QString &path, qint64 size, bool isDir) const
{
    QString rel;
    const QVariantMap *d = driveMap(path, &rel);
    if (!d || rel.isEmpty()) return QString();
    const QString id = d->value(QStringLiteral("id")).toString();
    const QString clean = QDir::cleanPath(path);
    if (m_conflicted.value(id).contains(clean)) return QStringLiteral("needs");
    if (!isDir && m_queued.value(id).contains(rel)) return QStringLiteral("uploading");
    for (const QVariant &k : d->value(QStringLiteral("kept")).toList()) {
        const QVariantMap m = k.toMap();
        const QString p = m.value(QStringLiteral("path")).toString();
        if (rel != p && !rel.startsWith(p + u'/')) continue;
        const QString st = m.value(QStringLiteral("state")).toString();
        if (st == QLatin1String("error")) return QStringLiteral("needs");
        if (st == QLatin1String("fetching")) {
            // Already here, or still coming down?
            if (isDir) return QStringLiteral("fetching");
            const QString local = m.value(QStringLiteral("local")).toString() + rel.mid(p.size());
            return QFile::exists(local) ? QStringLiteral("kept") : QStringLiteral("fetching");
        }
        return QStringLiteral("kept");
    }
    if (isDir) return QString();
    // Opened before: rclone's cache holds it whole (a sparse file with every block there)
    const QString cached = d->value(QStringLiteral("cache")).toString() + u'/' + rel;
    struct stat st{};
    if (::stat(QFile::encodeName(cached).constData(), &st) == 0) {
        const qint64 want = size >= 0 ? size : st.st_size;
        if (want == 0 || qint64(st.st_blocks) * 512 >= want) return QStringLiteral("here");
    }
    return QStringLiteral("online");
}

QString CloudsClient::sizeText(qint64 bytes) const
{
    return QLocale().formattedDataSize(qMax<qint64>(0, bytes), bytes < 10 * 1000 * 1000 ? 1 : (bytes < 1000LL * 1000 * 1000 * 10 ? 1 : 0), QLocale::DataSizeSIFormat);
}

QString CloudsClient::openUrl(const QString &url) const
{
    const QUrl u(url);
    if (!u.isValid() || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http"))) return tr("That isn’t a web address.");
    return zirah::askOpener({QStringLiteral("url"), url});
}

QString CloudsClient::showInFiles(const QString &path) const
{
    const QFileInfo fi(path);
    if (path.isEmpty()) return tr("Nothing to show.");
    // (a folder in a drive that isn't open shows as its drive's top)
    if (fi.isDir()) return zirah::askOpener({QStringLiteral("folder"), QDir::cleanPath(path)});
    return zirah::askOpener({QStringLiteral("folder"), fi.absolutePath(), fi.fileName()});
}

QString CloudsClient::openAccounts(const QString &sub) const
{
    const QString page = sub.isEmpty() ? QStringLiteral("accounts") : QStringLiteral("accounts/") + sub;
    return QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), page}) ? QString() : tr("Control Panel didn’t open.");
}

CloudsClient *registerClouds(QQmlEngine &engine)
{
    auto *client = new CloudsClient(true, &engine);
    qmlRegisterSingletonInstance("Zirah.Clouds", 1, 0, "Clouds", client);
    return client;
}
