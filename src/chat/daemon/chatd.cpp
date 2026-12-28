// SPDX-License-Identifier: GPL-3.0-or-later
#include "chatd.h"
#include "corewords.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QSaveFile>
#include <QStandardPaths>

#include <memory>
#include <utility>

#include <sqlite3.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace chat {

namespace {
const char kNotify[] = "org.freedesktop.Notifications";
const char kNotifyPath[] = "/org/freedesktop/Notifications";
constexpr int kCopyEveryMs = 60 * 60 * 1000;

QString enginePath()
{
    const QByteArray env = qgetenv("ZIRAH_CHAT_CORE");
    if (!env.isEmpty()) return QString::fromLocal8Bit(env);
    return QStringLiteral("/usr/libexec/zirah/deltachat-rpc-server");
}

// Installed (this program under /usr): the core starts behind zirah-seal's walls
bool sealed()
{
    if (!qEnvironmentVariableIsEmpty("ZIRAH_CHAT_CORE")) return false;
    if (qgetenv("ZIRAH_SEAL") == "off") return false;
    return QCoreApplication::applicationFilePath().startsWith(QLatin1String("/usr/"));
}

QString key(int account, int chat) { return QString::number(account) + u':' + QString::number(chat); }

QString windowProgram()
{
    const QByteArray env = qgetenv("ZIRAH_CHAT_WINDOW");
    return env.isEmpty() ? QStringLiteral("/usr/bin/zirah-chat") : QString::fromLocal8Bit(env);
}
}

Service::Service(QObject *parent) : QObject(parent)
{
    m_countTimer.setSingleShot(true);
    m_countTimer.setInterval(700);
    connect(&m_countTimer, &QTimer::timeout, this, [this] {
        if (!m_core || m_engineState != QLatin1String("running")) return;
        m_core->call(QStringLiteral("get_all_account_ids"), QJsonArray(), [this](const QJsonValue &ids, const RpcError &e) {
            if (e.isError()) return;
            const QJsonArray list = ids.toArray();
            auto total = std::make_shared<int>(0);
            auto left = std::make_shared<int>(int(list.size()));
            if (list.isEmpty()) { sendCount(0); return; }
            for (const QJsonValue &a : list) {
                m_core->call(QStringLiteral("get_fresh_msgs"), QJsonArray{a}, [this, total, left](const QJsonValue &msgs, const RpcError &) {
                    *total += int(msgs.toArray().size());
                    if (--*left == 0) sendCount(*total);
                });
            }
        });
    });
    m_copyTimer.setInterval(kCopyEveryMs);
    connect(&m_copyTimer, &QTimer::timeout, this, &Service::copyDatabases);

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QString::fromLatin1(kNotify), QString::fromLatin1(kNotifyPath), QString::fromLatin1(kNotify),
                QStringLiteral("ActionInvoked"), this, SLOT(onAction(uint, QString)));
    bus.connect(QString::fromLatin1(kNotify), QString::fromLatin1(kNotifyPath), QString::fromLatin1(kNotify),
                QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint, uint)));
}

// The core stops by itself when its input ends (it finishes what it was
// writing first); only one that doesn't is stopped
Service::~Service()
{
    // The windows first, while m_clients is still here: their sockets are the
    // server's, which C++ takes down after m_clients, and a socket closing
    // runs its "disconnected" handler (removing it from m_clients)
    disconnect(&m_server, nullptr, this, nullptr);
    for (Client *c : std::exchange(m_clients, {})) {
        if (c->socket) {
            c->socket->disconnect(this);
            delete c->socket.data();   // its line goes with it
        }
        delete c;
    }
    m_server.close();
    if (!m_engine || m_engine->state() == QProcess::NotRunning) return;
    m_engine->disconnect(this);
    m_engine->closeWriteChannel();
    if (m_engine->waitForFinished(5000)) return;
    m_engine->terminate();
    if (!m_engine->waitForFinished(2000)) {
        m_engine->kill();
        m_engine->waitForFinished(1000);
    }
}

QString Service::dataDir()
{
    return QDir::homePath() + QStringLiteral("/.local/share/zirah/chat");
}
QString Service::accountsDir() { return dataDir() + QStringLiteral("/accounts"); }
QString Service::copiesDir() { return dataDir() + QStringLiteral("/backup-copy"); }
QString Service::socketPath()
{
    QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (run.isEmpty()) run = QStringLiteral("/run/user/") + QString::number(::getuid());
    return run + QStringLiteral("/zirah-chat/chat.sock");
}
QString Service::settingsPath() { return QDir::homePath() + QStringLiteral("/.config/zirah/chat.json"); }

bool Service::hasProfile()
{
    QFile f(accountsDir() + QStringLiteral("/accounts.toml"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    // The core's list of profiles: one "[[accounts]]" table each
    return f.read(1 << 20).contains("[[accounts]]");
}

QStringList Service::restoreCopies()
{
    QStringList done;
    QDir copies(copiesDir());
    for (const QString &name : copies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString copy = copies.filePath(name + QStringLiteral("/dc.db"));
        const QString live = accountsDir() + u'/' + name + QStringLiteral("/dc.db");
        if (!QFileInfo::exists(copy) || QFileInfo::exists(live)) continue;
        if (!QFileInfo::exists(accountsDir() + u'/' + name)) continue;   // a profile removed since
        // Not the WAL or SHM of an older database: they'd belong to another one
        QFile::remove(live + QStringLiteral("-wal"));
        QFile::remove(live + QStringLiteral("-shm"));
        if (QFile::copy(copy, live)) {
            QFile::setPermissions(live, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            done << name;
        }
    }
    return done;
}

QString Service::start(qintptr adoptedSocket)
{
    QDir().mkpath(dataDir());
    QFile::setPermissions(dataDir(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QDir().mkpath(accountsDir());
    QDir().mkpath(dataDir() + QStringLiteral("/outbox"));
    // Files the windows staged to send, from more than a day ago (the core has its own copies)
    {
        QDir outbox(dataDir() + QStringLiteral("/outbox"));
        const QDateTime dayAgo = QDateTime::currentDateTime().addDays(-1);
        for (const QFileInfo &fi : outbox.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (fi.lastModified() < dayAgo) QDir(fi.absoluteFilePath()).removeRecursively();
    }
    const QStringList restored = restoreCopies();
    for (const QString &r : restored) qInfo("zirah-chatd: put back %s's messages from its copy (Zirah Backup)", qPrintable(r));

    if (adoptedSocket >= 0) {
        if (!m_server.listen(adoptedSocket)) return QStringLiteral("can't use the socket systemd made: ") + m_server.errorString();
    } else {
        const QString path = socketPath();
        const QString dir = QFileInfo(path).absolutePath();
        QDir().mkpath(dir);
        ::chmod(QFile::encodeName(dir).constData(), 0700);
        QLocalServer::removeServer(path);
        m_server.setSocketOptions(QLocalServer::UserAccessOption);
        if (!m_server.listen(path)) return QStringLiteral("can't listen at ") + path + QStringLiteral(": ") + m_server.errorString();
    }
    connect(&m_server, &QLocalServer::newConnection, this, &Service::newClient);
    startEngine();
    m_copyTimer.start();
    QTimer::singleShot(5 * 60 * 1000, this, &Service::copyDatabases);   // a first copy soon after the start
    return {};
}

// ---- The core -------------------------------------------------------------

void Service::startEngine()
{
    const QString program = enginePath();
    if (!QFileInfo(program).isExecutable()) {
        m_engineState = QStringLiteral("missing");
        m_engineError = program;
        broadcast(QStringLiteral("zirah.state"), hello());
        return;
    }
    m_lastStart = QDateTime::currentMSecsSinceEpoch();
    m_engine = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("DC_ACCOUNTS_PATH"), accountsDir());
    if (!env.contains(QStringLiteral("RUST_LOG"))) env.insert(QStringLiteral("RUST_LOG"), QStringLiteral("warn"));
    m_engine->setProcessEnvironment(env);
    m_engine->setProcessChannelMode(QProcess::ForwardedErrorChannel);   // its warnings into the journal
    m_engine->setReadChannel(QProcess::StandardOutput);
    if (sealed()) {
        m_engine->setProgram(QStringLiteral("/usr/libexec/zirah-seal"));
        m_engine->setArguments({QStringLiteral("chat-core"), QStringLiteral("--")});
    } else {
        m_engine->setProgram(program);
    }
    m_core = new RpcLine(m_engine, m_engine);
    connect(m_core, &RpcLine::broken, this, [](const QString &why) { qWarning("zirah-chatd: the core's line: %s", qPrintable(why)); });
    connect(m_engine, &QProcess::finished, this, &Service::engineGone);
    connect(m_engine, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) engineGone();
    });
    m_engine->start();
    m_engineState = QStringLiteral("running");
    m_engineError.clear();
    // The texts the core writes itself, in the person's language and Zirah's words
    m_core->call(QStringLiteral("set_stock_strings"), QJsonArray{coreWords()});
    // Everything online again for every profile, then the events
    m_core->call(QStringLiteral("start_io_for_all_accounts"), QJsonArray());
    pumpEvents();
    countLater();
    broadcast(QStringLiteral("zirah.state"), hello());
}

void Service::engineGone()
{
    if (!m_engine) return;
    QProcess *gone = m_engine;
    m_engine = nullptr;
    RpcLine *line = m_core;
    m_core = nullptr;   // first: the callbacks failAll() calls see no core
    if (line) line->failAll(QStringLiteral("the chat engine stopped"));
    const int code = gone->exitCode();
    gone->deleteLater();
    m_engineState = QStringLiteral("stopped");
    m_engineError = code == 70 ? QStringLiteral("walls") : QString::number(code);
    qWarning("zirah-chatd: the chat engine stopped (%d)", code);
    broadcast(QStringLiteral("zirah.state"), hello());
    // Again, a few times, quickly at first; a core that keeps failing stays stopped
    const qint64 ran = QDateTime::currentMSecsSinceEpoch() - m_lastStart;
    if (ran > 10 * 60 * 1000) m_restarts = 0;
    if (++m_restarts > 5) return;
    QTimer::singleShot(1000 * m_restarts * m_restarts, this, &Service::startEngine);
}

void Service::pumpEvents()
{
    if (!m_core) return;
    QPointer<RpcLine> line = m_core;
    m_core->call(QStringLiteral("get_next_event_batch"), QJsonArray(), [this, line](const QJsonValue &batch, const RpcError &e) {
        if (!line || line != m_core) return;   // a core that's gone
        if (e.isError()) {
            if (e.message != QLatin1String("gone")) QTimer::singleShot(1000, this, &Service::pumpEvents);
            return;
        }
        for (const QJsonValue &ev : batch.toArray()) onEvent(ev.toObject());
        pumpEvents();
    });
}

void Service::onEvent(const QJsonObject &wrapper)
{
    broadcast(QStringLiteral("event"), wrapper);
    const int account = field(wrapper, "contextId").toInt();
    const QJsonObject ev = wrapper.value(QLatin1String("event")).toObject();
    const QString kind = ev.value(QLatin1String("kind")).toString();
    const int chat = field(ev, "chatId").toInt();
    const int msg = field(ev, "msgId").toInt();
    if (kind == QLatin1String("IncomingMsg")) {
        notifyMessage(account, chat, msg);
        countLater();
    } else if (kind == QLatin1String("IncomingCall")) {
        notifyCall(account, chat, msg, field(ev, "hasVideo").toBool());
    } else if (kind == QLatin1String("MsgsNoticed")) {
        closeChatNotifications(account, chat);
        countLater();
    } else if (kind == QLatin1String("ChatlistChanged") || kind == QLatin1String("MsgsChanged") || kind == QLatin1String("ChatDeleted")
               || kind == QLatin1String("AccountsChanged")) {
        countLater();
    }
}

// ---- The windows ----------------------------------------------------------

void Service::newClient()
{
    while (QLocalSocket *s = m_server.nextPendingConnection()) {
        // The person's own programs only (the folder is theirs alone already)
        struct ucred cred{};
        socklen_t len = sizeof cred;
        if (::getsockopt(int(s->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != ::getuid()) {
            s->abort();
            s->deleteLater();
            continue;
        }
        auto *c = new Client;
        c->socket = s;
        c->line = new RpcLine(s, s);
        m_clients.append(c);
        connect(c->line, &RpcLine::requested, this, [this, c](const QJsonObject &r) { clientRequest(c, r); });
        connect(c->line, &RpcLine::noticed, this, [this, c](const QString &method, const QJsonValue &params) {
            if (method == QLatin1String("zirah.focus")) {
                const QJsonObject p = params.toObject();
                c->account = p.value(QLatin1String("account")).toInt();
                c->chat = p.value(QLatin1String("chat")).toInt();
                c->front = p.value(QLatin1String("front")).toBool();
                if (c->front && c->chat) closeChatNotifications(c->account, c->chat);
            }
        });
        connect(s, &QLocalSocket::disconnected, this, [this, c] {
            m_clients.removeAll(c);
            if (c->socket) c->socket->deleteLater();
            delete c;
        });
    }
}

void Service::answer(Client *c, const QJsonValue &id, const QJsonValue &result, const RpcError &error)
{
    if (!c || !c->line) return;
    QJsonObject o{{"jsonrpc", "2.0"}, {"id", id}};
    if (error.isError()) o.insert("error", QJsonObject{{"code", error.code ? error.code : -32000}, {"message", error.message}});
    else o.insert("result", result.isUndefined() ? QJsonValue() : result);
    c->line->sendRaw(o);
}

void Service::clientRequest(Client *c, const QJsonObject &request)
{
    const QJsonValue id = request.value(QLatin1String("id"));
    const QString method = request.value(QLatin1String("method")).toString();
    const QJsonValue params = request.value(QLatin1String("params"));
    if (method.startsWith(QLatin1String("zirah."))) {
        if (method == QLatin1String("zirah.hello")) {
            c->window = params.toObject().value(QLatin1String("window")).toBool();
            answer(c, id, hello());
        }
        else if (method == QLatin1String("zirah.settings")) answer(c, id, settings());
        else if (method == QLatin1String("zirah.setSettings")) { setSettings(params.toObject()); answer(c, id, settings()); }
        else if (method == QLatin1String("zirah.copyNow")) { copyDatabases(); answer(c, id, true); }
        else if (method == QLatin1String("zirah.restartEngine")) {
            m_restarts = 0;
            if (!m_engine) startEngine();
            answer(c, id, hello());
        } else answer(c, id, QJsonValue(), RpcError{-32601, QStringLiteral("no such method")});
        return;
    }
    // The core's own events are this service's to fetch
    if (method == QLatin1String("get_next_event") || method == QLatin1String("get_next_event_batch")) {
        answer(c, id, QJsonValue(), RpcError{-32601, QStringLiteral("events come as notices")});
        return;
    }
    if (!m_core) {
        answer(c, id, QJsonValue(), RpcError{-32000, QStringLiteral("the chat engine isn't running")});
        return;
    }
    QPointer<QLocalSocket> alive = c->socket;
    m_core->call(method, params, [this, c, alive, id](const QJsonValue &result, const RpcError &e) {
        if (!alive) return;   // its window has gone
        answer(c, id, result, e);
    });
}

QJsonObject Service::hello() const
{
    return QJsonObject{{"engine", m_engineState},
                       {"error", m_engineError},
                       {"sealed", sealed()},
                       {"dataDir", dataDir()},
                       {"outbox", dataDir() + QStringLiteral("/outbox")}};
}

void Service::broadcast(const QString &method, const QJsonValue &params)
{
    for (Client *c : std::as_const(m_clients))
        if (c->line) c->line->notice(method, params);
}

// ---- Notifications --------------------------------------------------------

QJsonObject Service::settings() const
{
    QFile f(settingsPath());
    QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 20)).object() : QJsonObject();
    if (!o.contains(QLatin1String("notifications"))) o.insert(QStringLiteral("notifications"), true);
    if (!o.contains(QLatin1String("previews"))) o.insert(QStringLiteral("previews"), true);
    return o;
}

void Service::setSettings(const QJsonObject &changes)
{
    QJsonObject o = settings();
    for (auto it = changes.begin(); it != changes.end(); ++it) o.insert(it.key(), it.value());
    QDir().mkpath(QFileInfo(settingsPath()).absolutePath());
    QSaveFile f(settingsPath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson());
    f.commit();
    broadcast(QStringLiteral("zirah.settings"), o);
}

bool Service::shownInFront(int account, int chat) const
{
    for (const Client *c : m_clients)
        if (c->front && c->account == account && c->chat == chat) return true;
    return false;
}

void Service::notifyMessage(int account, int chat, int msg)
{
    if (!m_core || shownInFront(account, chat)) return;
    const QJsonObject s = settings();
    if (!s.value(QLatin1String("notifications")).toBool(true)) return;
    const bool previews = s.value(QLatin1String("previews")).toBool(true);
    // Muted chats stay quiet
    m_core->call(QStringLiteral("get_basic_chat_info"), QJsonArray{account, chat}, [this, account, chat, msg, previews](const QJsonValue &b, const RpcError &be) {
        if (be.isError() || b.toObject().value(QLatin1String("isMuted")).toBool() || !m_core) return;
        m_core->call(QStringLiteral("get_message_notification_info"), QJsonArray{account, msg},
                     [this, account, chat, msg, previews](const QJsonValue &v, const RpcError &e) {
        if (e.isError()) return;
        const QJsonObject info = v.toObject();
        QString title = field(info, "chatName").toString();
        const QString prefix = field(info, "summaryPrefix").toString();
        QString body = field(info, "summaryText").toString();
        if (!prefix.isEmpty()) body = prefix + QStringLiteral(": ") + body;
        if (!previews) body = tr("New message");
        if (title.isEmpty()) title = tr("Zirah Chat");
        QVariantMap hints{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Chat")},
                          {QStringLiteral("category"), QStringLiteral("im.received")},
                          {QStringLiteral("x-zirah-private"), true}};
        const QString picture = field(info, "chatProfileImage").toString();
        if (!picture.isEmpty() && QFileInfo::exists(picture)) hints.insert(QStringLiteral("image-path"), picture);
        const uint replaces = m_chatNote.value(key(account, chat), 0);
        QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kNotify), QString::fromLatin1(kNotifyPath),
                                                        QString::fromLatin1(kNotify), QStringLiteral("Notify"));
        m << QStringLiteral("Zirah Chat") << replaces << QStringLiteral("org.zirah.Chat") << title << body
          << QStringList{QStringLiteral("default"), tr("Open"), QStringLiteral("read"), tr("Mark as read")} << hints << int(-1);
        QDBusPendingCall call = QDBusConnection::sessionBus().asyncCall(m);
        auto *w = new QDBusPendingCallWatcher(call, this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, account, chat, msg] {
            w->deleteLater();
            QDBusPendingReply<uint> r = *w;
            if (r.isError()) return;
            const uint id = r.value();
            m_notes.insert(id, Shown{account, chat, msg});
            m_chatNote.insert(key(account, chat), id);
        });
        });
    });
}

void Service::notifyCall(int account, int chat, int msg, bool video)
{
    if (!m_core || !settings().value(QLatin1String("notifications")).toBool(true)) return;
    m_core->call(QStringLiteral("get_basic_chat_info"), QJsonArray{account, chat}, [this, account, chat, msg, video](const QJsonValue &v, const RpcError &e) {
        if (e.isError()) return;
        const QString who = v.toObject().value(QLatin1String("name")).toString();
        QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kNotify), QString::fromLatin1(kNotifyPath),
                                                        QString::fromLatin1(kNotify), QStringLiteral("Notify"));
        const QString title = video ? tr("Video call from %1").arg(who) : tr("Call from %1").arg(who);
        const QString body = tr("Calls come to Zirah Chat with the next update. Answer on your phone if Chat is on it too.");
        m << QStringLiteral("Zirah Chat") << uint(0) << QStringLiteral("org.zirah.Chat") << title << body
          << QStringList{QStringLiteral("default"), tr("Open")}
          << QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Chat")}, {QStringLiteral("category"), QStringLiteral("im")}}
          << int(-1);
        QDBusPendingCall call = QDBusConnection::sessionBus().asyncCall(m);
        auto *w = new QDBusPendingCallWatcher(call, this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, account, chat, msg] {
            w->deleteLater();
            QDBusPendingReply<uint> r = *w;
            if (!r.isError()) m_notes.insert(r.value(), Shown{account, chat, msg});
        });
    });
}

void Service::closeChatNotifications(int account, int chat)
{
    const uint id = m_chatNote.take(key(account, chat));
    if (!id) return;
    m_notes.remove(id);
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kNotify), QString::fromLatin1(kNotifyPath),
                                                    QString::fromLatin1(kNotify), QStringLiteral("CloseNotification"));
    m << id;
    QDBusConnection::sessionBus().asyncCall(m);
}

void Service::onAction(uint id, const QString &actionKey)
{
    const auto it = m_notes.constFind(id);
    if (it == m_notes.constEnd()) return;
    const Shown s = it.value();
    if (actionKey == QLatin1String("read")) {
        if (m_core) {
            m_core->call(QStringLiteral("markseen_msgs"), QJsonArray{s.account, QJsonArray{s.msg}});
            m_core->call(QStringLiteral("marknoticed_chat"), QJsonArray{s.account, s.chat});
        }
        closeChatNotifications(s.account, s.chat);
        countLater();
    } else {
        openWindow(s.account, s.chat);
    }
}

void Service::onClosed(uint id, uint)
{
    const auto it = m_notes.constFind(id);
    if (it == m_notes.constEnd()) return;
    const Shown s = it.value();
    m_notes.erase(it);
    if (m_chatNote.value(key(s.account, s.chat)) == id) m_chatNote.remove(key(s.account, s.chat));
}

void Service::openWindow(int account, int chat)
{
    const QString which = QString::number(account) + u':' + QString::number(chat);
    // A window that's open shows the chat (it can't come forward by itself:
    // no activation token comes with a notification's click)
    bool told = false;
    for (Client *c : std::as_const(m_clients)) {
        if (!c->line || !c->window) continue;
        c->line->notice(QStringLiteral("zirah.open"), QJsonObject{{"account", account}, {"chat", chat}});
        told = true;
    }
    if (told) return;
    // Otherwise a new one, in a scope of its own, so it isn't this service's
    // (stopping the service mustn't close it)
    QProcess::startDetached(QStringLiteral("systemd-run"),
                            {QStringLiteral("--user"), QStringLiteral("--scope"), QStringLiteral("--quiet"), QStringLiteral("--collect"),
                             QStringLiteral("--slice=app.slice"), QStringLiteral("--"), windowProgram(), QStringLiteral("--open"), which});
}

// ---- The dock's count -----------------------------------------------------

void Service::countLater() { m_countTimer.start(); }

void Service::sendCount(int n)
{
    if (n == m_sentCount) return;
    m_sentCount = n;
    QDBusMessage s = QDBusMessage::createSignal(QStringLiteral("/org/zirah/Chat/launcher"), QStringLiteral("com.canonical.Unity.LauncherEntry"),
                                                QStringLiteral("Update"));
    s << QStringLiteral("application://org.zirah.Chat.desktop")
      << QVariantMap{{QStringLiteral("count"), qint64(n)}, {QStringLiteral("count-visible"), n > 0}};
    QDBusConnection::sessionBus().send(s);
}

// ---- Backup's copies ------------------------------------------------------

void Service::copyDatabases()
{
    QDir accounts(accountsDir());
    for (const QString &name : accounts.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString live = accounts.filePath(name + QStringLiteral("/dc.db"));
        if (!QFileInfo::exists(live)) continue;
        const QString dir = copiesDir() + u'/' + name;
        QDir().mkpath(dir);
        const QString tmp = dir + QStringLiteral("/dc.db.new");
        QFile::remove(tmp);
        // VACUUM INTO: one whole, consistent database while the core keeps
        // writing (SQLite reads a snapshot); the copy replaces the last one
        sqlite3 *db = nullptr;
        const QByteArray path = QFile::encodeName(live);
        if (sqlite3_open_v2(path.constData(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
            if (db) sqlite3_close(db);
            continue;
        }
        sqlite3_busy_timeout(db, 10000);
        char *err = nullptr;
        const QByteArray sql = "VACUUM INTO '" + QFile::encodeName(tmp).replace('\'', "''") + "'";
        const int rc = sqlite3_exec(db, sql.constData(), nullptr, nullptr, &err);
        if (err) {
            qWarning("zirah-chatd: no copy of %s for Backup: %s", qPrintable(name), err);
            sqlite3_free(err);
        }
        sqlite3_close(db);
        if (rc != SQLITE_OK) { QFile::remove(tmp); continue; }
        QFile::setPermissions(tmp, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        const QString copy = dir + QStringLiteral("/dc.db");
        if (::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(copy).constData()) != 0) QFile::remove(tmp);
    }
    // Copies of profiles that are gone go too
    QDir copies(copiesDir());
    for (const QString &name : copies.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (!QFileInfo::exists(accounts.filePath(name))) QDir(copies.filePath(name)).removeRecursively();
}

} // namespace chat
