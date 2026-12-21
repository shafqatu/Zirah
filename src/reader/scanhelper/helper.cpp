// SPDX-License-Identifier: GPL-3.0-or-later
#include "helper.h"
#include "scanargs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSocketNotifier>

#include <algorithm>
#include <cerrno>
#include <memory>
#include <unistd.h>

namespace {

constexpr qsizetype kLineBytes = 1 << 20;            // one command
constexpr int kRuns = 4;                             // scanimages at once
constexpr qsizetype kOutChunk = 64 * 1024;           // per "out"/"err" event
constexpr int kUsbFirst = 60000, kUsbLast = 60009;   // where ipp-usb serves scanners plugged in by USB
const QString kScanimage = QStringLiteral("/usr/bin/scanimage");

const QFileDevice::Permissions kPrivate = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;

}   // namespace

Helper::Helper(const QHostAddress &testAddress, QObject *parent) : QObject(parent), m_testAddress(testAddress)
{
    m_recheck.setSingleShot(true);
    connect(&m_recheck, &QTimer::timeout, this, &Helper::recheckNetwork);
    connect(&m_door, &PhoneDoor::joined, this, [this](const QString &agent) { send({{"event", "phone-joined"}, {"agent", agent}}); });
    connect(&m_door, &PhoneDoor::page, this, [this](int n, const QString &file, int again) {
        QJsonObject e{{"event", "phone-page"}, {"n", n}, {"file", file}};
        if (again > 0) e.insert(QStringLiteral("again"), again);
        send(e);
    });
    connect(&m_door, &PhoneDoor::expiresChanged, this, [this](qint64 expires) { send({{"event", "phone-time"}, {"expires", expires}}); });
    connect(&m_door, &PhoneDoor::closed, this, [this](const QString &why) {
        m_recheck.stop();
        if (!why.isEmpty()) send({{"event", "phone"}, {"state", "closed"}, {"why", why}});
    });
}

Helper::~Helper() = default;

void Helper::start()
{
    m_stdin = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(m_stdin, &QSocketNotifier::activated, this, &Helper::readStdin);
    send({{"event", "hello"}, {"version", 1}});
}

// ---- talking to Zirah Reader --------------------------------------------------

void Helper::readStdin()
{
    char buf[65536];
    const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return;
    if (n <= 0) return quit();   // Zirah Reader quit
    m_in.append(buf, n);
    for (;;) {
        const qsizetype nl = m_in.indexOf('\n');
        if (nl < 0) {
            if (m_in.size() > kLineBytes) {
                m_in.clear();
                m_skipLine = true;
                send({{"event", "error"}, {"message", "A command was too long."}});
            }
            return;
        }
        const QByteArray line = m_in.left(nl);
        m_in.remove(0, nl + 1);
        if (std::exchange(m_skipLine, false) || line.trimmed().isEmpty()) continue;
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) {
            send({{"event", "error"}, {"message", "That isn’t a command."}});
            continue;
        }
        command(doc.object());
    }
}

void Helper::command(const QJsonObject &c)
{
    const QString cmd = c.value(QLatin1String("cmd")).toString();
    if (cmd == QLatin1String("run")) run(c);
    else if (cmd == QLatin1String("kill")) kill(c.value(QLatin1String("id")).toInt(-1));
    else if (cmd == QLatin1String("probe-usb")) probeUsb();
    else if (cmd == QLatin1String("phone-start")) phoneStart();
    else if (cmd == QLatin1String("phone-stop")) phoneStop(QStringLiteral("stopped"));
    else if (cmd == QLatin1String("phone-again")) {
        if (m_door.isOpen()) m_door.askAgain(c.value(QLatin1String("page")).toInt(), c.value(QLatin1String("label")).toString());
    } else {
        send({{"event", "error"}, {"message", QStringLiteral("There’s no command “%1”.").arg(cmd.left(40))}});
    }
}

void Helper::send(const QJsonObject &event)
{
    const QByteArray line = QJsonDocument(event).toJson(QJsonDocument::Compact) + '\n';
    const char *p = line.constData();
    qsizetype left = line.size();
    while (left > 0) {
        const ssize_t n = ::write(STDOUT_FILENO, p, size_t(left));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {   // Zirah Reader is gone
            if (m_stdin && m_stdin->isEnabled()) QMetaObject::invokeMethod(this, &Helper::quit, Qt::QueuedConnection);
            return;
        }
        p += n;
        left -= n;
    }
}

void Helper::quit()
{
    if (!m_stdin || !m_stdin->isEnabled()) return;
    m_stdin->setEnabled(false);
    ++m_phoneAsk;
    m_recheck.stop();
    {
        const QSignalBlocker quiet(&m_door);
        m_door.close(QString());
    }
    for (QProcess *p : std::as_const(m_runs)) {
        p->disconnect(this);
        p->kill();
        p->waitForFinished(2000);
    }
    // Nothing a phone sent is left behind
    if (const QString dir = runDir(); !dir.isEmpty()) QDir(dir + QStringLiteral("/phone")).removeRecursively();
    QCoreApplication::quit();
}

// ---- run, kill ------------------------------------------------------------

// Zirah Reader's folder in $XDG_RUNTIME_DIR, the only place scanimage may write
// (and the AppArmor profile's only writable place)
QString Helper::runDir()
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty() || !QDir::isAbsolutePath(runtime)) return {};
    const QString dir = QDir::cleanPath(runtime) + QStringLiteral("/zirah-reader");
    if (!QDir().mkpath(dir)) return {};
    QFile::setPermissions(dir, kPrivate);
    return dir;
}

void Helper::run(const QJsonObject &c)
{
    const int id = c.value(QLatin1String("id")).toInt(-1);
    // Exit codes: -1 killed or crashed, -2 couldn't start, -3 refused
    const auto refuse = [this, id](const QString &why) { send({{"event", "exit"}, {"id", id}, {"code", -3}, {"error", why}}); };
    if (id < 0) return refuse(QStringLiteral("A run needs an id."));
    if (m_runs.contains(id)) return refuse(QStringLiteral("Something with that id is still running."));
    QStringList argv;
    for (const QJsonValue &v : c.value(QLatin1String("argv")).toArray()) {
        if (!v.isString()) return refuse(QStringLiteral("Every argument must be text."));
        argv << v.toString();
    }
    const QString dir = runDir();
    if (dir.isEmpty()) return refuse(QStringLiteral("There’s no folder to scan into (XDG_RUNTIME_DIR)."));
    QString why = scanargs::check(argv, dir);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (why.isEmpty()) why = scanargs::checkEnv(c.value(QLatin1String("env")).toObject(), dir, &env);
    if (!why.isEmpty()) return refuse(why);
    if (m_runs.size() >= kRuns) return refuse(QStringLiteral("Too many scans at once."));

    auto *p = new QProcess(this);
    m_runs.insert(id, p);
    p->setProgram(kScanimage);
    p->setArguments(argv.mid(1));
    p->setWorkingDirectory(dir);
    p->setProcessEnvironment(env);
    p->setStandardInputFile(QProcess::nullDevice());
    const auto forward = [this, id](const char *event, const QByteArray &data) {
        for (qsizetype at = 0; at < data.size(); at += kOutChunk)
            send({{"event", event}, {"id", id}, {"data", QString::fromLatin1(data.mid(at, kOutChunk).toBase64())}});
    };
    connect(p, &QProcess::readyReadStandardOutput, this, [p, forward] { forward("out", p->readAllStandardOutput()); });
    connect(p, &QProcess::readyReadStandardError, this, [p, forward] { forward("err", p->readAllStandardError()); });
    connect(p, &QProcess::finished, this, [this, id, p, forward](int code, QProcess::ExitStatus status) {
        forward("out", p->readAllStandardOutput());
        forward("err", p->readAllStandardError());
        m_runs.remove(id);
        p->deleteLater();
        send({{"event", "exit"}, {"id", id}, {"code", status == QProcess::NormalExit ? code : -1}});
    });
    connect(p, &QProcess::errorOccurred, this, [this, id, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_runs.remove(id);
        p->deleteLater();
        send({{"event", "exit"}, {"id", id}, {"code", -2}, {"error", "Scanning needs SANE’s scanimage, which isn’t installed."}});
    });
    p->start();
}

void Helper::kill(int id)
{
    if (QProcess *p = m_runs.value(id)) p->kill();
}

// ---- probe-usb -------------------------------------------------------------

// Scanners plugged in by USB: ipp-usb serves each on a port of its own on this
// computer, but can't announce them, so each port is asked for its eSCL
// capabilities (as Control Panel's Scanners page does, src/controlpanel/scanning.cpp)
void Helper::probeUsb()
{
    if (!m_net) {
        m_net = new QNetworkAccessManager(this);
        m_net->setProxy(QNetworkProxy::NoProxy);   // these are on this computer
    }
    auto found = std::make_shared<QList<QPair<int, QString>>>();
    auto left = std::make_shared<int>(kUsbLast - kUsbFirst + 1);
    for (int port = kUsbFirst; port <= kUsbLast; ++port) {
        QNetworkRequest request(QUrl(QStringLiteral("http://localhost:%1/eSCL/ScannerCapabilities").arg(port)));
        request.setTransferTimeout(2500);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        QNetworkReply *reply = m_net->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, port, found, left] {
            reply->deleteLater();
            if (reply->error() == QNetworkReply::NoError) {
                static const QRegularExpression model(QStringLiteral("<(?:[A-Za-z]+:)?MakeAndModel>\\s*([^<]+?)\\s*<"));
                const QRegularExpressionMatch m = model.match(QString::fromUtf8(reply->read(1 << 20)));
                found->append(qMakePair(port, m.hasMatch() ? m.captured(1).left(120) : QStringLiteral("Scanner")));
            }
            if (--*left > 0) return;
            std::sort(found->begin(), found->end());
            QJsonArray scanners;
            for (const auto &[p, name] : std::as_const(*found)) scanners.append(QJsonObject{{"port", p}, {"model", name}});
            send({{"event", "usb"}, {"scanners", scanners}});
        });
    }
}

// ---- phone-* ---------------------------------------------------------------

QString Helper::phoneDir()
{
    const QString base = runDir();
    if (base.isEmpty()) return {};
    const QString dir = base + QStringLiteral("/phone");
    if (!QDir().mkpath(dir)) return {};
    QFile::setPermissions(dir, kPrivate);
    return dir;
}

void Helper::phoneStart()
{
    // A new code each time: an open door closes (quietly, it's being replaced)
    const quint64 ask = ++m_phoneAsk;
    m_recheck.stop();
    if (m_door.isOpen()) {
        const QSignalBlocker quiet(&m_door);
        m_door.close(QString());
    }
    if (!m_testAddress.isNull()) {
        NetworkInfo net;
        net.id = QStringLiteral("test");
        net.name = QStringLiteral("Test");
        net.trusted = true;
        net.address = m_testAddress;
        return phoneOpen(net);
    }
    trustednet::ask(this, [this, ask](const NetworkInfo &net) {
        if (ask == m_phoneAsk) phoneOpen(net);
    });
}

void Helper::phoneOpen(const NetworkInfo &net)
{
    const auto error = [this](const QString &message) { send({{"event", "phone"}, {"state", "error"}, {"message", message}}); };
    if (!net.error.isEmpty()) return error(net.error);
    if (net.id.isEmpty() || net.id == QLatin1String("none")) return error(QStringLiteral("This computer isn’t on a network."));
    // Only on networks the person trusts: elsewhere, anything on the network
    // could knock (the security service keeps the firewall shut there too)
    if (!net.trusted) return send({{"event", "phone"}, {"state", "untrusted"}, {"network", net.name}});
    if (net.address.isNull()) return error(QStringLiteral("This computer has no address on %1.").arg(net.name));
    const QString dir = phoneDir();
    if (dir.isEmpty()) return error(QStringLiteral("There’s no folder for the pages (XDG_RUNTIME_DIR)."));
    // Pages from an earlier code that Zirah Reader never took
    QDir d(dir);
    for (const QString &f : d.entryList({QStringLiteral("page-*.locked"), QStringLiteral(".in-*.part")}, QDir::Files | QDir::Hidden)) d.remove(f);
    const QString why = m_door.open(net.address, dir, trustednet::computerName());
    if (!why.isEmpty()) return error(why);
    m_networkId = net.id;
    m_networkName = net.name;
    if (m_testAddress.isNull()) m_recheck.start(5000);
    send({{"event", "phone"}, {"state", "open"}, {"url", m_door.url()}, {"network", net.name}, {"expires", m_door.expires()}});
}

void Helper::phoneStop(const QString &why)
{
    ++m_phoneAsk;   // an answer on its way is for nothing now
    m_recheck.stop();
    if (m_door.isOpen()) m_door.close(why);   // says so itself
    else send({{"event", "phone"}, {"state", "closed"}, {"why", why}});
}

// While open: still on the same network, and still one the person trusts?
// (Moving to another network closes the door; the computer's address there
// is another one anyway.)
void Helper::recheckNetwork()
{
    const quint64 ask = m_phoneAsk;
    trustednet::ask(this, [this, ask](const NetworkInfo &net) {
        if (ask != m_phoneAsk || !m_door.isOpen()) return;
        if (!net.error.isEmpty() || (net.id == m_networkId && net.trusted)) {
            m_recheck.start(5000);   // fine (or the service is busy): look again soon
            return;
        }
        m_door.close(QStringLiteral("network"));
        if (!net.trusted && !net.id.isEmpty() && net.id != QLatin1String("none"))
            send({{"event", "phone"}, {"state", "untrusted"}, {"network", net.name}});
    });
}
