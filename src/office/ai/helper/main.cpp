// zirah-office-ai: the one door between Zirah AI inside Zirah Office
// (LibreOffice's extension, src/office/ai/extension, behind zirah-seal's walls)
// and Zirah's AI service (zirah-aid on the system bus). docs/design.md,
// "Zirah AI in Zirah Office".
//
// LibreOffice has no network, no session bus and no system bus. Inside its
// walls it's shown one socket, /run/user/<uid>/zirah-office-ai/socket
// (zirah-seal spec "office"), served here, outside, as the person
// (zirah-office-ai.socket, one zirah-office-ai --serve per connection). It
// hears only:
//
//   {"op":"status"}               the assistant's state, cut down to what the
//                                 extension shows (on, model, level, Zirah
//                                 Office's switch and choices, speed)
//   {"op":"settings"}             opens Control Panel › AI Assistant
//   {"op":"ask", "task", "purpose", "retry", "handed", "messages"}
//                                 a question with the source "Zirah Office",
//                                 at most 1 MB of text; the answer streams back
//                                 as lines {"ev":"started"|"token"|"done"|"failed"}
//   {"op":"stop"}                 (on an ask's connection) stop the answer
//   {"op":"used", "what"}         (on an ask's connection, after it's done)
//                                 kept, undone, copied, inserted or not written,
//                                 for the AI log
//
// Only LibreOffice itself may ask: the caller must be the person's own
// /usr/lib/libreoffice/program/soffice.bin under AppArmor's zirah-office
// profile. Closing the connection stops an answer that's still coming.
#include "opener.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTimer>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77
#endif

namespace
{
const QString kService = QStringLiteral("org.zirah.AI");
const QString kPath = QStringLiteral("/org/zirah/AI");
const QString kIface = QStringLiteral("org.zirah.AI1");
const QString kEditor = QStringLiteral("/usr/lib/libreoffice/program/soffice.bin");
const QString kProfile = QStringLiteral("zirah-office");
constexpr qsizetype kMaxText = 1024 * 1024;          // the words handed, in one request
constexpr qsizetype kMaxLine = kMaxText * 6 + 65536; // a request line, JSON escapes included
const QStringList kPurposes{QStringLiteral("office-write"),   QStringLiteral("office-rewrite"), QStringLiteral("office-document"),
                            QStringLiteral("office-parts"),   QStringLiteral("office-formula"), QStringLiteral("office-explain"),
                            QStringLiteral("office-slides"),  QStringLiteral("office-sheet")};
const QStringList kUsed{QStringLiteral("kept"), QStringLiteral("undone"), QStringLiteral("copied"), QStringLiteral("inserted"),
                        QStringLiteral("not written"), QStringLiteral("made"), QStringLiteral("commented"),
                        QStringLiteral("tried again")};

bool writeAll(int fd, const QByteArray &data)
{
    qsizetype done = 0;
    while (done < data.size()) {
        const ssize_t n = ::send(fd, data.constData() + done, size_t(data.size() - done), MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += n;
    }
    return true;
}

QString readLink(const QByteArray &link)
{
    char buf[4096];
    const ssize_t n = ::readlink(link.constData(), buf, sizeof buf - 1);
    if (n <= 0) return {};
    return QFile::decodeName(QByteArray(buf, n));
}

QString labelOf(qint64 pid)
{
    QFile f(QStringLiteral("/proc/%1/attr/current").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("?");
    return QString::fromUtf8(f.readAll()).trimmed();
}

// Only LibreOffice in Zirah Office's walls: the person's soffice.bin under zirah-office
bool callerIsEditor(int fd)
{
    ucred cred{};
    socklen_t len = sizeof cred;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.pid <= 0 || cred.uid != ::getuid()) return false;
    int pidfd = -1;
    len = sizeof pidfd;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &len) != 0 || pidfd < 0) return false;
    struct Closer
    {
        int fd;
        ~Closer() { ::close(fd); }
    } closer{pidfd};
    if (readLink("/proc/" + QByteArray::number(cred.pid) + "/exe") != kEditor) return false;
    if (QFileInfo::exists(QStringLiteral("/sys/kernel/security/apparmor/profiles"))) {
        const QString label = labelOf(cred.pid);
        if (label != kProfile + QLatin1String(" (enforce)") && label != kProfile + QLatin1String(" (complain)")) return false;
    }
    pollfd p{pidfd, POLLIN, 0};
    return ::poll(&p, 1, 0) == 0;   // still the same process
}

// This computer's recent speed for Zirah Office's answers (words a second,
// the last ten), kept in the person's own state folder
QString speedFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/office-ai-speed.json");
}

QJsonObject readSpeed()
{
    QFile f(speedFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(64 * 1024)).object();
}

void recordSpeed(const QString &model, double words, double seconds)
{
    if (words < 8 || seconds <= 0.2) return;
    QJsonObject all = readSpeed();
    QJsonArray list = all.value(model).toArray();
    list.append(QJsonObject{{"wps", words / seconds}, {"t", QDateTime::currentSecsSinceEpoch()}});
    while (list.size() > 10) list.removeFirst();
    all.insert(model, list);
    QDir().mkpath(QFileInfo(speedFile()).path());
    QSaveFile f(speedFile());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

int words(const QString &s)
{
    int n = 0;
    bool in = false;
    for (const QChar c : s) {
        const bool w = !c.isSpace();
        if (w && !in) ++n;
        in = w;
    }
    return n;
}

class Door : public QObject
{
    Q_OBJECT

public:
    explicit Door(int fd) : m_fd(fd), m_notifier(fd, QSocketNotifier::Read)
    {
        connect(&m_notifier, &QSocketNotifier::activated, this, &Door::readable);
        // An answer the person keeps the panel open for: at most two hours
        m_limit.setSingleShot(true);
        connect(&m_limit, &QTimer::timeout, this, [this] { end(); });
        m_limit.start(2 * 60 * 60 * 1000);
    }

private slots:
    void readable()
    {
        char buf[65536];
        const ssize_t n = ::read(m_fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) return;
        if (n <= 0) {
            // The extension went away (or closed the panel): stop an answer still coming
            if (!m_id.isEmpty() && !m_finished) call(QStringLiteral("Stop"), {m_id});
            end();
            return;
        }
        m_in.append(buf, n);
        if (m_in.size() > kMaxLine) {
            fail(QStringLiteral("That's more than the professor takes at once (1 MB of text)."));
            end();
            return;
        }
        qsizetype nl;
        while ((nl = m_in.indexOf('\n')) >= 0) {
            const QByteArray line = m_in.left(nl);
            m_in.remove(0, nl + 1);
            handle(QJsonDocument::fromJson(line).object());
        }
    }

    void onToken(const QString &id, const QString &text)
    {
        if (id != m_id) return;
        if (!m_clock) m_clock = QDateTime::currentMSecsSinceEpoch();
        m_text += text;
        send({{"ev", "token"}, {"text", text}});
    }

    void onDone(const QString &id, const QString &json)
    {
        if (id != m_id) return;
        m_finished = true;
        const QJsonObject r = QJsonDocument::fromJson(json.toUtf8()).object();
        if (m_clock && !r.value(QLatin1String("stopped")).toBool())
            recordSpeed(r.value(QLatin1String("model")).toString(), words(m_text), (QDateTime::currentMSecsSinceEpoch() - m_clock) / 1000.0);
        send({{"ev", "done"},
              {"text", r.value(QLatin1String("text")).toString()},
              {"ms", r.value(QLatin1String("ms"))},
              {"model", r.value(QLatin1String("model"))},
              {"modelName", r.value(QLatin1String("modelName"))},
              {"stopped", r.value(QLatin1String("stopped")).toBool()}});
    }

    void onFailed(const QString &id, const QString &why)
    {
        if (id != m_id) return;
        m_finished = true;
        fail(why);
    }

private:
    void handle(const QJsonObject &req)
    {
        const QString op = req.value(QLatin1String("op")).toString();
        if (op == QLatin1String("status") && m_id.isEmpty()) status();
        else if (op == QLatin1String("settings") && m_id.isEmpty()) settings();
        else if (op == QLatin1String("ask") && m_id.isEmpty() && !m_asking) ask(req);
        else if (op == QLatin1String("stop") && !m_id.isEmpty()) call(QStringLiteral("Stop"), {m_id});
        else if (op == QLatin1String("used") && !m_id.isEmpty() && m_finished) {
            const QString what = req.value(QLatin1String("what")).toString();
            if (kUsed.contains(what)) call(QStringLiteral("Used"), {m_id, what});
            QTimer::singleShot(300, this, [this] { end(); });
        } else {
            fail(QStringLiteral("Zirah Office's AI door doesn't know that request."));
            end();
        }
    }

    void status()
    {
        QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Status"));
        QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 8000);
        QJsonObject out{{"ev", "status"}};
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) {
            out.insert(QStringLiteral("present"), false);
        } else {
            const QJsonObject s = QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).object();
            const QString model = s.value(QLatin1String("model")).toString();
            const QString rec = s.value(QLatin1String("recommended")).toString();
            QJsonObject inUse, better, recommended;
            for (const QJsonValue &v : s.value(QLatin1String("models")).toArray()) {
                const QJsonObject m = v.toObject();
                const QString id = m.value(QLatin1String("id")).toString();
                const QJsonObject brief{{"id", id}, {"name", m.value(QLatin1String("name"))}, {"bytes", m.value(QLatin1String("bytes"))},
                                        {"ctx", m.value(QLatin1String("ctx"))}, {"smart", m.value(QLatin1String("smart"))},
                                        {"fits", m.value(QLatin1String("fits"))}, {"installed", m.value(QLatin1String("installed"))}};
                if (id == model) inUse = brief;
                if (id == rec) recommended = brief;
                // A better writer that fits this computer: Qwen3 4B or bigger
                if (m.value(QLatin1String("fits")).toBool() && m.value(QLatin1String("smart")).toInt() >= 3
                    && (better.isEmpty() || id == rec || m.value(QLatin1String("smart")).toInt() < better.value(QLatin1String("smart")).toInt()))
                    better = brief;
            }
            if (better.isEmpty())
                for (const QJsonValue &v : s.value(QLatin1String("models")).toArray())
                    if (v.toObject().value(QLatin1String("id")).toString() == QLatin1String("qwen3-4b")) {
                        const QJsonObject m = v.toObject();
                        better = {{"id", m.value(QLatin1String("id"))}, {"name", m.value(QLatin1String("name"))}, {"bytes", m.value(QLatin1String("bytes"))},
                                  {"fits", m.value(QLatin1String("fits"))}, {"installed", m.value(QLatin1String("installed"))}};
                    }
            // Speed: this computer's own last answers for the model in use
            double wps = 0;
            const QJsonArray sp = readSpeed().value(model).toArray();
            for (const QJsonValue &v : sp) wps += v.toObject().value(QLatin1String("wps")).toDouble();
            if (!sp.isEmpty()) wps /= sp.size();
            const QJsonObject hw = s.value(QLatin1String("hardware")).toObject();
            const QJsonObject gpu = hw.value(QLatin1String("gpu")).toObject();
            out = {{"ev", "status"},
                   {"present", true},
                   {"on", s.value(QLatin1String("on"))},
                   {"state", s.value(QLatin1String("state"))},
                   {"level", s.value(QLatin1String("level"))},
                   {"model", inUse},
                   {"better", better},
                   {"recommended", recommended},
                   {"office", s.value(QLatin1String("office"))},
                   {"speed", QJsonObject{{"wps", wps}, {"answers", sp.size()}}},
                   {"cores", hw.value(QLatin1String("cores"))},
                   {"gpu", gpu.value(QLatin1String("usable")).toBool() && s.value(QLatin1String("engine")).toObject().value(QLatin1String("usesGpu")).toBool()},
                   {"download", s.value(QLatin1String("download"))}};
        }
        send(out);
        end();
    }

    void settings()
    {
        // Control Panel's own start (its page argument), as the person, outside the walls
        const bool ok = zirah::launchApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("ai")});
        send({{"ev", "settings"}, {"ok", ok}});
        end();
    }

    void ask(const QJsonObject &req)
    {
        const QString purpose = req.value(QLatin1String("purpose")).toString();
        if (!kPurposes.contains(purpose)) {
            fail(QStringLiteral("Zirah Office's AI door doesn't know that request."));
            end();
            return;
        }
        QJsonArray messages;
        qsizetype size = 0;
        for (const QJsonValue &v : req.value(QLatin1String("messages")).toArray()) {
            const QJsonObject m = v.toObject();
            const QString role = m.value(QLatin1String("role")).toString();
            if (role != QLatin1String("user") && role != QLatin1String("assistant")) continue;
            const QString content = m.value(QLatin1String("content")).toString();
            size += content.toUtf8().size();
            messages.append(QJsonObject{{"role", role}, {"content", content}});
        }
        if (size > kMaxText) {
            fail(QStringLiteral("That's more than the professor takes at once (1 MB of text)."));
            end();
            return;
        }
        // What was handed, for the person's own view and the AI log (kinds and sizes)
        QJsonArray handed;
        for (const QJsonValue &v : req.value(QLatin1String("handed")).toArray()) {
            const QJsonObject h = v.toObject();
            handed.append(QJsonObject{{"kind", h.value(QLatin1String("kind")).toString().left(20)},
                                      {"label", h.value(QLatin1String("label")).toString().left(80)},
                                      {"size", h.value(QLatin1String("size")).toInteger()}});
            if (handed.size() == 6) break;
        }
        const QJsonObject aiReq{{"source", "Zirah Office"},
                                {"kind", "office"},
                                {"purpose", purpose},
                                {"task", req.value(QLatin1String("task")).toString().left(40)},
                                {"retry", qBound(0, req.value(QLatin1String("retry")).toInt(), 2)},
                                {"handed", handed},
                                {"messages", messages},
                                // The person's language, for anything said to them (src/common/aiclient.cpp)
                                {"language", [] {
                                     QString w = qEnvironmentVariable("LC_ALL", qEnvironmentVariable("LANG"));
                                     if (w.isEmpty() || w.startsWith(u"C.") || w == u"C" || w == u"POSIX") return QString();
                                     if (const QString list = qEnvironmentVariable("LANGUAGE"); !list.isEmpty()) w = list.section(u':', 0, 0);
                                     return w.section(u'.', 0, 0).section(u'@', 0, 0);
                                 }()}};
        QDBusConnection bus = QDBusConnection::systemBus();
        bus.connect(kService, kPath, kIface, QStringLiteral("Token"), this, SLOT(onToken(QString,QString)));
        bus.connect(kService, kPath, kIface, QStringLiteral("Done"), this, SLOT(onDone(QString,QString)));
        bus.connect(kService, kPath, kIface, QStringLiteral("Failed"), this, SLOT(onFailed(QString,QString)));
        m_asking = true;
        QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Ask"));
        m << QString::fromUtf8(QJsonDocument(aiReq).toJson(QJsonDocument::Compact));
        auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m, 60000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            QDBusPendingReply<QString> r = *w;
            if (r.isError()) {
                m_finished = true;
                fail(r.error().message().isEmpty() ? QStringLiteral("The assistant didn't answer.") : r.error().message());
                return;
            }
            m_id = r.value();
            send({{"ev", "started"}, {"id", m_id}});
        });
    }

    void call(const QString &method, const QVariantList &args)
    {
        QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, method);
        m.setArguments(args);
        QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
    }

    void send(const QJsonObject &o)
    {
        if (!writeAll(m_fd, QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n')) {
            if (!m_id.isEmpty() && !m_finished) call(QStringLiteral("Stop"), {m_id});
            end();
        }
    }

    void fail(const QString &why) { send({{"ev", "failed"}, {"why", why.left(400)}}); }

    void end()
    {
        m_notifier.setEnabled(false);
        QCoreApplication::exit(0);
    }

    int m_fd;
    QSocketNotifier m_notifier;
    QTimer m_limit;
    QByteArray m_in;
    QString m_id;
    QString m_text;
    qint64 m_clock = 0;
    bool m_asking = false;
    bool m_finished = false;
};
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) != QLatin1String("--serve")) {
        std::fprintf(stderr, "zirah-office-ai --serve: started by zirah-office-ai.socket for Zirah Office's editor\n");
        return 2;
    }
    const int fd = STDIN_FILENO;
    if (!callerIsEditor(fd)) {
        writeAll(fd, QByteArrayLiteral("{\"ev\":\"failed\",\"why\":\"Only Zirah Office's editor asks here.\"}\n"));
        return 1;
    }
    Door door(fd);
    return app.exec();
}

#include "main.moc"
