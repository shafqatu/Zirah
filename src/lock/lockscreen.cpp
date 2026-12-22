#include "lockscreen.h"
#include "language.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <pwd.h>
#include <unistd.h>

namespace
{
LockScreen *s_instance = nullptr;
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-lock-auth");

QString readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}

}   // namespace

LockScreen::LockScreen(QObject *parent) : QObject(parent)
{
    s_instance = this;
    if (const passwd *pw = getpwuid(getuid())) {
        m_user = QString::fromLocal8Bit(pw->pw_name);
        m_fullName = QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0).trimmed();
    }
    if (m_fullName.isEmpty()) m_fullName = m_user;
    // Their picture (Control Panel › Users), round already
    const QString pic = QStringLiteral("/var/lib/zirah/users/%1.png").arg(m_user);
    if (QFileInfo::exists(pic)) m_picture = QUrl::fromLocalFile(pic).toString();

    // The finger broker says how a finger goes, by the token PAM's step gave
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security/Fingers"),
                                         QStringLiteral("org.zirah.Security.Fingers1"), QStringLiteral("State"), this,
                                         SLOT(fingerState(QString,QString,QString)));
    m_again.setSingleShot(true);
    m_again.setInterval(1200);
    connect(&m_again, &QTimer::timeout, this, &LockScreen::startHelper);

    tick();
    m_clock.start(this, [this] { tick(); });       // once a minute: no seconds are shown
    refreshFacts();
    // The charger and the network as they change; everything every 30 s anyway
    m_news.start(this, [this](const QString &) { refreshFacts(); });
    // … and the count of notifications when the list is written
    auto *notes = new QFileSystemWatcher({QDir::homePath() + QStringLiteral("/.local/state/zirah")}, this);
    auto *soon = new QTimer(this);
    soon->setSingleShot(true);
    soon->setInterval(500);
    connect(notes, &QFileSystemWatcher::directoryChanged, soon, qOverload<>(&QTimer::start));
    connect(soon, &QTimer::timeout, this, &LockScreen::refreshFacts);
    m_facts.setInterval(30000);
    connect(&m_facts, &QTimer::timeout, this, &LockScreen::refreshFacts);
    m_facts.start();
}

LockScreen::~LockScreen()
{
    if (m_helper) {
        m_helper->disconnect(this);
        m_helper->kill();
        m_helper->waitForFinished(500);
    }
    m_typed.fill('\0');
    if (s_instance == this) s_instance = nullptr;
}

LockScreen *LockScreen::instance() { return s_instance; }

LockScreen *LockScreen::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void LockScreen::begin()
{
    if (m_demo) return;
    startHelper();
}

void LockScreen::setState(const QString &s, const QString &m)
{
    if (m_state == s && m_message == m) return;
    m_state = s;
    m_message = m;
    emit stateChanged();
}

void LockScreen::setFinger(const QString &state, int tries, const QString &note)
{
    if (m_finger == state && m_fingerTries == tries && m_fingerNote == note) return;
    m_finger = state;
    m_fingerTries = tries;
    m_fingerNote = note;
    emit fingerChanged();
}

// One PAM conversation per try, in its own process
void LockScreen::startHelper()
{
    if (m_helper) {
        m_helper->disconnect(this);
        m_helper->kill();
        m_helper->deleteLater();
        m_helper = nullptr;
    }
    m_buffer.clear();
    m_promptPending = false;
    m_fingerToken.clear();
    setFinger({});
    m_helper = new QProcess(this);
    m_helper->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(m_helper, &QProcess::readyReadStandardOutput, this, &LockScreen::readHelper);
    connect(m_helper, &QProcess::finished, this, [this] {
        // Ended without a verdict (killed, crashed): ask again
        if (m_state != QLatin1String("unlocking")) m_again.start();
    });
    m_helper->start(kHelper, {});
    if (m_state == QLatin1String("starting")) setState(QStringLiteral("ready"));
}

void LockScreen::readHelper()
{
    if (!m_helper) return;
    m_buffer += m_helper->readAllStandardOutput();
    while (true) {
        const int nl = m_buffer.indexOf('\n');
        if (nl < 0) return;
        const QString line = QString::fromUtf8(m_buffer.left(nl));
        m_buffer.remove(0, nl + 1);
        if (const QLatin1String pre("INFO zirah-finger:"); line.startsWith(pre)) {
            m_fingerToken = line.mid(pre.size()).trimmed();
            setFinger(QStringLiteral("waiting"));
        } else if (const QLatin1String off("INFO zirah-finger-off:"); line.startsWith(off)) {
            m_fingerToken.clear();
            setFinger({}, 0, line.mid(off.size()).trimmed());
        } else if (line.startsWith(QLatin1String("PROMPT "))) {
            if (!m_typed.isEmpty()) {
                QByteArray t = m_typed;
                m_typed.fill('\0');
                m_typed.clear();
                m_lastWasFinger = false;
                setState(QStringLiteral("busy"));
                m_helper->write(t + '\n');
                t.fill('\0');
            } else if (m_finger == QLatin1String("matched")) {
                m_lastWasFinger = true;
                setState(QStringLiteral("busy"));
                m_helper->write("\n");
            } else {
                m_promptPending = true;
                if (m_state != QLatin1String("error")) setState(QStringLiteral("ready"));
            }
        } else if (line == QLatin1String("DONE OK")) {
            qInfo("zirah-lock: the person is back");
            setState(QStringLiteral("unlocking"));
            m_helper->disconnect(this);
            emit unlocked();
            if (onUnlocked) QMetaObject::invokeMethod(this, [this] { onUnlocked(); }, Qt::QueuedConnection);
            else qWarning("zirah-lock: nothing to give the session back to");
            return;
        } else if (line.startsWith(QLatin1String("DONE"))) {
            m_helper->disconnect(this);
            setState(QStringLiteral("error"), m_lastWasFinger ? tr("Not a match. Try again, or type your password.")
                                                              : tr("That password isn’t right. Try again."));
            m_lastWasFinger = false;
            m_again.start();
        }
    }
}

void LockScreen::fingerState(const QString &token, const QString &state, const QString &json)
{
    if (token.isEmpty() || token != m_fingerToken) return;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    if (state == QLatin1String("stopped")) { setFinger({}); return; }
    setFinger(state, o.value(QLatin1String("tries")).toInt(), state == QLatin1String("password") ? o.value(QLatin1String("reason")).toString() : QString());
    // A match: answer the waiting prompt with nothing; PAM's step then asks
    // the broker itself whether it was a match
    if (state == QLatin1String("matched") && m_promptPending && m_helper) {
        m_promptPending = false;
        m_lastWasFinger = true;
        setState(QStringLiteral("busy"));
        m_helper->write("\n");
    }
}

void LockScreen::submit(const QString &password)
{
    if (m_demo || password.isEmpty() || m_state == QLatin1String("busy") || m_state == QLatin1String("unlocking")) return;
    m_again.stop();
    QByteArray pw = password.toUtf8();
    if (pw.contains('\n')) { pw.fill('\0'); return; }
    if (m_promptPending && m_helper) {
        m_promptPending = false;
        m_lastWasFinger = false;
        setState(QStringLiteral("busy"));
        m_helper->write(pw + '\n');
        pw.fill('\0');
        return;
    }
    // Not asked yet (the helper is starting): it goes in when asked
    m_typed = pw;
    pw.fill('\0');
    setState(QStringLiteral("busy"));
    if (!m_helper || m_helper->state() == QProcess::NotRunning) startHelper();
}

void LockScreen::restart() { QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot"), QStringLiteral("--no-wall")}); }
void LockScreen::shutDown() { QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff"), QStringLiteral("--no-wall")}); }

void LockScreen::tick()
{
    const QDateTime now = QDateTime::currentDateTime();
    // As the top bar writes it: Control Panel › Language & Region (24-hour clock,
    // formats), with the names and digits the person reads (src/language)
    static QDateTime seen;
    static QJsonObject prefs;
    const QString path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/shell.json");
    const QDateTime changed = QFileInfo(path).lastModified();
    if (changed != seen) {
        seen = changed;
        QFile f(path);
        prefs = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("prefs")).toObject() : QJsonObject();
    }
    const QString formats = prefs.value(QLatin1String("region.formats")).toString();
    const QString t = zirah::language::date(now, prefs.value(QLatin1String("clock.24h")).toBool(true) ? QStringLiteral("H:mm") : QStringLiteral("h:mm ap"), formats);
    const QString d = zirah::language::date(now, QStringLiteral("dddd, d MMMM"), formats);
    if (t != m_timeText || d != m_dateText) { m_timeText = t; m_dateText = d; emit clockChanged(); }
}

void LockScreen::refreshFacts()
{
    if (m_demo) return;
    QVariantMap net{{"up", false}, {"type", "none"}};
    const QDir ifs(QStringLiteral("/sys/class/net"));
    for (const QString &name : ifs.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (name == QLatin1String("lo")) continue;
        if (readFile(ifs.filePath(name + QStringLiteral("/operstate"))) == QLatin1String("up")) {
            net["up"] = true;
            net["type"] = QFileInfo::exists(ifs.filePath(name + QStringLiteral("/wireless"))) ? "wifi" : "wired";
            break;
        }
    }
    QVariantMap bat{{"present", false}};
    const QDir ps(QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : ps.entryList({QStringLiteral("BAT*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        bat["present"] = true;
        bat["percent"] = readFile(ps.filePath(name + QStringLiteral("/capacity"))).toInt();
        const QString st = readFile(ps.filePath(name + QStringLiteral("/status")));
        bat["charging"] = (st == QLatin1String("Charging") || st == QLatin1String("Full"));
        break;
    }
    // Only how many notifications came, never what they say (the shell's list)
    int unread = 0;
    QFile f(QDir::homePath() + QStringLiteral("/.local/state/zirah/notifications.json"));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        const QJsonArray items = doc.isArray() ? doc.array() : doc.object().value(QLatin1String("items")).toArray();
        for (const QJsonValue &v : items)
            if (!v.toObject().value(QLatin1String("read")).toBool()) ++unread;
    }
    if (net != m_network || bat != m_battery || unread != m_notifications) {
        m_network = net;
        m_battery = bat;
        m_notifications = unread;
        emit factsChanged();
    }
    // Phone link's counts: only how many from each phone (Zirah Phone lets
    // the lock screen ask for nothing else), nothing when it isn't there
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Phone"), QStringLiteral("/org/zirah/Phone"),
                                                    QStringLiteral("org.zirah.Phone1"), QStringLiteral("Call"));
    m << QStringLiteral("LockCounts") << QStringLiteral("[]");
    m.setAutoStartService(false);   // never start the phone service for someone without a phone
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 2000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        QVariantList counts;
        if (!r.isError())
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array()) {
                const QJsonObject o = v.toObject();
                if (o.value(QLatin1String("count")).toInt() > 0)
                    counts << QVariantMap{{"phone", o.value(QLatin1String("phone")).toString().left(40)}, {"count", o.value(QLatin1String("count")).toInt()}};
            }
        if (counts != m_phoneCounts) { m_phoneCounts = counts; emit factsChanged(); }
    });
}

QString LockScreen::keyboardLayout() const
{
    for (const QString &line : readFile(QStringLiteral("/etc/zirah/wayfire.ini")).split(u'\n'))
        if (line.trimmed().startsWith(QLatin1String("xkb_layout"))) return line.section(u'=', 1).trimmed().section(u',', 0, 0).toUpper();
    return QStringLiteral("US");
}

QString LockScreen::version() const
{
    for (const QString &line : readFile(QStringLiteral("/usr/lib/os-release")).split(u'\n'))
        if (line.startsWith(QLatin1String("PRETTY_NAME="))) return line.mid(12).remove(u'"');
    return QStringLiteral("Zirah");
}

void LockScreen::demo(const QString &kind)
{
    // Snapshots: the board's people and states, nothing real
    m_demo = true;
    m_fullName = QStringLiteral("Alex Morgan");
    m_user = QStringLiteral("alex");
    m_picture.clear();
    m_network = {{"up", true}, {"type", "wifi"}};
    m_battery = {{"present", true}, {"percent", 64}, {"charging", false}};
    m_notifications = 3;
    m_phoneCounts = {QVariantMap{{"phone", QStringLiteral("Alex’s phone")}, {"count", 2}}};
    m_state = QStringLiteral("ready");
    if (kind == QLatin1String("missed")) setFinger(QStringLiteral("missed"), 1);
    else if (kind == QLatin1String("restart")) setFinger({}, 0, QStringLiteral("restart"));
    else if (kind == QLatin1String("misses")) setFinger({}, 0, QStringLiteral("misses"));
    else if (kind == QLatin1String("password")) setFinger({});
    else setFinger(QStringLiteral("waiting"));
    emit factsChanged();
    emit stateChanged();
}

// The lock screen's own on-screen keyboard is a later piece (the shell's is
// a layer-shell surface, which never shows above a session lock): the button
// appears when the person turned the keyboard on and that program exists

bool LockScreen::keyboardButton() const
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/shell.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("prefs")).toObject().value(QLatin1String("a11y.osk")).toBool();
}

// (the keyboard is the lock screen's own, in Main.qml)
void LockScreen::showKeyboard() {}

// Fcitx's profile: the ways in their order, and the one new windows start with
// (Language & Region › Typing writes both); only keyboard layouts, since the
// lock screen types without Fcitx
QStringList LockScreen::keyboardWays() const
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/fcitx5/profile"));
    QStringList ways;
    QString first;
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bool inItem = false, inGroup = false;
        for (const QString &raw : QString::fromUtf8(f.readAll()).split(u'\n')) {
            const QString line = raw.trimmed();
            if (line.startsWith(u'[')) {
                inItem = line.startsWith(QLatin1String("[Groups/0/Items/"));
                inGroup = line == QLatin1String("[Groups/0]");
                continue;
            }
            const QString key = line.section(u'=', 0, 0).trimmed(), value = line.section(u'=', 1).trimmed();
            if (inItem && key == QLatin1String("Name") && value.startsWith(QLatin1String("keyboard-")) && !ways.contains(value)) ways << value;
            if (inGroup && key == QLatin1String("DefaultIM")) first = value;
        }
    }
    if (ways.contains(first)) ways.move(ways.indexOf(first), 0);
    if (ways.isEmpty()) ways << QStringLiteral("keyboard-us");
    return ways;
}
