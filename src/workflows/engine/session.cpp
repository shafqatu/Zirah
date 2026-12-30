// The runner's Session (session.h). Everything here either asks a part of
// Zirah that checks for itself (the agent, the shell, Downloads, Mail's
// portal, the AI service), or starts one of Zirah's own programs that asks
// the person (Nearby Share, Downloads' card) — never anything a workflow
// could point somewhere else.
#include "session.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QThread>
#include <QTimer>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

// org.freedesktop.systemd1.Manager.StartTransientUnit(ssa(sv)a(sa(sv))), as
// src/open/launch.cpp: a property is (sv), ExecStart's value a(sasb)
struct WfUnitProperty
{
    QString name;
    QDBusVariant value;
};
struct WfExecCommand
{
    QString path;
    QStringList argv;
    bool ignoreFailure = false;
};
struct WfAuxUnit
{
    QString name;
    QList<WfUnitProperty> properties;
};
Q_DECLARE_METATYPE(WfUnitProperty)
Q_DECLARE_METATYPE(WfExecCommand)
Q_DECLARE_METATYPE(WfAuxUnit)

QDBusArgument &operator<<(QDBusArgument &a, const WfUnitProperty &p) { a.beginStructure(); a << p.name << p.value; a.endStructure(); return a; }
const QDBusArgument &operator>>(const QDBusArgument &a, WfUnitProperty &p) { a.beginStructure(); a >> p.name >> p.value; a.endStructure(); return a; }
QDBusArgument &operator<<(QDBusArgument &a, const WfExecCommand &c) { a.beginStructure(); a << c.path << c.argv << c.ignoreFailure; a.endStructure(); return a; }
const QDBusArgument &operator>>(const QDBusArgument &a, WfExecCommand &c) { a.beginStructure(); a >> c.path >> c.argv >> c.ignoreFailure; a.endStructure(); return a; }
QDBusArgument &operator<<(QDBusArgument &a, const WfAuxUnit &u) { a.beginStructure(); a << u.name << u.properties; a.endStructure(); return a; }
const QDBusArgument &operator>>(const QDBusArgument &a, WfAuxUnit &u) { a.beginStructure(); a >> u.name >> u.properties; a.endStructure(); return a; }

namespace wf
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("workflows", text); }

QJsonObject ok(const QJsonObject &more = {})
{
    QJsonObject o = more;
    o.insert("ok", true);
    return o;
}
QJsonObject no(const QString &code, const QString &why = {}) { return {{"ok", false}, {"code", code}, {"why", why}}; }

// A call that may take as long as the person does: waits, but lets Stop through
QDBusMessage waitFor(QDBusConnection bus, const QDBusMessage &m, int timeoutMs, const std::function<bool()> &cancelled)
{
    QDBusPendingCall pending = bus.asyncCall(m, timeoutMs);
    QDBusPendingCallWatcher w(pending);
    QEventLoop loop;
    QObject::connect(&w, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, &loop, [&] { if (cancelled && cancelled()) loop.quit(); });
    tick.start(250);
    if (!pending.isFinished()) loop.exec();
    if (!pending.isFinished()) return QDBusMessage::createError(QStringLiteral("org.zirah.Workflows.Stopped"), QStringLiteral("stopped"));
    return pending.reply();
}

QJsonObject jsonOf(const QDBusMessage &r)
{
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).object();
}

// A length (8 bytes, big-endian) and that many bytes from a socket, within a
// time; false if it ends early, is longer than most or takes too long
bool readFramed(int fd, qint64 most, int ms, QByteArray *out)
{
    QElapsedTimer t;
    t.start();
    const auto readAll = [&](char *p, qint64 want) {
        while (want > 0) {
            const qint64 left = ms - t.elapsed();
            if (left <= 0) return false;
            pollfd pf{fd, POLLIN, 0};
            const int n = ::poll(&pf, 1, int(left));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            const ssize_t got = ::read(fd, p, size_t(want));
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) return false;
            p += got;
            want -= got;
        }
        return true;
    };
    unsigned char head[8];
    if (!readAll(reinterpret_cast<char *>(head), 8)) return false;
    quint64 n = 0;
    for (unsigned char b : head) n = (n << 8) | b;
    if (n > quint64(most)) return false;
    out->resize(qsizetype(n));
    return readAll(out->data(), qint64(n));
}

QJsonObject fromError(const QDBusMessage &r, const QString &missingWhy)
{
    if (r.errorName() == QLatin1String("org.zirah.Workflows.Stopped")) return no(QStringLiteral("stopped"), tr("Stopped"));
    if (r.errorName() == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown") || r.errorName() == QLatin1String("org.freedesktop.DBus.Error.UnknownMethod") ||
        r.errorName() == QLatin1String("org.freedesktop.DBus.Error.UnknownObject") || r.errorName() == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner"))
        return no(QStringLiteral("missing"), missingWhy);
    if (r.errorName() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied")) return no(QStringLiteral("refused"), r.errorMessage());
    return no(QStringLiteral("failed"), r.errorMessage());
}

// One of Zirah's programs as an app of its own (app.slice), as the launcher starts them
QJsonObject startUnit(const QStringList &argv, const QString &appId, const QString &name, const QString &slice = QStringLiteral("app.slice"),
                      const QList<WfUnitProperty> &more = {})
{
    qDBusRegisterMetaType<WfUnitProperty>();
    qDBusRegisterMetaType<QList<WfUnitProperty>>();
    qDBusRegisterMetaType<WfExecCommand>();
    qDBusRegisterMetaType<QList<WfExecCommand>>();
    qDBusRegisterMetaType<WfAuxUnit>();
    qDBusRegisterMetaType<QList<WfAuxUnit>>();
    const auto prop = [](const QString &n, const QVariant &v) { return WfUnitProperty{n, QDBusVariant(v)}; };
    QString hint = appId;
    hint.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("-"));
    const QString unit = slice == QLatin1String("app.slice")
                             ? QStringLiteral("app-zirah-%1-%2.service").arg(hint.left(150)).arg(QRandomGenerator::system()->bounded(100000, 999999))
                             : hint + QStringLiteral(".service");
    QList<WfUnitProperty> props{prop(QStringLiteral("Description"), name), prop(QStringLiteral("Slice"), slice),
                                prop(QStringLiteral("CollectMode"), QStringLiteral("inactive-or-failed")),
                                prop(QStringLiteral("WorkingDirectory"), QDir::homePath()),
                                prop(QStringLiteral("ExecStart"), QVariant::fromValue(QList<WfExecCommand>{{argv.first(), argv, false}}))};
    props += more;
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                       QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartTransientUnit"));
    call << unit << QStringLiteral("fail") << QVariant::fromValue(props) << QVariant::fromValue(QList<WfAuxUnit>{});
    const QDBusMessage r = QDBusConnection::sessionBus().call(call, QDBus::Block, 10000);
    if (r.type() == QDBusMessage::ReplyMessage) return ok();
    // Back up now when a backup is already going: that one goes on
    if (r.errorName() == QLatin1String("org.freedesktop.systemd1.UnitExists")) return ok({{"said", tr("It’s already going")}});
    return no(QStringLiteral("failed"), tr("%1 didn’t start: %2").arg(name, r.errorMessage()));
}

// Until a unit of the session's systemd is over: ok when it ended well
QJsonObject waitForUnit(const QString &unit, qint64 mostMs, const std::function<bool()> &cancelled, const QString &what)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    const auto get = [&](const QString &path, const QString &iface, const QString &name) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        m << iface << name;
        const QDBusMessage r = bus.call(m, QDBus::Block, 3000);
        return r.type() == QDBusMessage::ReplyMessage ? r.arguments().value(0).value<QDBusVariant>().variant().toString() : QString();
    };
    QElapsedTimer t;
    t.start();
    QString lastResult;
    while (t.elapsed() < mostMs) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                        QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("GetUnit"));
        m << unit;
        const QDBusMessage r = bus.call(m, QDBus::Block, 3000);
        if (r.type() != QDBusMessage::ReplyMessage) {   // gone (collected): it ended well, or its failure was collected too
            return lastResult.isEmpty() || lastResult == QLatin1String("success") ? ok() : no(QStringLiteral("failed"), tr("%1 didn’t finish (%2)").arg(what, lastResult));
        }
        const QString path = r.arguments().value(0).value<QDBusObjectPath>().path();
        const QString state = get(path, QStringLiteral("org.freedesktop.systemd1.Unit"), QStringLiteral("ActiveState"));
        lastResult = get(path, QStringLiteral("org.freedesktop.systemd1.Service"), QStringLiteral("Result"));
        if (state == QLatin1String("inactive") || state == QLatin1String("failed"))
            return lastResult == QLatin1String("success") ? ok() : no(QStringLiteral("failed"), tr("%1 didn’t finish (%2)").arg(what, lastResult));
        for (int i = 0; i < 12; ++i) {
            if (cancelled && cancelled()) return no(QStringLiteral("stopped"), tr("Stopped"));
            QThread::msleep(250);
        }
    }
    return no(QStringLiteral("failed"), tr("%1 took too long").arg(what));
}

QJsonObject runProgram(const QString &program, const QStringList &args, int timeoutMs, const std::function<bool()> &cancelled, QString *out = nullptr,
                       const QByteArray &input = {})
{
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(program, args);
    if (!p.waitForStarted(10000)) return no(QStringLiteral("missing"), tr("%1 isn’t there").arg(QFileInfo(program).fileName()));
    if (!input.isEmpty()) p.write(input);
    p.closeWriteChannel();
    QElapsedTimer t;
    t.start();
    while (!p.waitForFinished(250)) {
        if ((cancelled && cancelled()) || t.elapsed() > timeoutMs) {
            p.kill();
            p.waitForFinished(2000);
            return no(QStringLiteral("stopped"), t.elapsed() > timeoutMs ? tr("It took too long") : tr("Stopped"));
        }
    }
    const QString said = QString::fromUtf8(p.readAllStandardOutput());
    if (out) *out = said;
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed().section(u'\n', -1);
        // (zirah-open: 1 refused, as a stranger asking would be)
        return no(program.endsWith(QLatin1String("zirah-open")) && p.exitCode() == 1 ? QStringLiteral("refused") : QStringLiteral("failed"), err.isEmpty() ? tr("It didn’t work") : err);
    }
    return ok();
}

QJsonObject shellDo(const QJsonObject &j)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"),
                                                    QStringLiteral("ProfessorDo"));
    m << QString::fromUtf8(QJsonDocument(j).toJson(QJsonDocument::Compact));
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 15000);
    if (r.type() != QDBusMessage::ReplyMessage) return fromError(r, tr("Zirah’s desktop isn’t running"));
    const QJsonObject a = jsonOf(r);
    if (!a.value("ok").toBool()) return no(QStringLiteral("failed"), a.value("why").toString(a.value("said").toString()));
    return ok({{"said", a.value("said").toString()}});
}

QJsonObject mail(const QJsonObject &args)
{
    QVariantMap options;
    const QString to = args.value("to").toString().trimmed();
    if (!to.isEmpty()) options.insert(QStringLiteral("addresses"), to.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts));
    options.insert(QStringLiteral("subject"), args.value("subject").toString());
    options.insert(QStringLiteral("body"), args.value("body").toString());
    qDBusRegisterMetaType<QList<QDBusUnixFileDescriptor>>();
    QList<QDBusUnixFileDescriptor> fds;
    for (const QJsonValue &v : args.value("attachments").toArray()) {
        const int fd = ::open(QFile::encodeName(v.toString()).constData(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        fds.append(QDBusUnixFileDescriptor(fd));
        ::close(fd);   // (QDBusUnixFileDescriptor keeps its own copy)
    }
    if (!fds.isEmpty()) options.insert(QStringLiteral("attachment_fds"), QVariant::fromValue(fds));
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.Email"), QStringLiteral("ComposeEmail"));
    m << QString() << options;
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 20000);
    if (r.type() != QDBusMessage::ReplyMessage) return fromError(r, tr("Mail can’t be asked"));
    return ok();
}

QJsonObject audio(const QJsonObject &args, const std::function<bool()> &cancelled)
{
    const QString d = args.value("do").toString();
    if (d == QLatin1String("file")) return runProgram(QStringLiteral("/usr/libexec/zirah-open"), {QStringLiteral("with"), QStringLiteral("org.zirah.Audio"), args.value("file").toString()}, 20000, cancelled);
    const QString member = d == QLatin1String("play") ? QStringLiteral("Play") : d == QLatin1String("next") ? QStringLiteral("Next") : QStringLiteral("Pause");
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.mpris.MediaPlayer2.zirah_audio"), QStringLiteral("/org/mpris/MediaPlayer2"),
                                                    QStringLiteral("org.mpris.MediaPlayer2.Player"), member);
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
    if (r.type() != QDBusMessage::ReplyMessage) {
        // Not open: pausing what isn't playing is done already
        if (d == QLatin1String("pause")) return ok();
        return fromError(r, tr("Zirah Audio isn’t open"));
    }
    return ok();
}

// Only Lockers' own boxes and containers, by their labels; where a box's home is
QJsonObject box(const QJsonObject &args, const std::function<bool()> &cancelled)
{
    const QString name = args.value("box").toString();
    QString labels;
    const QJsonObject seen = runProgram(QStringLiteral("/usr/bin/podman"), {QStringLiteral("inspect"), QStringLiteral("--type"), QStringLiteral("container"),
                                                                            QStringLiteral("--format"), QStringLiteral("{{json .Config.Labels}}"), name},
                                        60000, cancelled, &labels);
    if (!seen.value("ok").toBool()) return no(QStringLiteral("notfound"), tr("There’s no box called %1").arg(name));
    const QJsonObject l = QJsonDocument::fromJson(labels.toUtf8()).object();
    if (l.value("org.zirah.lockers").toString() != QLatin1String("1") && l.value("org.zirah.box").toString() != QLatin1String("1"))
        return no(QStringLiteral("refused"), tr("%1 isn’t one of Lockers’ boxes").arg(name));
    if (args.value("do").toString() == QLatin1String("stop")) {
        const QJsonObject r = runProgram(QStringLiteral("/usr/bin/podman"), {QStringLiteral("stop"), QStringLiteral("--time"), QStringLiteral("10"), name}, 60000, cancelled);
        return r.value("ok").toBool() ? ok({{"said", tr("%1 is stopped").arg(name)}}) : r;
    }
    const bool isBox = l.value("org.zirah.box").toString() == QLatin1String("1");
    const QJsonObject r = isBox ? runProgram(QStringLiteral("/usr/bin/zirah-box"), {QStringLiteral("start"), name}, 300000, cancelled)
                                : runProgram(QStringLiteral("/usr/libexec/zirah/zirah-locker-start"), {name, QStringLiteral("start"), name}, 300000, cancelled);   // (in a unit of its own)
    if (!r.value("ok").toBool()) return r;
    return ok({{"home", l.value("org.zirah.box.home").toString()}, {"said", tr("%1 is running").arg(name)}});
}

// The professor, on this computer: the answer comes back as signals to us
class AiWait : public QObject
{
    Q_OBJECT
public:
    QString id, text, why;
    bool finished = false, failed = false;
public slots:
    void done(const QString &i, const QString &r)
    {
        if (i != id) return;
        text = QJsonDocument::fromJson(r.toUtf8()).object().value("text").toString();
        finished = true;
    }
    void fail(const QString &i, const QString &w)
    {
        if (i != id) return;
        why = w;
        failed = finished = true;
    }
};

QJsonObject ai(const QJsonObject &args, const std::function<bool()> &cancelled)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    AiWait wait;
    const QString svc = QStringLiteral("org.zirah.AI"), path = QStringLiteral("/org/zirah/AI"), iface = QStringLiteral("org.zirah.AI1");
    bus.connect(svc, path, iface, QStringLiteral("Done"), &wait, SLOT(done(QString,QString)));
    bus.connect(svc, path, iface, QStringLiteral("Failed"), &wait, SLOT(fail(QString,QString)));
    // One of zirah-aid's own purposes for Workflows (workflows-summary,
    // -rewrite, -dates), with its own system prompt and its switch in
    // Control Panel › AI; the instruction and the text are in the message.
    const QString purpose = args.value("purpose").toString();
    if (purpose != QLatin1String("workflows-summary") && purpose != QLatin1String("workflows-rewrite") && purpose != QLatin1String("workflows-dates"))
        return no(QStringLiteral("refused"), tr("That isn’t a question Zirah Workflows asks"));
    const QJsonObject req{{"source", "Zirah Workflows"}, {"kind", "workflows"}, {"purpose", purpose},
                          {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", args.value("content")}}}}};
    QDBusMessage m = QDBusMessage::createMethodCall(svc, path, iface, QStringLiteral("Ask"));
    m << QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));
    const QDBusMessage r = waitFor(bus, m, 60000, cancelled);
    if (r.type() != QDBusMessage::ReplyMessage) return fromError(r, tr("The professor isn’t on this computer (Control Panel › Professor)"));
    wait.id = r.arguments().value(0).toString();
    QEventLoop loop;
    QTimer tick;
    QElapsedTimer t;
    t.start();
    QObject::connect(&tick, &QTimer::timeout, &loop, [&] { if (wait.finished || (cancelled && cancelled()) || t.elapsed() > 10 * 60 * 1000) loop.quit(); });
    tick.start(200);
    loop.exec();
    if (!wait.finished) {
        QDBusMessage stop = QDBusMessage::createMethodCall(svc, path, iface, QStringLiteral("Stop"));
        stop << wait.id;
        bus.call(stop, QDBus::NoBlock);
        return no(QStringLiteral("stopped"), t.elapsed() > 10 * 60 * 1000 ? tr("The professor took more than 10 minutes") : tr("Stopped"));
    }
    if (wait.failed) return no(QStringLiteral("failed"), wait.why);
    return ok({{"text", wait.text}});
}
} // namespace

QJsonObject RunnerSession::call(const QString &what, const QJsonObject &args)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return no(QStringLiteral("nobody"), tr("Nobody is at the computer to answer"));
    if (what == QLatin1String("ask")) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.WorkflowsAgent"), QStringLiteral("/org/zirah/WorkflowsAgent"),
                                                        QStringLiteral("org.zirah.WorkflowsAgent1"), QStringLiteral("Ask"));
        m << QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
        const QDBusMessage r = waitFor(bus, m, 24 * 3600 * 1000, m_cancelled);
        if (r.type() != QDBusMessage::ReplyMessage) {
            QJsonObject e = fromError(r, tr("Nobody is at the computer to answer"));
            if (e.value("code").toString() == QLatin1String("missing")) e.insert("code", "nobody");
            return e;
        }
        const QJsonObject a = jsonOf(r);
        if (a.value("stopped").toBool()) return no(QStringLiteral("stopped"), tr("You stopped it"));
        return a.value("ok").toBool() ? a : no(a.value("code").toString(QStringLiteral("failed")), a.value("why").toString());
    }
    if (what == QLatin1String("clipboard.get") || what == QLatin1String("clipboard.set")) {
        const bool get = what == QLatin1String("clipboard.get");
        // The shell answers only the runner, running an allowed workflow with
        // this box in it (src/shell/workflowbridge.cpp)
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell/WorkflowClipboard"),
                                                        QStringLiteral("org.zirah.Shell.WorkflowClipboard"), get ? QStringLiteral("Text") : QStringLiteral("SetText"));
        if (!get) {
            m << args.value("text").toString();
            const QDBusMessage r = bus.call(m, QDBus::Block, 5000);
            if (r.type() != QDBusMessage::ReplyMessage) return fromError(r, tr("The clipboard can’t be reached"));
            return ok();
        }
        // What was copied comes back through a socket of our own, not in the
        // reply, so nothing that watches the bus sees it; the shell gets the
        // other end and can only write into it
        int sv[2];
        if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) return no(QStringLiteral("failed"), tr("The clipboard can’t be reached"));
        ::fcntl(sv[0], F_SETFD, FD_CLOEXEC);
        ::fcntl(sv[1], F_SETFD, FD_CLOEXEC);
        ::shutdown(sv[0], SHUT_WR);
        m << QVariant::fromValue(QDBusUnixFileDescriptor(sv[1]));   // a copy of its own
        ::close(sv[1]);
        const QDBusMessage r = bus.call(m, QDBus::Block, 5000);
        m = QDBusMessage();   // the message's copy of the shell's end goes too
        if (r.type() != QDBusMessage::ReplyMessage) {
            ::close(sv[0]);
            return fromError(r, tr("The clipboard can’t be reached"));
        }
        QByteArray text;
        const bool came = readFramed(sv[0], qint64(8) * 1024 * 1024 * 3, 10000, &text);
        ::close(sv[0]);
        if (!came) return no(QStringLiteral("failed"), tr("What you copied didn’t come through"));
        return ok({{"text", QString::fromUtf8(text)}});
    }
    if (what == QLatin1String("shell.do")) return shellDo(args);
    if (what == QLatin1String("open")) {
        const QString w = args.value("what").toString(), target = args.value("target").toString();
        if (w == QLatin1String("app")) return shellDo({{"do", "app"}, {"id", target}});
        if (w == QLatin1String("terminal"))
            return startUnit({QStringLiteral("/usr/bin/zirah-terminal"), QStringLiteral("--working-directory"), target}, QStringLiteral("org.zirah.Terminal"), tr("Zirah Terminal"));
        const QString verb = w == QLatin1String("url") ? QStringLiteral("url") : w == QLatin1String("folder") ? QStringLiteral("folder") : QStringLiteral("file");
        return runProgram(QStringLiteral("/usr/libexec/zirah-open"), {verb, target}, 60000, m_cancelled);
    }
    if (what == QLatin1String("mail")) return mail(args);
    if (what == QLatin1String("nearby")) {
        // Nearby's own window: nothing goes until the person picks a device there.
        // Whole paths only, so no file's name reads as one of its options
        QStringList argv{QStringLiteral("/usr/bin/zirah-nearby"), QStringLiteral("--send")};
        for (const QJsonValue &v : args.value("paths").toArray())
            if (v.toString().startsWith(u'/')) argv << v.toString();
        return startUnit(argv, QStringLiteral("org.zirah.Nearby"), tr("Nearby Share"));
    }
    if (what == QLatin1String("download")) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"), QStringLiteral("org.zirah.Downloads"),
                                                        QStringLiteral("Request"));
        m << args.value("url").toString() << args.value("name").toString();
        const QDBusMessage r = bus.call(m, QDBus::Block, 20000);
        if (r.type() != QDBusMessage::ReplyMessage) return fromError(r, tr("Zirah Downloads can’t be asked"));
        const QString why = r.arguments().value(0).toString();
        return why.isEmpty() ? ok() : no(QStringLiteral("failed"), why);
    }
    if (what == QLatin1String("backup")) {
        // As Control Panel › Backup's "Back up now" starts it: in the background, gently
        const auto prop = [](const QString &n, const QVariant &v) { return WfUnitProperty{n, QDBusVariant(v)}; };
        const QJsonObject started = startUnit({QStringLiteral("/usr/bin/zirah-backup"), QStringLiteral("run"), QStringLiteral("--now")}, QStringLiteral("zirah-backup-now"), tr("Zirah Backup"),
                         QStringLiteral("background.slice"),
                         {prop(QStringLiteral("Nice"), 10), prop(QStringLiteral("IOSchedulingClass"), 3), prop(QStringLiteral("KillMode"), QStringLiteral("mixed")),
                          prop(QStringLiteral("KillSignal"), 2), prop(QStringLiteral("TimeoutStopUSec"), quint64(90) * 1000000), prop(QStringLiteral("UMask"), quint32(0077))});
        if (!started.value("ok").toBool() || !args.value("wait").toBool()) return started;
        return waitForUnit(QStringLiteral("zirah-backup-now.service"), 12 * 3600 * 1000, m_cancelled, tr("The backup"));
    }
    if (what == QLatin1String("audio")) return audio(args, m_cancelled);
    if (what == QLatin1String("box")) return box(args, m_cancelled);
    if (what == QLatin1String("ai")) return ai(args, m_cancelled);
    if (what == QLatin1String("web")) {
        // The web helper can't read your files: a file to send goes in after
        // the request's line (zirah.workflow-web), read here
        QByteArray input = QJsonDocument(args).toJson(QJsonDocument::Compact);
        const QString file = args.value("file").toString();
        const QString method = args.value("method").toString().toUpper();
        if (!file.isEmpty() && method != QLatin1String("GET") && method != QLatin1String("DELETE")) {
            QFile f(file);
            if (!QFileInfo(file).isFile() || !f.open(QIODevice::ReadOnly)) return no(QStringLiteral("failed"), tr("%1 couldn’t be read").arg(QFileInfo(file).fileName()));
            if (f.size() > 20 * 1024 * 1024) return no(QStringLiteral("refused"), tr("%1 is more than 20 MB").arg(QFileInfo(file).fileName()));
            input += '\n' + f.read(20 * 1024 * 1024);
        }
        QString out;
        const QJsonObject r = runProgram(QStringLiteral("/usr/libexec/zirah-workflow-web"), {}, 120000, m_cancelled, &out, input);
        const QJsonObject a = QJsonDocument::fromJson(out.toUtf8()).object();
        if (!a.isEmpty()) return a;
        return r;
    }
    return no(QStringLiteral("missing"), tr("Zirah doesn’t know how to ask that"));
}
}

#include "session.moc"
