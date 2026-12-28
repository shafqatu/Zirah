// SPDX-License-Identifier: GPL-3.0-or-later
#include "chatapp.h"

#include "askopener.h"
#include "sysfacts.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <pwd.h>
#include <unistd.h>

namespace {
constexpr qint64 kMostToSend = 50ll * 1024 * 1024;   // what chatmail relays take in one message

QString dataDir() { return QDir::homePath() + QStringLiteral("/.local/share/zirah/chat"); }

// "name (2).ext" when "name.ext" is there already
QString freeName(const QString &folder, const QString &wanted)
{
    QString name = QFileInfo(wanted).fileName();
    name.replace(u'/', u'_');
    if (name.isEmpty() || name.startsWith(u'.')) name.prepend(QStringLiteral("file"));
    const QDir dir(folder);
    if (!dir.exists(name)) return dir.filePath(name);
    const QFileInfo fi(name);
    const QString base = fi.completeBaseName(), ext = fi.suffix().isEmpty() ? QString() : u'.' + fi.suffix();
    for (int i = 2; i < 1000; ++i) {
        const QString n = base + QStringLiteral(" (%1)").arg(i) + ext;
        if (!dir.exists(n)) return dir.filePath(n);
    }
    return dir.filePath(base + u'-' + QString::number(QDateTime::currentMSecsSinceEpoch()) + ext);
}
}

ChatApp *ChatApp::instance()
{
    static ChatApp *app = new ChatApp(nullptr);
    return app;
}

ChatApp *ChatApp::create(QQmlEngine *, QJSEngine *)
{
    ChatApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

ChatApp::ChatApp(QObject *parent) : QObject(parent)
{
    m_outbox = dataDir() + QStringLiteral("/outbox");
    m_retry.setSingleShot(true);
    m_retry.setInterval(2000);
    connect(&m_retry, &QTimer::timeout, this, &ChatApp::connectNow);
}

void ChatApp::setOptions(const QStringList &args) { handleArguments(args); }

void ChatApp::handleArguments(const QStringList &args)
{
    const int i = args.indexOf(QStringLiteral("--open"));
    if (i < 0 || i + 1 >= args.size()) return;
    const QStringList ac = args.at(i + 1).split(u':');
    if (ac.size() != 2) return;
    const int chat = ac.at(1).toInt();
    if (chat <= 0) return;
    if (m_account && ac.at(0).toInt() == m_account && m_ready) emit openChat(chat);
    else m_pendingOpen = chat;
}

QString ChatApp::socketPath() const
{
    const QByteArray env = qgetenv("ZIRAH_CHAT_SOCKET");
    if (!env.isEmpty()) return QString::fromLocal8Bit(env);
    QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (run.isEmpty()) run = QStringLiteral("/run/user/") + QString::number(::getuid());
    return run + QStringLiteral("/zirah-chat/chat.sock");
}

void ChatApp::start() { connectNow(); }

void ChatApp::connectNow()
{
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->deleteLater();
    }
    m_line = nullptr;
    m_socket = new QLocalSocket(this);
    connect(m_socket, &QLocalSocket::connected, this, &ChatApp::onConnected);
    connect(m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (m_socket->state() == QLocalSocket::ConnectedState) return;
        if (m_link != QLatin1String("gone")) { m_link = QStringLiteral("gone"); emit linkChanged(); }
        m_retry.start();
    });
    connect(m_socket, &QLocalSocket::disconnected, this, [this] {
        m_line = nullptr;
        m_link = QStringLiteral("gone");
        emit linkChanged();
        m_retry.start();
    });
    m_socket->connectToServer(socketPath());
}

void ChatApp::onConnected()
{
    m_line = new chat::RpcLine(m_socket, m_socket);
    connect(m_line, &chat::RpcLine::noticed, this, &ChatApp::onNotice);
    m_line->call(QStringLiteral("zirah.hello"), QJsonObject{{"window", true}}, [this](const QJsonValue &v, const chat::RpcError &e) {
        if (e.isError()) return;
        const QJsonObject o = v.toObject();
        m_engine = o.value(QLatin1String("engine")).toString();
        if (!o.value(QLatin1String("outbox")).toString().isEmpty()) m_outbox = o.value(QLatin1String("outbox")).toString();
        m_link = QStringLiteral("ready");
        emit linkChanged();
        if (m_engine == QLatin1String("running")) pickAccount();
    });
    m_line->call(QStringLiteral("zirah.settings"), QJsonValue(), [this](const QJsonValue &v, const chat::RpcError &e) {
        if (e.isError()) return;
        m_settings = v.toObject().toVariantMap();
        emit settingsChanged();
    });
    if (m_focusChat) focus(m_focusChat, m_focusFront);
}

void ChatApp::onNotice(const QString &method, const QJsonValue &params)
{
    const QJsonObject p = params.toObject();
    if (method == QLatin1String("event")) {
        const int account = chat::field(p, "contextId").toInt();
        const QJsonObject ev = p.value(QLatin1String("event")).toObject();
        const QString kind = ev.value(QLatin1String("kind")).toString();
        if (account != m_account && account != 0) return;
        if (kind == QLatin1String("SelfavatarChanged") || (kind == QLatin1String("ContactsChanged") && chat::field(ev, "contactId").toInt() == 1))
            refreshMe();
        emit event(kind, ev.toVariantMap());
    } else if (method == QLatin1String("zirah.state")) {
        const QString was = m_engine;
        m_engine = p.value(QLatin1String("engine")).toString();
        emit linkChanged();
        if (m_engine == QLatin1String("running") && was != m_engine) pickAccount();
    } else if (method == QLatin1String("zirah.settings")) {
        m_settings = p.toVariantMap();
        emit settingsChanged();
    } else if (method == QLatin1String("zirah.open")) {
        if (p.value(QLatin1String("account")).toInt() == m_account) emit openChat(p.value(QLatin1String("chat")).toInt());
    }
}

void ChatApp::pickAccount()
{
    if (!m_line) return;
    m_line->call(QStringLiteral("get_all_account_ids"), QJsonArray(), [this](const QJsonValue &ids, const chat::RpcError &e) {
        if (e.isError() || !m_line) return;
        auto use = [this](int id) {
            m_line->call(QStringLiteral("is_configured"), QJsonArray{id}, [this, id](const QJsonValue &v, const chat::RpcError &) {
                m_account = id;
                m_ready = v.toBool();
                emit accountChanged();
                refreshMe();
                if (m_ready && m_pendingOpen) {
                    emit openChat(m_pendingOpen);
                    m_pendingOpen = 0;
                }
            });
        };
        const QJsonArray list = ids.toArray();
        if (!list.isEmpty()) { use(list.first().toInt()); return; }
        // The first start: a profile of its own, set up on the first page
        m_line->call(QStringLiteral("add_account"), QJsonArray(), [use](const QJsonValue &id, const chat::RpcError &e2) {
            if (!e2.isError()) use(id.toInt());
        });
    });
}

void ChatApp::refreshMe()
{
    if (!m_line || !m_account) return;
    m_line->call(QStringLiteral("is_configured"), QJsonArray{m_account}, [this](const QJsonValue &v, const chat::RpcError &e) {
        if (e.isError()) return;
        if (v.toBool() != m_ready) { m_ready = v.toBool(); emit accountChanged(); }
        if (m_ready && m_pendingOpen) { emit openChat(m_pendingOpen); m_pendingOpen = 0; }
    });
    m_line->call(QStringLiteral("get_contact"), QJsonArray{m_account, 1}, [this](const QJsonValue &v, const chat::RpcError &e) {
        if (e.isError()) return;
        QVariantMap me = v.toObject().toVariantMap();
        // The core calls its own contact "Me" (in the language it was given):
        // the name people see is its displayname setting
        m_line->call(QStringLiteral("get_config"), QJsonArray{m_account, QStringLiteral("displayname")}, [this, me](const QJsonValue &n, const chat::RpcError &e2) mutable {
            const QString name = e2.isError() ? QString() : n.toString().trimmed();
            me.insert(QStringLiteral("displayName"), name);
            m_me = me;
            emit meChanged();
        });
    });
}

void ChatApp::restartEngine()
{
    if (m_line) m_line->call(QStringLiteral("zirah.restartEngine"), QJsonValue());
}

void ChatApp::call(const QString &method, const QJSValue &params, const QJSValue &callback)
{
    const QJsonValue p = params.isUndefined() ? QJsonValue(QJsonArray()) : QJsonValue::fromVariant(params.toVariant());
    if (!m_line) {
        if (callback.isCallable()) {
            QJSEngine *js = qjsEngine(this);
            QJSValue cb = callback;
            QTimer::singleShot(0, this, [cb, js]() mutable { if (js) cb.call({QJSValue(QJSValue::NullValue), js->toScriptValue(tr("Zirah Chat’s service isn’t running."))}); });
        }
        return;
    }
    QJSValue cb = callback;
    m_line->call(method, p, [this, cb](const QJsonValue &result, const chat::RpcError &e) mutable {
        if (!cb.isCallable()) return;
        QJSEngine *js = qjsEngine(this);
        if (!js) return;
        const QJSValue r = result.isNull() || result.isUndefined() ? QJSValue(QJSValue::NullValue) : js->toScriptValue(result.toVariant());
        const QJSValue err = js->toScriptValue(e.isError() ? (e.message.isEmpty() ? tr("Something went wrong") : e.message) : QString());
        cb.call({r, err});
    });
}

void ChatApp::focus(int chat, bool front)
{
    m_focusChat = chat;
    m_focusFront = front;
    if (m_line) m_line->notice(QStringLiteral("zirah.focus"), QJsonObject{{"account", m_account}, {"chat", chat}, {"front", front}});
}

void ChatApp::setSetting(const QString &key, const QVariant &value)
{
    m_settings.insert(key, value);
    emit settingsChanged();
    if (m_line) m_line->call(QStringLiteral("zirah.setSettings"), QJsonObject{{key, QJsonValue::fromVariant(value)}});
}

// ---- Files ----------------------------------------------------------------

QString ChatApp::stage(const QString &path)
{
    m_error.clear();
    const QFileInfo fi(path);
    if (!fi.isFile()) { m_error = tr("That file isn’t there any more."); return {}; }
    if (fi.size() > kMostToSend) { m_error = tr("%1 is too big to send by chat: up to 50 MB go in one message.").arg(fi.fileName()); return {}; }
    // A folder of its own, so two files of one name don't meet
    const QString folder = m_outbox + u'/' + QString::number(QRandomGenerator::global()->generate64(), 16);
    if (!QDir().mkpath(folder)) { m_error = tr("Chat can’t get the file ready to send."); return {}; }
    const QString to = folder + u'/' + fi.fileName();
    if (!QFile::copy(fi.absoluteFilePath(), to)) {
        m_error = tr("Chat can’t read %1.").arg(fi.fileName());
        QDir(folder).removeRecursively();
        return {};
    }
    QFile::setPermissions(to, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return to;
}

QString ChatApp::outboxFolder(const QString &kind)
{
    QString k = kind;
    k.remove(QRegularExpression(QStringLiteral("[^a-z0-9-]")));
    const QString folder = m_outbox + u'/' + k + u'-' + QString::number(QRandomGenerator::global()->generate64(), 16);
    QDir().mkpath(folder);
    return folder;
}

void ChatApp::dropStaged(const QString &path)
{
    const QString real = QFileInfo(path).canonicalFilePath();
    const QString box = QFileInfo(m_outbox).canonicalFilePath();
    if (real.isEmpty() || box.isEmpty() || !real.startsWith(box + u'/')) return;
    QFile::remove(real);
    const QString folder = QFileInfo(real).absolutePath();
    if (folder != box && QDir(folder).isEmpty()) QDir().rmdir(folder);
}

QString ChatApp::saveAs(const QString &blob, const QString &folder, const QString &name)
{
    m_error.clear();
    if (!QFileInfo(blob).isFile()) { m_error = tr("This file isn’t on this computer (any more)."); return {}; }
    QDir().mkpath(folder);
    const QString to = freeName(folder, name.isEmpty() ? QFileInfo(blob).fileName() : name);
    if (!QFile::copy(blob, to)) { m_error = tr("Chat can’t save it in %1.").arg(QFileInfo(folder).fileName()); return {}; }
    // A backup file holds the keys: for its owner only
    const bool keys = QFileInfo(to).fileName().startsWith(QLatin1String("delta-chat-backup-")) && to.endsWith(QLatin1String(".tar"));
    QFile::setPermissions(to, keys ? (QFileDevice::ReadOwner | QFileDevice::WriteOwner)
                                   : (QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther));
    return to;
}

QString ChatApp::saveCopy(const QString &blob, const QString &name)
{
    QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (downloads.isEmpty()) downloads = QDir::homePath() + QStringLiteral("/Downloads");
    return saveAs(blob, downloads, name);
}

QString ChatApp::openFile(const QString &blob, const QString &name)
{
    // Opened from Downloads: the other apps read your folders, never Chat's own
    const QString saved = saveCopy(blob, name);
    if (saved.isEmpty()) return {};
    const QString problem = zirah::askOpener({QStringLiteral("file"), saved});
    if (!problem.isEmpty()) m_error = problem;
    return saved;
}

void ChatApp::showInFolder(const QString &path)
{
    zirah::askOpener({QStringLiteral("folder"), QFileInfo(path).absolutePath(), QFileInfo(path).fileName()});
}

void ChatApp::openLink(const QString &url)
{
    const QUrl u(url);
    if (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("mailto")) return;
    // Links in chats come from anyone: zirah-open may ask first
    zirah::askOpener({QStringLiteral("url-from-new-sender"), url});
}

void ChatApp::openHelp() { zirah::openHelp(QStringLiteral("app:org.zirah.Chat")); }

QVariantList ChatApp::places() const
{
    QVariantList out;
    auto add = [&](const QString &label, QStandardPaths::StandardLocation loc) {
        const QString p = QStandardPaths::writableLocation(loc);
        if (!p.isEmpty() && QFileInfo(p).isDir()) out << QVariantMap{{"label", label}, {"path", p}};
    };
    out << QVariantMap{{"label", tr("Home")}, {"path", QDir::homePath()}};
    add(tr("Documents"), QStandardPaths::DocumentsLocation);
    add(tr("Downloads"), QStandardPaths::DownloadLocation);
    add(tr("Desktop"), QStandardPaths::DesktopLocation);
    add(tr("Pictures"), QStandardPaths::PicturesLocation);
    return out;
}

QVariantList ChatApp::listFolder(const QString &path) const
{
    QVariantList out;
    const QDir dir(path);
    const QFileInfoList entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : entries) {
        if (out.size() >= 3000) break;
        out << QVariantMap{{"name", fi.fileName()}, {"path", fi.absoluteFilePath()}, {"isDir", fi.isDir()},
                           {"size", fi.isDir() ? QString() : zirah::humanSize(fi.size())}};
    }
    return out;
}

QString ChatApp::fileUrl(const QString &path) const { return path.isEmpty() ? QString() : QUrl::fromLocalFile(path).toString(); }
QString ChatApp::humanSize(qint64 bytes) const { return zirah::humanSize(bytes); }
bool ChatApp::exists(const QString &path) const { return !path.isEmpty() && QFileInfo::exists(path); }

QString ChatApp::realName() const
{
    const passwd *pw = ::getpwuid(::getuid());
    if (!pw) return {};
    QString gecos = QString::fromLocal8Bit(pw->pw_gecos ? pw->pw_gecos : "").section(u',', 0, 0).trimmed();
    return gecos;
}

void ChatApp::copyText(const QString &text) { QGuiApplication::clipboard()->setText(text); }
QString ChatApp::pasteText() const { return QGuiApplication::clipboard()->text(); }

QString ChatApp::when(qint64 seconds, bool inList) const
{
    if (seconds <= 0) return {};
    const QDateTime t = QDateTime::fromSecsSinceEpoch(seconds);
    const QDate d = t.date(), today = QDate::currentDate();
    const QLocale l;
    if (!inList || d == today) return l.toString(t.time(), QLocale::ShortFormat);
    if (d == today.addDays(-1)) return tr("Yesterday");
    if (d > today.addDays(-7)) return l.dayName(d.dayOfWeek(), QLocale::ShortFormat);
    if (d.year() == today.year()) return l.toString(d, QStringLiteral("d MMM"));
    return l.toString(d, QStringLiteral("d MMM yyyy"));
}

QString ChatApp::dayLabel(qint64 seconds) const
{
    const QDate d = QDateTime::fromSecsSinceEpoch(seconds).date(), today = QDate::currentDate();
    const QLocale l;
    if (d == today) return tr("Today");
    if (d == today.addDays(-1)) return tr("Yesterday");
    if (d > today.addDays(-7)) return l.dayName(d.dayOfWeek(), QLocale::LongFormat);
    if (d.year() == today.year()) return l.toString(d, QStringLiteral("dddd d MMMM"));
    return l.toString(d, QLocale::LongFormat);
}
