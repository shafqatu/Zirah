#include "helperlink.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QStandardPaths>

#include <utility>

namespace {
QString g_program;
QStringList g_arguments;
constexpr qsizetype kLineBytes = 8 << 20;   // one event ("out" carries 64 KB as base64)
}   // namespace

HelperLink *HelperLink::shared()
{
    static HelperLink *link = new HelperLink(QCoreApplication::instance());
    return link;
}

void HelperLink::setProgram(const QString &program, const QStringList &arguments)
{
    g_program = program;
    g_arguments = arguments;
}

HelperLink::HelperLink(QObject *parent) : QObject(parent) {}

HelperLink::~HelperLink()
{
    if (m_sock) {
        // The connection closing tells it to close the door and go
        m_sock->disconnect(this);
        m_sock->disconnectFromServer();
        return;
    }
    if (!m_proc) return;
    m_proc->disconnect(this);
    if (m_proc->state() == QProcess::NotRunning) return;
    // Its stdin closing tells it to close the door and go. (AppArmor doesn't
    // let Zirah Reader signal it, so QProcess's kill-and-wait at destruction
    // would only wait: if it hasn't gone by then, it's left to go by itself.)
    m_proc->closeWriteChannel();
    if (!m_proc->waitForFinished(2000)) m_proc->setParent(nullptr);
}

// Sealed (src/seal), Zirah Reader can't start a program that may use the network
// or the system bus: the helper runs as a service of the session instead, one
// per connection on its socket (zirah-reader-scan.socket), which the walls show.
bool HelperLink::ensureService()
{
    if (m_sock && m_sock->state() == QLocalSocket::ConnectedState) return true;
    if (m_sock) m_sock->deleteLater();
    auto *s = new QLocalSocket(this);
    m_sock = s;
    m_buf.clear();
    connect(s, &QLocalSocket::readyRead, this, &HelperLink::readEvents);
    connect(s, &QLocalSocket::disconnected, this, [this, s] {
        if (s != m_sock) return;
        readEvents();
        gone(tr("Zirah Reader’s scan helper stopped."));
    });
    s->connectToServer(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-reader-scan/socket"));
    if (s->waitForConnected(5000)) return true;
    const QString why = tr("Zirah Reader’s scan helper couldn’t start: %1").arg(s->errorString());
    s->disconnect(this);
    s->deleteLater();
    m_sock = nullptr;
    gone(why);
    return false;
}

bool HelperLink::ensure()
{
    if (g_program.isEmpty() && qEnvironmentVariableIsSet("ZIRAH_SEALED")) return ensureService();
    if (m_proc && m_proc->state() != QProcess::NotRunning) return true;
    if (m_proc) m_proc->deleteLater();
    QString program = g_program;
    if (program.isEmpty()) {
        // Next to zirah-reader in a build folder; installed, both are in /usr/bin
        const QString near = QCoreApplication::applicationDirPath() + QStringLiteral("/zirah-reader-scanhelper");
        program = QFileInfo(near).isExecutable() ? near : QStringLiteral("/usr/bin/zirah-reader-scanhelper");
    }
    auto *p = new QProcess(this);
    m_proc = p;
    m_buf.clear();
    p->setProgram(program);
    p->setArguments(g_arguments);
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);   // its warnings go where Zirah Reader's go
    connect(p, &QProcess::readyReadStandardOutput, this, &HelperLink::readEvents);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        if (p != m_proc) return;
        readEvents();
        gone(status == QProcess::NormalExit ? tr("Zirah Reader’s scan helper stopped (%1).").arg(code) : tr("Zirah Reader’s scan helper crashed."));
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (p == m_proc && e == QProcess::FailedToStart) gone(tr("Zirah Reader’s scan helper couldn’t start: %1").arg(p->errorString()));
    });
    p->start();
    return p->waitForStarted(5000);
}

void HelperLink::send(const QJsonObject &command)
{
    const QByteArray line = QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n';
    if (m_sock && m_sock->state() == QLocalSocket::ConnectedState) m_sock->write(line);
    else if (m_proc && m_proc->state() == QProcess::Running) m_proc->write(line);
}

int HelperLink::run(const QStringList &argv, const QVariantMap &env)
{
    const int id = m_nextId++;
    if (!ensure()) {
        QMetaObject::invokeMethod(this, [this, id] { emit finished(id, -2, tr("Zirah Reader’s scan helper couldn’t start.")); }, Qt::QueuedConnection);
        return id;
    }
    m_running.insert(id);
    send({{"cmd", "run"}, {"id", id}, {"argv", QJsonArray::fromStringList(argv)}, {"env", QJsonObject::fromVariantMap(env)}});
    return id;
}

void HelperLink::kill(int id)
{
    if (m_running.contains(id)) send({{"cmd", "kill"}, {"id", id}});
}

void HelperLink::probeUsb()
{
    if (ensure()) send({{"cmd", "probe-usb"}});
}

void HelperLink::phoneStart()
{
    if (!ensure()) return;   // gone() has said why
    m_phone = true;
    send({{"cmd", "phone-start"}});
}

void HelperLink::phoneStop()
{
    send({{"cmd", "phone-stop"}});   // nothing to stop if it isn't running
}

void HelperLink::phoneAgain(int page, const QString &label)
{
    QJsonObject c{{"cmd", "phone-again"}, {"page", page}};
    if (!label.isEmpty()) c.insert(QStringLiteral("label"), label);
    send(c);
}

void HelperLink::readEvents()
{
    if (m_sock) m_buf += m_sock->readAll();
    else if (m_proc) m_buf += m_proc->readAllStandardOutput();
    else return;
    for (;;) {
        const qsizetype nl = m_buf.indexOf('\n');
        if (nl < 0) {
            if (m_buf.size() > kLineBytes) m_buf.clear();   // not something the helper sends
            return;
        }
        const QJsonObject e = QJsonDocument::fromJson(m_buf.left(nl)).object();
        m_buf.remove(0, nl + 1);
        if (!e.isEmpty()) event(e);
    }
}

void HelperLink::event(const QJsonObject &e)
{
    const QString ev = e.value(QLatin1String("event")).toString();
    const int id = e.value(QLatin1String("id")).toInt();
    if (ev == QLatin1String("out") || ev == QLatin1String("err")) {
        const QByteArray data = QByteArray::fromBase64(e.value(QLatin1String("data")).toString().toLatin1());
        if (ev == QLatin1String("out")) emit output(id, data);
        else emit errorOutput(id, data);
    } else if (ev == QLatin1String("exit")) {
        m_running.remove(id);
        emit finished(id, e.value(QLatin1String("code")).toInt(), e.value(QLatin1String("error")).toString());
    } else if (ev == QLatin1String("usb")) {
        emit usbScanners(e.value(QLatin1String("scanners")).toArray().toVariantList());
    } else if (ev == QLatin1String("phone")) {
        const QString state = e.value(QLatin1String("state")).toString();
        if (state != QLatin1String("open")) m_phone = false;
        QVariantMap info = e.toVariantMap();
        info.remove(QStringLiteral("event"));
        info.remove(QStringLiteral("state"));
        emit phoneState(state, info);
    } else if (ev == QLatin1String("phone-joined")) {
        emit phoneJoined(e.value(QLatin1String("agent")).toString());
    } else if (ev == QLatin1String("phone-page")) {
        emit phonePage(e.value(QLatin1String("n")).toInt(), e.value(QLatin1String("file")).toString(), e.value(QLatin1String("again")).toInt());
    } else if (ev == QLatin1String("phone-time")) {
        emit phoneTime(e.value(QLatin1String("expires")).toInteger());
    } else if (ev == QLatin1String("error")) {
        qWarning("zirah-reader-scanhelper: %s", qPrintable(e.value(QLatin1String("message")).toString()));
    }
}

void HelperLink::gone(const QString &why)
{
    // Whatever was running ends with it
    const QSet<int> running = std::exchange(m_running, {});
    for (int id : running) emit finished(id, -1, why);
    if (std::exchange(m_phone, false)) emit phoneState(QStringLiteral("error"), {{QStringLiteral("message"), why}});
    if (m_proc) {
        m_proc->deleteLater();
        m_proc = nullptr;
    }
    if (m_sock) {
        m_sock->disconnect(this);
        m_sock->deleteLater();
        m_sock = nullptr;
    }
    emit helperFailed(why);
}
