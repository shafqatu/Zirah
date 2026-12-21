#include "greeter.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QUrl>
#include <QProcess>
#include <QDebug>
#include <QDBusConnection>
#include <pwd.h>

static QString clockFormat(const QLocale &loc)
{
    // The locale's short time, without seconds and without a leading zero on the hour.
    QString f = loc.timeFormat(QLocale::ShortFormat);
    f.remove(QRegularExpression(":?s+"));
    f.replace("HH", "H").replace("hh", "h");
    return f.trimmed();
}

static QString readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}

Greeter::Greeter(QObject *parent) : QObject(parent)
{
    loadUsers();
    connect(&m_socket, &QLocalSocket::readyRead, this, &Greeter::readIncoming);
    connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        // Whatever was asked is lost with the connection; the next Sign in connects again
        m_pending.clear(); m_buffer.clear(); m_secret.clear(); m_sessionCreated = false;
        setState("error", tr("That didn’t work just now. Try again in a moment.") + " (" + m_socket.errorString() + ")");
    });
    const QString sock = qEnvironmentVariable("GREETD_SOCK");
    if (sock.isEmpty()) setState("error", "GREETD_SOCK is not set: this program is started by greetd");
    else m_socket.connectToServer(sock);

    // Fingerprint login: the finger broker says how a finger goes (by the
    // token PAM's step gave this try); only its word counts, and only in PAM
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security/Fingers"),
                                         QStringLiteral("org.zirah.Security.Fingers1"), QStringLiteral("State"), this,
                                         SLOT(fingerState(QString,QString,QString)));
    // After a wrong try greetd's session is gone: open a new one for the same
    // person, so the finger keeps working while the message shows
    m_again.setSingleShot(true);
    m_again.setInterval(1200);
    connect(&m_again, &QTimer::timeout, this, [this] {
        if (m_state == "error" && !m_user.isEmpty()) { const QString msg = m_message; prepare(m_user); m_message = msg; emit stateChanged(); }
    });

    tick();
    m_clock.start(this, [this] { tick(); });       // once a minute: no seconds are shown
    refreshFacts();
    // The charger and the network as they change; everything every 30 s anyway
    m_news.start(this, [this](const QString &) { refreshFacts(); });
    m_facts.setInterval(30000);
    connect(&m_facts, &QTimer::timeout, this, &Greeter::refreshFacts);
    m_facts.start();
}

void Greeter::loadUsers()
{
    // People with a home folder and a real shell. Never root.
    setpwent();
    while (const passwd *pw = getpwent()) {
        if (pw->pw_uid < 1000 || pw->pw_uid >= 60000) continue;
        const QString shell = QString::fromLocal8Bit(pw->pw_shell);
        if (shell.endsWith("nologin") || shell.endsWith("/false")) continue;
        const QString dir = QString::fromLocal8Bit(pw->pw_dir);
        if (!dir.startsWith("/home/") && dir != "/root") continue;
        const QString name = QString::fromLocal8Bit(pw->pw_name);
        QString full = QString::fromLocal8Bit(pw->pw_gecos).section(',', 0, 0).trimmed();
        if (full.isEmpty()) full = name;
        // Their picture (Control Panel › Users), round already
        const QString picture = QStringLiteral("/var/lib/zirah/users/%1.png").arg(name);
        m_users << QVariantMap{{"name", name}, {"fullName", full},
                               {"picture", QFileInfo::exists(picture) ? QUrl::fromLocalFile(picture).toString() : QString()}};
    }
    endpwent();
}

bool Greeter::ensureConnected()
{
    if (m_socket.state() == QLocalSocket::ConnectedState) return true;
    const QString sock = qEnvironmentVariable("GREETD_SOCK");
    if (sock.isEmpty()) return false;
    m_socket.abort();
    m_pending.clear(); m_buffer.clear();
    m_socket.connectToServer(sock);
    return m_socket.waitForConnected(2000);
}

// greetd framing: a native-endian 32-bit length, then JSON.
void Greeter::send(const QJsonObject &msg, Req kind)
{
    const QByteArray body = QJsonDocument(msg).toJson(QJsonDocument::Compact);
    const quint32 len = quint32(body.size());
    QByteArray frame(reinterpret_cast<const char *>(&len), 4);
    frame += body;
    m_pending.append({kind, false});
    m_socket.write(frame);
    m_socket.flush();
}

// Its answer doesn't matter. greetd (0.10) lets go of the session before it
// tells the session's PAM worker, and a worker that has already quit, as it
// does after a wrong password, makes that telling fail with "unable to send
// message: Connection refused (os error 111)". Either way the session is gone.
void Greeter::sendCancel()
{
    send({{"type", "cancel_session"}}, Req::Cancel);
}

void Greeter::readIncoming()
{
    m_buffer += m_socket.readAll();
    while (m_buffer.size() >= 4) {
        quint32 len;
        memcpy(&len, m_buffer.constData(), 4);
        if (quint64(m_buffer.size()) < 4 + quint64(len)) return;
        const QJsonObject reply = QJsonDocument::fromJson(m_buffer.mid(4, int(len))).object();
        m_buffer.remove(0, 4 + int(len));
        handle(reply);
    }
}

void Greeter::setState(const QString &s, const QString &m, const QString &p)
{
    m_state = s; m_message = m; m_prompt = p;
    emit stateChanged();
}

void Greeter::setFinger(const QString &state, int tries, const QString &note)
{
    if (m_finger == state && m_fingerTries == tries && m_fingerNote == note) return;
    m_finger = state;
    m_fingerTries = tries;
    m_fingerNote = note;
    emit fingerChanged();
}

void Greeter::fingerState(const QString &token, const QString &state, const QString &json)
{
    if (token.isEmpty() || token != m_fingerToken) return;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    if (state == "stopped") { setFinger({}); return; }
    setFinger(state, o.value("tries").toInt(), state == "password" ? o.value("reason").toString() : QString());
    // A match: answer the waiting prompt with nothing; PAM's step then asks
    // the broker itself whether it was really a match
    if (state == "matched" && m_promptPending) {
        m_promptPending = false;
        m_lastWasFinger = true;
        m_acted = true;
        m_message.clear();
        answer(QString());
    }
}

void Greeter::prepare(const QString &user)
{
    if (m_state == "busy" || m_state == "starting" || user.isEmpty()) return;
    // Only when a finger could work: otherwise the sign-in opens on Sign in, as
    // always. At boot the security service may start after this screen: look
    // again for half a minute
    if (!QFileInfo::exists(QStringLiteral("/run/zirah-finger/pam.sock"))) {
        static int looks = 0;
        if (looks++ < 15) QTimer::singleShot(2000, this, [this, user] { if (m_state != "busy" && m_state != "starting" && !m_sessionCreated) prepare(user); });
        return;
    }
    if (!ensureConnected()) return;
    m_again.stop();
    m_user = user;
    m_secret.clear();
    m_promptPending = false;
    m_authedWaiting = false;
    m_acted = false;
    m_secretPrompts = 0;
    m_fingerToken.clear();
    setFinger({});
    sendCancel();
    m_sessionCreated = true;
    send({{"type", "create_session"}, {"username", user}}, Req::Create);
}

void Greeter::login(const QString &user, const QString &secret)
{
    if (m_state == "busy" || m_state == "starting") return;
    m_again.stop();
    m_acted = true;
    if (m_authedWaiting && m_sessionCreated && user == m_user) {
        m_authedWaiting = false;
        m_sessionCreated = false;
        setState("starting", "Welcome, " + m_user);
        send({{"type", "start_session"}, {"cmd", QJsonArray{"zirah-session"}},
              {"env", QJsonArray{"XDG_SESSION_TYPE=wayland", "XDG_CURRENT_DESKTOP=Zirah", "XDG_SESSION_DESKTOP=zirah"}}},
             Req::Start);
        return;
    }
    // The sign-in is open already (prepare): the password answers its prompt
    if (m_promptPending && m_sessionCreated && user == m_user) {
        m_promptPending = false;
        m_lastWasFinger = false;
        m_message.clear();
        answer(secret);
        return;
    }
    m_lastWasFinger = false;
    m_secretPrompts = 0;
    if (!ensureConnected()) {
        setState("error", tr("That didn’t work just now. Try again in a moment."));
        return;
    }
    m_user = user; m_secret = secret;
    setState("busy");
    // greetd keeps a failed try's session (its PAM worker already quit) until
    // it's cancelled, and refuses a new one while it's there ("a session is
    // already being configured"), also after a greeter that quit mid-try.
    // Clearing it first costs nothing when there's none.
    sendCancel();
    m_sessionCreated = true;
    send({{"type", "create_session"}, {"username", user}}, Req::Create);
}

void Greeter::answer(const QString &response)
{
    setState("busy");
    send({{"type", "post_auth_message_response"}, {"response", response}}, Req::Answer);
}

void Greeter::cancel()
{
    if (m_state == "starting") return;   // greetd has the session already
    m_again.stop();
    m_promptPending = false;
    m_authedWaiting = false;
    m_fingerToken.clear();
    setFinger({});
    // Replies still on their way belong to the try being given up
    for (Pending &p : m_pending) p.dropped = true;
    if (m_sessionCreated) sendCancel();
    m_sessionCreated = false;
    m_secret.clear();
    setState("idle");
}

// greetd's text for a failed PAM step is "<step>: <PAM code>", e.g. "authenticate: AUTH_ERR".
static QString signInProblem(const QString &kind, const QString &desc)
{
    if (kind == "auth_error") {
        if (desc.isEmpty() || desc.contains("AUTH_ERR") || desc.contains("MAXTRIES") || desc.contains("USER_UNKNOWN"))
            return Greeter::tr("That password isn’t right. Try again.");
        if (desc.contains("ACCT_EXPIRED"))
            return Greeter::tr("This account has expired. Ask the computer’s administrator.");
        if (desc.contains("PERM_DENIED"))
            return Greeter::tr("This account can’t sign in here.");
    }
    return Greeter::tr("That didn’t work. Try again.") + (desc.isEmpty() ? QString() : " (" + desc + ")");
}

void Greeter::handle(const QJsonObject &r)
{
    if (m_pending.isEmpty()) { qWarning() << "greetd: reply to nothing asked" << r; return; }
    const Pending req = m_pending.takeFirst();
    const QString type = r.value("type").toString();
    if (req.kind == Req::Cancel || req.dropped) {
        if (type == "error") qInfo() << "greetd: earlier request ended with" << r.value("description").toString();
        return;
    }
    if (type == "auth_message") {
        const QString kind = r.value("auth_message_type").toString();
        const QString text = r.value("auth_message").toString();
        if (kind == "secret") {
            // The password prompt. Answer with what the person typed, once.
            ++m_secretPrompts;
            if (!m_secret.isEmpty()) { const QString s = m_secret; m_secret.clear(); answer(s); }
            else if (m_secretPrompts == 1 && m_finger == "matched") { m_lastWasFinger = true; m_acted = true; answer(QString()); }
            else if (m_secretPrompts == 1) {
                // "Password, or touch the reader": it waits for whichever comes first
                m_promptPending = true;
                if (m_state != "error") setState("ready");
            }
            else setState("prompt", {}, text);
        } else if (kind == "visible") {
            setState("prompt", {}, text);
        } else if (kind == "info" && text.startsWith("zirah-finger:")) {
            // Fingerprint login: a finger works on this try (pam_zirah_finger)
            m_fingerToken = text.mid(QLatin1String("zirah-finger:").size()).trimmed();
            setFinger("waiting");
            send({{"type", "post_auth_message_response"}}, Req::Answer);
        } else if (kind == "info" && text.startsWith("zirah-finger-off:")) {
            // Why not now: after a restart, 48 hours, 5 misses…
            m_fingerToken.clear();
            setFinger({}, 0, text.mid(QLatin1String("zirah-finger-off:").size()).trimmed());
            send({{"type", "post_auth_message_response"}}, Req::Answer);
        } else if (kind == "info") {
            setState("busy", text);
            send({{"type", "post_auth_message_response"}}, Req::Answer);
        } else {   // error from PAM, e.g. "Password expired"
            setState("busy", text);
            send({{"type", "post_auth_message_response"}}, Req::Answer);
        }
    } else if (type == "success") {
        if (req.kind == Req::Start) {
            emit sessionStarted();
            QCoreApplication::exit(0);   // greetd starts the session once the greeter quits
            return;
        }
        // Opened early (prepare) for an account without a password: start only
        // when the person presses Sign in
        if (!m_acted) { m_authedWaiting = true; setState("ready"); return; }
        // Authenticated: start the Zirah session. start_session hands greetd's
        // session over whatever its answer, so there's nothing left to cancel.
        m_sessionCreated = false;
        setState("starting", "Welcome, " + m_user);
        send({{"type", "start_session"}, {"cmd", QJsonArray{"zirah-session"}},
              {"env", QJsonArray{"XDG_SESSION_TYPE=wayland", "XDG_CURRENT_DESKTOP=Zirah", "XDG_SESSION_DESKTOP=zirah"}}},
             Req::Start);
    } else if (type == "error") {
        const QString kind = r.value("error_type").toString();
        const QString desc = r.value("description").toString();
        m_secret.clear();
        m_promptPending = false;
        m_fingerToken.clear();
        // Free greetd's failed session now (see sendCancel); its reply is ignored
        if (m_sessionCreated) { sendCancel(); m_sessionCreated = false; }
        setState("error", m_lastWasFinger ? tr("Not a match. Try again, or type your password.") : signInProblem(kind, desc));
        m_lastWasFinger = false;
        m_again.start();
    }
}

void Greeter::restart() { QProcess::startDetached("systemctl", {"reboot", "--no-wall"}); }
void Greeter::shutDown() { QProcess::startDetached("systemctl", {"poweroff", "--no-wall"}); }

void Greeter::tick()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QLocale loc = QLocale::system();
    const QString t = loc.toString(now.time(), clockFormat(loc));
    const QString d = loc.toString(now.date(), "dddd, d MMMM");
    if (t != m_timeText || d != m_dateText) { m_timeText = t; m_dateText = d; emit clockChanged(); }
}

void Greeter::refreshFacts()
{
    QVariantMap net{{"up", false}, {"type", "none"}};
    const QDir ifs("/sys/class/net");
    for (const QString &name : ifs.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (name == "lo") continue;
        if (readFile(ifs.filePath(name + "/operstate")) == "up") {
            net["up"] = true; net["type"] = QFileInfo::exists(ifs.filePath(name + "/wireless")) ? "wifi" : "wired"; break;
        }
    }
    QVariantMap bat{{"present", false}};
    const QDir ps("/sys/class/power_supply");
    for (const QString &name : ps.entryList({"BAT*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        bat["present"] = true; bat["percent"] = readFile(ps.filePath(name + "/capacity")).toInt();
        const QString st = readFile(ps.filePath(name + "/status")); bat["charging"] = (st == "Charging" || st == "Full"); break;
    }
    if (net != m_network || bat != m_battery) { m_network = net; m_battery = bat; emit factsChanged(); }
}

QString Greeter::keyboardLayout() const
{
    // The keyboard this screen types with: zirah-greeter-session hands the
    // computer's (/etc/default/keyboard, set in Welcome) to cage
    const QString chosen = qEnvironmentVariable("XKB_DEFAULT_LAYOUT").section(',', 0, 0).trimmed();
    if (!chosen.isEmpty()) return chosen.toUpper();
    for (const QString &line : readFile("/etc/zirah/wayfire.ini").split('\n'))
        if (line.trimmed().startsWith("xkb_layout")) return line.section('=', 1).trimmed().section(',', 0, 0).toUpper();
    return "US";
}
QString Greeter::version() const
{
    for (const QString &line : readFile("/usr/lib/os-release").split('\n'))
        if (line.startsWith("PRETTY_NAME=")) return line.mid(12).remove('"');
    return "Zirah";
}
bool Greeter::developmentBuild() const { return QFileInfo::exists("/home/dev"); }
