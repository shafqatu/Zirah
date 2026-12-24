#include "rclone.h"
#include "cloudswire.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>

namespace
{
// One HTTP/1.0 request on its own connection (rclone's rc server answers
// HTTP/1.0 without chunking and closes the connection when done)
class RcRequest : public QObject
{
  public:
    // A request freed before it finished (its Rclone going): the socket goes first,
    // or its "disconnected" would run finish() on members already freed
    ~RcRequest() override
    {
        m_socket.disconnect();
        m_socket.abort();
    }
    RcRequest(const QString &socket, const QString &path, const QJsonObject &params, Rclone::Answer answer, int timeoutMs, QObject *parent)
        : QObject(parent), m_answer(std::move(answer))
    {
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] { finish(QObject::tr("The cloud engine didn’t answer in time.")); });
        m_timer.start(timeoutMs);
        const QByteArray body = QJsonDocument(params).toJson(QJsonDocument::Compact);
        m_request = "POST /" + path.toUtf8() + " HTTP/1.0\r\nHost: rclone\r\nContent-Type: application/json\r\nContent-Length: "
                    + QByteArray::number(body.size()) + "\r\n\r\n" + body;
        connect(&m_socket, &QLocalSocket::connected, this, [this] { m_socket.write(m_request); });
        connect(&m_socket, &QLocalSocket::readyRead, this, [this] { if (m_socket.isOpen()) m_reply += m_socket.readAll(); });
        connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
            if (m_socket.isOpen() && m_socket.bytesAvailable() > 0) m_reply += m_socket.readAll();
            parse();
        });
        connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
            if (e == QLocalSocket::PeerClosedError) return;   // disconnected() follows
            finish(QObject::tr("The cloud engine isn’t running (%1).").arg(m_socket.errorString()));
        });
        m_socket.connectToServer(socket);
    }

  private:
    void parse()
    {
        const int end = m_reply.indexOf("\r\n\r\n");
        if (end < 0) { finish(QObject::tr("The cloud engine gave no answer.")); return; }
        const QList<QByteArray> head = m_reply.left(end).split('\n');
        const int status = head.value(0).split(' ').value(1).toInt();
        const QByteArray body = m_reply.mid(end + 4);
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        if (status != 200) {
            QString why = o.value(QLatin1String("error")).toString();
            if (why.isEmpty()) why = QString::fromUtf8(body.left(300)).trimmed();
            if (why.isEmpty()) why = QStringLiteral("HTTP %1").arg(status);
            finish(why, o);
            return;
        }
        finish(QString(), o);
    }
    void finish(const QString &error, const QJsonObject &out = {})
    {
        if (m_done) return;
        m_done = true;
        m_timer.stop();
        m_socket.abort();
        auto answer = std::move(m_answer);
        deleteLater();
        if (answer) answer(out, error);
    }
    Rclone::Answer m_answer;
    QLocalSocket m_socket;
    QTimer m_timer;
    QByteArray m_request, m_reply;
    bool m_done = false;
};
}

Rclone::Rclone(QObject *parent) : QObject(parent)
{
    m_socket = clouds::runtimeDir() + QStringLiteral("/rc.sock");
    m_proc.setProcessChannelMode(QProcess::ForwardedChannels);   // its log goes to the journal with ours
    connect(&m_proc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        const bool was = m_ready;
        m_ready = false;
        if (m_stopping) { m_stopping = false; emit stopped(QString()); return; }
        m_error = tr("The cloud engine stopped (code %1).").arg(code);
        emit stopped(m_error);
        Q_UNUSED(was)
    });
}

Rclone::~Rclone()
{
    stop();
}

QString Rclone::program()
{
    const QString env = qEnvironmentVariable("ZIRAH_RCLONE");
    return env.isEmpty() ? QStringLiteral("/usr/libexec/zirah/zirah-rclone") : env;
}

bool Rclone::present()
{
    return QFileInfo(program()).isExecutable();
}

QString Rclone::version()
{
    if (!present()) return QString();
    QProcess p;
    p.start(program(), {QStringLiteral("version")});
    if (!p.waitForFinished(5000)) { p.kill(); p.waitForFinished(1000); return QString(); }
    const QString first = QString::fromUtf8(p.readAllStandardOutput()).section(u'\n', 0, 0).trimmed();
    return first.startsWith(QLatin1String("rclone v")) ? first.mid(8) : first;
}

QString Rclone::configPath()
{
    return clouds::configDir() + QStringLiteral("/rclone.conf");
}

bool Rclone::makeEncryptedConfig(const QByteArray &key, QString *error)
{
    QDir().mkpath(clouds::configDir());
    QFile::setPermissions(clouds::configDir(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QString path = configPath();
    {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (error) *error = f.errorString();
            return false;
        }
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program(), {QStringLiteral("config"), QStringLiteral("encryption"), QStringLiteral("set"),
                        QStringLiteral("--config"), path, QStringLiteral("--ask-password=true")});
    if (!p.waitForStarted(5000)) {
        if (error) *error = tr("The cloud engine didn’t start: %1").arg(p.errorString());
        return false;
    }
    // The new password, then again to confirm (rclone reads both lines
    // through one buffered reader when its output isn't a terminal)
    p.write(key + "\n" + key + "\n");
    p.closeWriteChannel();
    if (!p.waitForFinished(30000) || p.exitCode() != 0) {
        const QString out = QString::fromUtf8(p.readAll()).trimmed();
        p.kill();
        if (error) *error = tr("The cloud engine couldn’t make its settings file: %1").arg(out.right(300));
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || !f.readAll().contains("RCLONE_ENCRYPT_V0")) {
        if (error) *error = tr("The cloud engine left its settings file unencrypted.");
        QFile::remove(path);
        return false;
    }
    return true;
}

void Rclone::start(const QByteArray &key)
{
    if (m_proc.state() != QProcess::NotRunning) return;
    m_error.clear();
    m_ready = false;
    const QString run = clouds::runtimeDir();
    QDir().mkpath(run);
    QFile::setPermissions(run, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile::remove(m_socket);
    QDir().mkpath(clouds::cacheDir());
    QStringList args{
        QStringLiteral("rcd"),
        QStringLiteral("--rc-addr"), QStringLiteral("unix://") + m_socket,
        QStringLiteral("--rc-no-auth"),             // the socket's folder is the person's alone
        QStringLiteral("--rc-server-read-timeout"), QStringLiteral("1h"),
        QStringLiteral("--rc-server-write-timeout"), QStringLiteral("1h"),
        QStringLiteral("--config"), configPath(),
        QStringLiteral("--ask-password=true"),
        QStringLiteral("--cache-dir"), clouds::cacheDir(),
        QStringLiteral("--log-level"), QStringLiteral("NOTICE"),
        QStringLiteral("--stats"), QStringLiteral("0"),
        QStringLiteral("--suffix-keep-extension"),
        // Changed files are written over the old copy, not uploaded beside it and
        // renamed: so a kept file edited through ~/Clouds is written to its local
        // copy (the union's first branch), and bisync takes it up
        QStringLiteral("--inplace"),
        // A service that's away is noticed quickly (the VFS retries uploads itself)
        QStringLiteral("--contimeout"), QStringLiteral("10s"),
        QStringLiteral("--low-level-retries"), QStringLiteral("3"),
        QStringLiteral("--use-mmap"),
        QStringLiteral("--user-agent"), QStringLiteral("Zirah Files"),
    };
    // Its temporary files in its own cache folder (its walls allow nothing else)
    const QString tmp = clouds::cacheDir() + QStringLiteral("/tmp");
    QDir().mkpath(tmp);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("TMPDIR"), tmp);
    for (const QString &k : env.keys())
        if (k.startsWith(QLatin1String("RCLONE_"))) env.remove(k);   // only Zirah's own settings
    m_proc.setProcessEnvironment(env);
    m_proc.setProgram(program());
    m_proc.setArguments(args);
    m_proc.setInputChannelMode(QProcess::ManagedInputChannel);
    m_proc.start();
    if (!m_proc.waitForStarted(5000)) {
        m_error = tr("The cloud engine didn’t start: %1").arg(m_proc.errorString());
        emit stopped(m_error);
        return;
    }
    // The settings' key, once (an empty file isn't encrypted and reads nothing)
    m_proc.write(key + "\n");
    m_proc.closeWriteChannel();
    m_tries = 0;
    QTimer::singleShot(200, this, &Rclone::checkReady);
}

void Rclone::checkReady()
{
    if (m_proc.state() != QProcess::Running) return;
    call(QStringLiteral("rc/noop"), {}, [this](const QJsonObject &, const QString &error) {
        if (error.isEmpty()) {
            m_ready = true;
            emit ready();
            return;
        }
        if (++m_tries > 100) {
            m_error = tr("The cloud engine started but doesn’t answer.");
            stop();
            emit stopped(m_error);
            return;
        }
        QTimer::singleShot(150, this, &Rclone::checkReady);
    }, 3000);
}

void Rclone::stop()
{
    if (m_proc.state() == QProcess::NotRunning) return;
    m_stopping = true;
    m_ready = false;
    // rclone unmounts its drives on SIGTERM
    m_proc.terminate();
    if (!m_proc.waitForFinished(15000)) {
        m_proc.kill();
        m_proc.waitForFinished(3000);
    }
}

void Rclone::call(const QString &path, const QJsonObject &params, Answer answer, int timeoutMs)
{
    new RcRequest(m_socket, path, params, std::move(answer), timeoutMs, this);
}

QJsonObject Rclone::callNow(const QString &path, const QJsonObject &params, QString *error, int timeoutMs)
{
    QEventLoop loop;
    QJsonObject out;
    QString why;
    bool done = false;
    call(path, params, [&](const QJsonObject &o, const QString &e) { out = o; why = e; done = true; loop.quit(); }, timeoutMs);
    if (!done) loop.exec();
    if (error) *error = why;
    return out;
}
