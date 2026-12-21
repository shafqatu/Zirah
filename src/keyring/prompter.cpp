#include "prompter.h"
#include "testhooks.h"

#include "secure.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QSocketNotifier>

#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace keyring
{
namespace
{
constexpr int kMaxMessage = 64 * 1024;

QString promptProgram()
{
    // Tests answer prompts with a stand-in program.
    if (keyringTestMode() && qEnvironmentVariableIsSet("ZIRAH_KEYRING_PROMPTER"))
        return qEnvironmentVariable("ZIRAH_KEYRING_PROMPTER");
    return QStringLiteral(ZIRAH_KEYRING_PROMPT);
}
}

Prompter::Prompter(QObject *parent) : QObject(parent)
{
    // Nobody stares at a prompt for three minutes: close it and say no.
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(180 * 1000);
    connect(&m_timeout, &QTimer::timeout, this, [this] { finish(false); });
}

Prompter::~Prompter()
{
    if (m_process) {
        m_process->kill();
        m_process->waitForFinished(1000);
    }
    if (m_fd >= 0) ::close(m_fd);
}

QProcessEnvironment Prompter::environment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char *name : {"LISTEN_FDS", "LISTEN_PID", "LISTEN_FDNAMES", "NOTIFY_SOCKET", "INVOCATION_ID"})
        env.remove(QString::fromLatin1(name));
    // The daemon may have started before the desktop. The session tells the
    // user's service manager where the display is (wayfire.ini imports
    // WAYLAND_DISPLAY), so ask it at the time of each prompt.
    QDBusMessage m = QDBusMessage::createMethodCall("org.freedesktop.systemd1", "/org/freedesktop/systemd1",
                                                    "org.freedesktop.DBus.Properties", "Get");
    m.setArguments({QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("Environment")});
    const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 1500);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        const QStringList vars = qdbus_cast<QDBusVariant>(reply.arguments().constFirst()).variant().toStringList();
        static const QStringList wanted{"WAYLAND_DISPLAY", "XDG_CURRENT_DESKTOP", "XDG_SESSION_TYPE", "XCURSOR_THEME",
                                        "XCURSOR_SIZE", "LANG", "LANGUAGE", "QT_QPA_PLATFORM"};
        for (const QString &v : vars) {
            const QString name = v.section('=', 0, 0);
            if (wanted.contains(name) || name.startsWith("LC_")) env.insert(name, v.section('=', 1));
        }
    }
    if (!env.contains("WAYLAND_DISPLAY") && !env.contains("QT_QPA_PLATFORM")) {
        const QDir run(env.value("XDG_RUNTIME_DIR", QStringLiteral("/run/user/%1").arg(::getuid())));
        for (const QFileInfo &f : run.entryInfoList({"wayland-*"}, QDir::System))
            if (!f.fileName().endsWith(".lock")) { env.insert("WAYLAND_DISPLAY", f.fileName()); break; }
    }
    if (env.contains("WAYLAND_DISPLAY") && !env.contains("QT_QPA_PLATFORM")) env.insert("QT_QPA_PLATFORM", "wayland");
    // The prompt draws on the CPU and doesn't compile JavaScript to machine
    // code, so it works under MemoryDenyWriteExecute and loads no GPU driver.
    env.insert("QT_QUICK_BACKEND", "software");
    env.insert("QV4_FORCE_INTERPRETER", "1");
    return env;
}

bool Prompter::available()
{
    const QProcessEnvironment env = environment();
    return env.contains("WAYLAND_DISPLAY") || env.value("QT_QPA_PLATFORM") == "offscreen"
           || (keyringTestMode() && qEnvironmentVariableIsSet("ZIRAH_KEYRING_PROMPTER"));
}

int Prompter::ask(const QJsonObject &card, const QString &owner, Handler handler, Finished finished, Shown shown)
{
    Request r;
    r.id = m_next++;
    r.card = card;
    r.owner = owner;
    r.handler = std::move(handler);
    r.finished = std::move(finished);
    r.shown = std::move(shown);
    m_queue.append(std::move(r));
    QMetaObject::invokeMethod(this, &Prompter::startNext, Qt::QueuedConnection);
    return m_next - 1;
}

void Prompter::notify(int id, const QJsonObject &message)
{
    if (m_current && m_current->id == id) send(message);
}

void Prompter::complete(int id)
{
    if (m_current && m_current->id == id) finish(true);
}

void Prompter::cancel(int id)
{
    if (m_current && m_current->id == id) {
        finish(false);
        return;
    }
    for (qsizetype i = 0; i < m_queue.size(); ++i) {
        if (m_queue.at(i).id != id) continue;
        Request r = m_queue.takeAt(i);
        if (r.finished) r.finished(false);
        return;
    }
}

void Prompter::cancelOwner(const QString &owner)
{
    QList<int> ids;
    if (m_current && m_current->owner == owner) ids.append(m_current->id);
    for (const Request &r : std::as_const(m_queue))
        if (r.owner == owner) ids.append(r.id);
    for (int id : ids) cancel(id);
}

void Prompter::startNext()
{
    if (m_current || m_queue.isEmpty()) return;
    m_current = m_queue.takeFirst();
    const QProcessEnvironment env = environment();
    if (!env.contains("WAYLAND_DISPLAY") && env.value("QT_QPA_PLATFORM") != "offscreen" && promptProgram() == ZIRAH_KEYRING_PROMPT) {
        qWarning("zirah-keyring: no desktop to show the prompt on");
        finish(false);
        return;
    }
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, fds) != 0) {
        finish(false);
        return;
    }
    m_fd = fds[0];
    const int childFd = fds[1];
    m_process = new QProcess(this);
    m_process->setProcessEnvironment(env);
    m_process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_process->setStandardInputFile(QProcess::nullDevice());
    m_process->setStandardOutputFile(QProcess::nullDevice());
    m_process->setChildProcessModifier([childFd] {
        // Our end of the pair becomes fd 3 in the prompt (dup2 clears close-on-exec).
        if (childFd == 3) ::fcntl(3, F_SETFD, 0);
        else ::dup2(childFd, 3);
    });
    connect(m_process, &QProcess::finished, this, [this] { finish(false); });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            qWarning("zirah-keyring: the prompt didn't start: %s", qPrintable(m_process->errorString()));
            finish(false);
        }
    });
    m_process->start(promptProgram(), {"--fd", "3"});
    ::close(childFd);
    if (!m_current) return;   // it failed to start and finished already
    m_notifier = new QSocketNotifier(qintptr(m_fd), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &Prompter::onReadable);
    QJsonObject show = m_current->card;
    show.insert("type", "show");
    send(show);
    m_timeout.start();
    if (m_current->shown) m_current->shown(m_current->id);
}

void Prompter::send(const QJsonObject &message)
{
    if (m_fd < 0) return;
    const QByteArray data = QJsonDocument(message).toJson(QJsonDocument::Compact);
    while (::send(m_fd, data.constData(), size_t(data.size()), MSG_NOSIGNAL) < 0 && errno == EINTR) {}
}

void Prompter::onReadable()
{
    QByteArray buf(kMaxMessage, Qt::Uninitialized);
    ssize_t n;
    do n = ::recv(m_fd, buf.data(), size_t(buf.size()), 0); while (n < 0 && errno == EINTR);
    if (n <= 0) {
        if (n < 0 && errno == EAGAIN) return;
        finish(false);   // the prompt went away
        return;
    }
    buf.truncate(n);
    QJsonObject answer = QJsonDocument::fromJson(buf).object();
    wipe(buf);
    if (!m_current || answer.value("type").toString() != "answer") return;
    if (answer.value("action").toString() == "cancel") {
        finish(false);
        return;
    }
    m_timeout.start();
    const QJsonObject next = m_current->handler ? m_current->handler(answer) : QJsonObject{{"done", true}};
    answer = QJsonObject();
    if (!m_current) return;   // the handler cancelled it
    if (next.value("done").toBool()) {
        finish(true);
    } else if (next.contains("show")) {
        QJsonObject show = next.value("show").toObject();
        show.insert("type", "show");
        send(show);
    } else {
        send({{"type", "result"}, {"error", next.value("error").toString()}});
    }
}

void Prompter::finish(bool answered)
{
    if (!m_current) return;
    Request r = std::move(*m_current);
    m_current.reset();
    m_timeout.stop();
    send({{"type", "result"}, {"done", true}});
    if (m_notifier) {
        m_notifier->setEnabled(false);
        m_notifier->deleteLater();
        m_notifier = nullptr;
    }
    if (m_fd >= 0) ::close(m_fd);
    m_fd = -1;
    if (m_process && m_process->state() == QProcess::NotRunning) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (m_process) {
        QProcess *p = m_process;
        m_process = nullptr;
        p->disconnect(this);
        // The prompt closes itself on "done"; make sure it does.
        QTimer::singleShot(3000, p, [p] { p->kill(); });
        connect(p, &QProcess::finished, p, &QObject::deleteLater);
        if (p->state() == QProcess::NotRunning) p->deleteLater();
    }
    if (r.finished) r.finished(answered);
    QMetaObject::invokeMethod(this, &Prompter::startNext, Qt::QueuedConnection);
}
}
