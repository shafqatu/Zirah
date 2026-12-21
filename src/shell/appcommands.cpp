#include "appcommands.h"
#include "commandsanitize.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJSEngine>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTimer>

#include <climits>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
AppCommands *s_commands = nullptr;
bool s_anyProgram = false;
constexpr int kWait = 300;   // ms for an answer; the Window part shows meanwhile
}

AppCommands::AppCommands(QObject *parent) : QObject(parent) { s_commands = this; }

AppCommands::~AppCommands()
{
    if (s_commands == this) s_commands = nullptr;
}

AppCommands *AppCommands::instance() { return s_commands; }

AppCommands *AppCommands::create(QQmlEngine *, QJSEngine *)
{
    if (!s_commands) new AppCommands(QCoreApplication::instance());
    QJSEngine::setObjectOwnership(s_commands, QJSEngine::CppOwnership);
    return s_commands;
}

void AppCommands::anyProgramForTests(bool any) { s_anyProgram = any; }

bool AppCommands::zirahApp(const QString &appId)
{
    static const QRegularExpression form(QStringLiteral("^org\\.zirah\\.[A-Za-z][A-Za-z0-9]{0,40}$"));
    return form.match(appId).hasMatch() && !appId.startsWith(QLatin1String("org.zirah.Site."));
}

bool AppCommands::zirahProgram(pid_t pid)
{
    if (pid <= 1) return false;
    const QByteArray link = "/proc/" + QByteArray::number(pid) + "/exe";
    char target[PATH_MAX];
    const ssize_t n = ::readlink(link.constData(), target, sizeof target - 1);
    if (n <= 0) return false;
    const QByteArray exe(target, n);
    if (!s_anyProgram) {
        // One of Zirah's programs by its name (no "..", not a file that's been replaced)...
        if (!(exe.startsWith("/usr/bin/zirah-") || exe.startsWith("/usr/libexec/zirah-")) || exe.contains("/.") || exe.contains("//")
            || exe.endsWith(" (deleted)") || exe.indexOf('/', exe.startsWith("/usr/bin/") ? 9 : 13) >= 0)
            return false;
    }
    // ... and that very file here: a box's or another namespace's "/usr/bin/zirah-x" is a different file
    struct stat running{}, here{};
    if (::stat(link.constData(), &running) != 0 || ::stat(exe.constData(), &here) != 0) return false;
    return running.st_dev == here.st_dev && running.st_ino == here.st_ino;
}

bool AppCommands::peerIs(int fd, pid_t pid)
{
    struct ucred cred{};
    socklen_t len = sizeof cred;
    if (fd < 0 || ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) return false;
    return cred.pid == pid && cred.uid == ::getuid();
}

QString AppCommands::socketFor(pid_t pid)
{
    if (pid <= 1) return {};
    QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.isEmpty()) run = QStringLiteral("/run/user/%1").arg(::getuid());
    const QString name = QStringLiteral("zirah-commands/%1.sock").arg(pid);
    auto ok = [](const QString &path) {
        struct stat st{};
        return ::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == ::getuid();
    };
    if (const QString path = run + u'/' + name; ok(path)) return path;
    // A sealed app: its runtime folder is zirah-apps/<spec> out here (src/common/seal.h)
    const QDir apps(run + QStringLiteral("/zirah-apps"));
    for (const QString &spec : apps.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
        if (const QString path = apps.filePath(spec) + u'/' + name; ok(path)) return path;
    return {};
}

void AppCommands::setState(const QString &state)
{
    m_state = state;
    if (state != QLatin1String("ready") && state != QLatin1String("asking")) {
        m_menus.clear();
        m_entries.clear();
        m_runnable.clear();
    }
    emit changed();
}

void AppCommands::sample(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    ++m_asked;
    m_sample = true;
    answered(m_asked, f.read(zirah::commands::kMaxMessage));
    m_runnable.clear();
}

void AppCommands::forget()
{
    if (m_sample) return;
    ++m_asked;
    if (m_socket) m_socket->abort();
    m_pid = 0;
    m_appId.clear();
    m_path.clear();
    setState(QString());
}

void AppCommands::load(int pid, const QString &appId)
{
    if (m_sample) return;
    const quint64 asked = ++m_asked;
    if (m_socket) m_socket->abort();
    const bool same = pid_t(pid) == m_pid && appId == m_appId;
    if (!same) {
        m_menus.clear();
        m_entries.clear();
        m_runnable.clear();
    }
    m_pid = pid;
    m_appId = appId;
    m_path.clear();
    if (!zirahApp(appId) || !zirahProgram(pid)) return setState(QStringLiteral("none"));
    m_path = socketFor(pid);
    if (m_path.isEmpty()) return setState(QStringLiteral("none"));
    setState(QStringLiteral("asking"));

    auto *s = new QLocalSocket(this);
    m_socket = s;
    auto give = [this, s, asked] {
        s->deleteLater();
        if (asked == m_asked && m_state == QLatin1String("asking")) setState(QStringLiteral("none"));
    };
    QTimer::singleShot(kWait, s, [s, give] { s->disconnect(); s->abort(); give(); });
    connect(s, &QLocalSocket::disconnected, s, give);
    connect(s, &QLocalSocket::errorOccurred, s, give);
    connect(s, &QLocalSocket::connected, s, [this, s, pid] {
        if (!peerIs(int(s->socketDescriptor()), pid)) { s->abort(); return; }
        s->write("{\"get\":true}\n");
    });
    connect(s, &QLocalSocket::readyRead, s, [this, s, asked] {
        if (s->bytesAvailable() > zirah::commands::kMaxMessage) { s->abort(); return; }
        if (!s->canReadLine()) return;
        const QByteArray line = s->readLine(zirah::commands::kMaxMessage + 1);
        s->disconnect();   // (closing it isn't "no answer")
        s->abort();
        s->deleteLater();
        answered(asked, line);
    });
    s->connectToServer(m_path);
}

void AppCommands::answered(quint64 asked, const QByteArray &line)
{
    if (asked != m_asked) return;
    QSet<QString> runnable;
    const QJsonObject list = zirah::commands::sanitize(QJsonDocument::fromJson(line).toVariant().toMap(), &runnable);
    // (sanitize drops a menu "window" and its entries; ids like the shell's own go too)
    auto shells = [](const QString &id) {
        return id.startsWith(QLatin1String("window.")) || id.startsWith(QLatin1String("shell.")) || id.startsWith(QLatin1String("site."));
    };
    QVariantList entries;
    for (const QVariant &v : list.value(QLatin1String("entries")).toArray().toVariantList()) {
        QVariantMap e = v.toMap();
        if (shells(e.value(QStringLiteral("id")).toString())) { runnable.remove(e.value(QStringLiteral("id")).toString()); continue; }
        if (e.contains(QStringLiteral("submenu"))) {
            QVariantList sub;
            for (const QVariant &sv : e.value(QStringLiteral("submenu")).toList())
                if (const QString id = sv.toMap().value(QStringLiteral("id")).toString(); shells(id)) runnable.remove(id); else sub << sv;
            e.insert(QStringLiteral("submenu"), sub);
        }
        entries << e;
    }
    m_menus = list.value(QLatin1String("menus")).toArray().toVariantList();
    m_entries = entries;
    m_runnable = runnable;
    setState(m_menus.isEmpty() ? QStringLiteral("none") : QStringLiteral("ready"));
}

bool AppCommands::run(const QString &id)
{
    if (m_state != QLatin1String("ready") || !m_runnable.contains(id) || m_path.isEmpty()) return false;
    const pid_t pid = m_pid;
    if (!zirahProgram(pid)) return false;
    auto *s = new QLocalSocket(this);
    const QByteArray request = QJsonDocument(QJsonObject{{QStringLiteral("run"), id}}).toJson(QJsonDocument::Compact) + '\n';
    QTimer::singleShot(1000, s, [s] { s->abort(); });
    connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
    connect(s, &QLocalSocket::errorOccurred, s, &QObject::deleteLater);
    connect(s, &QLocalSocket::connected, s, [s, pid, request] {
        if (!peerIs(int(s->socketDescriptor()), pid)) { s->abort(); return; }
        s->write(request);
    });
    connect(s, &QLocalSocket::readyRead, s, [s] { if (s->canReadLine()) s->abort(); });
    s->connectToServer(m_path);
    return true;
}

void AppCommands::dropAt(const QString &menu, qreal x, bool whole)
{
    m_dropMenu = zirah::commands::validId(menu) ? menu : QString();
    m_dropX = x;
    m_dropWhole = whole;
    emit dropChanged();
}

void AppCommands::clearDrop()
{
    if (m_dropMenu.isEmpty() && m_dropX < 0 && !m_dropWhole) return;
    m_dropMenu.clear();
    m_dropX = -1;
    m_dropWhole = false;
    emit dropChanged();
}
